#include "song.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"

#define SONG_FILE_MAX  (64 * 1024)   // songs are ~1-3 KB; refuse anything absurd
#define LINE_MAX_LEN   512
#define SONG_LINES_MAX 5000           // stops a damaged file that loops from being read forever

static const char *TAG = "song";

/* ---------- small helpers ---------- */

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} strbuf_t;

static bool sb_reserve(strbuf_t *sb, size_t extra)
{
    if (sb->len + extra + 1 <= sb->cap) {
        return true;
    }
    size_t cap = sb->cap ? sb->cap : 1024;
    while (cap < sb->len + extra + 1) {
        cap *= 2;
    }
    char *p = realloc(sb->buf, cap);
    if (p == NULL) {
        return false;
    }
    sb->buf = p;
    sb->cap = cap;
    return true;
}

static bool sb_append(strbuf_t *sb, const char *s, size_t n)
{
    if (!sb_reserve(sb, n)) {
        return false;
    }
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
    return true;
}

static bool sb_puts(strbuf_t *sb, const char *s)
{
    return sb_append(sb, s, strlen(s));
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

/* Strip CR/LF from the end of a line read by fgets. */
static void chomp(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

/*
 * Convert UTF-8 to the ASCII the lyrics font can draw, in place:
 * curly quotes, dashes, ellipsis and non-breaking space become plain ASCII,
 * anything else outside ASCII becomes '?'. Also drops a leading BOM.
 */
static void to_display_ascii(char *s)
{
    const unsigned char *in = (const unsigned char *)s;
    char *out = s;

    if (in[0] == 0xEF && in[1] == 0xBB && in[2] == 0xBF) {
        in += 3;
    }
    while (*in) {
        unsigned char c = *in;
        if (c < 0x80) {
            *out++ = (char)*in++;
            continue;
        }
        uint32_t cp = 0;
        int len = 1;
        if ((c & 0xE0) == 0xC0 && in[1]) {
            cp = ((c & 0x1F) << 6) | (in[1] & 0x3F);
            len = 2;
        } else if ((c & 0xF0) == 0xE0 && in[1] && in[2]) {
            cp = ((c & 0x0F) << 12) | ((in[1] & 0x3F) << 6) | (in[2] & 0x3F);
            len = 3;
        } else if ((c & 0xF8) == 0xF0 && in[1] && in[2] && in[3]) {
            len = 4;
        }
        in += len;

        switch (cp) {
        case 0x2018: case 0x2019: case 0x201A: case 0x2032:
            *out++ = '\'';
            break;
        case 0x201C: case 0x201D: case 0x201E: case 0x2033:
            *out++ = '"';
            break;
        case 0x2013: case 0x2014: case 0x2212:
            *out++ = '-';
            break;
        case 0x00A0:
            *out++ = ' ';
            break;
        case 0x2026:
            // "..." is longer than the 3-byte UTF-8 it replaces, so it always fits.
            *out++ = '.';
            *out++ = '.';
            *out++ = '.';
            break;
        default:
            *out++ = '?';
            break;
        }
    }
    *out = '\0';
}

/*
 * If the line is a tag ("{name}" or "{name:value}" alone on the line),
 * split it in place and return true. Name is lower-cased, value trimmed ("" if none).
 */
static bool parse_tag(char *line, char **name, char **value)
{
    char *s = trim(line);
    size_t n = strlen(s);
    if (n < 2 || s[0] != '{' || s[n - 1] != '}') {
        return false;
    }
    s[n - 1] = '\0';
    s++;
    char *colon = strchr(s, ':');
    if (colon) {
        *colon = '\0';
        *value = trim(colon + 1);
    } else {
        *value = s + strlen(s);   // empty string
    }
    *name = trim(s);
    for (char *p = *name; *p; p++) {
        *p = (char)tolower((unsigned char)*p);
    }
    return true;
}

static void copy_str(char *dst, size_t size, const char *src)
{
    snprintf(dst, size, "%s", src);
}

static void title_from_path(char *dst, size_t size, const char *path)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    copy_str(dst, size, base);
    char *dot = strrchr(dst, '.');
    if (dot && strcasecmp(dot, ".txt") == 0) {
        *dot = '\0';
    }
}

/* ---------- public API ---------- */

esp_err_t song_read_info(const char *path, song_info_t *info)
{
    title_from_path(info->title, sizeof(info->title), path);
    info->artist[0] = '\0';

    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    char line[LINE_MAX_LEN];
    bool have_title = false, have_artist = false;
    while (!(have_title && have_artist) && fgets(line, sizeof(line), f)) {
        chomp(line);
        to_display_ascii(line);
        char *name, *value;
        if (!parse_tag(line, &name, &value)) {
            if (*trim(line) != '\0') {
                break;   // first lyric line: the header is over
            }
            continue;    // blank line
        }
        if (strcmp(name, "title") == 0 && *value) {
            copy_str(info->title, sizeof(info->title), value);
            have_title = true;
        } else if ((strcmp(name, "artist") == 0 || strcmp(name, "artists") == 0) && *value) {
            copy_str(info->artist, sizeof(info->artist), value);
            have_artist = true;
        }
    }
    fclose(f);
    return ESP_OK;
}

/* Append text in a colour. A literal '#' can't appear inside a colour span,
 * so close the span, write "##" (an escaped '#'), and reopen it. */
static bool append_colored(strbuf_t *sb, const char *text, uint32_t rgb)
{
    char open[10];
    snprintf(open, sizeof(open), "#%06" PRIX32 " ", rgb & 0xFFFFFF);
    if (!sb_puts(sb, open)) {
        return false;
    }
    for (const char *p = text; *p; p++) {
        if (*p == '#') {
            if (!sb_puts(sb, "# ##") || !sb_puts(sb, open)) {
                return false;
            }
        } else if (!sb_append(sb, p, 1)) {
            return false;
        }
    }
    return sb_puts(sb, "#");
}

static bool append_plain(strbuf_t *sb, const char *text)
{
    for (const char *p = text; *p; p++) {
        if (!sb_append(sb, *p == '#' ? "##" : p, *p == '#' ? 2 : 1)) {
            return false;
        }
    }
    return true;
}

esp_err_t song_load_display_text(const char *path, const song_colors_t *colors, char **out)
{
    *out = NULL;
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        ESP_LOGE(TAG, "Can't open %s", path);
        return ESP_ERR_NOT_FOUND;
    }

    strbuf_t sb = { 0 };
    char line[LINE_MAX_LEN];
    bool in_chorus = false;
    bool ok = true;
    bool any_output = false;
    int lines = 0;

    while (ok && fgets(line, sizeof(line), f)) {
        if (sb.len > SONG_FILE_MAX || ++lines > SONG_LINES_MAX) {
            ESP_LOGW(TAG, "%s is too long, truncated", path);
            break;
        }
        chomp(line);
        to_display_ascii(line);

        char *name, *value;
        if (parse_tag(line, &name, &value)) {
            if (strcmp(name, "soc") == 0 || strcmp(name, "start_of_chorus") == 0) {
                in_chorus = true;
            } else if (strcmp(name, "eoc") == 0 || strcmp(name, "end_of_chorus") == 0) {
                in_chorus = false;
            } else if ((strcmp(name, "c") == 0 || strcmp(name, "comment") == 0) && *value) {
                if (any_output) {
                    ok = sb_puts(&sb, "\n");
                }
                ok = ok && append_colored(&sb, value, colors->comment);
                any_output = true;
            }
            // Every other tag is hidden.
            continue;
        }

        if (*trim(line) == '\0') {
            if (any_output) {   // keep blank lines between lyrics, skip leading ones
                ok = sb_puts(&sb, "\n");
            }
            continue;
        }

        if (any_output) {
            ok = sb_puts(&sb, "\n");
        }
        ok = ok && (in_chorus ? append_colored(&sb, line, colors->chorus) : append_plain(&sb, line));
        any_output = true;
    }
    fclose(f);

    if (!ok) {
        free(sb.buf);
        ESP_LOGE(TAG, "Out of memory loading %s", path);
        return ESP_ERR_NO_MEM;
    }
    if (sb.buf == NULL) {
        sb.buf = strdup("");
        if (sb.buf == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    *out = sb.buf;
    return ESP_OK;
}
