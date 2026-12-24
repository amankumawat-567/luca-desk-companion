// The model, in flash. TensorFlow needs it aligned, which EMBED_FILES doesn't
// promise. WAKE_WORD_MODEL is set in main/CMakeLists.txt.
    .section .rodata.wake_word_model, "a"
    .balign 16
    .global wake_word_model
wake_word_model:
    .incbin WAKE_WORD_MODEL
