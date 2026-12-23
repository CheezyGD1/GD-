cmake_minimum_required(VERSION 3.21)
project(GDPlus VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Geode Docker images expose the SDK location as GEODE_SDK in the environment.
# Promote it to a CMake variable before adding the SDK project.
if (NOT DEFINED GEODE_SDK AND DEFINED ENV{GEODE_SDK})
    set(GEODE_SDK "$ENV{GEODE_SDK}")
endif()

if (NOT DEFINED GEODE_SDK OR NOT EXISTS "${GEODE_SDK}/CMakeLists.txt")
    message(FATAL_ERROR "GEODE_SDK is not set to a valid Geode SDK directory.")
endif()

add_subdirectory(${GEODE_SDK} geode)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})
setup_geode_mod(${PROJECT_NAME})
