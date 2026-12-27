/*
 * Saved games and settings on the memory card. The card in slot 1 is used, or the one in slot 2
 * when there is no usable card in slot 1.
 */
#include "ps2.h"

#include "pack.h"

#include <fcntl.h>
#include <libmc.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define DIRECTORY "/JULIUSC3"
#define MAX_FILES 100
#define SMALL_FILE 8192
#define MEMCARD_SERVER 0x80000400

static struct {
    int initialized;
    int port; /**< -1 = no usable card */
    int free_kb;
    memcard_file files[MAX_FILES];
    int sizes[MAX_FILES];
    int num_files;
    int is_listed;
    sceMcTblGetDir table[MAX_FILES + 4] __attribute__((aligned(64)));
} data = {.port = -1};

static int sync_result(int call_result)
{
    int result = -100;
    if (call_result < 0) {
        return call_result;
    }
    mcSync(MC_WAIT, NULL, &result);
    return result;
}

static int is_card_usable(int port)
{
    int type = 0, free = 0, format = 0;
    int result = -100;
    if (mcGetInfo(port, 0, &type, &free, &format) != 0) {
        return 0;
    }
    mcSync(MC_WAIT, NULL, &result);
    // 0 = same card as last time, -1 = other card, less than -1: no card or not formatted
    if (result < -1 || type != MC_TYPE_PS2 || !format) {
        return 0;
    }
    data.free_kb = free;
    return 1;
}

static int find_card(void)
{
    if (!data.initialized) {
        return 0;
    }
    if (is_card_usable(0)) {
        data.port = 0;
    } else if (is_card_usable(1)) {
        data.port = 1;
    } else {
        data.port = -1;
    }
    return data.port >= 0;
}

void ps2_memcard_init(void)
{
    data.initialized = ps2_wait_for_driver(MEMCARD_SERVER, 0) && mcInit(MC_TYPE_MC) >= 0;
    if (!data.initialized) {
        ps2_boot_step("  The memory card driver does not respond");
    }
}

/** Creates a valid name for the memory card: at most 31 ASCII characters, keeping the extension */
static void card_name(const char *filename, char *name)
{
    const char *extension = strrchr(filename, '.');
    int base_length = extension ? extension - filename : (int) strlen(filename);
    int extension_length = extension ? strlen(extension) : 0;
    if (base_length > 31 - extension_length) {
        base_length = 31 - extension_length;
    }
    memcpy(name, filename, base_length);
    memcpy(&name[base_length], extension ? extension : "", extension_length);
    name[base_length + extension_length] = 0;
    for (char *c = name; *c; c++) {
        if ((unsigned char) *c < ' ' || (unsigned char) *c > '~' || strchr("/\\?*:", *c)) {
            *c = '_';
        }
    }
}

static void full_path(const char *filename, char *path)
{
    char name[32];
    card_name(filename, name);
    sprintf(path, DIRECTORY "/%s", name);
}

int ps2_memcard_list(const memcard_file **files)
{
    ps2_boot_step("Reading the memory card");
    data.num_files = 0;
    data.is_listed = 1;
    *files = data.files;
    if (!find_card()) {
        return 0;
    }
    int count = sync_result(mcGetDir(data.port, 0, DIRECTORY "/*", 0, MAX_FILES + 4, data.table));
    for (int i = 0; i < count && data.num_files < MAX_FILES; i++) {
        const sceMcTblGetDir *entry = &data.table[i];
        if ((entry->AttrFile & MC_ATTR_SUBDIR) || entry->EntryName[0] == '.') {
            continue;
        }
        memcpy(data.files[data.num_files].name, entry->EntryName, 32);
        data.files[data.num_files].name[31] = 0;
        data.sizes[data.num_files] = entry->FileSizeByte;
        data.num_files++;
    }
    return data.num_files;
}

