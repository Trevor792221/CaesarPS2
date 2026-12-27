#include "pack.h"

#include "ps2.h"

#include <delaythread.h>
#include <kernel.h>
#include <libcdvd.h>
#include <malloc.h>
#include <sifrpc.h>
#include <stdio.h>
#include <string.h>

#define SECTOR_SIZE 2048
// Limits the time other threads (i.e. music) have to wait for the disc
#define MAX_SECTORS 64
#define BUFFER_SECTORS 16
#define MAX_RETRIES 50
#define CONNECT_TIMEOUT_MILLIS 10000
#define DISC_TIMEOUT_MILLIS 30000

#define CD_SERVER_INIT 0x80000592
#define CD_SERVER_COMMANDS 0x80000595
#define CD_COMMAND_READ 1

static struct {
    SifRpcClientData_t client;
    uint32_t start_sector;
    int num_entries;
    pack_entry *entries;
    int sema;
    uint32_t buffer_sector; /**< First sector in the buffer, 0 = empty */
    uint8_t buffer[BUFFER_SECTORS * SECTOR_SIZE] __attribute__((aligned(64)));
} data;

/**
 * Reads sectors with a direct call to the CD/DVD server on the IOP.
 * This is the same request that sceCdRead sends. sceCdRead itself is not used, because:
 * - Its version check never releases its semaphore if the server answers in an unexpected way
 * - Waiting for its result needs polling, while this call lets other threads run until the data is there
 * The buffer must be aligned to 64 bytes, so the server never needs to return unaligned parts separately.
 */
static int read_sectors(uint32_t sector, int count, void *buffer)
{
    static uint32_t args[6] __attribute__((aligned(64)));
    static uint8_t unaligned_parts[256] __attribute__((aligned(64)));
    static uint32_t read_position[16] __attribute__((aligned(64)));

    for (int retry = 0; retry < MAX_RETRIES; retry++) {
        args[0] = sector;
        args[1] = count;
        args[2] = (uint32_t) buffer;
        args[3] = 16 | (SCECdSpinNom << 8) | (SCECdSecS2048 << 16);
        args[4] = (uint32_t) unaligned_parts;
        args[5] = (uint32_t) read_position;
        SifWriteBackDCache(buffer, count * SECTOR_SIZE);
        SifWriteBackDCache(unaligned_parts, sizeof(unaligned_parts));
        SifWriteBackDCache(read_position, sizeof(read_position));
        if (SifCallRpc(&data.client, CD_COMMAND_READ, 0, args, sizeof(args), 0, 0, 0, 0) >= 0 &&
            sceCdGetError() == SCECdErNO) {
            ps2_boot_progress(count * SECTOR_SIZE);
            return 1;
        }
        DelayThread(20000);
        sceCdDiskReady(0);
    }
    printf("Unable to read sector %u\n", (unsigned int) sector);
    return 0;
}

static int connect_server(void)
{
    unsigned int start = ps2_get_millis();
    while (SifBindRpc(&data.client, CD_SERVER_COMMANDS, 0) < 0 || !data.client.server) {
        if (ps2_get_millis() - start > CONNECT_TIMEOUT_MILLIS) {
            return 0;
        }
        DelayThread(1000);
    }
    return 1;
}

static int wait_for_disc(void)
{
    unsigned int start = ps2_get_millis();
    while (sceCdDiskReady(1) != SCECdComplete) {
        if (ps2_get_millis() - start > DISC_TIMEOUT_MILLIS) {
            return 0;
        }
        DelayThread(10000);
    }
    return 1;
}

