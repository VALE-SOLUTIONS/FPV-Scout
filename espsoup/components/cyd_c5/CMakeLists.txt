# Voice alert clips (tools/voice) for boards with a speaker codec.
set(cyd_voice)
if(CONFIG_CYD_C5_BOARD_WAVESHARE_TOUCH169)
    set(cyd_voice "voice/voice.bin")
endif()
idf_component_register(SRCS "cyd_c5.c" "cyd_font_smooth.c" "cyd_indicator.c" "cyd_wallpaper.c" "cyd_audio.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    EMBED_FILES ${cyd_voice}
    REQUIRES esp_driver_spi esp_driver_gpio
    PRIV_REQUIRES nvs_flash esp_driver_rmt esp_driver_ledc esp_timer esp_driver_sdspi fatfs esp_psram esp_driver_i2c
                  esp_driver_i2s)
