# Teleprompter

A hands-free lyrics teleprompter for live musicians. Build your set lists, put the device on a mic stand or the floor, and page through songs with a Bluetooth MIDI foot controller while you play.

> **Status:** beta development. The touchscreen UI is designed. The firmware (storage, USB, Bluetooth MIDI) has been built and is being tested.


## Features  

- **Set lists:** create, load, reorder and edit set lists on the device.
- **Lyrics view:** large, readable text with fixed-step scrolling. Uses a subset of the format [LivePrompter](https://www.liveprompter.com/) uses.
- **Foot control:** Next Song, Previous Song, Scroll Up and Scroll Down from a Bluetooth MIDI foot controller.
- **USB disk mode:** plug the device into a computer and it appears as a drive, so you can copy songs and set lists onto the SD card.
- **Plain-text files:** songs and set lists are simple text files you can edit in any editor.
- **Config Screen:** set the MIDI CC numbers, font size and scroll distance in a file on the SD card, with no recompiling, right on the device.
- **Config file:** set the MIDI CC numbers, font size and scroll distance in a file on the SD card, with no recompiling.

## Demo / Screenshots

When the device powers on (it takes about a second or so to boot) the first view is the 'setlists' view - where you see a list of shows/setlists that you've created. 

![Setlists view-the bootup screen](/images/setlists.jpg)

Here you can also create a new (or copy an existing) setlist by tapping the "+" button. 

![Setlists view-the bootup screen](/images/new-setlist.jpg)

Selecting a setlist from this list brings the list up, showing the list of songs that are in the setlist. From here you can add/remove songs, and reorder them.

![Setlist view](/images/setlist.jpg)

Start your performance by selecting the first entry. Comments/Notes can be added to the setlist by editing them on your PC and adding ---your comment goes here--- to the set list. 

```
---set one---
Freeze Frame
Heart Of Rock And Roll.txt
Good Thing
Dance Hall Days
.
.

```

When loaded, the lyrics will appear on the screen. You can swipe up/down to scroll, or use the ^ v buttons in the tool bar at the bottom. The tool bar also shows the NEXT song in the setlist, as well as the CURRENT song. 

![Lyric View](/images/lyrics-1.jpg)

The device can be controlled via bluetooth midi as well. I've paired it with the inexpensive [Sonicake Pocket Control](https://www.sonicake.com/products/pocket-control). 


https://github.com/user-attachments/assets/4fb8d218-c94f-4c7a-8540-c1beec5043c2


The buttons are set to send cc 20, 21, 22 and 23- for last song, next song, scroll up, scroll down functionality. 

AND - it's configurable on the device:

![Settings](/images/settings-1.jpg)
![Settings](/images/settings-3.jpg)


## Hardware

| Part | Model |
|---|---|
| Display board | [Waveshare ESP32-S3-Touch-LCD-7](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7): ESP32-S3, 8 MB flash, 8 MB PSRAM, 7" 800×480 capacitive touch |
| Foot controller | [Sonicake Pocket Control](https://www.sonicake.com/products/pocket-control) (Bluetooth MIDI), or any BLE MIDI controller that sends CC messages |
| Storage | microSD card (FAT32) |

The device finds the foot controller by its Bluetooth name (set in the config file) and connects by itself. There's no pairing step on the device. A Bluetooth symbol in the top-right corner turns green when the controller is connected. Set up the switches in the controller's own app first, then close that app so the controller is free to connect.

Default foot controller mapping (MIDI channel 1, changeable in the config file):

| CC | Action |
|---|---|
| 20 | Previous Song |
| 21 | Next Song |
| 22 | Scroll Up |
| 23 | Scroll Down |

## File formats

Songs go in a `lyrics` folder on the SD card and set lists in a `sets` folder (the device creates `sets` if it's missing).

**Always eject the drive before unplugging it** (Windows: right-click the drive → Eject). Unplugging without ejecting can lose changes the computer hasn't finished writing and damage the card. If that happens, plug it back in and check the drive (Windows: right-click the drive → Properties → Tools → Check). If the device restarts twice in a row while reading the card, it stops reading it at startup and shows a message. The drive still works over USB, so you can repair it, then eject.

**Songs** are `.txt` files using a subset of [LivePrompter's song tags](https://www.liveprompter.com/help/help-lp2/advanced/song-file-tags/), so LivePrompter files work as they are:

```
{title:My Song}
{artist:The Band}

First verse line...

{c:Guitar solo}

{soc}
Chorus line...
{eoc}
```

Supported: `{title}`, `{artist}`, `{start_of_chorus}`/`{soc}` and `{end_of_chorus}`/`{eoc}` (chorus shown in its own colour), and `{comment}`/`{c}` (shown in the comment colour). Other tags are hidden. The colours are set in the config file.

**Settings** are in `config.json` in the card's root folder. If it's missing, the device writes one with the defaults:

```json
{
	"lyrics": {
		"font_size": 38,
		"text_color": "#FFFFFF",
		"chorus_color": "#FFD54F",
		"comment_color": "#4FC3F7",
		"scroll_step_percent": 50
	},
	"midi": {
		"device_name": "Pocket Control BLE",
		"channel": 1,
		"ignore_cc_value_0": false,
		"previous_song": { "type": "cc", "number": 20 },
		"next_song": { "type": "cc", "number": 21 },
		"scroll_up": { "type": "cc", "number": 22 },
		"scroll_down": { "type": "cc", "number": 23 }
	}
}
```

- `font_size`: 28, 34, 38 or 48.
- `scroll_step_percent`: how far one scroll moves, as a percentage of the visible lyrics (10–100).
- `device_name`: the controller's Bluetooth name. Leave it empty (`""`) to use the first Bluetooth MIDI device found.
- `channel`: 1–16, or 0 for any channel.
- `ignore_cc_value_0`: by default every CC message counts as a press, whatever its value (the Pocket Control sends value 0 for each press). Set this to `true` if your pedal sends 127 when pressed and 0 when released, otherwise each press would act twice. A Note On with velocity 0 is always ignored.
- `type`: `"cc"`, `"program"` or `"note"`; `number`: 0–127.

Any setting can be left out. A mistake in the file shows a warning on screen, and the affected setting keeps its default.

Most of these can also be changed on the device: tap the **cog** on the set list screen. On the Settings screen, **Learn** sets a pedal switch by pressing it. Settings are saved to `config.json` when you leave the screen. Anything else you've put in the file is kept.

**Set lists** are `.set` or `.txt` files in `sets/`, one entry per line, in performance order. LivePrompter's `.txt` set lists work as they are. The set list's name is its filename without the extension. Set lists made on the device are `.set`.

- **A song** can be given by its filename in `lyrics/` (`.txt` can be left off) or by its `{title:}`. Matching ignores case, spaces and punctuation, so `Doesn't Really Matter` finds `Doesn t Really Matter.txt`. A song that isn't on the card stays in the list, marked "missing". The serial log lists lines that match no song.
- **A line starting with `-`** (`--Encore--`, `---get your guitar---`) is a cue. It shows as a header in the set list. On the lyrics screen, cue lines that follow each other make up one **cue page**, which Next/Last Song stops on like a song. The "next" title also shows upcoming cues, e.g. `get your guitar:  Just Like Heaven`.
- **Missing songs** show as "missing" in the set list and are skipped on the lyrics screen.
- Blank lines are ignored. Editing a set list on the device keeps every other line as it was.

```
---set one---
Africa.txt
99 Red Balloons
--get your guitar--
Doesn't Really Matter
```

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

An **ESP-IDF 5.5.x** project (tested with 5.5.6; 6.x isn't supported yet), based on Waveshare's `08_lvgl_v8_demo` example for this board. The ESP-IDF component manager downloads LVGL 8.3.11 and the other dependencies on the first build.

```
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

The board has two USB-C ports:

- **UART:** for flashing and the serial log.
- **USB:** shows the SD card to the computer as a drive.

**Eject the drive before you flash.** Flashing restarts the board, which is the same as unplugging it without ejecting.

To start, put a FAT32 microSD card in the board with your songs in `lyrics/` and your set lists in `sets/` (see File formats). The device writes a default `config.json` the first time it starts.

## Credits

- **Button icons:** [Font Awesome Free](https://fontawesome.com) by Fonticons, Inc., licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). They are exported as PNGs (`Squareline/assets/`) and compiled into the firmware as C image arrays (`components/ui/export/images/`). The sizes and colours are modified.
- **Display and touch setup:** from Waveshare's [ESP32-S3-Touch-LCD-7 examples](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-7), originally Espressif example code (CC0 1.0).
- **UI framework:** [LVGL](https://lvgl.io) (MIT License).
- **Font:** Montserrat, bundled with LVGL ([SIL Open Font License 1.1](https://openfontlicense.org)).
- **UI layout tool:** [SquareLine Studio](https://squareline.io).

## License

The project's own code and documentation are under BSD 3-Clause; see [LICENSE.md](LICENSE.md). Third-party assets listed under Credits keep their own licenses.

## AI use disclaimer

This project was built with the assistance of AI (Claude). 
