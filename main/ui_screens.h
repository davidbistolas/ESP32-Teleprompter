#pragma once

/*
 * The hand-written side of each SquareLine screen. Each *_init() adds event
 * handlers to the generated widgets (the generated ones only call empty stubs
 * in ui_events.c, which stay empty). LVGL task only.
 */

#include <stddef.h>
#include "config.h"

#define UI_SCREEN_ANIM_MS 500   // same as SquareLine's screen changes

/* Set_List_Picker (startup screen): the saved set lists. */
void ui_picker_init(void);
void ui_picker_refresh(void);

/* Set_List: the songs in the open set list. */
void ui_set_list_init(void);
void ui_set_list_refresh(void);
void ui_set_list_open_screen(void);   // fill it and slide it in

/* File_Manager: every song in the library; tap to add to / remove from the set. */
void ui_file_manager_init(void);
void ui_file_manager_rebuild(void);   // after the library changes

/* Song_Lyrics: one song of the open set list. */
void ui_lyrics_init(void);
void ui_lyrics_show(size_t set_index);
void ui_lyrics_refresh(void);         // reload the current song (e.g. after USB)
void ui_lyrics_apply_config(void);    // font and text colour from config_get()
void ui_lyrics_action(app_action_t action);   // a foot switch: same as the on-screen buttons

void ui_settings_init(void);
void ui_settings_open(void);                  // slide to the Configuration screen
void ui_settings_refresh(void);               // show config_get() (e.g. after the card was reread)
void ui_settings_midi_state(void);            // connection status changed
void ui_settings_midi_message(int packed);    // MIDI_MSG_PACK(): used by "Learn"
