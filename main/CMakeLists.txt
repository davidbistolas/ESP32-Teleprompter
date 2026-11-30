idf_component_register(
    SRCS
        "main.c"
        "boot_guard.c"
        "midi_ble.c"
        "app_events.c"
        "board_io.c"
        "config.c"
        "song.c"
        "song_library.c"
        "storage.c"
        "setlist.c"
        "ui_file_manager.c"
        "ui_glue.c"
        "ui_lyrics.c"
        "ui_picker.c"
        "ui_set_list.c"
        "ui_settings.c"
        "ui_widgets.c"
    INCLUDE_DIRS "."
    REQUIRES
        ui
        waveshare_rgb_lcd_port
        driver
        esp_driver_spi
        esp_driver_sdspi
        sdmmc
        fatfs
        json
        bt
        nvs_flash)

# LVGL's own sources trip -Wformat on this toolchain (carried over from Waveshare's demo).
idf_build_get_property(build_components BUILD_COMPONENTS)
if("lvgl" IN_LIST build_components)
    idf_component_get_property(lvgl_lib lvgl COMPONENT_LIB)
elseif("lvgl__lvgl" IN_LIST build_components)
    idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
endif()
if(lvgl_lib)
    target_compile_options(${lvgl_lib} PRIVATE -Wno-format)
endif()
