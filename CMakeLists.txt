cmake_minimum_required(VERSION 3.21)
project(GDPlus VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Geode Docker images expose the SDK location as GEODE_SDK in the environment.
if (NOT DEFINED GEODE_SDK AND DEFINED ENV{GEODE_SDK})
    set(GEODE_SDK "$ENV{GEODE_SDK}")
endif()

if (NOT DEFINED GEODE_SDK OR NOT EXISTS "${GEODE_SDK}/CMakeLists.txt")
    message(FATAL_ERROR "GEODE_SDK is not set to a valid Geode SDK directory.")
endif()

add_subdirectory(${GEODE_SDK} geode)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)

# The Geode iOS Docker SDK currently does not ship libwebsockets headers.
# These two editor modules directly include Geode's Cocos WebSocket wrapper,
# so omit them from iOS until the SDK image provides that dependency.
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    list(FILTER SOURCES EXCLUDE REGEX "/(CollabPopup|EditorSync)\\.cpp$")
endif()

add_library(${PROJECT_NAME} SHARED ${SOURCES})

# main.cpp still exposes the Collab entry point in the hub. Provide a clear
# iOS fallback because the WebSocket-based implementation is excluded above.
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    target_compile_definitions(${PROJECT_NAME} PRIVATE GDPLUS_IOS_NO_COLLAB=1 GDPLUS_IOS_UI=1)
endif()

setup_geode_mod(${PROJECT_NAME})
