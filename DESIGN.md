# Design Decisions

A running log of UI decisions for the Teleprompter, with the reasons behind them. Add new entries at the top of the log.

## Initial project scope (2026-11-29)

0. **Config file** on the SD card for settings that aren't compiled in: the MIDI CC numbers for each control (see 2), lyrics font size (if possible) and how far each scroll moves (if possible).
1. **USB disk:** the SD card shows up as a disk when the device is plugged into a computer.
2. **Bluetooth MIDI control** of Next Song, Previous Song, Scroll Up and Scroll Down. No long press: each message moves one fixed step, set in the config file.
3. **Read set lists** (`*.set`) from the SD card.
4. **Write set lists** (`*.set`) to the SD card.
5. **Read songs** (`*.txt`) from the SD card. Songs use LivePrompter tags (`{title:…}`, `{artist:…}`, chorus and comment tags; see the decision log). Title and artist fill in the rows on the File Manager and Set List screens.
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
- **SD card is on SPI** (MOSI 11, SCK 12, MISO 13), with chip-select on **CH422G EXIO4**, not a GPIO. Since the card is the only device on that bus, hold chip-select low permanently and configure the SPI driver with no chip-select pin. **Verified:** esp_tinyusb's SD-card storage serves the SPI card as a USB disk.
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
- **Song tags:** see "Song files use LivePrompter (ChordPro-style) tags" in the decision log. For the song lists, read only until both `{title}` and `{artist}` are found (or a lyric line), so indexing stays fast.
- **Startup speed:** filling the song list means opening every `.txt` file. With hundreds of songs, read only the first few lines of each, and build the index once at startup and after each USB eject, not every time the screen opens.
- **`.set` format:** one song filename per line, in order. A song listed in a set but missing from the card should still appear, marked as missing, so it isn't silently dropped.
- **Safe writes:** write a set list to a temporary file, then rename it over the old one, so a power cut mid-save can't corrupt it.

