# Cheeko Gotchi — screen grid / orientation reference (ESP-IDF)
# Target board: Cheeko Gotchi v1.2 (ESP32-S3 + JD9853 2.01" 240x296 LCD)
#
# Draws a labeled grid + corner/edge markers in the panel's native (no
# rotation) orientation, so we have ground truth for how pixel (0,0) sits
# on the physical device before touching rotation again.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(cheeko_gotchi_screen_grid)
