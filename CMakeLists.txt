cmake_minimum_required(VERSION 3.20)
project(distributed_object_storage VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(DOS_BUILD_TESTS "Build the test suite" ON)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
find_package(Threads REQUIRED)
include(Dependencies)

add_subdirectory(proto)
add_subdirectory(src)
add_subdirectory(tools)

if(DOS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
