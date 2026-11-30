# Teleprompter

A hands-free lyrics teleprompter for live musicians. Build your set lists, put the device on a mic stand or the floor, and page through songs with a Bluetooth MIDI foot controller while you play.

> **Status:** early development. The touchscreen UI is designed. The firmware (storage, USB, Bluetooth MIDI) is in progress.

## Vibe-coded with Claude

This project is being **vibe-coded with [Claude](https://claude.ai)** (Anthropic's AI assistant, via Claude Code). The human, David Bistolas, makes the design decisions, lays out the UI and tests on real hardware. Claude writes most of the firmware and keeps the design notes. Expect the code to read accordingly, and please review it before trusting it with your gig.

## Features (planned)

- **Set lists:** create, load, reorder and edit set lists on the device.
- **Lyrics view:** large, readable text with fixed-step scrolling.
- **Foot control:** Next Song, Previous Song, Scroll Up and Scroll Down from a Bluetooth MIDI foot controller.
- **USB disk mode:** plug the device into a computer and it appears as a drive, so you can copy songs and set lists onto the SD card.
- **Plain-text files:** songs and set lists are simple text files you can edit in any editor.
- **Config file:** set the MIDI CC numbers, font size and scroll distance in a file on the SD card, with no recompiling.

## Hardware

| Part | Model |
|---|---|
| Display board | [Waveshare ESP32-S3-Touch-LCD-7](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7): ESP32-S3, 8 MB flash, 8 MB PSRAM, 7" 800×480 capacitive touch |
| Foot controller | [Sonicake Pocket Control](https://www.sonicake.com/products/pocket-control) (Bluetooth MIDI), or any BLE MIDI controller that sends CC messages |
| Storage | microSD card (FAT32) |

Default foot controller mapping (MIDI channel 1, changeable in the config file):

| CC | Action |
|---|---|
| 20 | Previous Song |
| 21 | Next Song |
| 22 | Scroll Up |
| 23 | Scroll Down |

## File formats

**Songs** are `.txt` files with a short header, followed by the lyrics:

```
Title: My Song
Artist: The Band
Duration: 3:45

First line of lyrics...
```

**Set lists** are `.set` files that list one song filename per line, in performance order.

## Repository layout

| Path | Contents |
|---|---|
| `Squareline/` | SquareLine Studio project (the source of truth for the screen layouts) |
| `main/` | Firmware application code |
| `components/ui/export/` | C code exported from SquareLine (LVGL 8.3.11). Don't edit by hand. |
| `components/ui/` | Small hand-written wrapper that builds the export as an ESP-IDF component |
| `components/waveshare_rgb_lcd_port/` | Display and touch setup from Waveshare's example code |
| `DESIGN.md` | Design decisions, hardware notes, risks and open questions |
| `CLAUDE.md` | Guidance for Claude Code when working in this repo |

## Building

An **ESP-IDF 5.5.x** project, based on Waveshare's `08_lvgl_v8_demo` example for this board.

```
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

Flash over the board's **UART** USB-C port. So far the firmware only shows the touchscreen UI; the lists are empty. Build instructions will be added once the first firmware runs on the board.

## Credits

- **Button icons:** [Font Awesome Free](https://fontawesome.com) by Fonticons, Inc., licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). They are exported as PNGs (`Squareline/assets/`) and compiled into the firmware as C image arrays (`components/ui/export/images/`). The sizes and colours are modified.
- **Display and touch setup:** from Waveshare's [ESP32-S3-Touch-LCD-7 examples](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-7), originally Espressif example code (CC0 1.0).
- **UI framework:** [LVGL](https://lvgl.io) (MIT License).
- **Font:** Montserrat, bundled with LVGL ([SIL Open Font License 1.1](https://openfontlicense.org)).
- **UI layout tool:** [SquareLine Studio](https://squareline.io).

## License

The project's own code and documentation are under BSD 3-Clause; see [LICENSE.md](LICENSE.md). Third-party assets listed under Credits keep their own licenses.
