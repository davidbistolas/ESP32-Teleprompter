#pragma once

/*
 * Stops a boot loop caused by the SD card. A load of the card runs from the FAT
 * mount in storage_init() to the end of reload_from_card(). If the device crashed
 * (panic, watchdog, brownout) during a load on each of the last
 * BOOT_GUARD_MAX_FAILED_LOADS starts, this start is in safe mode: the card isn't
 * mounted for the app at startup, only offered to a computer over USB so it can be
 * checked and fixed. When the computer ejects it, it is loaded as usual.
 * The count lives in RTC memory, which survives a crash restart but not a power cycle.
 */

#include <stdbool.h>

#define BOOT_GUARD_MAX_FAILED_LOADS 2

/* Call once, first thing in app_main(). */
void boot_guard_init(void);

/* True if this start is in safe mode (decided by boot_guard_init()). */
bool boot_guard_safe_mode(void);

/* Bracket each load of the card. Calling start again before done has no effect. */
void boot_guard_load_start(void);
void boot_guard_load_done(void);
