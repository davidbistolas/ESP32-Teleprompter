#include "ui_widgets.h"

#include <stdlib.h>
#include <string.h>

#define ROW_FONT     (&lv_font_montserrat_24)
#define DETAIL_FONT  (&lv_font_montserrat_20)
#define TOAST_MS     2500

/* Child order inside a row. */
enum { ROW_TITLE, ROW_DETAIL, ROW_MARK };

static lv_style_t s_row;
static lv_style_t s_row_pressed;
static lv_style_t s_row_checked;
static lv_style_t s_row_remove;

static lv_obj_t *s_toast;
static lv_obj_t *s_dialog;        // prompt background or message box, whichever is open

/* ---------- lists ---------- */

void ui_widgets_init(void)
{
    lv_style_init(&s_row);
    lv_style_set_bg_color(&s_row, lv_color_hex(0x1C1C1C));
    lv_style_set_bg_opa(&s_row, LV_OPA_COVER);
    lv_style_set_radius(&s_row, 6);
    lv_style_set_border_width(&s_row, 0);
    lv_style_set_pad_hor(&s_row, 16);
    lv_style_set_pad_ver(&s_row, 14);
    lv_style_set_pad_column(&s_row, 12);
    lv_style_set_text_color(&s_row, lv_color_white());
    lv_style_set_text_font(&s_row, ROW_FONT);

    lv_style_init(&s_row_pressed);
    lv_style_set_bg_color(&s_row_pressed, lv_color_hex(0x3A3A3A));

    lv_style_init(&s_row_checked);
    lv_style_set_bg_color(&s_row_checked, lv_color_hex(0x1F4E8C));

    lv_style_init(&s_row_remove);
    lv_style_set_bg_color(&s_row_remove, lv_color_hex(0x5C1A1A));
}

void ui_list_panel_init(lv_obj_t *panel)
{
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_pad_row(panel, 6, 0);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_clean(panel);
}

lv_coord_t ui_list_clear(lv_obj_t *panel)
{
    lv_coord_t y = lv_obj_get_scroll_y(panel);
    lv_obj_clean(panel);
    return y;
}

void ui_list_restore_scroll(lv_obj_t *panel, lv_coord_t y)
{
    lv_obj_update_layout(panel);
    lv_coord_t max = y + lv_obj_get_scroll_bottom(panel);   // don't scroll past the end
    lv_obj_scroll_to_y(panel, LV_MIN(y, LV_MAX(max, 0)), LV_ANIM_OFF);
}

void ui_list_add_note(lv_obj_t *panel, const char *text)
{
    lv_obj_t *label = lv_label_create(panel);
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_pad_top(label, 40, 0);
    lv_obj_set_style_text_font(label, ROW_FONT, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0x9E9E9E), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, text);
}

lv_obj_t *ui_list_add_row(lv_obj_t *panel, const char *title, const char *detail,
                          lv_event_cb_t cb, void *user_data)
{
    lv_obj_t *row = lv_obj_create(panel);
    lv_obj_remove_style_all(row);
    lv_obj_add_style(row, &s_row, 0);
    lv_obj_add_style(row, &s_row_pressed, LV_STATE_PRESSED);
    lv_obj_add_style(row, &s_row_checked, LV_STATE_CHECKED);
    lv_obj_add_style(row, &s_row_remove, LV_STATE_USER_1);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);

    lv_obj_t *t = lv_label_create(row);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(t, 1);
    lv_label_set_text(t, title);

    lv_obj_t *d = lv_label_create(row);
    lv_label_set_long_mode(d, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(d, LV_PCT(40), 0);
    lv_obj_set_style_text_font(d, DETAIL_FONT, 0);
    lv_obj_set_style_text_color(d, lv_color_hex(0x9E9E9E), 0);
    lv_label_set_text(d, detail ? detail : "");

    lv_obj_t *m = lv_label_create(row);
    lv_obj_set_style_text_color(m, lv_palette_main(LV_PALETTE_GREEN), 0);
    lv_label_set_text(m, LV_SYMBOL_OK);
    lv_obj_add_flag(m, LV_OBJ_FLAG_HIDDEN);

    if (cb) {
        lv_obj_add_event_cb(row, cb, LV_EVENT_ALL, user_data);
    }
    return row;
}

