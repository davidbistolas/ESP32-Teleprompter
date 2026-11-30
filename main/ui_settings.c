/*
 * Configuration screen (opened with the cog on the Set List Picker): the settings
 * from config.json, edited on the device.
 *
 *   Lyrics           text size, scroll step, text/chorus/comment colours, with a preview
 *   Foot controller  connection status, Bluetooth name, MIDI channel, "ignore CC value 0",
 *                    and the switch for each action, set by "Learn" (press the switch)
 *
 * Changes take effect at once and are saved to config.json when the screen is left
 * (Back button or swipe right). The SquareLine screen is empty; everything here is
 * built at runtime.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "esp_log.h"
#include "lvgl.h"
#include "midi_ble.h"
#include "ui.h"
#include "ui_screens.h"
#include "ui_widgets.h"

static const char *TAG = "ui_settings";

#define LABEL_WIDTH 250
#define ACCENT      0x4FC3F7

static const uint8_t FONT_SIZES[] = CONFIG_FONT_SIZES;
static const char *FONT_MAP[] = { "28", "34", "38", "48", "" };

static const uint32_t PALETTE[] = {
    0xFFFFFF, 0xBDBDBD, 0xFFF176, 0xFFD54F, 0xFFB74D,
    0xE57373, 0xF06292, 0xBA68C8, 0x4FC3F7, 0x81C784,
};
#define PALETTE_LEN (sizeof(PALETTE) / sizeof(PALETTE[0]))

static const char *const ACTION_LABELS[APP_ACTION_COUNT] = {
    [APP_ACTION_PREVIOUS_SONG] = "Previous song",
    [APP_ACTION_NEXT_SONG]     = "Next song",
    [APP_ACTION_SCROLL_UP]     = "Scroll up",
    [APP_ACTION_SCROLL_DOWN]   = "Scroll down",
};

static app_config_t s_edit;     // what the screen shows; applied with config_set()
static bool s_dirty;            // changed since the screen was opened
static int s_learning = -1;     // action waiting for a switch press, or -1

/* A colour row: which setting it edits, and its swatches (the last one is for a
 * colour from the file that isn't in the palette). */
typedef struct {
    uint32_t *value;
    lv_obj_t *swatches[PALETTE_LEN + 1];
} color_row_t;

static struct {
    lv_obj_t *content;
    lv_obj_t *font_size;
    lv_obj_t *scroll_slider;
    lv_obj_t *scroll_value;
    color_row_t colors[3];
    lv_obj_t *preview;
    lv_obj_t *status;
    lv_obj_t *device_name;
    lv_obj_t *channel;
    lv_obj_t *ignore_zero;
    lv_obj_t *binding[APP_ACTION_COUNT];
    lv_obj_t *learn[APP_ACTION_COUNT];
} w;

/* ---------- helpers ---------- */

static const lv_font_t *lyric_font(uint8_t size)
{
    switch (size) {
    case 28: return &lv_font_montserrat_28;
    case 34: return &lv_font_montserrat_34;
    case 48: return &lv_font_montserrat_48;
    default: return &lv_font_montserrat_38;
    }
}

static void binding_text(const midi_binding_t *b, char *buf, size_t size)
{
    static const char *const names[] = { [MIDI_MSG_CC] = "CC", [MIDI_MSG_PROGRAM] = "Program", [MIDI_MSG_NOTE] = "Note" };
    snprintf(buf, size, "%s %u", names[b->type], b->number);
}

static void update_preview(void)
{
    lv_obj_set_style_text_font(w.preview, lyric_font(s_edit.lyrics.font_size), 0);
    lv_obj_set_style_text_color(w.preview, lv_color_hex(s_edit.lyrics.text_color), 0);
    lv_label_set_text_fmt(w.preview, "Lyrics look like this\n#%06lX Chorus looks like this#\n#%06lX A comment#",
                          (unsigned long)(s_edit.lyrics.chorus_color & 0xFFFFFF),
                          (unsigned long)(s_edit.lyrics.comment_color & 0xFFFFFF));
}

/* Make the edited settings current (not saved until the screen is left). */
static void apply(void)
{
    config_set(&s_edit);
    ui_lyrics_apply_config();
    midi_ble_set_config(&s_edit);
    s_dirty = true;
    update_preview();
}