static int find_file(const char *filename)
{
    if (!data.is_listed) {
        const memcard_file *files;
        ps2_memcard_list(&files);
    }
    char name[32];
    card_name(filename, name);
    for (int i = 0; i < data.num_files; i++) {
        if (strcasecmp(data.files[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int ps2_memcard_has_file(const char *filename)
{
    return find_file(filename) >= 0;
}

void *ps2_memcard_read(const char *filename, int *size)
{
    int index = find_file(filename);
    if (index < 0 || data.port < 0) {
        return 0;
    }
    char path[64];
    sprintf(path, DIRECTORY "/%s", data.files[index].name);
    int fd = sync_result(mcOpen(data.port, 0, path, O_RDONLY));
    if (fd < 0) {
        data.is_listed = 0; // Another card, probably
        return 0;
    }
    int file_size = data.sizes[index];
    uint8_t *buffer = memalign(64, (file_size + 64 + 63) & ~63);
    int total = 0;
    while (buffer && total < file_size) {
        int chunk = file_size - total > 16384 ? 16384 : file_size - total;
        int bytes = sync_result(mcRead(fd, &buffer[total], chunk));
        if (bytes <= 0) {
            break;
        }
        total += bytes;
    }
    sync_result(mcClose(fd));
    if (total != file_size) {
        free(buffer);
        return 0;
    }
    *size = file_size;
    return buffer;
}

static int write_file(const char *path, const uint8_t *buffer, int size)
{
    // Needs to be deleted first: opening does not truncate the file
    sync_result(mcDelete(data.port, 0, path));
    int fd = sync_result(mcOpen(data.port, 0, path, O_WRONLY | O_CREAT));
    if (fd < 0) {
        printf("Unable to create %s: %d\n", path, fd);
        return 0;
    }
    static uint8_t chunk_buffer[16384] __attribute__((aligned(64)));
    int total = 0;
    while (total < size) {
        int chunk = size - total > (int) sizeof(chunk_buffer) ? (int) sizeof(chunk_buffer) : size - total;
        memcpy(chunk_buffer, &buffer[total], chunk);
        int bytes = sync_result(mcWrite(fd, chunk_buffer, chunk));
        if (bytes != chunk) {
            printf("Unable to write %s: %d\n", path, bytes);
            break;
        }
        total += chunk;
    }
    int close_result = sync_result(mcClose(fd));
    if (total != size || close_result < 0) {
        sync_result(mcDelete(data.port, 0, path));
        return 0;
    }
    return 1;
}

/** Copies one of the files that the PS2 browser needs to show the saved games */
static void write_browser_file(const char *name, const char *path)
{
    const pack_entry *entry = pack_find(name);
    if (!entry) {
        return;
    }
    uint8_t *buffer = memalign(64, entry->size + 64);
    if (buffer && pack_read(entry, 0, buffer, entry->size) == (int) entry->size) {
        write_file(path, buffer, entry->size);
    }
    free(buffer);
}

static int create_directory(void)
{
    if (sync_result(mcGetDir(data.port, 0, DIRECTORY, 0, 1, data.table)) > 0) {
        return 1;
    }
    int result = sync_result(mcMkDir(data.port, 0, DIRECTORY));
    if (result < 0 && result != -4) {
        printf("Unable to create directory: %d\n", result);
        return 0;
    }
    write_browser_file("ps2/icon.icn", DIRECTORY "/icon.icn");
    write_browser_file("ps2/icon.sys", DIRECTORY "/icon.sys");
    return 1;
}

static int is_unchanged(const char *filename, const void *buffer, int size)
{
    int index = find_file(filename);
    if (size > SMALL_FILE || index < 0 || data.sizes[index] != size) {
        return 0;
    }
    int old_size;
    void *old = ps2_memcard_read(filename, &old_size);
    int result = old && old_size == size && memcmp(old, buffer, size) == 0;
    free(old);
    return result;
}

int ps2_memcard_write(const char *filename, const void *buffer, int size)
{
    const memcard_file *files;
    ps2_memcard_list(&files);
    if (data.port < 0) {
        printf("No memory card\n");
        return 0;
    }
    if (is_unchanged(filename, buffer, size)) {
        return 1;
    }
    int index = find_file(filename);
    int available = data.free_kb + (index >= 0 ? data.sizes[index] / 1024 : 0);
    // icon and directory entries also take space
    int required = size / 1024 + (data.num_files ? 3 : 50);
    if (available < required) {
        printf("Memory card full: %d KB required, %d KB available\n", required, available);
        return 0;
    }
    char path[64];
    full_path(filename, path);
    int result = create_directory() && write_file(path, buffer, size);
    ps2_memcard_list(&files);
    return result;
}

int ps2_memcard_delete(const char *filename)
{
    int index = find_file(filename);
    if (index < 0 || data.port < 0) {
        return 0;
    }
    char path[64];
    sprintf(path, DIRECTORY "/%s", data.files[index].name);
    int result = sync_result(mcDelete(data.port, 0, path));
    const memcard_file *files;
    ps2_memcard_list(&files);
    return result >= 0;
}
