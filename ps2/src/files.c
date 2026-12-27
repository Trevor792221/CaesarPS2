/*
 * File access for the PlayStation 2.
 *
 * Reading: files on the memory card go first, then files in the archive on the disc.
 * Writing: always to the memory card. The file is written when it is closed.
 */
#include "platform/file_manager.h"

#include "core/file.h"
#include "core/image.h"
#include "pack.h"
#include "ps2.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define WRITE_BUFFER_STEP 65536

typedef struct {
    const pack_entry *entry;
    fpos_t position;
} disc_file;

typedef struct {
    char name[32];
    int writable;
    char *buffer;
    int allocated;
    int size;
    int position;
    int error;
} card_file;

static int is_card_file(const char *filename)
{
    // The other file types are never written by the game
    return !strchr(filename, '/') && !strchr(filename, '\\') && (
        file_has_extension(filename, "sav") || file_has_extension(filename, "svx") ||
        file_has_extension(filename, "ini") || file_has_extension(filename, "inf"));
}

static int seek_position(int position, int size, fpos_t offset, int whence)
{
    if (whence == SEEK_CUR) {
        offset += position;
    } else if (whence == SEEK_END) {
        offset += size;
    }
    return offset < 0 ? -1 : (int) offset;
}

static int disc_read(void *cookie, char *buffer, int size)
{
    disc_file *file = cookie;
    int bytes = pack_read(file->entry, file->position, buffer, size);
    file->position += bytes;
    return bytes;
}

static fpos_t disc_seek(void *cookie, fpos_t offset, int whence)
{
    disc_file *file = cookie;
    int position = seek_position(file->position, file->entry->size, offset, whence);
    if (position < 0) {
        return -1;
    }
    file->position = position;
    return position;
}

static int disc_close(void *cookie)
{
    free(cookie);
    return 0;
}

static int card_read(void *cookie, char *buffer, int size)
{
    card_file *file = cookie;
    if (size > file->size - file->position) {
        size = file->size - file->position;
    }
    if (size <= 0) {
        return 0;
    }
    memcpy(buffer, &file->buffer[file->position], size);
    file->position += size;
    return size;
}

static int card_write(void *cookie, const char *buffer, int size)
{
    card_file *file = cookie;
    int required = file->position + size;
    if (required > file->allocated) {
        int allocated = required + WRITE_BUFFER_STEP;
        char *new_buffer = realloc(file->buffer, allocated);
        if (!new_buffer) {
            file->error = 1;
            return -1;
        }
        file->buffer = new_buffer;
        file->allocated = allocated;
    }
    memcpy(&file->buffer[file->position], buffer, size);
    file->position += size;
    if (file->position > file->size) {
        file->size = file->position;
    }
    return size;
}

static fpos_t card_seek(void *cookie, fpos_t offset, int whence)
{
    card_file *file = cookie;
    int position = seek_position(file->position, file->size, offset, whence);
    if (position < 0 || position > file->size) {
        return -1;
    }
    file->position = position;
    return position;
}

static int card_close(void *cookie)
{
    card_file *file = cookie;
    int result = 0;
    if (file->writable) {
        if (file->error || !ps2_memcard_write(file->name, file->buffer, file->size)) {
            result = -1;
        }
    }
    free(file->buffer);
    free(file);
    return result;
}

static FILE *open_from_card(const char *filename, int writable)
{
    // Saving a game must not fail because of cached images
    image_free_external_images();
    ps2_sound_free_memory();

    card_file *file = calloc(1, sizeof(card_file));
    if (!file) {
        return 0;
    }
    snprintf(file->name, sizeof(file->name), "%s", filename);
    file->writable = writable;
    if (!writable) {
        file->buffer = ps2_memcard_read(filename, &file->size);
        if (!file->buffer) {
            free(file);
            return 0;
        }
    }
    FILE *fp = funopen(file, writable ? 0 : card_read, writable ? card_write : 0, card_seek, card_close);
    if (!fp) {
        free(file->buffer);
        free(file);
    }
    return fp;
}

FILE *platform_file_manager_open_file(const char *filename, const char *mode)
{
    if (!filename) {
        return 0;
    }
    if (strchr(mode, 'w')) {
        return is_card_file(filename) ? open_from_card(filename, 1) : 0;
    }
    if (is_card_file(filename) && ps2_memcard_has_file(filename)) {
        FILE *fp = open_from_card(filename, 0);
        if (fp) {
            return fp;
        }
    }
    const pack_entry *entry = pack_find(filename);
    if (!entry) {
        return 0;
    }
    ps2_boot_step("Loading %s", filename);
    disc_file *file = calloc(1, sizeof(disc_file));
    if (!file) {
        return 0;
    }
    file->entry = entry;
    FILE *fp = funopen(file, disc_read, 0, disc_seek, disc_close);
    if (!fp) {
        free(file);
    }
    return fp;
}

int platform_file_manager_close_file(FILE *stream)
{
    return fclose(stream);
}

int platform_file_manager_file_exists(const char *filename)
{
    return (is_card_file(filename) && ps2_memcard_has_file(filename)) || pack_find(filename) != 0;
}

int platform_file_manager_remove_file(const char *filename)
{
    return ps2_memcard_delete(filename);
}

int platform_file_manager_list_directory_contents(
    const char *dir, int type, const char *extension, int (*callback)(const char *))
{
    if (!(type & TYPE_FILE) || (dir && *dir && strcmp(dir, ".") != 0)) {
        return LIST_NO_MATCH;
    }
    const memcard_file *files;
    int num_files = ps2_memcard_list(&files);
    for (int i = 0; i < num_files; i++) {
        if (file_has_extension(files[i].name, extension) && callback(files[i].name) == LIST_MATCH) {
            return LIST_MATCH;
        }
    }
    for (int i = 0; i < pack_num_entries(); i++) {
        const char *name = pack_get(i)->name;
        if (strchr(name, '/') || !file_has_extension(name, extension)) {
            continue;
        }
        int is_on_card = 0;
        for (int j = 0; j < num_files; j++) {
            is_on_card |= strcasecmp(files[j].name, name) == 0;
        }
        if (is_on_card) {
            continue;
        }
        // Names in the archive are lower case, capitalize for display
        char display_name[FILE_NAME_MAX];
        snprintf(display_name, FILE_NAME_MAX, "%s", name);
        if (display_name[0] >= 'a' && display_name[0] <= 'z') {
            display_name[0] += 'A' - 'a';
        }
        if (callback(display_name) == LIST_MATCH) {
            return LIST_MATCH;
        }
    }
    return LIST_NO_MATCH;
}

int platform_file_manager_should_case_correct_file(void)
{
    return 0;
}

int platform_file_manager_compare_filename(const char *a, const char *b)
{
    return strcasecmp(a, b);
}

int platform_file_manager_compare_filename_prefix(const char *filename, const char *prefix, int prefix_len)
{
    return strncasecmp(filename, prefix, prefix_len);
}

int platform_file_manager_set_base_path(const char *path)
{
    return 1;
}
