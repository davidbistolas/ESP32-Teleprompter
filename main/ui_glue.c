#include "ui_glue.h"

#include <stdio.h>

#include "config.h"
#include "esp_log.h"
#include "lvgl.h"
#include "setlist.h"
#include "song_library.h"
#include "storage.h"
#include "ui.h"
#include "ui_screens.h"
#include "ui_widgets.h"

static const char *TAG = "ui_glue";

/* Covers every screen while a computer has the SD card. Lives on lv_layer_top(),
 * so it stays put across screen changes and blocks touches underneath. */
static lv_obj_t *s_usb_overlay;

/* Small notice at the top of the screen when the card can't be used. */
static lv_obj_t *s_storage_banner;

/* ---------- overlays ---------- */

static lv_obj_t *create_usb_overlay(void)
{
    lv_obj_t *overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(overlay);
    lv_obj_set_size(overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_CLICKABLE);   // swallow touches
    lv_obj_clear_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *label = lv_label_create(overlay);
    lv_label_set_text(label, "Connected to computer\n\n"
                             "Copy songs and set lists to the drive,\n"
                             "then eject it to continue.");
    lv_obj_set_style_text_font(label, &lv_font_montserrat_38, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);

    lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
    return overlay;
}

static lv_obj_t *create_storage_banner(void)
{
    lv_obj_t *banner = lv_label_create(lv_layer_top());
    lv_obj_set_style_bg_color(banner, lv_palette_main(LV_PALETTE_RED), 0);
    lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(banner, lv_color_white(), 0);
    lv_obj_set_style_text_font(banner, &lv_font_montserrat_24, 0);
    lv_obj_set_style_pad_all(banner, 8, 0);
    lv_obj_set_style_radius(banner, 6, 0);
    lv_label_set_text(banner, "SD card not readable (missing, or not FAT32)");
    lv_obj_align(banner, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_add_flag(banner, LV_OBJ_FLAG_HIDDEN);
    return banner;
}

/* ---------- card events ---------- */

/* The card is back (at startup, or after the computer ejected it): anything on it
 * may have changed, so reread it all and refresh every screen. */
static void reload_from_card(void)
{
    char problem[128];
    bool config_bad = config_load(problem, sizeof(problem)) != ESP_OK && problem[0];
    ui_lyrics_apply_config();

    song_library_rebuild();
    setlist_scan();
    bool set_gone = setlist_current_name() != NULL && setlist_reload() != ESP_OK;
    if (set_gone) {
        setlist_close();
    }

    ui_picker_refresh();
    ui_set_list_refresh();
    ui_file_manager_rebuild();
    ui_lyrics_refresh();

    if (config_bad) {
        char text[sizeof(problem) + 64];
        snprintf(text, sizeof(text), "config.json: %s.\nUsing the default for that setting.", problem);
        ui_toast_long(text);
    }

    lv_obj_t *scr = lv_scr_act();
    if (setlist_current_name() == NULL && scr != ui_Set_List_Picker) {
        if (set_gone) {
            ui_toast("The set list is no longer on the card");
        }
        lv_scr_load(ui_Set_List_Picker);
    } else if (scr == ui_Song_Lyrics && setlist_count() == 0) {
        lv_scr_load(ui_Set_List);
    }
}

/* ---------- public ---------- */

void ui_glue_init(void)
{
    ui_widgets_init();
    ui_picker_init();
    ui_set_list_init();
    ui_file_manager_init();
    ui_lyrics_init();
    // Created last so they sit above anything else on the top layer.
    s_usb_overlay = create_usb_overlay();
    s_storage_banner = create_storage_banner();
}

void ui_glue_handle_event(const app_event_t *event)
{
    switch (event->type) {
    case APP_EVT_STORAGE_TO_USB:
        ui_dialogs_close();   // anything typed now couldn't be saved
        lv_obj_move_foreground(s_usb_overlay);
        lv_obj_clear_flag(s_usb_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_storage_banner, LV_OBJ_FLAG_HIDDEN);
        break;
    case APP_EVT_STORAGE_READY:
        lv_obj_add_flag(s_usb_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_storage_banner, LV_OBJ_FLAG_HIDDEN);
        if (storage_is_available()) {   // the computer may have taken it back already
            ESP_LOGI(TAG, "Reloading from the SD card");
            reload_from_card();
        }
        break;
    case APP_EVT_STORAGE_ERROR:
        lv_obj_add_flag(s_usb_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_storage_banner);
        lv_obj_clear_flag(s_storage_banner, LV_OBJ_FLAG_HIDDEN);
        break;
    }
}
