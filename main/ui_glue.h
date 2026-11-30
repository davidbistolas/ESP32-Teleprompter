#pragma once

/*
 * Hand-written UI logic on top of the SquareLine export (which must not be edited).
 * Everything here runs in the LVGL task.
 */

#include "app_events.h"

/* Call inside the LVGL lock, after ui_init(). */
void ui_glue_init(void);

/* app_events handler. */
void ui_glue_handle_event(const app_event_t *event);
