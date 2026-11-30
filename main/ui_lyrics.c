/*
 * Song_Lyrics screen: one stop of the open set list at a time, with Last/Next
 * (buttons or pedal) stepping between stops. A stop is either
 *   - a song whose file is in /lyrics, or
 *   - a cue page: a run of consecutive header lines ("--get your guitar--"),
 *     all shown together on one page.
 * Songs whose file is missing are passed over (the Set List already marks them);
 * headers separated only by missing songs still make one cue page.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "esp_log.h"
#include "lvgl.h"
#include "setlist.h"
#include "song.h"
#include "song_library.h"
#include "storage.h"
#include "ui.h"
#include "ui_screens.h"

static const char *TAG = "ui_lyrics";

#define NO_STOP SIZE_MAX

static size_t s_current;   // index in the open set list of the stop shown

static bool is_playable(size_t index)
{
    return index < setlist_count() && !setlist_is_header(index)
           && song_library_find(setlist_song(index)) != NULL;
}

static bool is_missing(size_t index)
{
    return index < setlist_count() && !setlist_is_header(index) && !is_playable(index);
}

/* Index of the first header of the cue page that the header at index belongs to. */
static size_t cue_start(size_t index)
{
    size_t start = index;
    for (size_t i = index; i-- > 0;) {
        if (setlist_is_header(i)) {
            start = i;
        } else if (!is_missing(i)) {
            break;
        }
    }
    return start;
}

static bool is_stop(size_t index)
{
    return is_playable(index) || (setlist_is_header(index) && cue_start(index) == index);
}

/* The first stop from index on, going in direction step (+1/-1). */
static size_t find_stop(size_t index, int step)
{
    for (size_t i = index; i < setlist_count(); i += step) {   // wraps to SIZE_MAX going below 0
        if (is_stop(i)) {
            return i;
        }
    }
    return NO_STOP;
}

/* The end of the cue page starting at index: the first song that isn't missing, or the end. */
static size_t cue_end(size_t index)
{
    size_t i = index;
    while (i < setlist_count() && (setlist_is_header(i) || is_missing(i))) {
        i++;
    }
    return i;
}

/* ---------- wrapping coloured text ----------
 *
 * LVGL 8 resets the label's recolour state at the start of every drawn line, so a
 * "#RRGGBB ...#" span that wraps onto a second line loses its colour there, and its
 * closing '#' is taken as the start of a new colour code (eating the next characters).
 * So the text is wrapped here, with LVGL's own line breaking for the label's font and
 * width: at each wrap point an open span is closed, and reopened on the next line.
 */

typedef struct {
    char *buf;
    size_t len, cap;
    bool ok;
} outbuf_t;

static void out_append(outbuf_t *o, const char *s, size_t n)
{
    if (!o->ok) {
        return;
    }
    if (o->len + n + 1 > o->cap) {
        size_t cap = (o->len + n + 1) * 2;
        char *p = realloc(o->buf, cap);
        if (p == NULL) {
            o->ok = false;
            return;
        }
        o->buf = p;
        o->cap = cap;
    }
    memcpy(o->buf + o->len, s, n);
    o->len += n;
    o->buf[o->len] = '\0';
}

/* Follow the recolour codes through s[0..n): is a colour span open at the end, and
 * with which code ("#RRGGBB ")? Same states as LVGL's lv_draw_label(). */
static bool span_open_after(const char *s, size_t n, char code[9])
{
    enum { WAIT, PAR, IN } state = WAIT;
    size_t par_start = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '#') {
            if (state == WAIT) {
                state = PAR;
                par_start = i + 1;
            } else {
                state = WAIT;   // "##" is a literal '#'; '#' in a span closes it
            }
        } else if (state == PAR && s[i] == ' ') {
            size_t len = i - par_start;
            snprintf(code, 9, "#%.*s ", (int)(len < 6 ? len : 6), s + par_start);
            state = IN;
        }
    }
    return state == IN;
}

/* text, with a line break wherever the label would wrap, and colour spans closed and
 * reopened around each break. NULL if out of memory. */
