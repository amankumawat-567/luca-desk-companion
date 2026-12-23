# Cheeko Gotchi — animated face demo (ESP-IDF)
# Target board: Cheeko Gotchi v1.2 (ESP32-S3 + JD9853 2.01" 240x296 LCD)
#
# Ports examples/animated_face/src/app.cc onto real hardware: the SDK app
# runtime isn't wired to the display driver yet (see firmware/cheekoai_base),
# so this reuses the proven board bring-up from firmware/hardware_test and
# reimplements the same DrawFace()/OnTick()/OnTouch() logic directly against
# esp_lcd + LVGL.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(cheeko_gotchi_animated_face)
