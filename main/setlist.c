#include "setlist.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_log.h"

static const char *TAG = "setlist";

#define TMP_EXT  ".tmp"         // "<name>.set.tmp" while saving
#define PATH_LEN 320

/* A growable array of malloc'd strings. */
typedef struct {
    char **items;
    size_t count;
    size_t cap;
} strlist_t;

static strlist_t s_names;       // saved set lists, sorted
static strlist_t s_songs;       // songs in the open set list
static char s_current[SETLIST_NAME_MAX];
static bool s_is_open;

/* ---------- helpers ---------- */

static void strlist_clear(strlist_t *l)
{
    for (size_t i = 0; i < l->count; i++) {
        free(l->items[i]);
    }
    free(l->items);
    *l = (strlist_t){ 0 };
}

static bool strlist_insert(strlist_t *l, size_t index, const char *s)
{
    if (l->count == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 32;
        char **p = realloc(l->items, cap * sizeof(*p));
        if (p == NULL) {
            return false;
        }
        l->items = p;
        l->cap = cap;
    }
    char *copy = strdup(s);
    if (copy == NULL) {
        return false;
    }
    memmove(&l->items[index + 1], &l->items[index], (l->count - index) * sizeof(*l->items));
    l->items[index] = copy;
    l->count++;
    return true;
}

static void strlist_erase(strlist_t *l, size_t index)
{
    free(l->items[index]);
    memmove(&l->items[index], &l->items[index + 1], (l->count - index - 1) * sizeof(*l->items));
    l->count--;
}

static int compare_names(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) {
        s++;
    }
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    return s;
}

static bool ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcasecmp(s + n - m, suffix) == 0;
}

static void set_path(char *buf, const char *name, const char *ext)
{
    snprintf(buf, PATH_LEN, "%s/%s%s", SETLIST_DIR, name, ext);
}

static bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static esp_err_t ensure_dir(void)
{
    if (mkdir(SETLIST_DIR, 0777) != 0 && errno != EEXIST) {
        ESP_LOGE(TAG, "Can't create %s (errno %d)", SETLIST_DIR, errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

/* Write a song list to <name>.set: write a temporary file, then swap it in.
 * FAT can't rename over an existing file, so the old one is deleted first;
 * setlist_scan() recovers a leftover .tmp if the power fails in between. */
static esp_err_t write_file(const char *name, const strlist_t *songs)
{
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (ensure_dir() != ESP_OK) {
        return ESP_FAIL;
    }
    char path[PATH_LEN], tmp[PATH_LEN];
    set_path(path, name, SETLIST_EXT);
    set_path(tmp, name, SETLIST_EXT TMP_EXT);

    FILE *f = fopen(tmp, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Can't write %s (errno %d)", tmp, errno);
        return ESP_FAIL;
    }
    bool ok = true;
    for (size_t i = 0; i < songs->count && ok; i++) {
        ok = fprintf(f, "%s\r\n", songs->items[i]) > 0;   // CRLF, like the song files
    }
    ok = (fflush(f) == 0) && ok;
    ok = (fsync(fileno(f)) == 0) && ok;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        ESP_LOGE(TAG, "Writing %s failed", tmp);
        unlink(tmp);
        return ESP_FAIL;
    }
    unlink(path);   // fine if it didn't exist
    if (rename(tmp, path) != 0) {
        ESP_LOGE(TAG, "Can't rename %s (errno %d)", tmp, errno);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Saved %s (%u songs)", path, (unsigned)songs->count);
    return ESP_OK;
}

static esp_err_t save_current(void)
{
    return s_is_open ? write_file(s_current, &s_songs) : ESP_ERR_INVALID_STATE;
}

/* Read <name>.set into songs. Lines are trimmed and blank lines skipped; a name
 * without ".txt" gets it added, and any folder part is dropped. */
static esp_err_t read_file(const char *name, strlist_t *songs)
{
    char path[PATH_LEN];
    set_path(path, name, SETLIST_EXT);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    char line[300];
    bool first = true;
    esp_err_t err = ESP_OK;
    while (fgets(line, sizeof(line), f)) {
        char *s = line;
        if (first && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) {
            s += 3;   // UTF-8 BOM
        }
        first = false;
        s = trim(s);
        const char *slash = strrchr(s, '/');
        const char *back = strrchr(s, '\\');
        if (back > slash) {
            slash = back;
        }
        if (slash) {
            s = (char *)slash + 1;
        }
        if (*s == '\0') {
            continue;
        }
        char song[300];
        snprintf(song, sizeof(song), ends_with(s, ".txt") ? "%s" : "%s.txt", s);
        if (!strlist_insert(songs, songs->count, song)) {
            err = ESP_ERR_NO_MEM;
            break;
        }
    }
    fclose(f);
    return err;
}

/* ---------- saved set lists ---------- */

esp_err_t setlist_scan(void)
{
    strlist_clear(&s_names);
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (ensure_dir() != ESP_OK) {
        return ESP_FAIL;
    }
    DIR *dir = opendir(SETLIST_DIR);
    if (dir == NULL) {
        return ESP_FAIL;
    }
    struct dirent *e;
    while ((e = readdir(dir)) != NULL) {
        if (e->d_type == DT_DIR || e->d_name[0] == '.') {
            continue;
        }
        char name[300];
        snprintf(name, sizeof(name), "%s", e->d_name);

        if (ends_with(name, SETLIST_EXT TMP_EXT)) {
            // A save was interrupted after the old file was deleted: keep the new one.
            name[strlen(name) - strlen(SETLIST_EXT TMP_EXT)] = '\0';
            char path[PATH_LEN], tmp[PATH_LEN];
            set_path(path, name, SETLIST_EXT);
            set_path(tmp, name, SETLIST_EXT TMP_EXT);
            if (file_exists(path)) {
                unlink(tmp);
                continue;   // the .set itself is (or will be) listed
            }
            if (rename(tmp, path) != 0) {
                continue;
            }
            ESP_LOGW(TAG, "Recovered %s from an interrupted save", path);
        } else if (ends_with(name, SETLIST_EXT)) {
            name[strlen(name) - strlen(SETLIST_EXT)] = '\0';
        } else {
            continue;
        }
        if (strlen(name) < SETLIST_NAME_MAX && !strlist_insert(&s_names, s_names.count, name)) {
            break;
        }
    }
    closedir(dir);
    qsort(s_names.items, s_names.count, sizeof(*s_names.items), compare_names);
    ESP_LOGI(TAG, "%u set lists", (unsigned)s_names.count);
    return ESP_OK;
}

size_t setlist_name_count(void)
{
    return s_names.count;
}

const char *setlist_name(size_t index)
{
    return index < s_names.count ? s_names.items[index] : NULL;
}

const char *setlist_check_new_name(const char *name)
{
    size_t n = strlen(name);
    if (n == 0) {
        return "Please enter a name.";
    }
    if (n >= SETLIST_NAME_MAX) {
        return "That name is too long.";
    }
    if (isspace((unsigned char)name[0]) || isspace((unsigned char)name[n - 1])) {
        return "The name can't start or end with a space.";
    }
    if (name[0] == '.' || name[n - 1] == '.') {
        return "The name can't start or end with a dot.";
    }
    for (const char *p = name; *p; p++) {
        if ((unsigned char)*p < 0x20 || (unsigned char)*p > 0x7E || strchr("\\/:*?\"<>|", *p)) {
            return "The name can't contain \\ / : * ? \" < > |";
        }
    }
    char path[PATH_LEN];
    set_path(path, name, SETLIST_EXT);
    if (storage_is_available() && file_exists(path)) {
        return "A set list with that name already exists.";
    }
    return NULL;
}

esp_err_t setlist_create(const char *name)
{
    strlist_t empty = { 0 };
    esp_err_t err = write_file(name, &empty);
    if (err == ESP_OK) {
        strlist_clear(&s_songs);
        snprintf(s_current, sizeof(s_current), "%s", name);
        s_is_open = true;
    }
    return err;
}

esp_err_t setlist_delete(const char *name)
{
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_is_open && strcasecmp(name, s_current) == 0) {
        setlist_close();
    }
    char path[PATH_LEN];
    set_path(path, name, SETLIST_EXT);
    if (unlink(path) != 0) {
        ESP_LOGE(TAG, "Can't delete %s (errno %d)", path, errno);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Deleted %s", path);
    return ESP_OK;
}

/* ---------- the open set list ---------- */

esp_err_t setlist_open(const char *name)
{
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    strlist_t songs = { 0 };
    esp_err_t err = read_file(name, &songs);
    if (err != ESP_OK) {
        strlist_clear(&songs);
        return err;
    }
    strlist_clear(&s_songs);
    s_songs = songs;
    snprintf(s_current, sizeof(s_current), "%s", name);
    s_is_open = true;
    ESP_LOGI(TAG, "Opened \"%s\" (%u songs)", name, (unsigned)s_songs.count);
    return ESP_OK;
}

void setlist_close(void)
{
    strlist_clear(&s_songs);
    s_current[0] = '\0';
    s_is_open = false;
}

const char *setlist_current_name(void)
{
    return s_is_open ? s_current : NULL;
}

esp_err_t setlist_reload(void)
{
    if (!s_is_open) {
        return ESP_OK;
    }
    char name[SETLIST_NAME_MAX];
    snprintf(name, sizeof(name), "%s", s_current);
    esp_err_t err = setlist_open(name);
    if (err == ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "\"%s\" is no longer on the card", name);
        setlist_close();
    }
    return err;
}

size_t setlist_count(void)
{
    return s_songs.count;
}

const char *setlist_song(size_t index)
{
    return index < s_songs.count ? s_songs.items[index] : NULL;
}

int setlist_find(const char *filename)
{
    for (size_t i = s_songs.count; i-- > 0;) {
        if (strcasecmp(s_songs.items[i], filename) == 0) {
            return (int)i;
        }
    }
    return -1;
}

esp_err_t setlist_append(const char *filename)
{
    if (!s_is_open) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!strlist_insert(&s_songs, s_songs.count, filename)) {
        return ESP_ERR_NO_MEM;
    }
    return save_current();
}

esp_err_t setlist_remove(size_t index)
{
    if (!s_is_open || index >= s_songs.count) {
        return ESP_ERR_INVALID_ARG;
    }
    strlist_erase(&s_songs, index);
    return save_current();
}

esp_err_t setlist_move(size_t index, int delta)
{
    size_t to = index + delta;
    if (!s_is_open || index >= s_songs.count || to >= s_songs.count) {
        return ESP_ERR_INVALID_ARG;
    }
    char *tmp = s_songs.items[index];
    s_songs.items[index] = s_songs.items[to];
    s_songs.items[to] = tmp;
    return save_current();
}

esp_err_t setlist_save_as(const char *name)
{
    if (!s_is_open) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = write_file(name, &s_songs);
    if (err == ESP_OK) {
        snprintf(s_current, sizeof(s_current), "%s", name);
    }
    return err;
}