void ui_row_set_mark(lv_obj_t *row, bool shown)
{
    lv_obj_t *m = lv_obj_get_child(row, ROW_MARK);
    if (shown) {
        lv_obj_clear_flag(m, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(m, LV_OBJ_FLAG_HIDDEN);
    }
}

void ui_row_set_detail_warning(lv_obj_t *row)
{
    lv_obj_set_style_text_color(lv_obj_get_child(row, ROW_DETAIL), lv_palette_lighten(LV_PALETTE_RED, 1), 0);
}

void ui_row_set_header(lv_obj_t *row)
{
    // No background normally, but keep the pressed/selected/remove looks (they only set a colour).
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_USER_1);
    lv_obj_t *t = lv_obj_get_child(row, ROW_TITLE);
    lv_obj_set_style_text_color(t, lv_color_hex(0xFFB74D), 0);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
}

void ui_list_set_state_all(lv_obj_t *panel, lv_state_t state, bool on)
{
    uint32_t n = lv_obj_get_child_cnt(panel);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *row = lv_obj_get_child(panel, i);
        if (on) {
            lv_obj_add_state(row, state);
        } else {
            lv_obj_clear_state(row, state);
        }
    }
}

/* ---------- toast ---------- */

static void on_toast_deleted(lv_event_t *e)
{
    if (lv_event_get_target(e) == s_toast) {
        s_toast = NULL;
    }
}

static void show_toast(const char *text, uint32_t ms);

void ui_toast(const char *text)
{
    show_toast(text, TOAST_MS);
}

void ui_toast_long(const char *text)
{
    show_toast(text, 8000);
}

static void show_toast(const char *text, uint32_t ms)
{
    if (s_toast) {
        lv_obj_del(s_toast);
    }
    s_toast = lv_label_create(lv_layer_top());
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x303030), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_toast, lv_color_white(), 0);
    lv_obj_set_style_text_font(s_toast, ROW_FONT, 0);
    lv_obj_set_style_pad_hor(s_toast, 20, 0);
    lv_obj_set_style_pad_ver(s_toast, 12, 0);
    lv_obj_set_style_radius(s_toast, 8, 0);
    lv_obj_set_style_max_width(s_toast, LV_PCT(90), 0);
    lv_label_set_text(s_toast, text);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -90);   // above the button bar
    lv_obj_add_event_cb(s_toast, on_toast_deleted, LV_EVENT_DELETE, NULL);
    lv_obj_del_delayed(s_toast, ms);
}

/* ---------- dialogs ---------- */

static void on_dialog_deleted(lv_event_t *e)
{
    if (lv_event_get_target(e) == s_dialog) {
        s_dialog = NULL;
    }
    free(lv_event_get_user_data(e));   // the confirm box's copied ctx (NULL for the prompt)
}

void ui_dialogs_close(void)
{
    // Often called from the dialog's own event handlers, so delete it once they've returned.
    if (s_dialog) {
        lv_obj_del_async(s_dialog);   // deletes its children too
        s_dialog = NULL;
    }
}

/* The prompt: a dark full-screen background holding a text box, buttons and a keyboard. */
typedef struct {
    lv_obj_t *textarea;
    lv_obj_t *error;
    ui_prompt_done_cb_t done;
} prompt_t;

static prompt_t s_prompt;

static void prompt_submit(void)
{
    const char *err = s_prompt.done(lv_textarea_get_text(s_prompt.textarea));
    if (err == NULL) {
        ui_dialogs_close();
    } else {
        lv_label_set_text(s_prompt.error, err);
    }
}

static void on_prompt_keyboard(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) {
        prompt_submit();
    } else if (code == LV_EVENT_CANCEL) {
        ui_dialogs_close();
    }
}

static void on_prompt_button(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }
    if (lv_event_get_user_data(e)) {
        prompt_submit();
    } else {
        ui_dialogs_close();
    }
}

