idf_component_register(
    SRCS "sensor_power.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES freertos esp_driver_gpio esp_timer
)
