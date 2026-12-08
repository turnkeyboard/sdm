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

add_subdirectory(libelf)
add_subdirectory(libdwarf)
