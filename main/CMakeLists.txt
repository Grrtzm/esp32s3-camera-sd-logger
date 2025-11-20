idf_component_register(SRCS take_picture.c
    PRIV_INCLUDE_DIRS .
    PRIV_REQUIRES nvs_flash esp_psram fatfs sdmmc driver)

# idf_component_register(
#     SRCS "take_picture.c"
#     INCLUDE_DIRS .
#     REQUIRES esp32-camera led_strip esp_timer fatfs sdmmc driver
# )
