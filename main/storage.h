#pragma once

/*
 * SD card (SPI) shared between the app and a computer over USB (mass storage).
 *
 * The card is mounted for the app at STORAGE_MOUNT_POINT. When a computer
 * connects, esp_tinyusb unmounts it and hands the raw card to the computer;
 * when the computer ejects it (or the cable is unplugged) it is mounted for the
 * app again. Each change is reported with app_events_post().
 *
 * Rule: the app reads and writes the card only from the LVGL task, with the LVGL
 * lock held (event callbacks and app_events handlers already run that way), and
 * checks storage_is_available() first. Handing the card to the computer takes the
 * LVGL lock, so it waits until the app is done instead of unmounting the filesystem
 * under an open file.
 */

#include <stdbool.h>
#include "esp_err.h"

#define STORAGE_MOUNT_POINT "/sdcard"

/* Requires board_io_init() first (SD chip-select is on the CH422G).
 * With mount_for_app false, the card is only offered to a computer at first; it is
 * mounted for the app when the computer ejects it (or the cable is unplugged). */
esp_err_t storage_init(bool mount_for_app);

/* True while the card is mounted for the app (not connected to a computer). */
bool storage_is_available(void);

/* Log the files in the card's root folder. Call only while storage_is_available(). */
void storage_log_root(void);
