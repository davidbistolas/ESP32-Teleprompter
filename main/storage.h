#pragma once

/*
 * SD card (SPI) shared between the app and a computer over USB (mass storage).
 *
 * The card is mounted for the app at STORAGE_MOUNT_POINT. When a computer
 * connects, esp_tinyusb unmounts it and hands the raw card to the computer;
 * when the computer ejects it (or the cable is unplugged) it is mounted for the
 * app again. Each change is reported with app_events_post().
 */

#include <stdbool.h>
#include "esp_err.h"

#define STORAGE_MOUNT_POINT "/sdcard"

/* Requires board_io_init() first (SD chip-select is on the CH422G). */
esp_err_t storage_init(void);

/* True while the card is mounted for the app (not connected to a computer). */
bool storage_is_available(void);

/* Log the files in the card's root folder. Call only while storage_is_available(). */
void storage_log_root(void);
