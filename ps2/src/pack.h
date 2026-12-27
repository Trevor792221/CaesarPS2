#ifndef PS2_PACK_H
#define PS2_PACK_H

#include <stdint.h>

/** Entry in the directory of the data archive, as written by builder/convert.go */
typedef struct {
    char name[44]; /**< Lower case name */
    uint32_t sector; /**< Start sector relative to the start of the archive */
    uint32_t size; /**< Size in bytes */
    uint16_t rate; /**< Only for sounds */
    uint8_t channels; /**< Only for sounds */
    uint8_t bits; /**< Only for sounds */
    uint32_t unused[2];
} pack_entry;

/** @return Null, or a description of the problem */
const char *pack_init(void);

/** Finds a file, ignoring case and the type of slashes */
const pack_entry *pack_find(const char *filename);

int pack_num_entries(void);
const pack_entry *pack_get(int index);

/**
 * Reads from the archive, safe to be called from multiple threads.
 * Fastest when offset is on a sector boundary and buffer is aligned on 64 bytes.
 * @return Number of bytes read
 */
int pack_read(const pack_entry *entry, uint32_t offset, void *buffer, int size);

#endif // PS2_PACK_H