const char *pack_init(void)
{
    ee_sema_t sema = {0};
    sema.init_count = 1;
    sema.max_count = 1;
    data.sema = CreateSema(&sema);

    ps2_boot_step("Connecting to the disc drive");
    if (!ps2_wait_for_driver(CD_SERVER_INIT, 0)) {
        return "The disc driver does not respond.";
    }
    sceCdInit(SCECdINIT);
    ps2_boot_step("Waiting for the disc");
    if (!wait_for_disc() || !connect_server()) {
        return "The disc drive does not respond.";
    }

    ps2_boot_step("Looking for the game data");

    sceCdlFILE file;
    memset(&file, 0, sizeof(file));
    if (!sceCdSearchFile(&file, "\\C3DATA.PAK;1")) {
        return "C3DATA.PAK was not found on the disc.";
    }
    data.start_sector = file.lsn;

    if (!read_sectors(data.start_sector, 1, data.buffer)) {
        return "The disc can not be read.";
    }
    if (memcmp(data.buffer, "C3PK", 4) != 0) {
        return "C3DATA.PAK is not valid.";
    }
    data.num_entries = ((uint32_t *) data.buffer)[1];
    int sectors = (16 + data.num_entries * sizeof(pack_entry) + SECTOR_SIZE - 1) / SECTOR_SIZE;
    uint8_t *directory = memalign(64, sectors * SECTOR_SIZE);
    if (!directory || !read_sectors(data.start_sector, sectors, directory)) {
        return "The list of files can not be read.";
    }
    data.entries = (pack_entry *) (directory + 16);
    return 0;
}

static void normalize(const char *filename, char *result, int size)
{
    int length = 0;
    while (filename[0] == '.' && (filename[1] == '/' || filename[1] == '\\')) {
        filename += 2;
    }
    for (; *filename && length < size - 1; filename++) {
        char c = *filename;
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        if (c == '/' && (!length || result[length - 1] == '/')) {
            continue;
        }
        result[length++] = c;
    }
    result[length] = 0;
}

const pack_entry *pack_find(const char *filename)
{
    char name[128];
    normalize(filename, name, sizeof(name));
    int low = 0;
    int high = data.num_entries - 1;
    while (low <= high) {
        int middle = (low + high) / 2;
        int diff = strcmp(name, data.entries[middle].name);
        if (diff == 0) {
            return &data.entries[middle];
        } else if (diff < 0) {
            high = middle - 1;
        } else {
            low = middle + 1;
        }
    }
    return 0;
}

int pack_num_entries(void)
{
    return data.num_entries;
}

const pack_entry *pack_get(int index)
{
    return &data.entries[index];
}

static int read_part(uint32_t sector, int offset, uint8_t *buffer, int size)
{
    if (offset == 0 && size >= SECTOR_SIZE && ((uintptr_t) buffer & 63) == 0) {
        int count = size / SECTOR_SIZE;
        if (count > MAX_SECTORS) {
            count = MAX_SECTORS;
        }
        return read_sectors(sector, count, buffer) ? count * SECTOR_SIZE : 0;
    }
    if (!data.buffer_sector || sector < data.buffer_sector || sector >= data.buffer_sector + BUFFER_SECTORS) {
        // The archive has padding at the end of the disc: reading too much is not a problem
        data.buffer_sector = 0;
        if (!read_sectors(sector, BUFFER_SECTORS, data.buffer)) {
            return 0;
        }
        data.buffer_sector = sector;
    }
    int buffer_offset = (sector - data.buffer_sector) * SECTOR_SIZE + offset;
    int available = sizeof(data.buffer) - buffer_offset;
    if (size > available) {
        size = available;
    }
    memcpy(buffer, &data.buffer[buffer_offset], size);
    return size;
}

int pack_read(const pack_entry *entry, uint32_t offset, void *buffer, int size)
{
    if (offset >= entry->size || size <= 0) {
        return 0;
    }
    if ((uint32_t) size > entry->size - offset) {
        size = entry->size - offset;
    }
    int total = 0;
    while (total < size) {
        uint32_t position = offset + total;
        WaitSema(data.sema);
        int bytes = read_part(data.start_sector + entry->sector + position / SECTOR_SIZE, position % SECTOR_SIZE,
            (uint8_t *) buffer + total, size - total);
        SignalSema(data.sema);
        if (!bytes) {
            break;
        }
        total += bytes;
    }
    return total;
}
