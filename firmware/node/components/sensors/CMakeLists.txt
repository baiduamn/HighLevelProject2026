# 聚合组件：只负责按角色调用下面四个驱动组件
idf_component_register(
    SRCS "sensors.c"
    INCLUDE_DIRS "include"
    REQUIRES espnow_protocol
    PRIV_REQUIRES sensor_aht20 sensor_veml7700 sensor_pm25 sensor_power
)