**Code structure** (keep all of it outside SquareLine's generated files)
- Separate modules: `config`, `storage` (mount, unmount, lock), `song_library` (index and header parsing), `setlist` (model, load, save), `midi_ble`, `usb_msc`, and `ui_glue` (fills the list panels, handles the `tp_*` events).
- One action queue that touch, MIDI and USB events all feed into, handled in the LVGL task.

## Decision log

### 2026-11-30: Configuration (Settings) screen

**Decision:**
- **Opening it:** the cog on the Set List Picker opens `ui_Configuration`, which is empty in SquareLine; `ui_settings.c` builds its contents at runtime. Back, or a swipe right, returns to the Picker.
- **Lyrics settings:**
  - text size (28/34/38/48)
  - scroll step (10–100 %)
  - text, chorus and comment colours, picked from a 10-colour palette. A colour typed into `config.json` that isn't in the palette shows as an extra swatch, so it isn't lost.
  - a preview of the lyrics in the chosen size and colours
- **Foot controller settings:**
  - status, and the Bluetooth name (edited on the on-screen keyboard; empty means any MIDI device)
  - MIDI channel (Any/1–16), and "ignore CC value 0"
  - one row per action with **Learn**: tap it, press a pedal switch, and that message (CC, Program or Note) is used. If the pedal is on another channel than the one set, the channel follows it. Using the same switch for two actions is allowed, with a warning.
- **Applying and saving:** changes apply at once and are saved when the screen is left. `config_save()` updates the known keys inside the existing `config.json` (other keys are kept, formatting isn't), writing a temp file and renaming it. If the card is with the computer, the settings apply until a restart, and a message says so.
- **Bluetooth name change:** changing the name drops the current connection, so the scan finds the new pedal.

### 2026-11-30: LivePrompter set lists and section headers

**Decision:**
- **Formats:** `/sets` holds `.set` and `.txt` set lists (LivePrompter writes `.txt`). New set lists are `.set`. Saving an edited set list keeps its extension, and "Save as" copies it.
- **Lines are kept as written:** a line can be a filename or a song title. `song_library_find()` tries the exact filename first, then a loose match (letters and digits only, ignoring case) on the filename, then on the `{title:}`. Edits only touch the lines they change.
- **Section headers (cues):** a line starting with `-` is a cue (`--Encore--`, `---get your guitar---`). It's shown in amber, centred and unnumbered on the Set List screen, and can be moved and removed like a song.
- **Cue pages:** on the lyrics screen, a run of consecutive cue lines is shown together on one page, in the comment colour, titled "Cue". Next/Last (buttons and pedal) stop on it like a song, so a group of cues costs one press. The user preferred this over showing cues at the top of the next song. Tapping a cue in the set list opens its page. The "next" title also lists upcoming cues ("get your guitar:  Just Like Heaven").
- **Editing cues:** in sort mode, cue rows are selected, moved and removed like songs. They have no background normally but show the selected/pressed/remove colours.
- **Missing songs** (no matching file) are marked in the set list and skipped on the lyrics screen. Tapping one shows a message instead of opening it. Cues separated only by missing songs still form one page.
- **Memory:** `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=0`, so plain `malloc` (LVGL widgets, the song index) uses PSRAM. Before, every small allocation went to internal RAM. With 79 songs and 16 set lists, only about 11 KB of internal RAM was left, and `fopen` aborted when it couldn't create its lock. Now about 72 KB is left after loading. The LVGL draw buffer (80 KB) stays in internal RAM on purpose, for speed.

### 2026-11-30: SD card handoff hardening

**Problem:** after the drive was unplugged without ejecting, the card was damaged (a set list file couldn't be opened, even on Windows) and the device restarted over and over.

**Decision:**
- **No unmounting under an open file:** esp_tinyusb unmounts the filesystem as soon as a computer connects, even while the app is reading. At startup the app spends about 2 s reading the card, which overlaps with Windows connecting. Rule now: the app touches the card only from the LVGL task with the LVGL lock held. The `MOUNT_START` handler takes the same lock, so the handoff waits for the app to finish.
- **Waking from suspend reconnects the USB:** without VBUS sensing, unplugging the cable looks like a bus suspend, so the card goes back to the app. If the bus later resumes (the computer woke up), the device drops off the bus for 1 s and reconnects. The computer then reads the disk fresh instead of writing from a cached view the app may have changed. This only happens if the card was taken from the computer on suspend.
- **Boot-loop guard (`boot_guard`):** a count of failed loads is kept in RTC memory, which survives a crash restart. A load runs from the FAT mount in `storage_init()` to the end of `reload_from_card()`. If the device crashed during a load on two starts in a row, the next start is in safe mode: the card is offered only to a computer over USB and isn't mounted for the app. A banner says to check the drive on a computer. When the computer ejects the card, it is loaded as usual.
- **Limits on reads:** caps on songs (2000), set lists and set list lines (500), and lyric lines (5000), so a folder or file that loops on a damaged card can't hang the device.

Not fixable on the device: data Windows hadn't written yet when the cable was pulled is lost. The README says to eject first, and to run Windows' drive check if the cable was pulled.

### 2026-11-30: Bluetooth MIDI implementation

**Decision:**
- **Stack and role:** NimBLE, central and observer roles only, host memory in PSRAM. Wi-Fi is never started.
- **Finding the controller:** active scanning (the name is often only in the scan response), matched on `midi.device_name`. An empty name connects to the first device advertising the BLE MIDI service. The device scans continuously while not connected and rescans immediately after a dropout.
- **Setup after connecting:** discover the MIDI service, its characteristic and the CCCD, then enable notifications. If the controller rejects that with "insufficient authentication/encryption", the device pairs ("just works", no passkey), bonds, and subscribes again. Bonds are kept in NVS. If the controller has forgotten the bond, the old one is deleted and pairing is retried.
- **Messages:** the full BLE MIDI packet format (timestamps, running status, several messages per packet; sysex and real-time skipped). CC with value 0, Note Off and Note On with velocity 0 are ignored (switch releases). Channel 0 in the config means any channel. Every received message is logged (`midi_ble: ch 1 CC 20 value 127`), which helps when setting up the pedal.
- **What actions do:** pedal actions only work on the Song Lyrics screen, where they do the same as Last/Next Song and Scroll Up/Down. They're ignored on other screens and while the USB overlay is up.
- **Status:** a small Bluetooth symbol in the top-right corner of every screen, grey while searching and green when connected, plus a pop-up message on connect and disconnect.
- **Partition table:** the firmware outgrew the 1.5 MB "single app large" app partition (fonts plus Bluetooth), so `partitions.csv` gives the app 4 MB. NVS and phy_init stay at the same offsets.

**Verified with the real pedal (2026-11-30):**
- **Pairing:** none needed; it connects about 2.3 s after boot.
- **Name:** "Pocket Control BLE" matches.
- **Reconnecting:** after the pedal is power-cycled, the link times out (reason 0x208), and it is found and reconnected about 4.4 s later with no reboot.
- **Values:** the Pocket Control sends a fixed CC value of **0** on each press (one message per press, nothing on release). So every CC value now counts as a press. `midi.ignore_cc_value_0` is for pedals that send 127 on press and 0 on release.

### 2026-11-30: Config file and drive name

**Config file:** `/config.json` in the card's root (JSON, read with ESP-IDF's cJSON). See the README for the format.
- **Sections:** `lyrics` holds `font_size`, `text_color`, `chorus_color`, `comment_color` and `scroll_step_percent`. `midi` holds `device_name`, `channel`, and one `{type, number}` per action (`previous_song`, `next_song`, `scroll_up`, `scroll_down`).
- **Font sizes:** Montserrat 28, 34, 38 and 48 are compiled in. Any other size picks the nearest one and shows a warning.
- **Missing file:** the defaults are written to the card, so there's a template to edit.
- **Errors:** a JSON syntax error means all defaults. A bad value keeps that setting's default. The first problem is shown on screen for 8 seconds.
- **When it's read:** at startup and after every USB eject, along with the songs and set lists.
- **MIDI channel 0** means any channel.

**Drive name:** the USB disk reports itself as "DIY Teleprompter" (SCSI inquiry). esp_tinyusb hard-codes "TinyUSB TEST MSC Storage" in `tud_msc_inquiry_cb`. TinyUSB calls the weak `tud_msc_inquiry2_cb` first, so we override that and esp_tinyusb stays unpatched. The name in Explorer is still the card's FAT volume label.

### 2026-11-30: Set list editing on the device

**Decision:**
- **Folders:** songs in `/lyrics`, set lists in `/sets` (created if missing). A set list's name is its filename without `.set`.
- **`.set` format:** one song filename per line. Lines are trimmed; blank lines are skipped; `.txt` may be left off; any folder part is dropped. Song lookup is case-insensitive, like FAT. Files are written with CRLF.
- **Edits save immediately.** Adding, removing and reordering songs each rewrite the file at once (temporary file, then rename). There's no unsaved state to lose on stage, and nothing to confirm when leaving a screen. A `.set.tmp` left by a power cut between the delete and the rename is recovered on the next scan.
- **Save button = "Save a copy as…"**, using the keyboard prompt. The copy becomes the open set list. Since edits already save, a plain Save would do nothing.
- **Add Set List (Picker)** asks for a name, creates an empty set list and opens it on the Set List screen.
- **Remove Set List (Picker)** arms a delete mode (rows turn red, "Tap a set list to delete it"). The next tap asks for confirmation; pressing Remove again cancels. Song files are never deleted.
- **Remove Song (Set List):** in sort mode, removes the selected song straight away. Otherwise it arms a remove mode like the Picker's, without confirmation, since a song is easy to add back.
- **Sort mode:** as decided earlier (Sort toggle or long-press a song, then Move Up/Down, which also repeat while held). Leaving the screen leaves sort mode. Row taps use `SHORT_CLICKED`, so releasing a long press doesn't also open the song.
- **File Manager:** lists every song (title and artist) with a check mark on songs already in the set. A tap toggles: it adds the song to the end of the set or removes it. The screen stays open. Its rows are built once per library reload and only the check marks are updated when it opens.
- **Missing songs** stay in the set, shown with the filename and a red "missing". Opening one shows "Song file not found".
- **Set list name** is shown in the Set List screen's bottom-bar blank panel, as a label created in code.
- **After the computer ejects the card**, everything is reread: library, set list names and the open set list. If the open set list's file is gone, the device returns to the Picker.

**Why:** these settle the open questions on Save, Add Set List, Remove Song and the folder layout in the simplest way that's safe on stage.

**Known limitation:** a write in progress when the computer takes the card (USB resume) isn't locked against the unmount. Writes are a few hundred bytes, so the window is small. A storage lock is still planned.

### 2026-11-29: Song files use LivePrompter (ChordPro-style) tags

**Decision:** Song files use a subset of [LivePrompter's song file tags](https://www.liveprompter.com/help/help-lp2/advanced/song-file-tags/), so existing lyric files work without being rewritten. This replaces the planned `Title:` / `Artist:` / `Duration:` header.

**Syntax:** `{tag:value}` or `{tag}`, alone on its own line, starting at the beginning of the line.

**Supported tags:**

| Tag | Alias | Effect |
|---|---|---|
| `{title:…}` | | Song title in the lists. Falls back to the filename if missing. |
| `{artist:…}` | | Artist in the lists. |
| `{start_of_chorus}` / `{end_of_chorus}` | `{soc}` / `{eoc}` | Lines in between are shown in the chorus colour. |
| `{comment:…}` | `{c:…}` | The text is shown as its own line in the comment colour. |

**Unsupported tags** (e.g. `{book:…}`, and non-tags such as `{outro}`) are hidden, as in LivePrompter.

**Parsing rules** (checked against the user's 79 song files):
- Tag names are case-insensitive, and values are trimmed (`{title: Africa}` is common). `{artists:…}` is accepted as `{artist:…}`; 14 files use it.
- `{soc}` switches the chorus colour on and `{eoc}` switches it off, so an unclosed `{soc}` runs to the end of the song, and doubled or stray tags do no harm. Five files rely on this.
- Strip a UTF-8 BOM (64 files have one) and accept CRLF or LF.
- The lyrics font is ASCII only. Curly quotes, dashes and ellipses are converted to plain ASCII; any other non-ASCII character shows as `?`. The user is cleaning accented and garbled characters out of the files.
- Braces in the middle of a line (`No {repeating delay}`) and `[Post-Chorus]` are ordinary lyric text.

**Colours:** normal text, chorus and comment colours come from the config file, with built-in defaults.

**Why:** the user's lyric files already use these tags. A recognised format also lets the same files be used in LivePrompter.

**Implementation notes:**
- Colours use the label's built-in recolouring (`lv_label_set_recolor`, `#rrggbb text#`) in the existing `Lyric_Container_Text_View` label. No SquareLine change is needed.
- A colour code can't span a line break, so each coloured line gets its own colour code.
- `#` starts a colour code, so the loader must double every `#` in the lyrics (e.g. `C#m` becomes `C##m`), which LVGL displays as a single `#`.

### 2026-11-29: File Manager is read-only (no Add/Remove File)

**Decision:** Remove the Add File and Remove File buttons. Song files are managed only from a computer over USB. The File Manager becomes the song picker for **Add Song**.

**Why:** With files arriving over USB, Add File has nothing to do. Deleting files on a touchscreen, possibly on stage, is risky and gains little. The device then never writes to the songs folder; only set lists are written.

**Superseded by the 2026-11-30 entry** (tap toggles the song in the set). Originally proposed: tapping a song adds it to the current set list, marks it (checkmark or brief highlight) and stays on the screen so several can be added in a row. Keep one Back button on the bottom bar so swipe-right isn't the only way back.

### 2026-11-29: Lyrics shown in a label, not a textarea

**Decision:** `Lyric_View` becomes a label (long mode Wrap, 100% width) inside a vertically scrolling container. Scroll Up/Down scroll the container in code.

**Why:** A textarea is an editable text box: tapping it shows a cursor and can bring up a keyboard. Lyrics are read-only.

### 2026-11-29: Song files on the SD card; device appears as a USB disk

**Decision:** Songs and set lists are stored on the SD card. When plugged into a computer, the device appears as a USB disk so files can be added and edited there.

**Format:** plain text so files are easy to edit on a computer. Songs are `*.txt` files using LivePrompter tags (see the decision entry above), and set lists are `*.set` files (see "Initial project scope"). Folders: `/lyrics` and `/sets` (see the 2026-11-30 entry).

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

- **The Set List "Save" button is misleading (to fix in the UI design).** Changes are already saved as they're made, and Save makes a *copy* under a new name. In testing, the natural reaction after editing a set was to press Save, expecting it to save the changes. Options: rename or re-icon the button ("Save as copy" / "Duplicate"), show "Saved" briefly after each edit, or both.

- **Renaming set lists** on the device (Save a copy + delete works for now).
- **Naming:** "Sort" may suggest A→Z sorting; consider "Reorder" for the button label.
