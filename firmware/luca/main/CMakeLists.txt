# Includes are written from this folder: #include "face/dice.h".
# Every .c and .cc file below it is built; after adding one, run: idf.py reconfigure
file(GLOB_RECURSE SOURCES "${CMAKE_CURRENT_LIST_DIR}/*.c" "${CMAKE_CURRENT_LIST_DIR}/*.cc")

# The phrase Luca wakes to, and how sure it has to be. The model comes from
# wakeword/ and, unlike the code, is for non-commercial use only.
set(WAKE_WORD_MODEL "${CMAKE_CURRENT_LIST_DIR}/voice/hey_luca.tflite")
set(WAKE_WORD "WAKE_WORD_PHRASE=\"Hey Luca\"" WAKE_WORD_CUTOFF=0.90f)
set(MODEL_SOURCE "${CMAKE_CURRENT_LIST_DIR}/voice/wake_word_model.S")

# See LUCA_SELFTEST=11 below: what it says to itself.
if(LUCA_HELPER_URL)
    set(SPOKEN "${LUCA_SPOKEN}")
endif()

idf_component_register(
    SRCS ${SOURCES} ${MODEL_SOURCE}
    INCLUDE_DIRS "."
    REQUIRES driver esp_driver_usb_serial_jtag esp_adc esp_lcd esp_timer esp_lcd_jd9853 esp_lvgl_port lvgl nvs_flash esp_wifi esp_netif esp_event json mbedtls esp_app_format esp_websocket_client esp_http_client esp-tls esp_http_server lwip esp-tflite-micro esp-micro-speech-features esp_player esp_audio_render gmf_audio gmf_core media_lib_sal esp-sr
    EMBED_TXTFILES "time/setup.html"
    EMBED_FILES "time/places.bin" ${SPOKEN}
)

set_source_files_properties(${MODEL_SOURCE} PROPERTIES
    COMPILE_DEFINITIONS "WAKE_WORD_MODEL=\"${WAKE_WORD_MODEL}\""
    OBJECT_DEPENDS "${WAKE_WORD_MODEL}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${WAKE_WORD})

# LVGL's objects don't need fast memory; the wake word and Wi-Fi do.
idf_component_get_property(LVGL_LIB lvgl__lvgl COMPONENT_LIB)
target_compile_definitions(${LVGL_LIB} PRIVATE "LV_ATTRIBUTE_LARGE_RAM_ARRAY=__attribute__((section(\".ext_ram.bss.lvgl\")))")

# idf.py -DLUCA_SELFTEST=1 build — runs a script instead of waiting for
# touches (2: only its timer part); see app/selftest.c.
if(LUCA_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LUCA_SELFTEST=${LUCA_SELFTEST})
endif()

# idf.py -DLUCA_SELFTEST=7 -DLUCA_SOAK_URL=http://... build — everything at
# once. The folder at that address holds lc.aac, he.aac, a.mp3 and he.m4a.
if(LUCA_SOAK_URL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LUCA_SOAK_URL="${LUCA_SOAK_URL}")
endif()

# idf.py -DLUCA_HELPER_URL=my-helper.onrender.com -DLUCA_HELPER_TOKEN=... build
# flash — tells Luca where its helper is, and saves it there. Later builds can
# leave both out (-DLUCA_HELPER_URL=). The token ends up inside that build, so
# don't give it to anybody.
#
# idf.py -DLUCA_SELFTEST=11 -DLUCA_HELPER_URL=192.168.1.20:8010
# -DLUCA_HELPER_TOKEN=... -DLUCA_SPOKEN=/path/to/spoken.pcm build — saves the
# helper without a phone, and talks to it with that sound instead of the
# microphones: for each sentence its length in samples (32 bit), then 16 kHz. The token ends up inside that build, so use a folder of its own for it.
if(LUCA_HELPER_URL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LUCA_HELPER_URL="${LUCA_HELPER_URL}" LUCA_HELPER_TOKEN="${LUCA_HELPER_TOKEN}")
endif()

# idf.py -DLUCA_SLEEP_AFTER_MS=10000 build — falls asleep sooner, to look at it.
if(LUCA_SLEEP_AFTER_MS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLEEP_AFTER_MS=${LUCA_SLEEP_AFTER_MS}u)
endif()
