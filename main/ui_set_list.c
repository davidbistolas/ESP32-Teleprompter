/*
 * Set_List screen: the songs of the open set list, in order.
 *
 *   tap a song           open it on the Song Lyrics screen
 *   long-press a song    sort mode, with that song selected
 *   Sort                 sort mode on/off; in sort mode a tap selects a song
 *                        or cue line, and Move Up/Down move it
 *   Remove Song          in sort mode: remove the selected song;
 *                        otherwise: the next tap on a song removes it
 *   Save                 save a copy under a new name
 *
 * Every change is saved to the card straight away.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "setlist.h"
#include "song_library.h"
#include "storage.h"
#include "ui.h"
#include "ui_screens.h"
#include "ui_widgets.h"

#define NO_SELECTION SIZE_MAX

static bool s_sort_mode;
static bool s_remove_mode;
static size_t s_selected = NO_SELECTION;
static lv_obj_t *s_name_label;   // set list name, in the bar's blank panel

static void report(esp_err_t err)
{
    if (err == ESP_ERR_INVALID_STATE) {
        ui_toast("The SD card isn't available");
    } else if (err != ESP_OK) {
        ui_toast("Couldn't save the set list");
    }
}

static void show_hidden(lv_obj_t *obj, bool shown)
{
    if (shown) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

static void select_row(size_t index)
{
    s_selected = index < setlist_count() ? index : NO_SELECTION;
    uint32_t n = lv_obj_get_child_cnt(ui_SetListPanel);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *row = lv_obj_get_child(ui_SetListPanel, i);
        if (i == s_selected) {
            lv_obj_add_state(row, LV_STATE_CHECKED);
            lv_obj_scroll_to_view(row, LV_ANIM_ON);
        } else {
            lv_obj_clear_state(row, LV_STATE_CHECKED);
        }
    }
}

static void set_remove_mode(bool on)
{
    s_remove_mode = on;
    ui_list_set_state_all(ui_SetListPanel, LV_STATE_USER_1, on);
}

/* Keeps the Sort button's checked look in step, e.g. when a long-press starts sort mode. */
static void set_sort_mode(bool on)
{
    s_sort_mode = on;
    if (on) {
        lv_obj_add_state(ui_Sort, LV_STATE_CHECKED);
        set_remove_mode(false);
    } else {
        lv_obj_clear_state(ui_Sort, LV_STATE_CHECKED);
        select_row(NO_SELECTION);
    }
    show_hidden(ui_Move_Song_Up, on);
    show_hidden(ui_Move_Song_Down, on);
}

static void remove_song(size_t index)
{
    report(setlist_remove(index));
    ui_set_list_refresh();
    if (s_sort_mode && setlist_count() > 0) {
        select_row(index < setlist_count() ? index : setlist_count() - 1);
    }
}

static void on_row(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    size_t index = (size_t)(uintptr_t)lv_event_get_user_data(e);

    if (code == LV_EVENT_LONG_PRESSED) {
        if (!s_sort_mode) {
            set_sort_mode(true);
        }
        select_row(index);
    } else if (code == LV_EVENT_SHORT_CLICKED) {   // not after a long press
        if (s_remove_mode) {
            set_remove_mode(false);
            remove_song(index);
        } else if (s_sort_mode) {
            select_row(index);
        } else if (!setlist_is_header(index) && song_library_find(setlist_song(index)) == NULL) {
            ui_toast("That song isn't in the lyrics folder");
        } else {
            ui_lyrics_show(index);
            lv_scr_load_anim(ui_Song_Lyrics, LV_SCR_LOAD_ANIM_MOVE_LEFT, UI_SCREEN_ANIM_MS, 0, false);
        }
    }
}

static void on_sort(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        set_sort_mode(lv_obj_has_state(ui_Sort, LV_STATE_CHECKED));
        if (s_sort_mode && setlist_count() > 0) {
            ui_toast("Tap a song or cue, then move it with the arrows");
        }
    }
}

static void on_move(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_LONG_PRESSED_REPEAT) {
        return;
    }
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    size_t to = s_selected + delta;
    if (s_selected == NO_SELECTION || to >= setlist_count()) {
        return;
    }
    report(setlist_move(s_selected, delta));
    ui_set_list_refresh();
    select_row(to);
}

static void on_remove(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_sort_mode && s_selected != NO_SELECTION) {
        remove_song(s_selected);
    } else if (s_remove_mode) {
        set_remove_mode(false);
    } else if (setlist_count() == 0) {
        ui_toast("The set list is empty");
    } else {
        set_sort_mode(false);
        set_remove_mode(true);
        ui_toast("Tap a song to remove it from the set");
    }
}

