SET(SOURCES screens/ui_Set_List_Picker.c
    screens/ui_Set_List.c
    screens/ui_Song_Lyrics.c
    screens/ui_File_Manager.c
    screens/ui_Configuration.c
    ui.c
    components/ui_comp_hook.c
    ui_helpers.c
    ui_events.c
    images/ui_img_add_up_png.c
    images/ui_img_add_down_png.c
    images/ui_img_delete_up_png.c
    images/ui_img_delete_down_png.c
    images/ui_img_gear_up_png.c
    images/ui_img_gear_down_png.c
    images/ui_img_return_up_png.c
    images/ui_img_return_down_png.c
    images/ui_img_save_up_png.c
    images/ui_img_save_down_png.c
    images/ui_img_sort_up_png.c
    images/ui_img_sort_down_png.c
    images/ui_img_scrollup_up_png.c
    images/ui_img_scrollup_down_png.c
    images/ui_img_scrolldown_up_png.c
    images/ui_img_scrolldown_down_png.c
    images/ui_img_back_up_png.c
    images/ui_img_back_down_png.c
    images/ui_img_next_up_png.c
    images/ui_img_next_down_png.c)

add_library(ui ${SOURCES})
