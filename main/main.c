/*
 * Teleprompter firmware entry point.
 * Display, touch and LVGL setup are from Waveshare's 08_lvgl_v8_demo
 * (SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD, CC0-1.0).
 */

#include <assert.h>

#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "app_events.h"
#include "board_io.h"
#include "boot_guard.h"
#include "midi_ble.h"
#include "nvs_flash.h"
#include "storage.h"
#include "ui.h"
#include "ui_glue.h"
#include "waveshare_rgb_lcd_port.h"

static const char *TAG = "teleprompter";


void app_main(void)
{
    boot_guard_init();   // before anything reads the card

    const esp_lv_adapter_rotation_t rotation = ESP_LV_ADAPTER_ROTATE_0;
    const esp_lv_adapter_tear_avoid_mode_t tear_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_DEFAULT_RGB;

    esp_lcd_panel_handle_t panel_handle = NULL;
    esp_lcd_touch_handle_t touch_handle = NULL;

    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init(
        tear_mode,
        rotation,
        &panel_handle,
        &touch_handle));
    ESP_ERROR_CHECK(waveshare_rgb_lcd_backlight_on());
    // Take over the CH422G from the LCD port: SD card selected, USB (not CAN) on GPIO19/20.
    ESP_ERROR_CHECK(board_io_init());

    esp_lv_adapter_config_t adapter_config = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_config.task_stack_size = 12 * 1024;
    adapter_config.stack_in_psram = true;
    ESP_ERROR_CHECK(esp_lv_adapter_init(&adapter_config));

    esp_lv_adapter_display_config_t disp_config = ESP_LV_ADAPTER_DISPLAY_RGB_DEFAULT_CONFIG(
        panel_handle,
        NULL,
        EXAMPLE_LCD_H_RES,
        EXAMPLE_LCD_V_RES,
        rotation);
    disp_config.profile.use_psram = true;

    lv_display_t *disp = esp_lv_adapter_register_display(&disp_config);
    assert(disp != NULL);

    if (touch_handle != NULL) {
        esp_lv_adapter_touch_config_t touch_config = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, touch_handle);
        lv_indev_t *touch = esp_lv_adapter_register_touch(&touch_config);
        assert(touch != NULL);
    }

    ESP_ERROR_CHECK(esp_lv_adapter_start());

    ESP_LOGI(TAG, "Starting Teleprompter UI");
    if (esp_lv_adapter_lock(-1) == ESP_OK) {
        ui_init();
        ui_glue_init();
        app_events_init(ui_glue_handle_event);
        esp_lv_adapter_unlock();
    }

    // After app_events_init(), so the first "card ready" or "no card" event isn't lost.
    // A missing card is reported on screen; the rest of the UI still runs.
    // The guard brackets the FAT mount too: a damaged card can crash it.
    bool safe_mode = boot_guard_safe_mode();
    if (!safe_mode) {
        boot_guard_load_start();   // done once ui_glue has read the card
    }
    if (storage_init(!safe_mode) != ESP_OK) {
        ESP_LOGW(TAG, "Continuing without the SD card");
    }

    // NVS holds the Bluetooth pairing keys (and the radio's calibration data).
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    if (midi_ble_init() != ESP_OK) {
        ESP_LOGW(TAG, "Continuing without Bluetooth MIDI");
    }
}
