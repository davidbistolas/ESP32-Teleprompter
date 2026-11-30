#pragma once

/*
 * One queue that every non-UI task (USB, later Bluetooth MIDI) posts to.
 * An LVGL timer drains it, so handlers run in the LVGL task and may call lv_* directly.
 */

#include <stdbool.h>

typedef enum {
    APP_EVT_STORAGE_READY,      // SD card mounted for the app at STORAGE_MOUNT_POINT
    APP_EVT_STORAGE_TO_USB,     // the computer has the card; the app must not touch it
    APP_EVT_STORAGE_ERROR,      // no card, unreadable card, or a mount failure
    APP_EVT_ACTION,             // arg: app_action_t (from the MIDI foot controller)
    APP_EVT_MIDI_STATE,         // arg: midi_ble_state_t
    APP_EVT_MIDI_MESSAGE,       // arg: MIDI_MSG_PACK(); every CC, Program and Note On received (for "learn")
} app_event_type_t;

typedef struct {
    app_event_type_t type;
    int arg;                    // meaning depends on type; 0 if unused
} app_event_t;

typedef void (*app_event_handler_t)(const app_event_t *event);

/* Call from the LVGL task (inside the LVGL lock), after ui_init(). */
void app_events_init(app_event_handler_t handler);

/* Safe from any task. Returns false if the queue is full or not created yet. */
bool app_events_post(app_event_type_t type);
bool app_events_post_arg(app_event_type_t type, int arg);
