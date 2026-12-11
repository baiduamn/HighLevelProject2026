cmake_minimum_required(VERSION 3.16)

# 共享组件目录（espnow_protocol: 帧定义；espnow_link: 从机侧链路）
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../components")

# 主机使用自己的 main/comm/espnow_link.c（带 peer 管理），
# 排除共享的 espnow_link 组件，避免同名符号冲突。
set(EXCLUDE_COMPONENTS espnow_link)

include("${CMAKE_CURRENT_LIST_DIR}/../cmake/idf_version_check.cmake")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(hub)
