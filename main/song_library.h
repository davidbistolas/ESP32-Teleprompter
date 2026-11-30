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
    char *file_key;     // song_library_key() of the filename and the title
    char *title_key;
} song_entry_t;

esp_err_t song_library_rebuild(void);
size_t song_library_count(void);
const song_entry_t *song_library_get(size_t index);   // NULL if out of range

/*
 * Look up a song from a set list line, which may be a filename ("Doesn t Really
 * Matter.txt", as the device writes) or a title ("Doesn't Really Matter", as
 * LivePrompter set lists often have). Tried in order: the exact filename
 * (case-insensitive), then a loose match on the filename, then on the title.
 * Loose means only letters and digits count, ignoring case: "Lets Go" matches
 * "Let's Go". A folder part and ".txt" are ignored. NULL if nothing matches.
 */
const song_entry_t *song_library_find(const char *entry);

/* The loose form used above: letters and digits only, lower case, without a
 * folder part or ".txt". Writes at most size-1 characters. */
void song_library_key(const char *text, char *buf, size_t size);

/* Full path of a song, written into buf. */
void song_library_path(const song_entry_t *song, char *buf, size_t size);
