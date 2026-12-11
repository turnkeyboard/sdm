# SPDX-License-Identifier: GPL-3.0-or-later
#
# SDM - Serial Debug Monitor
# Cross platform SWDM master: ELF/DWARF symbol browser and cyclic variable monitor.

cmake_minimum_required(VERSION 3.24)

project(sdm
  VERSION 1.1.0 # x-release-please-version (set by the release PR, see release-please-config.json)
  DESCRIPTION "Serial Debug Monitor - SWDM master"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(SDM_BUILD_TESTS "Build the unit tests" ON)

# --- Qt ----------------------------------------------------------------------
# By default the official prebuilt Qt is downloaded into SDM_DEPS_CACHE on the first configure.
# Set SDM_QT_DIR to the prefix of an installed Qt 6 (e.g. C:/Qt/6.12.1/msvc2022_64) to skip the download.
set(SDM_QT_VERSION "6.12.1" CACHE STRING "Qt version to download")
set(SDM_QT_DIR "" CACHE PATH "Prefix of an installed Qt 6, empty = download Qt")
if(DEFINED ENV{SDM_DEPS_CACHE})
  set(_sdm_cache_default "$ENV{SDM_DEPS_CACHE}")
else()
  set(_sdm_cache_default "${CMAKE_CURRENT_SOURCE_DIR}/.deps")
endif()
set(SDM_DEPS_CACHE "${_sdm_cache_default}" CACHE PATH "Download cache for third-party binaries (Qt)")

if(SDM_QT_DIR STREQUAL "")
  include(FetchQt)
  sdm_fetch_qt(VERSION ${SDM_QT_VERSION} MODULES qtserialport qtserialbus CACHE_DIR "${SDM_DEPS_CACHE}" RESULT_VAR _sdm_qt_prefix)
  set(SDM_QT_PREFIX "${_sdm_qt_prefix}")
else()
  set(SDM_QT_PREFIX "${SDM_QT_DIR}")
endif()
list(PREPEND CMAKE_PREFIX_PATH "${SDM_QT_PREFIX}")

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets SerialPort SerialBus)
qt_standard_project_setup()
message(STATUS "SDM: using Qt ${Qt6_VERSION} from ${SDM_QT_PREFIX}")

# --- warnings for our own code ------------------------------------------------
function(sdm_set_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

add_subdirectory(src)

if(SDM_BUILD_TESTS)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  enable_testing()
  add_subdirectory(tests)
endif()
