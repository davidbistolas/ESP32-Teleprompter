#include "ui_glue.h"

#include <stdio.h>

#include "boot_guard.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "lvgl.h"
#include "midi_ble.h"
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

/* Bluetooth symbol in the top-right corner: grey while searching, green when connected. */
static lv_obj_t *s_midi_icon;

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

static void show_banner(const char *text)
{
    lv_label_set_text(s_storage_banner, text);
    lv_obj_move_foreground(s_storage_banner);
    lv_obj_clear_flag(s_storage_banner, LV_OBJ_FLAG_HIDDEN);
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
    lv_obj_set_style_text_align(banner, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(banner, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_add_flag(banner, LV_OBJ_FLAG_HIDDEN);
    return banner;
}

static lv_obj_t *create_midi_icon(void)
{
    lv_obj_t *icon = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(icon, &lv_font_montserrat_20, 0);
    lv_label_set_text(icon, LV_SYMBOL_BLUETOOTH);
    lv_obj_align(icon, LV_ALIGN_TOP_RIGHT, -6, 4);
    lv_obj_add_flag(icon, LV_OBJ_FLAG_HIDDEN);   // until Bluetooth is up
    return icon;
}

static void show_midi_state(midi_ble_state_t state)
{
    static midi_ble_state_t shown = MIDI_BLE_OFF;
    if (state == MIDI_BLE_OFF) {
        lv_obj_add_flag(s_midi_icon, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(s_midi_icon, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(s_midi_icon, state == MIDI_BLE_CONNECTED
                                    ? lv_palette_main(LV_PALETTE_GREEN) : lv_color_hex(0x707070), 0);
    }
    if (state == MIDI_BLE_CONNECTED) {
        ui_toast("Foot controller connected");
    } else if (shown == MIDI_BLE_CONNECTED) {
        ui_toast("Foot controller disconnected");
    }
    shown = state;
}

/* ---------- card events ---------- */

/* The card is back (at startup, or after the computer ejected it): anything on it
 * may have changed, so reread it all and refresh every screen. */
static void reload_from_card(void)
{
    char problem[128];
    bool config_bad = config_load(problem, sizeof(problem)) != ESP_OK && problem[0];
    ui_lyrics_apply_config();
    midi_ble_set_config(config_get());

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
    ui_settings_refresh();

    if (config_bad) {
        char text[sizeof(problem) + 64];
        snprintf(text, sizeof(text), "config.json: %s.\nUsing the default for that setting.", problem);
        ui_toast_long(text);
    }

    lv_obj_t *scr = lv_scr_act();
    if (setlist_current_name() == NULL && scr != ui_Set_List_Picker && scr != ui_Configuration) {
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
    ui_settings_init();
    // Created last so they sit above anything else on the top layer.
    s_usb_overlay = create_usb_overlay();
    s_storage_banner = create_storage_banner();
    s_midi_icon = create_midi_icon();
    midi_ble_set_config(config_get());   // defaults until the card is read
    if (boot_guard_safe_mode()) {
        show_banner("The teleprompter kept restarting while reading the SD card.\n"
                    "Connect its USB port to a computer, check the drive for errors\n"
                    "(Windows: Properties > Tools > Check), then eject it.");
    }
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
        if (!storage_is_available()) {   // the computer may have taken it back already
            break;
        }
        ESP_LOGI(TAG, "Reloading from the SD card");
        boot_guard_load_start();
        reload_from_card();
        boot_guard_load_done();
        ESP_LOGI(TAG, "Free internal RAM %u bytes (largest block %u), PSRAM %u",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        break;
    case APP_EVT_ACTION:
        // Only while reading lyrics (dialogs only open on other screens), and not under the USB overlay.
        if (lv_scr_act() == ui_Song_Lyrics && lv_obj_has_flag(s_usb_overlay, LV_OBJ_FLAG_HIDDEN)) {
            ui_lyrics_action((app_action_t)event->arg);
        }
        break;
    case APP_EVT_MIDI_STATE:
        show_midi_state((midi_ble_state_t)event->arg);
        ui_settings_midi_state();
        break;
    case APP_EVT_MIDI_MESSAGE:
        if (lv_scr_act() == ui_Configuration) {
            ui_settings_midi_message(event->arg);
        }
        break;
    case APP_EVT_STORAGE_ERROR:
        boot_guard_load_done();   // the load failed, but didn't crash
        lv_obj_add_flag(s_usb_overlay, LV_OBJ_FLAG_HIDDEN);
        show_banner("SD card not readable (missing, or not FAT32)");
        break;
    }
}
