#include "song_library.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "song_library";

/* A damaged card can have a folder that loops back on itself: don't read forever. */
#define SONG_LIBRARY_MAX 2000

static song_entry_t *s_songs;
static size_t s_count;

static void clear(void)
{
    for (size_t i = 0; i < s_count; i++) {
        free(s_songs[i].filename);
        free(s_songs[i].file_key);
        free(s_songs[i].title_key);
    }
    free(s_songs);
    s_songs = NULL;
    s_count = 0;
}

/* Skip hidden files and the junk computers leave behind (macOS "._*" etc.). */
static bool is_song_file(const struct dirent *e)
{
    if (e->d_type == DT_DIR || e->d_name[0] == '.') {
        return false;
    }
    const char *dot = strrchr(e->d_name, '.');
    return dot != NULL && strcasecmp(dot, ".txt") == 0;
}

static int compare_by_title(const void *a, const void *b)
{
    const song_entry_t *sa = a, *sb = b;
    int c = strcasecmp(sa->info.title, sb->info.title);
    return c ? c : strcasecmp(sa->filename, sb->filename);
}

esp_err_t song_library_rebuild(void)
{
    clear();
    int64_t start = esp_timer_get_time();

    DIR *dir = opendir(SONG_LIBRARY_DIR);
    if (dir == NULL) {
        ESP_LOGW(TAG, "No %s folder on the card", SONG_LIBRARY_DIR);
        return ESP_ERR_NOT_FOUND;
    }

    size_t cap = 0;
    struct dirent *e;
    char path[300];
    while ((e = readdir(dir)) != NULL) {
        if (s_count >= SONG_LIBRARY_MAX) {
            ESP_LOGW(TAG, "More than %d songs: the rest are ignored", SONG_LIBRARY_MAX);
            break;
        }
        if (!is_song_file(e)) {
            continue;
        }
        if (s_count == cap) {
            size_t new_cap = cap ? cap * 2 : 64;
            song_entry_t *p = heap_caps_realloc(s_songs, new_cap * sizeof(*p), MALLOC_CAP_SPIRAM);
            if (p == NULL) {
                ESP_LOGE(TAG, "Out of memory after %u songs", (unsigned)s_count);
                break;
            }
            s_songs = p;
            cap = new_cap;
        }
        song_entry_t *song = &s_songs[s_count];
        song->filename = strdup(e->d_name);
        if (song->filename == NULL) {
            break;
        }
        snprintf(path, sizeof(path), "%s/%s", SONG_LIBRARY_DIR, e->d_name);
        song_read_info(path, &song->info);
        char key[sizeof(song->info.title)];
        song_library_key(song->filename, key, sizeof(key));
        song->file_key = strdup(key);
        song_library_key(song->info.title, key, sizeof(key));
        song->title_key = strdup(key);
        if (song->file_key == NULL || song->title_key == NULL) {
            free(song->filename);
            free(song->file_key);
            free(song->title_key);
            break;
        }
        s_count++;
    }
    closedir(dir);

    qsort(s_songs, s_count, sizeof(*s_songs), compare_by_title);

    ESP_LOGI(TAG, "%u songs indexed in %lld ms", (unsigned)s_count,
             (long long)((esp_timer_get_time() - start) / 1000));
    for (size_t i = 0; i < s_count; i++) {
        ESP_LOGD(TAG, "  %-40s %-28s %s", s_songs[i].info.title, s_songs[i].info.artist, s_songs[i].filename);
    }
    return ESP_OK;
}

size_t song_library_count(void)
{
    return s_count;
}

const song_entry_t *song_library_get(size_t index)
{
    return index < s_count ? &s_songs[index] : NULL;
}

void song_library_key(const char *text, char *buf, size_t size)
{
    const char *slash = strrchr(text, '/');
    const char *back = strrchr(text, '\\');
    if (back > slash) {
        slash = back;
    }
    if (slash) {
        text = slash + 1;
    }
    size_t len = strlen(text);
    if (len >= 4 && strcasecmp(text + len - 4, ".txt") == 0) {
        len -= 4;
    }
    size_t n = 0;
    for (size_t i = 0; i < len && n + 1 < size; i++) {
        unsigned char c = (unsigned char)text[i];
        if (isalnum(c)) {
            buf[n++] = (char)tolower(c);
        }
    }
    if (size > 0) {
        buf[n] = '\0';
    }
}

const song_entry_t *song_library_find(const char *entry)
{
    for (size_t i = 0; i < s_count; i++) {
        if (strcasecmp(s_songs[i].filename, entry) == 0) {
            return &s_songs[i];
        }
    }
    char key[sizeof(s_songs[0].info.title)];
    song_library_key(entry, key, sizeof(key));
    if (key[0] == '\0') {
        return NULL;
    }
    for (size_t i = 0; i < s_count; i++) {
        if (strcmp(s_songs[i].file_key, key) == 0) {
            return &s_songs[i];
        }
    }
    for (size_t i = 0; i < s_count; i++) {
        if (strcmp(s_songs[i].title_key, key) == 0) {
            return &s_songs[i];
        }
    }
    return NULL;
}

void song_library_path(const song_entry_t *song, char *buf, size_t size)
{
    snprintf(buf, size, "%s/%s", SONG_LIBRARY_DIR, song->filename);
}
