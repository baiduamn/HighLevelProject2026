idf_component_register(
    SRCS "sensor_veml7700.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_i2c driver esp_veml7700 i2c_bus
)
