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

#define TXT_EXT  ".txt"         // LivePrompter's set lists
#define TMP_EXT  ".tmp"         // "<name>.set.tmp" while saving
#define EXT_LEN  4              // both ".set" and ".txt"
#define PATH_LEN 320
#define HEADER_MARK "-"             // "-cue-", "--encore--", "---set two---"

/* Limits, so a damaged card (e.g. a folder or file that loops) can't keep us reading forever. */
#define MAX_SET_LISTS 500
#define MAX_SONGS     500
#define MAX_LINES     2000

/* A growable array of malloc'd strings. */
typedef struct {
    char **items;
    size_t count;
    size_t cap;
} strlist_t;

static strlist_t s_names;       // saved set lists without extension, sorted
static strlist_t s_exts;        // each one's extension, same order
static strlist_t s_songs;       // entries of the open set list
static char s_current[SETLIST_NAME_MAX];
static char s_current_ext[EXT_LEN + 1];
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

/* The set list extension a filename ends with, or NULL. */
static const char *set_ext(const char *filename)
{
    if (ends_with(filename, SETLIST_EXT)) {
        return SETLIST_EXT;
    }
    if (ends_with(filename, TXT_EXT)) {
        return TXT_EXT;
    }
    return NULL;
}

static void set_path(char *buf, const char *name, const char *ext, const char *suffix)
{
    snprintf(buf, PATH_LEN, "%s/%s%s%s", SETLIST_DIR, name, ext, suffix);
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

/* Index in s_names, or -1. */
static int find_name(const char *name)
{
    for (size_t i = 0; i < s_names.count; i++) {
        if (strcasecmp(s_names.items[i], name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* The extension of a saved set list; SETLIST_EXT if it isn't known. */
static const char *ext_of(const char *name)
{
    int i = find_name(name);
    return i >= 0 ? s_exts.items[i] : SETLIST_EXT;
}

/* Write entries to <name><ext>: write a temporary file, then swap it in.
 * FAT can't rename over an existing file, so the old one is deleted first;
 * setlist_scan() recovers a leftover .tmp if the power fails in between. */
static esp_err_t write_file(const char *name, const char *ext, const strlist_t *songs)
{
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (ensure_dir() != ESP_OK) {
        return ESP_FAIL;
    }
    char path[PATH_LEN], tmp[PATH_LEN];
    set_path(path, name, ext, "");
    set_path(tmp, name, ext, TMP_EXT);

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
    ESP_LOGI(TAG, "Saved %s (%u entries)", path, (unsigned)songs->count);
    return ESP_OK;
}

static esp_err_t save_current(void)
{
    return s_is_open ? write_file(s_current, s_current_ext, &s_songs) : ESP_ERR_INVALID_STATE;
}

/* Read <name><ext> into songs: each line trimmed, blank lines skipped. */
static esp_err_t read_file(const char *name, const char *ext, strlist_t *songs)
{
    char path[PATH_LEN];
    set_path(path, name, ext, "");
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    char line[300];
    bool first = true;
    esp_err_t err = ESP_OK;
    int lines = 0;
    while (songs->count < MAX_SONGS && lines++ < MAX_LINES && fgets(line, sizeof(line), f)) {
        char *s = line;
        if (first && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) {
            s += 3;   // UTF-8 BOM
        }
        first = false;
        s = trim(s);
        if (*s == '\0') {
            continue;
        }
        if (!strlist_insert(songs, songs->count, s)) {
            err = ESP_ERR_NO_MEM;
            break;
        }
    }
    fclose(f);
    return err;
}

/* Add a saved set list name, keeping s_names sorted (s_exts follows along). */
static bool add_name(const char *name, const char *ext)
{
    if (find_name(name) >= 0) {
        ESP_LOGW(TAG, "Ignoring %s/%s%s: there's another set list called \"%s\"", SETLIST_DIR, name, ext, name);
        return true;
    }
    size_t at = 0;
    while (at < s_names.count && strcasecmp(s_names.items[at], name) < 0) {
        at++;
    }
    if (!strlist_insert(&s_names, at, name)) {
        return false;
    }
    if (!strlist_insert(&s_exts, at, ext)) {
        strlist_erase(&s_names, at);
        return false;
    }
    return true;
}

/* ---------- saved set lists ---------- */

esp_err_t setlist_scan(void)
{
    strlist_clear(&s_names);
    strlist_clear(&s_exts);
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
    int entries = 0;
    while (s_names.count < MAX_SET_LISTS && entries++ < MAX_LINES && (e = readdir(dir)) != NULL) {
        if (e->d_type == DT_DIR || e->d_name[0] == '.') {
            continue;
        }
        char name[300];
        snprintf(name, sizeof(name), "%s", e->d_name);

        bool interrupted = ends_with(name, TMP_EXT);
        if (interrupted) {
            name[strlen(name) - strlen(TMP_EXT)] = '\0';
        }
        const char *ext = set_ext(name);
        if (ext == NULL) {
            ESP_LOGW(TAG, "Ignoring %s/%s: set lists must end in %s or %s", SETLIST_DIR, e->d_name, SETLIST_EXT, TXT_EXT);
            continue;
        }
        name[strlen(name) - EXT_LEN] = '\0';

        if (interrupted) {
            // A save was interrupted after the old file was deleted: keep the new one.
            char path[PATH_LEN], tmp[PATH_LEN];
            set_path(path, name, ext, "");
            set_path(tmp, name, ext, TMP_EXT);
            if (file_exists(path)) {
                unlink(tmp);
                continue;   // the set list itself is (or will be) listed
            }
            if (rename(tmp, path) != 0) {
                continue;
            }
            ESP_LOGW(TAG, "Recovered %s from an interrupted save", path);
        }
        if (strlen(name) >= SETLIST_NAME_MAX) {
            ESP_LOGW(TAG, "Ignoring %s/%s: name longer than %d characters", SETLIST_DIR, e->d_name, SETLIST_NAME_MAX - 1);
            continue;
        }
        if (!add_name(name, ext)) {
            break;
        }
    }
    closedir(dir);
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
    char set_file[PATH_LEN], txt_file[PATH_LEN];
    set_path(set_file, name, SETLIST_EXT, "");
    set_path(txt_file, name, TXT_EXT, "");
    if (find_name(name) >= 0
        || (storage_is_available() && (file_exists(set_file) || file_exists(txt_file)))) {
        return "A set list with that name already exists.";
    }
    return NULL;
}

esp_err_t setlist_create(const char *name)
{
    strlist_t empty = { 0 };
    esp_err_t err = write_file(name, SETLIST_EXT, &empty);
    if (err == ESP_OK) {
        strlist_clear(&s_songs);
        snprintf(s_current, sizeof(s_current), "%s", name);
        snprintf(s_current_ext, sizeof(s_current_ext), "%s", SETLIST_EXT);
        s_is_open = true;
    }
    return err;
}

esp_err_t setlist_delete(const char *name)
{
    if (!storage_is_available()) {
        return ESP_ERR_INVALID_STATE;
    }
    char path[PATH_LEN];
    set_path(path, name, ext_of(name), "");
    if (s_is_open && strcasecmp(name, s_current) == 0) {
        setlist_close();
    }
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
    const char *ext = ext_of(name);
    strlist_t songs = { 0 };
    esp_err_t err = read_file(name, ext, &songs);
    if (err != ESP_OK) {
        strlist_clear(&songs);
        return err;
    }
    strlist_clear(&s_songs);
    s_songs = songs;
    snprintf(s_current, sizeof(s_current), "%s", name);
    snprintf(s_current_ext, sizeof(s_current_ext), "%s", ext);
    s_is_open = true;
    ESP_LOGI(TAG, "Opened \"%s%s\" (%u entries)", name, ext, (unsigned)s_songs.count);
    for (size_t i = 0; i < s_songs.count; i++) {
        if (!setlist_is_header(i) && song_library_find(s_songs.items[i]) == NULL) {
            ESP_LOGW(TAG, "  line \"%s\": no song in %s matches it", s_songs.items[i], SONG_LIBRARY_DIR);
        }
    }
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

bool setlist_is_header(size_t index)
{
    return index < s_songs.count && strncmp(s_songs.items[index], HEADER_MARK, strlen(HEADER_MARK)) == 0;
}

void setlist_header_text(size_t index, char *buf, size_t size)
{
    const char *s = setlist_song(index);
    s = s ? s : "";
    while (*s == '-' || *s == ' ') {
        s++;
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '-' || s[n - 1] == ' ')) {
        n--;
    }
    snprintf(buf, size, "%.*s", (int)n, s);
}

int setlist_find(const song_entry_t *song)
{
    for (size_t i = s_songs.count; i-- > 0;) {
        if (!setlist_is_header(i) && song_library_find(s_songs.items[i]) == song) {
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
    esp_err_t err = write_file(name, s_current_ext, &s_songs);
    if (err == ESP_OK) {
        snprintf(s_current, sizeof(s_current), "%s", name);
    }
    return err;
}
