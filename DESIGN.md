# Design Decisions

A running log of UI decisions for the Teleprompter, with the reasons behind them. Add new entries at the top of the log.

## Initial project scope (2026-11-29)

0. **Config file** on the SD card for settings that aren't compiled in: the MIDI CC numbers for each control (see 2), lyrics font size (if possible) and how far each scroll moves (if possible).
1. **USB disk:** the SD card shows up as a disk when the device is plugged into a computer.
2. **Bluetooth MIDI control** of Next Song, Previous Song, Scroll Up and Scroll Down. No long press: each message moves one fixed step, set in the config file.
3. **Read set lists** (`*.set`) from the SD card.
4. **Write set lists** (`*.set`) to the SD card.
5. **Read songs** (`*.txt`) from the SD card. Each file starts with `Title:`, `Artist:` and `Duration:` on separate lines. These fill in the rows on the File Manager and Set List screens.
6. **Edit set lists on the device:** add, remove and reorder songs.

Items 0–2 come first because they shape the code design: storage locking, cross-task events and runtime settings.

### Hardware

**Board:** Waveshare **ESP32-S3-Touch-LCD-7** (SKU 27078). [Docs](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7)
- ESP32-S3 module with **8 MB flash** (the chip reports 8192k; Waveshare lists a 16 MB N16R8, but this unit has 8 MB) and 8 MB PSRAM, BLE 5.
- 800×480 RGB display. 5-point capacitive touch over I²C (GPIO8/9, interrupt GPIO4).
- CH422G I/O expander (on I²C), which controls the backlight (EXIO2), touch reset (EXIO1), SD chip-select (EXIO4) and the USB/CAN selector (EXIO5).
- Two USB-C ports: **the ESP32-S3's built-in USB** (GPIO19/20) and a **USB-to-serial** port (UART1).