static lv_obj_t *add_section(const char *title)
{
    lv_obj_t *l = lv_label_create(w.content);
    lv_label_set_text(l, title);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(ACCENT), 0);
    lv_obj_set_style_pad_top(l, 12, 0);
    return l;
}

/* A row: a label on the left, then whatever is added to the returned row. */
static lv_obj_t *add_row(const char *label)
{
    lv_obj_t *row = lv_obj_create(w.content);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_set_style_pad_row(row, 8, 0);
    lv_obj_add_flag(row, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *l = lv_label_create(row);
    lv_label_set_text(l, label);
    lv_obj_set_width(l, LABEL_WIDTH);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
    return row;
}

static lv_obj_t *add_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user_data)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_height(b, 56);
    lv_obj_set_style_pad_hor(b, 18, 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    return b;
}

/* ---------- lyrics ---------- */

static void on_font_size(lv_event_t *e)
{
    uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
    if (id < sizeof(FONT_SIZES)) {
        s_edit.lyrics.font_size = FONT_SIZES[id];
        apply();
    }
}

static void on_scroll_step(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target(e)) * 10;
    lv_label_set_text_fmt(w.scroll_value, "%d%%", v);
    s_edit.lyrics.scroll_step_percent = (uint8_t)v;
    apply();
}

