# SPDX-License-Identifier: GPL-3.0-or-later
# Build wrapper for the vendored libdwarf (LGPL-2.1, see COPYING / LIBDWARFCOPYRIGHT).
# Static library, ELF/PE/Mach-O readers included, no zlib/zstd (compressed debug sections unsupported).

# version.json is the record, src/libdwarf.h must agree
sdm_vendored_version(LIBDWARF_VERSION src/libdwarf.h "^#define DW_LIBDWARF_VERSION \"")

include(CheckIncludeFile)
check_include_file("unistd.h"    HAVE_UNISTD_H)
check_include_file("sys/types.h" HAVE_SYS_TYPES_H)
check_include_file("malloc.h"    HAVE_MALLOC_H)
check_include_file("fcntl.h"     HAVE_FCNTL_H)
check_include_file("sys/stat.h"  HAVE_SYS_STAT_H)
if(CMAKE_C_BYTE_ORDER STREQUAL "BIG_ENDIAN")
  set(WORDS_BIGENDIAN 1)
endif()
configure_file(config.h.cmake "${CMAKE_CURRENT_BINARY_DIR}/config.h")

file(GLOB LIBDWARF_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")

add_library(libdwarf STATIC ${LIBDWARF_SOURCES})
add_library(sdm::libdwarf ALIAS libdwarf)
set_target_properties(libdwarf PROPERTIES
  C_STANDARD 99
  OUTPUT_NAME dwarf-static
  POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(libdwarf
  PUBLIC  LIBDWARF_STATIC
  PRIVATE LIBDWARF_BUILD HAVE_CONFIG_H)
if(MSVC)
  target_compile_definitions(libdwarf PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  target_compile_options(libdwarf PRIVATE /W1)
else()
  target_compile_options(libdwarf PRIVATE -w)
endif()
target_include_directories(libdwarf
  PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
