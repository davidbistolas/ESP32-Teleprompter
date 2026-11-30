#pragma once

/*
 * CH422G I/O expander (I2C address 0x24 = mode, 0x38 = output).
 *
 * The expander's 8 outputs are written as one byte, so this module keeps a
 * shadow copy and changes single bits. Waveshare's LCD port writes the byte
 * directly during display init; call board_io_init() after that.
 *
 *   EXIO1  touch reset (high = run)
 *   EXIO2  backlight   (high = on)
 *   EXIO3  LCD power   (kept high, as in Waveshare's code)
 *   EXIO4  SD card CS  (low = selected; held low, the card is alone on its SPI bus)
 *   EXIO5  USB/CAN select on GPIO19/20 (low = USB)
 */

#include "esp_err.h"

esp_err_t board_io_init(void);
