# Cheeko Gotchi — Luca (ESP-IDF)
# Target board: Cheeko Gotchi v1.2 (ESP32-S3 + JD9853 2.01" 240x296 LCD)
#
# Luca is a pair of animated eyes that drifts between moods, reacts to touch
# and shake, and stays silent until interacted with — see the product
# requirements doc for the full spec. Forked from firmware/animated_face_demo,
# which proved out this board's display/touch/audio bring-up: the SDK app
# runtime (firmware/cheekoai_base) doesn't drive the display yet, so this
# still talks to the board directly via esp_lcd + LVGL.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(cheeko_gotchi_luca)