**Framework:** **ESP-IDF 5.5.x** (using 5.5.6; Waveshare's docs use 5.5.2). 5.1 or later is needed for the display fixes below. ESP-IDF 6.x is deferred: Waveshare's demos target 5.x, and 6.x removed older driver interfaces they may rely on. LVGL 8.3.11, matching the SquareLine export.

**Base project:** Waveshare's [`examples/ESP-IDF/08_lvgl_v8_demo`](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-7) (LVGL 8.3 port with RGB display, GT911 touch and the CH422G I/O expander). `03_SD_Test` is the reference for the SD card setup. There's no USB disk example; that part is ours to write. Touch is turned on by `CONFIG_EXAMPLE_LCD_TOUCH_CONTROLLER_GT911` in `waveshare_rgb_lcd_port.h`.

**Controller:** **Sonicake Pocket Control (QCT-4)**. [Product page](https://www.sonicake.com/products/pocket-control)
- Four footswitches, one each for Next Song, Previous Song, Scroll Up and Scroll Down.
- Each switch can send CC, Program Change or Note On/Off messages, set up in Sonicake's **SonicLink** app. Use **Single** mode (one message per press).
- Shows up as **"Pocket Control BLE"**, a standard Bluetooth MIDI **peripheral** (works with iPad apps, macOS, and Windows with a BLE MIDI driver). **Confirmed:** a second unit pairs reliably with a CME WIDI dongle acting as BLE central, the same role the teleprompter will take.
- **Default mapping** (channel 1, CC; the config file can override it):

  | Switch | CC | Action |
  |---|---|---|
  | A | 20 | Previous Song |
  | B | 21 | Next Song |
  | C | 22 | Scroll Up |
  | D | 23 | Scroll Down |

**Project structure:** one ESP-IDF project in this repo, based on Waveshare's ESP-IDF demo for this board:
- `main/`: application code (config, storage, midi_ble, usb_msc, song_library, setlist, ui_glue).
- `components/ui/`: a wrapper component whose `CMakeLists.txt` collects every source file in `components/ui/export/`.
- SquareLine exports into `components/ui/export/`, so re-exports never touch the wrapper or the app code.
- The project path must not contain spaces (ESP-IDF requirement), e.g. `D:\Teleprompter`.

### Risks and design implications

**Hardware**
- **USB disk on the built-in USB port.** GPIO19/20 are shared with CAN, so the firmware must set **EXIO5 low** (USB) on the CH422G at startup. Debug logs go out the other port (USB-to-serial).
- **SD card is on SPI** (MOSI 11, SCK 12, MISO 13), with chip-select on **CH422G EXIO4**, not a GPIO. Since the card is the only device on that bus, hold chip-select low permanently and configure the SPI driver with no chip-select pin. **To verify:** serving an SPI card as a USB disk. ESP-IDF's SD layer (`sdmmc_card_t`) works over both SPI and SDMMC, so the ESP-IDF USB-disk SD support should accept it. Test this before building on it.
- **Display drift** (the picture shifts during heavy PSRAM or flash traffic) is a known problem on ESP32-S3 RGB displays. It's likely to show up during SD writes and USB transfers. Mitigations: an RGB **bounce buffer**, `CONFIG_ESP32S3_DATA_CACHE_LINE_64B=y`, `CONFIG_LCD_RGB_RESTART_IN_VSYNC=y`, and lowering the pixel clock if needed. Start from Waveshare's ESP-IDF demo configuration, and test the display while the SD card and USB are busy.
- **Memory:** 8 MB flash and 8 MB PSRAM is plenty for several compiled-in font sizes. Use the NimBLE Bluetooth stack (lighter than Bluedroid) and keep Wi-Fi off.

**Bluetooth MIDI**
- **The teleprompter is the BLE central.** The Pocket Control advertises as a peripheral. The firmware scans for it (by name, "Pocket Control BLE", or by an address saved in the config), connects, subscribes to the BLE MIDI characteristic, and reconnects automatically after a dropout. Show the connection state on screen.
- **Update the pedal's firmware first.** Sonicake's FAQ once said Bluetooth only worked with their app. Users now connect it from other apps, so a firmware update appears to have opened it up.
- **Set up the pedal first, then connect.** Configure the switches in SonicLink, then close the app. The pedal probably can't stay connected to the phone and the teleprompter at the same time.
- **Message mapping in config:** MIDI channel, plus for each action the message type (CC, Program Change or Note) and number. In Single mode each press sends one message, so every matching message counts as one step. Ignore Note Off and CC value 0, in case the pedal is set up to send a release message.
- **Threading:** LVGL isn't thread-safe. BLE callbacks run in the Bluetooth task, so they must post actions to a queue that the UI task handles. USB connect and eject events need the same treatment.

**USB disk**
- The firmware must unmount the SD card while the computer has it, and mount it again after the computer ejects it. Then reload the songs, set lists and config, since any of them may have changed. Editing stays disabled while connected (already decided).
- **Long filenames:** turn on FATFS long filename support (`CONFIG_FATFS_LFN_*`), or names are cut to 8.3 format.
- **Junk files from computers:** skip macOS `._*` files, `.Trashes` and `.Spotlight-V100`, Windows `System Volume Information`, and hidden files in general.

**Config file**
- **Font size:** LVGL fonts are bitmaps built into the firmware, so arbitrary sizes aren't possible. The practical option is to compile in a few lyric sizes (e.g. 28/34/38/48) and have the config pick one. Each adds flash usage. FreeType would allow any size, but costs much more memory and CPU.
- **Scroll step:** easy. Express it in lines or as a percentage of the screen height rather than pixels, so it still works if the font size changes.
- Invalid or missing config: fall back to built-in defaults and show a warning. Never fail to start.
- JSON parsing: cJSON comes with ESP-IDF.

**Song and set list files**
- **Character set:** the built-in Montserrat fonts are ASCII only. Accented letters (é, ñ) and "smart" quotes from word processors will show as boxes. Generate the lyrics font with a Latin-1 range (LVGL font converter), and/or convert smart quotes to plain ones on load.
- **Encoding details:** strip a UTF-8 BOM and accept both CRLF and LF line endings.
- **Song header:** read `Key: value` lines at the top until the first line that isn't one (or a blank line). Accept keys in any letter case and in any order. If Title is missing, use the filename. Duration is `m:ss`, which makes a total set time possible later.
- **Startup speed:** filling the song list means opening every `.txt` file. With hundreds of songs, read only the first few lines of each, and build the index once at startup and after each USB eject, not every time the screen opens.
- **`.set` format:** one song filename per line, in order. A song listed in a set but missing from the card should still appear, marked as missing, so it isn't silently dropped.
- **Safe writes:** write a set list to a temporary file, then rename it over the old one, so a power cut mid-save can't corrupt it.

**Code structure** (keep all of it outside SquareLine's generated files)
- Separate modules: `config`, `storage` (mount, unmount, lock), `song_library` (index and header parsing), `setlist` (model, load, save), `midi_ble`, `usb_msc`, and `ui_glue` (fills the list panels, handles the `tp_*` events).
- One action queue that touch, MIDI and USB events all feed into, handled in the LVGL task.

## Decision log

### 2026-11-29: File Manager is read-only (no Add/Remove File)

**Decision:** Remove the Add File and Remove File buttons. Song files are managed only from a computer over USB. The File Manager becomes the song picker for **Add Song**.

**Why:** With files arriving over USB, Add File has nothing to do. Deleting files on a touchscreen, possibly on stage, is risky and gains little. The device then never writes to the songs folder; only set lists are written.

**Proposed (not yet confirmed):** tapping a song adds it to the current set list, marks it (checkmark or brief highlight) and stays on the screen so several can be added in a row. Keep one Back button on the bottom bar so swipe-right isn't the only way back.

### 2026-11-29: Lyrics shown in a label, not a textarea

**Decision:** `Lyric_View` becomes a label (long mode Wrap, 100% width) inside a vertically scrolling container. Scroll Up/Down scroll the container in code.

**Why:** A textarea is an editable text box: tapping it shows a cursor and can bring up a keyboard. Lyrics are read-only.

### 2026-11-29: Song files on the SD card; device appears as a USB disk

**Decision:** Songs and set lists are stored on the SD card. When plugged into a computer, the device appears as a USB disk so files can be added and edited there.

**Format:** plain text so files are easy to edit on a computer. Songs are `*.txt` files with a `Title:` / `Artist:` / `Duration:` header, and set lists are `*.set` files (see "Initial project scope"). The folder layout (e.g. `/songs/` and `/setlists/`) isn't decided yet.

**Constraint:** the computer and the device must never write to the card at the same time. While USB is connected, the device locks the card: show a "Connected to computer" message and disable editing. After the computer ejects it, reread the card.

### 2026-11-29: Save button creates set lists on the device

**Decision:** The Save button on the Set List screen lets new set lists be created on the device itself, not only on a computer. Naming one needs an on-screen keyboard (LVGL keyboard plus a one-line text box, probably in a pop-up).

### 2026-11-29: Navigation flow and swipe-back gestures

**Decision:**
- **Startup screen:** Set List Picker.
- **Forward navigation:** select a set on the Picker → Set List screen. Tap a song → Song Lyrics screen. Add Song on the Set List → file manager.
- **Swipe right goes back one level** (finger moves left to right, like the "back" swipe on phones):

  | Screen | Swipe right → |
  |---|---|
  | File manager | Set List |
  | Set List | Set List Picker |

- **Song Lyrics has no swipe-back.** You leave it only with its Back to Set List button, so a stray swipe during a performance can't exit the song.

**Implementation notes:**
- Set up in SquareLine: on the File manager and Set List screens, trigger **Gesture Right** → **Change screen**, with the **Move Right** transition so the old screen slides off following the finger.
- List panels and the lyrics view must scroll vertically only. LVGL doesn't detect a gesture once the press has started scrolling something.
- Song rows and navigation buttons (including Back to Set List) act on **Clicked** (on release), not **Pressed**, so a swipe that starts on a row doesn't open that song.

### 2026-11-29: Multiple set lists; file manager and set list picker screens added

**Decision:** The device supports several saved set lists. Two screens are added, both cloned from the Set List screen layout:
- **Set List Picker:** choose which set list to load.
- **File manager** (the Lyric Manager screen, reintroduced): browse the song files. It's where Add Song gets its songs.

Navigation and the startup screen are covered in "Navigation flow and swipe-back gestures" above.

**Why:**
- Separate set lists need a way to pick one.
- All three screens are a list of names with a few action buttons, so they share one layout and one list-building function in code. Only the buttons and what a tap does differ per screen.
- Cloned widgets must be renamed per screen (e.g. `Picker List Panel`, `Files List Panel`), because SquareLine names the generated C globals after the widgets.

**Supersedes:** the earlier decision to remove the Lyric Manager screen.

### 2026-11-29: Sort mode toggle button

**Decision:** A **Sort** button on the Set List screen toggles sort (reorder) mode. Sort mode can be entered by pressing Sort **or** long-pressing a song. Pressing Sort again leaves it. The toggle replaces the separate Done button.

**Why:** A visible button is easier to discover than long-press alone. Keeping long-press as well still makes it quick to start reordering from a specific song.

**Implementation notes:** Sort is a checkable button whose checked state shows the mode. Long-press must also set it to checked so the button and the mode stay in step.

### 2026-11-29: ~~Remove the Lyric Manager (file manager) screen~~ (superseded)

Superseded the same day by the multiple-set-lists decision above. The original reason for removing it was that a full file browser adds complexity and isn't core to the choose song → read lyrics flow.

### 2026-11-29: Set List reordering uses Move Up / Move Down buttons

**Decision:** Songs in the set list are reordered with buttons, not drag-and-drop:

1. **Normal mode:** tapping a song opens it on the Song Lyrics screen.
2. **Enter sort mode** by long-pressing a song (that song becomes selected) or by pressing Sort. The Move Up and Move Down buttons appear.
3. **In sort mode:** Move Up and Move Down move the selected song one place. Tapping a different song selects it instead of opening it.
4. **Leave sort mode** by pressing Sort again. This hides the reorder buttons and saves the new order.

**Why:**
- It's harder to trigger by mistake on stage than drag-and-drop, and doesn't depend on precise finger tracking (gloves, a wobbly mic stand).
- Dragging conflicts with list scrolling in LVGL and would need custom handling for scrolling, auto-scroll near the edges and choosing where to drop.
- Long-press still makes entering the mode quick and keeps the reorder buttons off screen during a performance.

**Rejected:** long-press then drag (more code, more fragile, easier to trigger by accident).

### 2026-11-29: Replace the Set List roller with an `lv_list` built at runtime

**Decision:** The `Set_List_Roller` is replaced by an empty scrollable Panel in SquareLine. Code fills it with an `lv_list` (or buttons) at runtime.

**Why:**
- A roller is a value picker: it shows only a few rows, has no icons or per-row actions, and can't be reordered.
- SquareLine Studio doesn't offer `lv_list`, so the list must be created in code. That code lives in hand-written files (`ui_events.c` or the host project), never in generated files, so it survives re-exports.

## Open questions

- **Save vs. existing set lists:** after editing an existing set list, does Save overwrite it or always ask for a name ("Save As")? Does leaving sort mode save automatically?
- **Add Set List (Picker):** does it create an empty list and open the Set List screen, with Save naming it?

- **Remove Song:** does it act on the selected song only in sort mode, or also in normal mode? Should it ask for confirmation?
- **Folder layout:** `/songs/` and `/setlists/` folders, or everything in the root? Where does the config file live (e.g. `/config.json`)?
- **Font sizes:** which lyric sizes to compile in for the config to choose from?
- **Set list management:** where are set lists created, renamed and deleted? The Picker screen is the obvious place.
- **Naming:** "Sort" may suggest A→Z sorting; consider "Reorder" for the button label.
