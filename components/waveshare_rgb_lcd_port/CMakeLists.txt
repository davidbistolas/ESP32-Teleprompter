# Waveshare's RGB LCD + GT911 touch + CH422G setup, copied from their 08_lvgl_v8_demo.
idf_component_register(
    SRCS "waveshare_rgb_lcd_port.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_lcd)
