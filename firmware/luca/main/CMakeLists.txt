# Includes are written from this folder: #include "face/dice.h".
# Every .c and .cc file below it is built; after adding one, run: idf.py reconfigure
file(GLOB_RECURSE SOURCES "${CMAKE_CURRENT_LIST_DIR}/*.c" "${CMAKE_CURRENT_LIST_DIR}/*.cc")

# The phrase Luca wakes to, and how sure it has to be. The model comes from
# wakeword/ and, unlike the code, is for non-commercial use only.
set(WAKE_WORD_MODEL "${CMAKE_CURRENT_LIST_DIR}/voice/hey_luca.tflite")
set(WAKE_WORD "WAKE_WORD_PHRASE=\"Hey Luca\"" WAKE_WORD_CUTOFF=0.90f)
set(MODEL_SOURCE "${CMAKE_CURRENT_LIST_DIR}/voice/wake_word_model.S")

idf_component_register(
    SRCS ${SOURCES} ${MODEL_SOURCE}
    INCLUDE_DIRS "."
    REQUIRES driver esp_lcd esp_timer esp_lcd_jd9853 esp_lvgl_port lvgl nvs_flash esp_wifi esp_netif esp_event esp_http_server lwip esp-tflite-micro esp-micro-speech-features
    EMBED_TXTFILES "time/setup.html"
)

set_source_files_properties(${MODEL_SOURCE} PROPERTIES
    COMPILE_DEFINITIONS "WAKE_WORD_MODEL=\"${WAKE_WORD_MODEL}\""
    OBJECT_DEPENDS "${WAKE_WORD_MODEL}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${WAKE_WORD})

# idf.py -DLUCA_SELFTEST=1 build — runs a script instead of waiting for
# touches (2: only its timer part); see app/selftest.c.
if(LUCA_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LUCA_SELFTEST=${LUCA_SELFTEST})
endif()

# idf.py -DLUCA_SLEEP_AFTER_MS=10000 build — falls asleep sooner, to look at it.
if(LUCA_SLEEP_AFTER_MS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLEEP_AFTER_MS=${LUCA_SLEEP_AFTER_MS}u)
endif()
