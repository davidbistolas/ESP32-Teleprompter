#pragma once

/*
 * Widgets the hand-written UI builds at runtime: list rows for the Picker,
 * Set List and File Manager panels, a name prompt with an on-screen keyboard,
 * a confirmation box and short pop-up messages. LVGL task only.
 */

#include <stdbool.h>
#include "lvgl.h"

/* Call once, before any of the others. */
void ui_widgets_init(void);

/* Get a SquareLine list panel ready for rows: vertical scrolling only (so
 * swipe-right still works as a gesture), and no rows. */
void ui_list_panel_init(lv_obj_t *panel);

/* Delete every row. Returns the scroll position so it can be restored. */
lv_coord_t ui_list_clear(lv_obj_t *panel);
void ui_list_restore_scroll(lv_obj_t *panel, lv_coord_t y);

/* Grey centred text in an empty list ("No set lists yet..."). */
void ui_list_add_note(lv_obj_t *panel, const char *text);

/*
 * A row: title on the left, optional detail (artist, "missing") on the right,
 * and a check mark that starts hidden. Its events go to cb with user_data.
 * Rows use these states:
 *   LV_STATE_CHECKED  selected (Set List sort mode)
 *   LV_STATE_USER_1   "tap to remove" mode (red)
 */
lv_obj_t *ui_list_add_row(lv_obj_t *panel, const char *title, const char *detail,
                          lv_event_cb_t cb, void *user_data);
void ui_row_set_mark(lv_obj_t *row, bool shown);
void ui_row_set_detail_warning(lv_obj_t *row);    // detail text in red
void ui_row_set_header(lv_obj_t *row);            // set list section header: no background, centred amber text
void ui_list_set_state_all(lv_obj_t *panel, lv_state_t state, bool on);

/* A short message near the bottom of the screen that goes away by itself. */
void ui_toast(const char *text);
void ui_toast_long(const char *text);   // for warnings worth reading (8 s)

/*
 * Ask for a name with the on-screen keyboard. done() gets the text when OK is
 * pressed and returns NULL to close the prompt, or an error message to show
 * (the prompt stays open). Cancel closes it without calling done().
 */
typedef const char *(*ui_prompt_done_cb_t)(const char *text);
void ui_prompt_text(const char *title, const char *initial, ui_prompt_done_cb_t done);

/* "Are you sure?" box. yes() is called with ctx if the first button is pressed.
 * ctx is a string that is copied, so it may be temporary. */
typedef void (*ui_confirm_cb_t)(const char *ctx);
void ui_confirm(const char *text, const char *yes_label, ui_confirm_cb_t yes, const char *ctx);

/* Close an open prompt or confirmation box (e.g. when the computer takes the card). */
void ui_dialogs_close(void);
