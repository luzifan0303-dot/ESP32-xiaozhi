idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES bsp_led bsp_i2c bsp_xl9555 bsp_audio
)
