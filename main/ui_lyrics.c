/* Song_Lyrics screen: one song of the open set list, with Last/Next stepping through the set. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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

static size_t s_current;   // index in the open set list

static const char *song_title(size_t set_index)
{
    const char *file = setlist_song(set_index);
    const song_entry_t *song = file ? song_library_find(file) : NULL;
    return song ? song->info.title : file;
}

void ui_lyrics_show(size_t index)
{
    const char *file = setlist_song(index);
    if (file == NULL) {
        lv_label_set_text(ui_Current_Song_Title, "");
        lv_label_set_text(ui_Lyric_Container_Text_View, "");
        lv_label_set_text(ui_Next_Song_Title, "");
        return;
    }
    s_current = index;
    lv_label_set_text(ui_Current_Song_Title, song_title(index));

    char path[300];
    snprintf(path, sizeof(path), "%s/%s", SONG_LIBRARY_DIR, file);
    char *text = NULL;
    const app_config_t *cfg = config_get();
    const song_colors_t colors = { .chorus = cfg->lyrics.chorus_color, .comment = cfg->lyrics.comment_color };
    if (storage_is_available() && song_load_display_text(path, &colors, &text) == ESP_OK) {
        lv_label_set_text(ui_Lyric_Container_Text_View, text);   // LVGL copies it
        free(text);
    } else {
        // Recolour is on, so "#" in the filename has to be doubled; filenames rarely have one.
        lv_label_set_text_fmt(ui_Lyric_Container_Text_View, "Song file not found:\n%s", file);
    }
    lv_obj_scroll_to_y(ui_Lyric_Container_Panel, 0, LV_ANIM_OFF);

    const char *next = song_title(index + 1);
    lv_label_set_text(ui_Next_Song_Title, next ? next : "(end of set)");
    ESP_LOGI(TAG, "Showing %u/%u: %s", (unsigned)index + 1, (unsigned)setlist_count(), song_title(index));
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
        ui_lyrics_show(0);   // clears it
        return;
    }
    ui_lyrics_show(s_current < n ? s_current : n - 1);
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

static void step_song(int step)   // -1 = previous, +1 = next
{
    if (step < 0 && s_current > 0) {
        ui_lyrics_show(s_current - 1);
    } else if (step > 0 && s_current + 1 < setlist_count()) {
        ui_lyrics_show(s_current + 1);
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