static const char *save_copy(const char *name)
{
    const char *problem = setlist_check_new_name(name);
    if (problem) {
        return problem;
    }
    if (setlist_save_as(name) != ESP_OK) {
        return "Couldn't save to the SD card.";
    }
    setlist_scan();
    ui_picker_refresh();
    ui_set_list_refresh();
    char text[SETLIST_NAME_MAX + 16];
    snprintf(text, sizeof(text), "Saved as \"%s\"", name);
    ui_toast(text);
    return NULL;
}

static void on_save(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED || setlist_current_name() == NULL) {
        return;
    }
    set_remove_mode(false);
    if (!storage_is_available()) {
        ui_toast("The SD card isn't available");
        return;
    }
    char initial[SETLIST_NAME_MAX];
    snprintf(initial, sizeof(initial), "%.*s copy", SETLIST_NAME_MAX - 6, setlist_current_name());
    ui_prompt_text("Save a copy of this set list as:", initial, save_copy);
}

static void on_screen(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_SCREEN_LOAD_START) {
        ui_set_list_refresh();   // songs may have been added on the File Manager
    } else if (code == LV_EVENT_SCREEN_UNLOAD_START) {
        set_sort_mode(false);
        set_remove_mode(false);
    }
}

void ui_set_list_init(void)
{
    ui_list_panel_init(ui_SetListPanel);

    lv_obj_set_style_pad_all(ui_Setlist_Blank_Panel, 0, 0);
    s_name_label = lv_label_create(ui_Setlist_Blank_Panel);
    lv_obj_set_width(s_name_label, LV_PCT(100));
    lv_label_set_long_mode(s_name_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_name_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_align(s_name_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_name_label);
    lv_label_set_text(s_name_label, "");

    lv_obj_add_event_cb(ui_Sort, on_sort, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(ui_Move_Song_Up, on_move, LV_EVENT_ALL, (void *)(intptr_t)-1);
    lv_obj_add_event_cb(ui_Move_Song_Down, on_move, LV_EVENT_ALL, (void *)(intptr_t)1);
    lv_obj_add_event_cb(ui_Remove_Song, on_remove, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Save_Set_List, on_save, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Set_List, on_screen, LV_EVENT_ALL, NULL);
}

void ui_set_list_refresh(void)
{
    lv_obj_t *panel = ui_SetListPanel;
    s_remove_mode = false;
    size_t keep = s_selected;
    s_selected = NO_SELECTION;

    const char *name = setlist_current_name();
    lv_label_set_text(s_name_label, name ? name : "");

    lv_coord_t y = ui_list_clear(panel);
    size_t n = setlist_count();
    if (name == NULL) {
        return;
    }
    if (n == 0) {
        ui_list_add_note(panel, "No songs yet.\nTap + to add some.");
        return;
    }
    unsigned number = 0;   // songs are numbered; headers aren't
    for (size_t i = 0; i < n; i++) {
        char title[140];
        if (setlist_is_header(i)) {
            char text[100];
            setlist_header_text(i, text, sizeof(text));
            snprintf(title, sizeof(title), "-  %s  -", text);
            ui_row_set_header(ui_list_add_row(panel, title, NULL, on_row, (void *)(uintptr_t)i));
            continue;
        }
        const char *file = setlist_song(i);
        const song_entry_t *song = song_library_find(file);
        snprintf(title, sizeof(title), "%u.  %s", ++number, song ? song->info.title : file);
        lv_obj_t *row = ui_list_add_row(panel, title, song ? song->info.artist : "missing",
                                        on_row, (void *)(uintptr_t)i);
        if (song == NULL) {
            ui_row_set_detail_warning(row);
        }
    }
    ui_list_restore_scroll(panel, y);
    if (s_sort_mode) {
        select_row(keep);
    }
}

void ui_set_list_open_screen(void)
{
    if (lv_scr_act() == ui_Set_List) {
        ui_set_list_refresh();
        return;
    }
    // Starts at the top; on_screen() fills it as it slides in.
    lv_obj_scroll_to_y(ui_SetListPanel, 0, LV_ANIM_OFF);
    lv_obj_clean(ui_SetListPanel);
    lv_scr_load_anim(ui_Set_List, LV_SCR_LOAD_ANIM_MOVE_LEFT, UI_SCREEN_ANIM_MS, 0, false);
}
