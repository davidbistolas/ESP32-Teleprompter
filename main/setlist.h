#pragma once

/*
 * Set lists: files in SETLIST_DIR ending in ".set" or ".txt" (LivePrompter's set
 * lists are .txt), one entry per line, in order. An entry is either
 *   - a song: its filename in /lyrics ("Africa.txt") or its title ("Africa");
 *     song_library_find() works out which song it means, or
 *   - a header: a line starting with "-" ("--encore--", "---set two---"), a cue
 *     shown between songs. Headers aren't songs: Next/Last Song skip them.
 * Lines are kept as they are, so saving doesn't change entries that weren't edited
 * (blank lines are dropped).
 *
 * Keeps the list of saved set names, and one "open" set list that the Set List,
 * File Manager and Song Lyrics screens work on. Every change to the open set is
 * saved straight away (written to a temporary file, then renamed over the old one).
 * New set lists get SETLIST_EXT; a copy made with "Save as" keeps its original's.
 *
 * Run from the LVGL task only (not thread-safe). Calls that touch the card
 * return ESP_ERR_INVALID_STATE while the computer has it.
 */

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "song_library.h"
#include "storage.h"

#define SETLIST_DIR      STORAGE_MOUNT_POINT "/sets"
#define SETLIST_EXT      ".set"  // for new set lists; ".txt" is read too
#define SETLIST_NAME_MAX 48     // including the terminating NUL

/* ---------- saved set lists ---------- */

/* Re-read the names in SETLIST_DIR (creating the folder if needed), sorted A-Z. */
esp_err_t setlist_scan(void);
size_t setlist_name_count(void);
const char *setlist_name(size_t index);              // without extension; NULL if out of range

/* NULL if the name is usable as a file name; otherwise a message for the user. */
const char *setlist_check_new_name(const char *name);

/* Create an empty set list and open it. */
esp_err_t setlist_create(const char *name);

/* Delete a saved set list (closes it first if it's the open one). */
esp_err_t setlist_delete(const char *name);

/* ---------- the open set list ---------- */

esp_err_t setlist_open(const char *name);
void setlist_close(void);
const char *setlist_current_name(void);              // NULL if none is open

/* Re-read the open set list from the card (after the computer had it).
 * Closes it and returns ESP_ERR_NOT_FOUND if its file is gone. */
esp_err_t setlist_reload(void);

/* Entries (songs and headers). */
size_t setlist_count(void);
const char *setlist_song(size_t index);              // the entry's line, NULL if out of range
bool setlist_is_header(size_t index);

/* A header's text without the dashes ("---set two---" -> "set two"). */
void setlist_header_text(size_t index, char *buf, size_t size);

/* Index of the last entry that refers to this song, or -1. */
int setlist_find(const song_entry_t *song);

/* These change the open set list and save it. On a save error the change is kept
 * in memory and the error is returned. */
esp_err_t setlist_append(const char *filename);
esp_err_t setlist_remove(size_t index);
esp_err_t setlist_move(size_t index, int delta);     // delta -1 = up, +1 = down

/* Save the open set list under a new name and open the copy. */
esp_err_t setlist_save_as(const char *name);
