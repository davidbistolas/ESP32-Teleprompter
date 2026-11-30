# Teleprompter firmware (ESP-IDF 5.5.x). Based on Waveshare's 08_lvgl_v8_demo.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
add_compile_options("-Wno-attributes")
project(teleprompter)
