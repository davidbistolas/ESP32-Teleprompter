#pragma once

/*
 * Settings from CONFIG_PATH (JSON) on the SD card, with built-in defaults.
 * If the file is missing, a default one is written so there's a template to edit.
 * A bad file or bad value never stops the device: that setting keeps its default
 * and config_load() reports the first problem. LVGL task only.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "storage.h"

#define CONFIG_PATH STORAGE_MOUNT_POINT "/config.json"

/* What a foot switch (or anything else) can ask for. */
typedef enum {
    APP_ACTION_PREVIOUS_SONG,
    APP_ACTION_NEXT_SONG,
    APP_ACTION_SCROLL_UP,
    APP_ACTION_SCROLL_DOWN,
    APP_ACTION_COUNT
} app_action_t;

typedef enum {
    MIDI_MSG_CC,                // Control Change, any value (unless ignore_cc_value_0)
    MIDI_MSG_PROGRAM,           // Program Change
    MIDI_MSG_NOTE,              // Note On; velocity 0 and Note Off are ignored
} midi_msg_type_t;

typedef struct {
    midi_msg_type_t type;
    uint8_t number;             // 0-127: CC number, program number or note number
} midi_binding_t;

typedef struct {
    struct {
        uint8_t font_size;      // one of CONFIG_FONT_SIZES
        uint32_t text_color;    // 0xRRGGBB
        uint32_t chorus_color;
        uint32_t comment_color;
        uint8_t scroll_step_percent;   // of the visible lyrics height, 10-100
    } lyrics;
    struct {
        char device_name[32];   // the controller's Bluetooth name; "" = any BLE MIDI device
        uint8_t channel;        // 1-16, or 0 for any channel
        bool ignore_cc_value_0; // for pedals that send value 0 on release (default: every CC counts)
        midi_binding_t actions[APP_ACTION_COUNT];
    } midi;
} app_config_t;

/* Lyric font sizes compiled into the firmware (sdkconfig LV_FONT_MONTSERRAT_*). */
#define CONFIG_FONT_SIZES { 28, 34, 38, 48 }

/* The current settings (defaults until config_load() succeeds). */
const app_config_t *config_get(void);

/*
 * Reset to defaults, then read CONFIG_PATH. Returns ESP_OK if the file was read
 * without problems (or was missing and a default one was written). Otherwise a
 * short description of the first problem is written to problem.
 */
esp_err_t config_load(char *problem, size_t problem_size);

/* Replace the current settings (e.g. from the Settings screen). Doesn't save them. */
void config_set(const app_config_t *config);

/*
 * Save the current settings to CONFIG_PATH. Other keys already in the file are
 * kept (its formatting isn't); a file that isn't valid JSON is replaced.
 * ESP_ERR_INVALID_STATE while the computer has the card.
 */
esp_err_t config_save(void);

/* "previous_song" etc., as used in the file. */
const char *config_action_name(app_action_t action);
