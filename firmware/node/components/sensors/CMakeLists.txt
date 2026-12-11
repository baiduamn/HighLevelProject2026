# 聚合组件：只负责按角色调用下面三个驱动组件
idf_component_register(
    SRCS "sensors.c"
    INCLUDE_DIRS "include"
    REQUIRES espnow_protocol
    PRIV_REQUIRES sensor_env sensor_pm25 sensor_power
)
