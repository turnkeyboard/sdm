# SPDX-License-Identifier: GPL-3.0-or-later

# Test support: bit level simulation of the SWDM client (swdm::uart of src/lib/swdm/swdm.h), the client behind
# a VirtualCAN device (swdm::client), ELF image reader
add_library(sdm_testsupport STATIC
  support/SimulatedSlave.h support/SimulatedSlave.cpp
  support/ElfImage.h       support/ElfImage.cpp
  support/SimulatedCanClient.h support/SimulatedCanClient.cpp
)
target_include_directories(sdm_testsupport PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_link_libraries(sdm_testsupport PUBLIC sdm_io sdm_core PRIVATE sdm::libelf)
sdm_set_warnings(sdm_testsupport)

function(sdm_add_test name)
  qt_add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE sdm_testsupport sdm_core sdm_io sdm_util Qt6::Test)
  target_compile_definitions(${name} PRIVATE SDM_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
  set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE OFF MACOSX_BUNDLE OFF)
  sdm_set_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${SDM_QT_PREFIX}/bin")
endfunction()

sdm_add_test(tst_swdm)
# GCC false positive: with swdm::client inlined into the tests, GCC cannot see that a request executes only after
# all of its data bytes arrived, and warns about prot_data_ (swdm.h stays identical to the turnkeyboard copy)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(tst_swdm PRIVATE -Wno-maybe-uninitialized)
endif()
sdm_add_test(tst_codec)
sdm_add_test(tst_symboldb)
sdm_add_test(tst_planner)
sdm_add_test(tst_monitorfile)
sdm_add_test(tst_elf)
sdm_add_test(tst_link)
sdm_add_test(tst_can)
sdm_add_test(tst_demangle)
sdm_add_test(tst_actions)
# the value editor of the monitor list: the view sources it needs, built into the test
sdm_add_test(tst_monitordelegate)
target_sources(tst_monitordelegate PRIVATE
  ${PROJECT_SOURCE_DIR}/src/view/MonitorDelegate.h ${PROJECT_SOURCE_DIR}/src/view/MonitorDelegate.cpp
  ${PROJECT_SOURCE_DIR}/src/view/MonitorModel.h    ${PROJECT_SOURCE_DIR}/src/view/MonitorModel.cpp
  ${PROJECT_SOURCE_DIR}/src/view/TypeColors.h      ${PROJECT_SOURCE_DIR}/src/view/TypeColors.cpp)
target_link_libraries(tst_monitordelegate PRIVATE Qt6::Widgets)
# a widget test needs the offscreen platform plugin; on Windows the build directory only has the deployed qwindows
set_property(TEST tst_monitordelegate APPEND PROPERTY ENVIRONMENT "QT_PLUGIN_PATH=${SDM_QT_PREFIX}/plugins")

# Command line dump of an ELF as SDM sees it (debugging aid)
qt_add_executable(sdm_elfdump elfdump.cpp)
target_link_libraries(sdm_elfdump PRIVATE sdm_testsupport sdm_core)
set_target_properties(sdm_elfdump PROPERTIES WIN32_EXECUTABLE OFF MACOSX_BUNDLE OFF)
