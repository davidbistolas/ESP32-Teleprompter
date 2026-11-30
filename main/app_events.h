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
} app_event_type_t;

typedef struct {
    app_event_type_t type;
} app_event_t;

typedef void (*app_event_handler_t)(const app_event_t *event);

/* Call from the LVGL task (inside the LVGL lock), after ui_init(). */
void app_events_init(app_event_handler_t handler);

/* Safe from any task. Returns false if the queue is full or not created yet. */
bool app_events_post(app_event_type_t type);
