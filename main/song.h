#pragma once

/*
 * Song files: plain text with a subset of LivePrompter (ChordPro-style) tags.
 * See DESIGN.md, "Song files use LivePrompter (ChordPro-style) tags".
 */

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define SONG_TITLE_MAX  96
#define SONG_ARTIST_MAX 96

typedef struct {
    uint32_t chorus;    // 0xRRGGBB
    uint32_t comment;   // 0xRRGGBB
} song_colors_t;

typedef struct {
    char title[SONG_TITLE_MAX];     // from {title:}, or the filename without ".txt"
    char artist[SONG_ARTIST_MAX];   // from {artist:} / {artists:}, or ""
} song_info_t;

/* Read just the title and artist. Stops at the first lyric line, so it's quick. */
esp_err_t song_read_info(const char *path, song_info_t *info);

/*
 * Load a song as text for an lv_label with recolouring enabled:
 * tags removed, chorus and comment lines wrapped in "#RRGGBB ...#", literal '#' escaped.
 * On success *out is a malloc'd string the caller must free().
 */
esp_err_t song_load_display_text(const char *path, const song_colors_t *colors, char **out);
