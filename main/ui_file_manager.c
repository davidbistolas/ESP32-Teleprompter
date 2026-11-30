/*
 * File_Manager screen: every song in /lyrics, in title order. Songs in the open
 * set list have a check mark. Tapping a song adds it to the end of the set, or
 * takes it out again if it's already there. The screen stays open so several
 * songs can be picked in a row.
 */

#include <stdint.h>

#include "lvgl.h"
#include "setlist.h"
#include "song_library.h"
#include "storage.h"
#include "ui.h"
#include "ui_screens.h"
#include "ui_widgets.h"

static bool s_have_rows;   // the panel holds one row per library song (not a note)

static void update_marks(void)
{
    if (!s_have_rows) {
        return;
    }
    size_t n = song_library_count();
    for (size_t i = 0; i < n; i++) {
        lv_obj_t *row = lv_obj_get_child(ui_File_Manager_Panel, (int32_t)i);
        ui_row_set_mark(row, setlist_find(song_library_get(i)->filename) >= 0);
    }
}

static void on_row(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    size_t index = (size_t)(uintptr_t)lv_event_get_user_data(e);
    const song_entry_t *song = song_library_get(index);
    if (song == NULL || setlist_current_name() == NULL) {
        return;
    }
    int pos = setlist_find(song->filename);
    esp_err_t err = pos >= 0 ? setlist_remove((size_t)pos) : setlist_append(song->filename);
    if (err == ESP_ERR_INVALID_STATE) {
        ui_toast("The SD card isn't available");
    } else if (err != ESP_OK) {
        ui_toast("Couldn't save the set list");
    }
    ui_row_set_mark(lv_event_get_target(e), setlist_find(song->filename) >= 0);
}

static void on_screen(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_SCREEN_LOAD_START) {
        update_marks();
    }
}

void ui_file_manager_init(void)
{
    ui_list_panel_init(ui_File_Manager_Panel);
    lv_obj_add_event_cb(ui_File_Manager, on_screen, LV_EVENT_SCREEN_LOAD_START, NULL);
}

/* Building ~100 rows takes a moment, so it's done when the library changes,
 * not every time the screen opens. */
void ui_file_manager_rebuild(void)
{
    lv_obj_t *panel = ui_File_Manager_Panel;
    lv_coord_t y = ui_list_clear(panel);
    s_have_rows = false;

    size_t n = song_library_count();
    if (n == 0) {
        ui_list_add_note(panel, storage_is_available()
                         ? "No songs found.\nCopy .txt files to the lyrics folder\non the SD card."
                         : "Waiting for the SD card...");
        return;
    }
    for (size_t i = 0; i < n; i++) {
        const song_entry_t *song = song_library_get(i);
        ui_list_add_row(panel, song->info.title, song->info.artist, on_row, (void *)(uintptr_t)i);
    }
    s_have_rows = true;
    update_marks();
    ui_list_restore_scroll(panel, y);
}
