idf_component_register(
    SRCS "bsp_audio.c"
    INCLUDE_DIRS "include"
    REQUIRES bsp_i2c bsp_xl9555 esp_driver_i2s
)