static char *wrap_for_label(const char *text, lv_obj_t *label)
{
    const lv_font_t *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    lv_coord_t space = lv_obj_get_style_text_letter_space(label, LV_PART_MAIN);
    lv_coord_t width = lv_obj_get_content_width(label);
    outbuf_t o = { .ok = true };
    out_append(&o, "", 0);
    if (width <= 0) {
        out_append(&o, text, strlen(text));
        return o.ok ? o.buf : (free(o.buf), NULL);
    }

    char *line = NULL;   // the rest of the current line, with its colour code put back
    while (o.ok && *text) {
        const char *nl = strchr(text, '\n');
        size_t len = nl ? (size_t)(nl - text) : strlen(text);
        free(line);
        line = strndup(text, len);
        if (line == NULL) {
            o.ok = false;
            break;
        }
        for (;;) {
            size_t rest = strlen(line);
            uint32_t n = _lv_txt_get_next_line(line, font, space, width, NULL, LV_TEXT_FLAG_RECOLOR);
            if (n == 0 || n >= rest) {
                out_append(&o, line, rest);
                break;
            }
            char code[9];
            bool open = span_open_after(line, n, code);
            out_append(&o, line, n);
            out_append(&o, open ? "#\n" : "\n", open ? 2 : 1);
            char *next = malloc(strlen(code) + rest - n + 1);
            if (next == NULL) {
                o.ok = false;
                break;
            }
            sprintf(next, "%s%s", open ? code : "", line + n);
            free(line);
            line = next;
        }
        text += len;
        if (*text == '\n') {
            out_append(&o, "\n", 1);
            text++;
        }
    }
    free(line);
    if (!o.ok) {
        free(o.buf);
        return NULL;
    }
    return o.buf;
}

/* Set the lyrics label's text (coloured spans wrapped safely). */
static void set_lyrics_text(const char *text)
{
    lv_obj_t *label = ui_Lyric_Container_Text_View;
    lv_obj_update_layout(label);   // for its current width
    char *wrapped = wrap_for_label(text, label);
    lv_label_set_text(label, wrapped ? wrapped : text);
    free(wrapped);
}

static const char *song_title(size_t index)
{
    const song_entry_t *song = song_library_find(setlist_song(index));
    return song ? song->info.title : setlist_song(index);
}

/* Header text without '#', which the label's recolour would treat as a colour code. */
static void cue_text(size_t index, char *buf, size_t size)
{
    setlist_header_text(index, buf, size);
    for (char *p = buf; *p; p++) {
        if (*p == '#') {
            *p = ' ';
        }
    }
}

/* "Next" label: the next song, after the text of any cue lines before it ("set two:  Title"). */
static void show_next_title(size_t after)
{
    char text[200] = "";
    size_t len = 0;
    size_t i = after;
    for (; i < setlist_count() && !is_playable(i); i++) {
        if (setlist_is_header(i)) {
            char header[100];
            setlist_header_text(i, header, sizeof(header));
            len += snprintf(text + len, sizeof(text) - len, "%s:  ", header);
            len = len < sizeof(text) ? len : sizeof(text) - 1;
        }
    }
    if (i < setlist_count()) {
        snprintf(text + len, sizeof(text) - len, "%s", song_title(i));
    } else if (len > 2) {
        text[len - 3] = '\0';   // cue lines at the very end: drop the last ":  "
    } else {
        snprintf(text, sizeof(text), "(end of set)");
    }
    lv_label_set_text(ui_Next_Song_Title, text);
}

static void show_cue_page(size_t index)
{
    size_t end = cue_end(index);
    uint32_t rgb = config_get()->lyrics.comment_color & 0xFFFFFF;
    char text[600] = "";
    size_t len = 0;
    for (size_t i = index; i < end; i++) {
        if (setlist_is_header(i)) {
            char header[100];
            cue_text(i, header, sizeof(header));
            len += snprintf(text + len, sizeof(text) - len, "%s#%06lX %s#", len ? "\n\n" : "",
                            (unsigned long)rgb, header);
            len = len < sizeof(text) ? len : sizeof(text) - 1;
        }
    }
    lv_label_set_text(ui_Current_Song_Title, "Cue");
    set_lyrics_text(text);
    show_next_title(end);
}

static void show_song(size_t index)
{
    lv_label_set_text(ui_Current_Song_Title, song_title(index));
    char path[300];
    song_library_path(song_library_find(setlist_song(index)), path, sizeof(path));
    char *text = NULL;
    const app_config_t *cfg = config_get();
    const song_colors_t colors = { .chorus = cfg->lyrics.chorus_color, .comment = cfg->lyrics.comment_color };
    if (storage_is_available() && song_load_display_text(path, &colors, &text) == ESP_OK) {
        set_lyrics_text(text);   // LVGL copies it
        free(text);
    } else {
        // The file was there when the card was indexed: the card is with the computer, or failed.
        lv_label_set_text(ui_Lyric_Container_Text_View, "Can't read the song file.");
    }
    show_next_title(index + 1);
}

