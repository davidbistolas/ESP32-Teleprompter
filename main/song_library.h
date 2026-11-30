#pragma once

/*
 * Index of the song files in SONG_LIBRARY_DIR: filename, title and artist,
 * sorted by title. Rebuilt whenever the SD card comes back from the computer.
 * Run from the LVGL task only (not thread-safe).
 */

#include <stddef.h>
#include "esp_err.h"
#include "song.h"
#include "storage.h"

#define SONG_LIBRARY_DIR STORAGE_MOUNT_POINT "/lyrics"

typedef struct {
    char *filename;     // e.g. "Africa.txt"
    song_info_t info;
} song_entry_t;

esp_err_t song_library_rebuild(void);
size_t song_library_count(void);
const song_entry_t *song_library_get(size_t index);   // NULL if out of range

/* Look up a song by filename (case-insensitive, like FAT). NULL if it isn't on the card. */
const song_entry_t *song_library_find(const char *filename);

/* Full path of a song, written into buf. */
void song_library_path(const song_entry_t *song, char *buf, size_t size);
