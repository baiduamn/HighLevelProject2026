idf_component_register(
    SRCS "sensor_aht20.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_i2c driver aht20 i2c_bus
)