void ui_lyrics_show(size_t index)
{
    // A header opens its whole cue page; a missing song, the next stop.
    index = setlist_is_header(index) ? cue_start(index) : find_stop(index, 1);
    if (index >= setlist_count()) {
        lv_label_set_text(ui_Current_Song_Title, "");
        lv_label_set_text(ui_Lyric_Container_Text_View, "");
        lv_label_set_text(ui_Next_Song_Title, "");
        return;
    }
    s_current = index;
    if (setlist_is_header(index)) {
        show_cue_page(index);
    } else {
        show_song(index);
    }
    lv_obj_scroll_to_y(ui_Lyric_Container_Panel, 0, LV_ANIM_OFF);
    ESP_LOGI(TAG, "Showing %u/%u: %s", (unsigned)index + 1, (unsigned)setlist_count(),
             setlist_is_header(index) ? "(cue page)" : song_title(index));
}

void ui_lyrics_apply_config(void)
{
    const app_config_t *cfg = config_get();
    const lv_font_t *font;
    switch (cfg->lyrics.font_size) {
    case 28: font = &lv_font_montserrat_28; break;
    case 34: font = &lv_font_montserrat_34; break;
    case 48: font = &lv_font_montserrat_48; break;
    default: font = &lv_font_montserrat_38; break;
    }
    lv_obj_set_style_text_font(ui_Lyric_Container_Text_View, font, 0);
    lv_obj_set_style_text_color(ui_Lyric_Container_Text_View, lv_color_hex(cfg->lyrics.text_color), 0);
}

void ui_lyrics_refresh(void)
{
    size_t n = setlist_count();
    if (n == 0) {
        ui_lyrics_show(NO_STOP);   // clears it
        return;
    }
    size_t at = find_stop(s_current < n ? s_current : n - 1, 1);
    ui_lyrics_show(at != NO_STOP ? at : find_stop(n - 1, -1));   // NO_STOP clears it
}

static void scroll_lyrics(int direction)   // +1 = further into the song, -1 = back
{
    lv_coord_t step = lv_obj_get_content_height(ui_Lyric_Container_Panel)
                      * config_get()->lyrics.scroll_step_percent / 100;
    lv_obj_scroll_by_bounded(ui_Lyric_Container_Panel, 0, -direction * step, LV_ANIM_ON);
}

static void on_scroll_button(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_LONG_PRESSED_REPEAT) {
        scroll_lyrics((int)(intptr_t)lv_event_get_user_data(e));
    }
}

static void step_song(int step)   // -1 = previous stop, +1 = next
{
    size_t to = find_stop(s_current + step, step);
    if (to != NO_STOP) {
        ui_lyrics_show(to);
    }
}

static void on_song_button(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        step_song((int)(intptr_t)lv_event_get_user_data(e));
    }
}

void ui_lyrics_action(app_action_t action)
{
    switch (action) {
    case APP_ACTION_PREVIOUS_SONG: step_song(-1); break;
    case APP_ACTION_NEXT_SONG:     step_song(1); break;
    case APP_ACTION_SCROLL_UP:     scroll_lyrics(-1); break;
    case APP_ACTION_SCROLL_DOWN:   scroll_lyrics(1); break;
    default: break;
    }
}

void ui_lyrics_init(void)
{
    lv_label_set_recolor(ui_Lyric_Container_Text_View, true);
    lv_obj_set_scroll_dir(ui_Lyric_Container_Panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(ui_Lyric_Container_Panel, LV_SCROLLBAR_MODE_AUTO);
    lv_label_set_text(ui_Current_Song_Title, "");
    lv_label_set_text(ui_Next_Song_Title, "");

    lv_obj_add_event_cb(ui_Scroll_Down, on_scroll_button, LV_EVENT_ALL, (void *)(intptr_t)1);
    lv_obj_add_event_cb(ui_Scroll_Up, on_scroll_button, LV_EVENT_ALL, (void *)(intptr_t)-1);
    lv_obj_add_event_cb(ui_Next_Song, on_song_button, LV_EVENT_ALL, (void *)(intptr_t)1);
    lv_obj_add_event_cb(ui_Last_Song, on_song_button, LV_EVENT_ALL, (void *)(intptr_t)-1);
}
