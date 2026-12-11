# SPDX-License-Identifier: GPL-3.0-or-later

# SWDM: client, software UART and master in one header (swdm/swdm.h, shared with turnkeyboard), no Qt dependency
add_library(swdm INTERFACE)
add_library(sdm::swdm ALIAS swdm)
target_sources(swdm INTERFACE
  FILE_SET HEADERS
  BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/swdm"
  FILES swdm/swdm.h)
target_compile_features(swdm INTERFACE cxx_std_11)
# the host has 64 bit addresses: every translation unit must see the same swdm::client (the tests run it on host memory)
target_compile_definitions(swdm INTERFACE SWDM_64_BIT_ADDRESS_SUPPORT)

# Each vendored library records its upstream release in version.json ("localFiles" lists the files that are
# SDM's own, everything else is upstream). Returns that version in <out_var> and stops the configure if the
# vendored sources declare another one: the first line of <file> matching <regex> must contain it.
function(sdm_vendored_version out_var file regex)
  set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/version.json")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}" "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
  file(READ "${manifest}" json)
  string(JSON version GET "${json}" version)
  file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/${file}" line REGEX "${regex}" LIMIT_COUNT 1)
  string(REGEX MATCH "[0-9]+(\\.[0-9]+)+" upstream "${line}")
  if(NOT upstream STREQUAL version)
    message(FATAL_ERROR "${manifest} says ${version}, but ${file} says '${upstream}'")
  endif()
  set(${out_var} "${version}" PARENT_SCOPE)
endfunction()

add_subdirectory(libelf)
add_subdirectory(libdwarf)
