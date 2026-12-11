idf_component_register(
    SRCS "sensor_pm25.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_uart
)
