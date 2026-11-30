/* Set_List_Picker screen: one row per saved set list. */

#include <stdint.h>
#include <stdio.h>

#include "esp_log.h"
#include "lvgl.h"
#include "setlist.h"
#include "storage.h"
#include "ui.h"
#include "ui_screens.h"
#include "ui_widgets.h"

static const char *TAG = "ui_picker";

/* Remove pressed: the next tap on a row asks to delete that set list. */
static bool s_remove_mode;

static void set_remove_mode(bool on)
{
    s_remove_mode = on;
    ui_list_set_state_all(ui_Set_List_Picker_Panel, LV_STATE_USER_1, on);
}

static void delete_set(const char *name)
{
    esp_err_t err = setlist_delete(name);
    if (err != ESP_OK) {
        ui_toast("Couldn't delete the set list");
    }
    setlist_scan();
    ui_picker_refresh();
}

static void on_row(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    const char *name = setlist_name((size_t)(uintptr_t)lv_event_get_user_data(e));
    if (name == NULL) {
        return;
    }
    if (s_remove_mode) {
        set_remove_mode(false);
        char text[SETLIST_NAME_MAX + 80];
        snprintf(text, sizeof(text), "Delete the set list \"%s\"?\nThe song files are not deleted.", name);
        ui_confirm(text, "Delete", delete_set, name);
        return;
    }
    esp_err_t err = setlist_open(name);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Can't open \"%s\": %s", name, esp_err_to_name(err));
        ui_toast("Couldn't open the set list");
        return;
    }
    ui_set_list_open_screen();
}

static const char *create_set(const char *name)
{
    const char *problem = setlist_check_new_name(name);
    if (problem) {
        return problem;
    }
    if (setlist_create(name) != ESP_OK) {
        return "Couldn't create the file on the SD card.";
    }
    setlist_scan();
    ui_picker_refresh();
    ui_set_list_open_screen();
    return NULL;
}

static void on_add(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    set_remove_mode(false);
    if (!storage_is_available()) {
        ui_toast("The SD card isn't available");
        return;
    }
    ui_prompt_text("Name for the new set list:", "", create_set);
}

static void on_remove(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (s_remove_mode) {
        set_remove_mode(false);
    } else if (setlist_name_count() == 0) {
        ui_toast("There are no set lists to delete");
    } else {
        set_remove_mode(true);
        ui_toast("Tap a set list to delete it");
    }
}

static void on_screen(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_SCREEN_UNLOAD_START) {
        set_remove_mode(false);
    }
}

static void on_config(lv_event_t *e)
{
    (void)e;
    set_remove_mode(false);
    ui_settings_open();
}

void ui_picker_init(void)
{
    lv_obj_add_event_cb(ui_Config, on_config, LV_EVENT_CLICKED, NULL);
    ui_list_panel_init(ui_Set_List_Picker_Panel);
    lv_obj_add_event_cb(ui_Add_Set_List, on_add, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Remove_Set_List, on_remove, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(ui_Set_List_Picker, on_screen, LV_EVENT_SCREEN_UNLOAD_START, NULL);
    ui_picker_refresh();
}

void ui_picker_refresh(void)
{
    s_remove_mode = false;
    lv_obj_t *panel = ui_Set_List_Picker_Panel;
    lv_coord_t y = ui_list_clear(panel);
    if (!storage_is_available()) {
        ui_list_add_note(panel, "Waiting for the SD card...");
        return;
    }
    size_t n = setlist_name_count();
    if (n == 0) {
        ui_list_add_note(panel, "No set lists yet.\nTap + to make one.");
        return;
    }
    for (size_t i = 0; i < n; i++) {
        ui_list_add_row(panel, setlist_name(i), NULL, on_row, (void *)(uintptr_t)i);
    }
    ui_list_restore_scroll(panel, y);
}
