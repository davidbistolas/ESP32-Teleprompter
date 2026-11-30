#pragma once

/*
 * Bluetooth MIDI foot controller (NimBLE, the teleprompter as BLE central).
 *
 * Scans for the controller by name (config "midi.device_name"; empty = the first
 * device advertising the BLE MIDI service), connects, subscribes to the MIDI
 * characteristic and reconnects after a dropout. Incoming messages that match
 * the configured mapping are posted as APP_EVT_ACTION; connection changes as
 * APP_EVT_MIDI_STATE. Pairing (bonding) is done automatically if the controller
 * asks for it, with no passkey.
 */

#include "config.h"
#include "esp_err.h"

typedef enum {
    MIDI_BLE_OFF,               // not started, or the Bluetooth stack failed
    MIDI_BLE_SEARCHING,         // scanning for the controller
    MIDI_BLE_CONNECTING,        // found it; connecting / setting up
    MIDI_BLE_CONNECTED,         // receiving MIDI
} midi_ble_state_t;

/* Requires nvs_flash_init() (pairing keys are kept in NVS). Call once. */
esp_err_t midi_ble_init(void);

/* Copy the MIDI settings to use (device name, channel, mapping). Any task. */
void midi_ble_set_config(const app_config_t *config);

midi_ble_state_t midi_ble_get_state(void);
