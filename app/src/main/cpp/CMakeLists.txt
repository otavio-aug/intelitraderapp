cmake_minimum_required(VERSION 3.22.1)

project("intelitraderapp")

# ---------- hiredis (static lib) ----------
add_library(
        hiredis
        STATIC
        libs/hiredis/alloc.c
        libs/hiredis/net.c
        libs/hiredis/hiredis.c
        libs/hiredis/sds.c
        libs/hiredis/read.c
        libs/hiredis/async.c
)

target_include_directories(
        hiredis
        PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/libs/hiredis"
)

# ---------- sqlite3 (static lib) ----------
add_library(
        sqlite
        STATIC
        libs/sqlite3.c
)

target_include_directories(
        sqlite
        PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/libs"
)

# ---------- shared lib usada pelo app Android ----------
# add_library(
#         ${CMAKE_PROJECT_NAME}
#         SHARED
#         dbmanager.cpp
#         zap-agent.cpp
#         redisclient.cpp
#         androidcontroller.cpp
# )

# target_link_libraries(
#         ${CMAKE_PROJECT_NAME}
#         PRIVATE
#         android
#         log
#         sqlite
#         hiredis
# )

# ---------- executável standalone zap-agent (monitor/contact inserter) ----------
add_executable(
        zap-agent
        zap-agent.cpp
        androidcontroller.cpp
        dbmanager.cpp
        redisclient.cpp
)

target_link_libraries(
        zap-agent
        PRIVATE
        sqlite
        hiredis
)

set_target_properties(
        zap-agent
        PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY
        "${CMAKE_CURRENT_LIST_DIR}/../../../build/${CMAKE_BUILD_TYPE}/${ANDROID_ABI}"
)
