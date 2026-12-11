# SPDX-License-Identifier: GPL-3.0-or-later
# Build wrapper for the vendored libelf 0.8.13 by Michael Riepe (LGPL-2.0-or-later, see COPYING.LIB).
# Same configuration on every host: the bundled elf_repl.h is used instead of a system <elf.h>,
# 64-bit ELF support is on, mmap is off (files are read into memory).
# On Linux SDM_SYSTEM_LIBELF=ON links the elfutils libelf instead.

option(SDM_SYSTEM_LIBELF "Use the system libelf (elfutils) instead of the vendored one" OFF)

if(SDM_SYSTEM_LIBELF)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SYSTEM_LIBELF REQUIRED IMPORTED_TARGET libelf)
  add_library(libelf INTERFACE)
  target_link_libraries(libelf INTERFACE PkgConfig::SYSTEM_LIBELF)
  target_compile_definitions(libelf INTERFACE SDM_SYSTEM_LIBELF=1)
  add_library(sdm::libelf ALIAS libelf)
  return()
endif()

# version.json is the record, the upstream VERSION file must agree
sdm_vendored_version(LIBELF_VERSION VERSION ".")

include(CheckIncludeFile)
check_include_file("unistd.h" HAVE_UNISTD_H)
check_include_file("fcntl.h"  HAVE_FCNTL_H)

set(gen "${CMAKE_CURRENT_BINARY_DIR}/include")
configure_file(config.h.cmake  "${gen}/config.h")
configure_file(sys_elf.h.cmake "${gen}/sys_elf.h")
# public headers are included as <libelf/libelf.h>, <libelf/gelf.h>
foreach(h libelf.h gelf.h nlist.h elf_repl.h)
  configure_file("src/${h}" "${gen}/libelf/${h}" COPYONLY)
endforeach()
configure_file(sys_elf.h.cmake "${gen}/libelf/sys_elf.h")

file(GLOB LIBELF_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")

add_library(libelf STATIC ${LIBELF_SOURCES})
add_library(sdm::libelf ALIAS libelf)
set_target_properties(libelf PROPERTIES
  C_STANDARD 99
  OUTPUT_NAME elf-static
  POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(libelf PRIVATE HAVE_CONFIG_H=1)
if(MSVC)
  target_compile_definitions(libelf PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  # C4311: gelf_newehdr/gelf_newphdr return a pointer as unsigned long (only a success flag, unused by SDM)
  target_compile_options(libelf PRIVATE /W1 /wd4311)
else()
  target_compile_options(libelf PRIVATE -w)
endif()
target_include_directories(libelf
  PUBLIC  "${gen}"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