static lv_obj_t *dialog_button(lv_obj_t *parent, const char *text, bool ok)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_height(btn, 56);
    lv_obj_set_style_min_width(btn, 140, 0);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_add_event_cb(btn, on_prompt_button, LV_EVENT_CLICKED, ok ? (void *)1 : NULL);
    if (!ok) {
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x444444), 0);
    }
    return btn;
}

void ui_prompt_text(const char *title, const char *initial, ui_prompt_done_cb_t done)
{
    ui_dialogs_close();
    s_prompt.done = done;

    lv_obj_t *bg = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(bg);
    lv_obj_set_size(bg, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(bg, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(bg, ROW_FONT, 0);
    lv_obj_add_flag(bg, LV_OBJ_FLAG_CLICKABLE);   // swallow touches
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(bg, on_dialog_deleted, LV_EVENT_DELETE, NULL);
    s_dialog = bg;

    lv_obj_t *heading = lv_label_create(bg);
    lv_obj_set_style_text_color(heading, lv_color_white(), 0);
    lv_label_set_text(heading, title);
    lv_obj_set_pos(heading, 20, 16);

    lv_obj_t *ta = lv_textarea_create(bg);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_text(ta, initial ? initial : "");
    lv_obj_set_width(ta, 460);
    lv_obj_set_pos(ta, 20, 56);
    lv_obj_add_state(ta, LV_STATE_FOCUSED);   // show the cursor
    s_prompt.textarea = ta;

    lv_obj_t *cancel = dialog_button(bg, "Cancel", false);
    lv_obj_set_pos(cancel, 500, 56);
    lv_obj_t *ok = dialog_button(bg, "OK", true);
    lv_obj_set_pos(ok, 650, 56);
    lv_obj_set_style_min_width(cancel, 130, 0);
    lv_obj_set_style_min_width(ok, 130, 0);

    lv_obj_t *error = lv_label_create(bg);
    lv_obj_set_style_text_color(error, lv_palette_lighten(LV_PALETTE_RED, 1), 0);
    lv_obj_set_style_text_font(error, DETAIL_FONT, 0);
    lv_label_set_text(error, "");
    lv_obj_set_pos(error, 20, 124);
    s_prompt.error = error;

    lv_obj_t *kb = lv_keyboard_create(bg);
    lv_obj_set_size(kb, LV_PCT(100), 300);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(kb, ROW_FONT, LV_PART_ITEMS);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, on_prompt_keyboard, LV_EVENT_ALL, NULL);
}

static void on_confirm(lv_event_t *e)
{
    lv_obj_t *mbox = lv_event_get_current_target(e);
    uint16_t btn = lv_msgbox_get_active_btn(mbox);
    ui_confirm_cb_t yes = (ui_confirm_cb_t)lv_obj_get_user_data(mbox);
    const char *ctx = lv_event_get_user_data(e);
    if (btn == 0 && yes) {
        yes(ctx);   // before closing: closing frees ctx
    }
    ui_dialogs_close();
}

void ui_confirm(const char *text, const char *yes_label, ui_confirm_cb_t yes, const char *ctx)
{
    ui_dialogs_close();
    static const char *buttons[3] = { NULL, "Cancel", "" };
    buttons[0] = yes_label;   // msgbox keeps the pointer; yes_label must be a literal

    lv_obj_t *mbox = lv_msgbox_create(NULL, NULL, text, buttons, false);
    lv_obj_set_width(mbox, 560);
    lv_obj_set_style_text_font(mbox, ROW_FONT, 0);
    lv_obj_t *btns = lv_msgbox_get_btns(mbox);
    lv_obj_set_height(btns, 64);
    lv_obj_set_style_text_font(btns, ROW_FONT, LV_PART_ITEMS);
    lv_obj_center(mbox);

    char *copy = ctx ? strdup(ctx) : NULL;
    lv_obj_set_user_data(mbox, (void *)yes);
    lv_obj_add_event_cb(mbox, on_confirm, LV_EVENT_VALUE_CHANGED, copy);

    // lv_msgbox_create(NULL, ...) puts the box on a modal background on lv_layer_top();
    // that background is what has to be deleted to close it.
    s_dialog = lv_obj_get_parent(mbox);
    lv_obj_add_event_cb(s_dialog, on_dialog_deleted, LV_EVENT_DELETE, copy);
}
