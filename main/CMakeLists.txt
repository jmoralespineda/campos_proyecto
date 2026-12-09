idf_component_register(
    SRCS "main.c" "oled_ssd1306.c" "modelo_capacitancia.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_driver_pcnt esp_driver_ledc esp_driver_gpio esp_timer
)
