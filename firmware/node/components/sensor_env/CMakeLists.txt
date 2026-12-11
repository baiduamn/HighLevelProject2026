idf_component_register(
    SRCS "sensor_env.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_i2c driver aht20 esp_veml7700 i2c_bus
)