static void show_color(color_row_t *row)
{
    uint32_t value = *row->value & 0xFFFFFF;
    bool in_palette = false;
    for (size_t i = 0; i < PALETTE_LEN; i++) {
        bool on = PALETTE[i] == value;
        in_palette |= on;
        if (on) {
            lv_obj_add_state(row->swatches[i], LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(row->swatches[i], LV_STATE_CHECKED);
        }
    }
    // A colour typed into config.json that isn't in the palette gets its own swatch.
    lv_obj_t *custom = row->swatches[PALETTE_LEN];
    if (in_palette) {
        lv_obj_add_flag(custom, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_set_style_bg_color(custom, lv_color_hex(value), 0);
        lv_obj_add_state(custom, LV_STATE_CHECKED);
        lv_obj_clear_flag(custom, LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_swatch(lv_event_t *e)
{
    color_row_t *row = lv_event_get_user_data(e);
    lv_obj_t *sw = lv_event_get_target(e);
    for (size_t i = 0; i < PALETTE_LEN; i++) {
        if (row->swatches[i] == sw) {
            *row->value = PALETTE[i];
            show_color(row);
            apply();
            return;
        }
    }
}

static void add_color_row(color_row_t *row, const char *label, uint32_t *value)
{
    lv_obj_t *r = add_row(label);
    row->value = value;
    for (size_t i = 0; i <= PALETTE_LEN; i++) {
        lv_obj_t *s = lv_obj_create(r);
        lv_obj_remove_style_all(s);
        lv_obj_set_size(s, 42, 42);
        lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s, lv_color_hex(i < PALETTE_LEN ? PALETTE[i] : 0), 0);
        lv_obj_set_style_border_width(s, 1, 0);
        lv_obj_set_style_border_color(s, lv_color_hex(0x606060), 0);
        lv_obj_set_style_border_width(s, 4, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(s, lv_color_hex(ACCENT), LV_STATE_CHECKED);
        lv_obj_set_style_outline_width(s, 2, LV_STATE_CHECKED);
        lv_obj_set_style_outline_color(s, lv_color_black(), LV_STATE_CHECKED);
        lv_obj_set_style_outline_pad(s, -6, LV_STATE_CHECKED);
        lv_obj_add_flag(s, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
        if (i < PALETTE_LEN) {
            lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_ext_click_area(s, 4);
            lv_obj_add_event_cb(s, on_swatch, LV_EVENT_CLICKED, row);
        }
        row->swatches[i] = s;
    }
}

/* ---------- foot controller ---------- */

static void show_device_name(void)
{
    lv_label_set_text(w.device_name, s_edit.midi.device_name[0] ? s_edit.midi.device_name
                                                               : "Any Bluetooth MIDI device");
}

static const char *on_name_entered(const char *text)
{
    if (strlen(text) >= sizeof(s_edit.midi.device_name)) {
        return "That name is too long.";
    }
    snprintf(s_edit.midi.device_name, sizeof(s_edit.midi.device_name), "%s", text);
    show_device_name();
    apply();
    return NULL;
}

static void on_change_name(lv_event_t *e)
{
    (void)e;
    ui_prompt_text("The pedal's Bluetooth name (leave empty for any MIDI device):",
                   s_edit.midi.device_name, on_name_entered);
}

static void on_channel(lv_event_t *e)
{
    s_edit.midi.channel = (uint8_t)lv_dropdown_get_selected(lv_event_get_target(e));   // 0 = Any
    apply();
}

static void on_ignore_zero(lv_event_t *e)
{
    s_edit.midi.ignore_cc_value_0 = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    apply();
}

static void show_binding(int a)
{
    char text[24];
    binding_text(&s_edit.midi.actions[a], text, sizeof(text));
    lv_label_set_text(w.binding[a], text);
    bool learning = a == s_learning;
    lv_label_set_text(lv_obj_get_child(w.learn[a], 0), learning ? "Press the switch..." : "Learn");
    if (learning) {
        lv_obj_add_state(w.learn[a], LV_STATE_CHECKED);
    } else {
        lv_obj_clear_state(w.learn[a], LV_STATE_CHECKED);
    }
}

static void set_learning(int a)
{
    s_learning = a;
    for (int i = 0; i < APP_ACTION_COUNT; i++) {
        show_binding(i);
    }
}

static void on_learn(lv_event_t *e)
{
    int a = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_learning == a) {
        set_learning(-1);   // tapped again: cancel
        return;
    }
    set_learning(a);
    if (midi_ble_get_state() != MIDI_BLE_CONNECTED) {
        ui_toast("The pedal isn't connected yet");
    }
}

/* ---------- whole screen ---------- */

/* Show s_edit in every widget. */
static void show_all(void)
{
    for (size_t i = 0; i < sizeof(FONT_SIZES); i++) {
        if (FONT_SIZES[i] == s_edit.lyrics.font_size) {
            lv_btnmatrix_set_btn_ctrl(w.font_size, i, LV_BTNMATRIX_CTRL_CHECKED);
        } else {
            lv_btnmatrix_clear_btn_ctrl(w.font_size, i, LV_BTNMATRIX_CTRL_CHECKED);
        }
    }
    lv_slider_set_value(w.scroll_slider, s_edit.lyrics.scroll_step_percent / 10, LV_ANIM_OFF);
    lv_label_set_text_fmt(w.scroll_value, "%u%%", s_edit.lyrics.scroll_step_percent);
    for (int i = 0; i < 3; i++) {
        show_color(&w.colors[i]);
    }
    update_preview();

    show_device_name();
    lv_dropdown_set_selected(w.channel, s_edit.midi.channel);
    if (s_edit.midi.ignore_cc_value_0) {
        lv_obj_add_state(w.ignore_zero, LV_STATE_CHECKED);
    } else {
        lv_obj_clear_state(w.ignore_zero, LV_STATE_CHECKED);
    }
    for (int a = 0; a < APP_ACTION_COUNT; a++) {
        show_binding(a);
    }
    ui_settings_midi_state();
}

static void leave(void)
{
    lv_scr_load_anim(ui_Set_List_Picker, LV_SCR_LOAD_ANIM_MOVE_RIGHT, UI_SCREEN_ANIM_MS, 0, false);
}

static void on_back(lv_event_t *e)
{
    (void)e;
    leave();
}

static void on_screen(lv_event_t *e)
{
    switch (lv_event_get_code(e)) {
    case LV_EVENT_SCREEN_LOAD_START:
        ui_settings_refresh();
        lv_obj_scroll_to_y(w.content, 0, LV_ANIM_OFF);
        break;
    case LV_EVENT_SCREEN_UNLOAD_START:
        set_learning(-1);
        if (s_dirty) {
            s_dirty = false;
            ui_lyrics_refresh();   // chorus/comment colours are baked into the shown text
            esp_err_t err = config_save();
            if (err == ESP_OK) {
                ui_toast("Settings saved");
            } else if (err == ESP_ERR_INVALID_STATE) {
                ui_toast_long("Settings not saved: the SD card isn't available.\n"
                              "They apply until the device restarts.");
            } else {
                ui_toast_long("Couldn't save the settings to config.json");
            }
        }
        break;
    case LV_EVENT_GESTURE:
        if (lv_indev_get_gesture_dir(lv_indev_get_act()) == LV_DIR_RIGHT) {
            leave();
        }
        break;
    default:
        break;
    }
}

void ui_settings_open(void)
{
    lv_scr_load_anim(ui_Configuration, LV_SCR_LOAD_ANIM_MOVE_LEFT, UI_SCREEN_ANIM_MS, 0, false);
}

void ui_settings_refresh(void)
{
    s_edit = *config_get();
    s_dirty = false;
    show_all();
}

void ui_settings_midi_state(void)
{
    switch (midi_ble_get_state()) {
    case MIDI_BLE_CONNECTED:
        lv_label_set_text(w.status, "Connected");
        lv_obj_set_style_text_color(w.status, lv_palette_main(LV_PALETTE_GREEN), 0);
        break;
    case MIDI_BLE_SEARCHING:
    case MIDI_BLE_CONNECTING:
        lv_label_set_text(w.status, "Searching...");
        lv_obj_set_style_text_color(w.status, lv_color_hex(0xBDBDBD), 0);
        break;
    default:
        lv_label_set_text(w.status, "Bluetooth is off");
        lv_obj_set_style_text_color(w.status, lv_palette_main(LV_PALETTE_RED), 0);
        break;
    }
}

void ui_settings_midi_message(int packed)
{
    if (s_learning < 0) {
        return;
    }
    int a = s_learning;
    s_edit.midi.actions[a] = (midi_binding_t){ MIDI_MSG_TYPE(packed), MIDI_MSG_NUMBER(packed) };
    char text[96];
    binding_text(&s_edit.midi.actions[a], text, 24);
    uint8_t channel = MIDI_MSG_CHANNEL(packed);
    if (s_edit.midi.channel != 0 && s_edit.midi.channel != channel) {
        s_edit.midi.channel = channel;   // the pedal is on another channel: follow it
        lv_dropdown_set_selected(w.channel, channel);
        ui_toast("MIDI channel changed to match the pedal");
    }
    for (int i = 0; i < APP_ACTION_COUNT; i++) {
        if (i != a && memcmp(&s_edit.midi.actions[i], &s_edit.midi.actions[a], sizeof(midi_binding_t)) == 0) {
            size_t n = strlen(text);
            snprintf(text + n, sizeof(text) - n, " is also set for %s", ACTION_LABELS[i]);
            ui_toast(text);
            break;
        }
    }
    ESP_LOGI(TAG, "%s = %s", ACTION_LABELS[a], text);
    set_learning(-1);
    apply();
}

void ui_settings_init(void)
{
    lv_obj_t *scr = ui_Configuration;
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_pad_row(scr, 0, 0);
    lv_obj_add_event_cb(scr, on_screen, LV_EVENT_ALL, NULL);

    // Title bar: Back, title.
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LV_PCT(100), 72);
    lv_obj_set_style_pad_hor(bar, 12, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x202020), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *back = add_button(bar, LV_SYMBOL_LEFT "  Back", on_back, NULL);
    lv_obj_align(back, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *title = lv_label_create(bar);
    lv_label_set_text(title, "Settings");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_34, 0);
    lv_obj_center(title);

    // Scrolling content.
    w.content = lv_obj_create(scr);
    lv_obj_remove_style_all(w.content);
    lv_obj_set_width(w.content, LV_PCT(100));
    lv_obj_set_flex_grow(w.content, 1);
    lv_obj_set_flex_flow(w.content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(w.content, 16, 0);
    lv_obj_set_style_pad_row(w.content, 14, 0);
    lv_obj_set_scroll_dir(w.content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(w.content, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_flag(w.content, LV_OBJ_FLAG_GESTURE_BUBBLE);

    // ----- Lyrics
    add_section("Lyrics");
    lv_obj_t *r = add_row("Text size");
    w.font_size = lv_btnmatrix_create(r);
    lv_btnmatrix_set_map(w.font_size, FONT_MAP);
    lv_btnmatrix_set_btn_ctrl_all(w.font_size, LV_BTNMATRIX_CTRL_CHECKABLE);
    lv_btnmatrix_set_one_checked(w.font_size, true);
    lv_obj_set_size(w.font_size, 400, 64);
    lv_obj_set_style_text_font(w.font_size, &lv_font_montserrat_24, 0);
    lv_obj_add_flag(w.font_size, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(w.font_size, on_font_size, LV_EVENT_VALUE_CHANGED, NULL);

    r = add_row("Scroll step");
    w.scroll_slider = lv_slider_create(r);
    lv_slider_set_range(w.scroll_slider, 1, 10);
    lv_obj_set_width(w.scroll_slider, 320);
    lv_obj_set_style_pad_ver(r, 10, 0);   // room for the knob
    lv_obj_add_event_cb(w.scroll_slider, on_scroll_step, LV_EVENT_VALUE_CHANGED, NULL);
    w.scroll_value = lv_label_create(r);
    lv_obj_set_style_text_font(w.scroll_value, &lv_font_montserrat_24, 0);
    lv_obj_set_style_pad_left(w.scroll_value, 12, 0);

    add_color_row(&w.colors[0], "Text colour", &s_edit.lyrics.text_color);
    add_color_row(&w.colors[1], "Chorus colour", &s_edit.lyrics.chorus_color);
    add_color_row(&w.colors[2], "Comment colour", &s_edit.lyrics.comment_color);

    lv_obj_t *box = lv_obj_create(w.content);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(box, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(0x606060), 0);
    lv_obj_set_style_pad_all(box, 12, 0);
    lv_obj_add_flag(box, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    w.preview = lv_label_create(box);
    lv_label_set_recolor(w.preview, true);

    // ----- Foot controller
    add_section("Foot controller");
    r = add_row("Status");
    w.status = lv_label_create(r);
    lv_obj_set_style_text_font(w.status, &lv_font_montserrat_24, 0);

    r = add_row("Bluetooth name");
    w.device_name = lv_label_create(r);
    lv_obj_set_style_text_font(w.device_name, &lv_font_montserrat_24, 0);
    lv_obj_set_width(w.device_name, 290);
    lv_label_set_long_mode(w.device_name, LV_LABEL_LONG_DOT);
    add_button(r, "Change", on_change_name, NULL);

    r = add_row("MIDI channel");
    w.channel = lv_dropdown_create(r);
    lv_dropdown_set_options(w.channel, "Any\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16");
    lv_obj_set_width(w.channel, 160);
    lv_obj_set_style_text_font(w.channel, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_font(lv_dropdown_get_list(w.channel), &lv_font_montserrat_24, 0);
    lv_obj_add_event_cb(w.channel, on_channel, LV_EVENT_VALUE_CHANGED, NULL);

    r = add_row("Ignore CC value 0");
    w.ignore_zero = lv_switch_create(r);
    lv_obj_set_size(w.ignore_zero, 80, 42);
    lv_obj_add_event_cb(w.ignore_zero, on_ignore_zero, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_t *hint = lv_label_create(r);
    lv_label_set_text(hint, "Only for pedals that send 0 on release");
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x9E9E9E), 0);

    for (int a = 0; a < APP_ACTION_COUNT; a++) {
        r = add_row(ACTION_LABELS[a]);
        w.binding[a] = lv_label_create(r);
        lv_obj_set_width(w.binding[a], 160);
        lv_obj_set_style_text_font(w.binding[a], &lv_font_montserrat_24, 0);
        w.learn[a] = add_button(r, "Learn", on_learn, (void *)(intptr_t)a);
        lv_obj_set_style_bg_color(w.learn[a], lv_palette_main(LV_PALETTE_ORANGE), LV_STATE_CHECKED);
    }
    lv_obj_t *note = lv_label_create(w.content);
    lv_label_set_text(note, "Tap Learn, then press the pedal switch to use for that action.\n"
                            "Settings are saved to config.json on the SD card when you leave this screen.");
    lv_obj_set_style_text_font(note, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(note, lv_color_hex(0x9E9E9E), 0);

    ui_settings_refresh();
}
