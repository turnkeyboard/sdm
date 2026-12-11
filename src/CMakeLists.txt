# SPDX-License-Identifier: GPL-3.0-or-later

# third-party and protocol libraries (no Qt)
add_subdirectory(lib)

# --- util ----------------------------------------------------------------------
add_library(sdm_util STATIC
  util/ByteOrder.h
  util/AppSettings.h util/AppSettings.cpp
  util/Demangle.h util/Demangle.cpp
)
target_include_directories(sdm_util PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sdm_util PUBLIC Qt6::Core)
sdm_set_warnings(sdm_util)

# --- core (ELF/DWARF, symbols, values, monitor list) ---------------------------
add_library(sdm_core STATIC
  core/Settings.h       core/Settings.cpp
  core/SymbolDb.h       core/SymbolDb.cpp
  core/ElfReader.h      core/ElfReader.cpp
  core/DwarfReader.h    core/DwarfReader.cpp
  core/SymbolLoader.h   core/SymbolLoader.cpp
  core/ValueCodec.h     core/ValueCodec.cpp
  core/MonitorList.h    core/MonitorList.cpp
  core/ReadPlanner.h    core/ReadPlanner.cpp
  core/MonitorFile.h    core/MonitorFile.cpp
  core/ActionButton.h   core/ActionButton.cpp
)
target_include_directories(sdm_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sdm_core
  PUBLIC  sdm_util sdm::swdm Qt6::Core
  PRIVATE sdm::libelf sdm::libdwarf)
sdm_set_warnings(sdm_core)

# --- io (serial line, CAN, SWDM link, poller) ----------------------------------------
add_library(sdm_io STATIC
  io/ITransport.h
  io/SerialTransport.h  io/SerialTransport.cpp
  io/CanTransport.h     io/CanTransport.cpp
  io/SwdmLink.h         io/SwdmLink.cpp
  io/Poller.h           io/Poller.cpp
)
target_include_directories(sdm_io PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sdm_io PUBLIC sdm_util sdm::swdm Qt6::Core Qt6::SerialPort Qt6::SerialBus)
sdm_set_warnings(sdm_io)

# --- application ---------------------------------------------------------------
# program icon: resources/sdm.svg (after the turnkeyboard logo), rendered to sdm.ico (Windows), sdm.icns (macOS)
# and icons/sdm-<size>.png (window icon and About box on every platform)
set(sdm_icon "")
if(WIN32)
  set(sdm_icon resources/sdm.rc)
elseif(APPLE)
  set(sdm_icon resources/sdm.icns)
  set_source_files_properties(resources/sdm.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

qt_add_executable(sdm WIN32 MACOSX_BUNDLE
  main.cpp
  ${sdm_icon}
  view/MainWindow.h        view/MainWindow.cpp
  view/SymbolTreeModel.h   view/SymbolTreeModel.cpp
  view/SymbolSortProxy.h   view/SymbolSortProxy.cpp
  view/MonitorModel.h      view/MonitorModel.cpp
  view/MonitorDelegate.h   view/MonitorDelegate.cpp
  view/MonitorController.h view/MonitorController.cpp
  view/SettingsDialog.h    view/SettingsDialog.cpp
  view/TypeColors.h        view/TypeColors.cpp
  view/ActionIcons.h       view/ActionIcons.cpp
  view/ActionBar.h         view/ActionBar.cpp
  view/ActionButtonsDialog.h view/ActionButtonsDialog.cpp
)
target_link_libraries(sdm PRIVATE sdm_core sdm_io sdm_util Qt6::Widgets)
qt_add_resources(sdm "sdm_icons" PREFIX "/icons" BASE resources/icons FILES
  resources/icons/sdm-16.png  resources/icons/sdm-24.png  resources/icons/sdm-32.png  resources/icons/sdm-48.png
  resources/icons/sdm-64.png  resources/icons/sdm-128.png resources/icons/sdm-256.png resources/icons/sdm-512.png)
target_compile_definitions(sdm PRIVATE SDM_VERSION="${PROJECT_VERSION}")
sdm_set_warnings(sdm)
set_target_properties(sdm PROPERTIES
  OUTPUT_NAME sdm
  MACOSX_BUNDLE_BUNDLE_NAME "SDM"
  MACOSX_BUNDLE_GUI_IDENTIFIER "org.sdm.serialdebugmonitor"
  MACOSX_BUNDLE_ICON_FILE sdm.icns
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

# Windows: copy the Qt runtime next to the executable so it starts from the build directory
if(WIN32)
  option(SDM_DEPLOY_ON_BUILD "Run windeployqt after building (Windows)" ON)
  if(SDM_DEPLOY_ON_BUILD)
    find_program(SDM_WINDEPLOYQT windeployqt HINTS "${SDM_QT_PREFIX}/bin" NO_DEFAULT_PATH)
    if(SDM_WINDEPLOYQT)
      add_custom_command(TARGET sdm POST_BUILD
        COMMAND "${SDM_WINDEPLOYQT}" --no-translations --no-system-d3d-compiler --no-opengl-sw
                --no-compiler-runtime "$<TARGET_FILE:sdm>"
        COMMENT "Deploying Qt runtime"
        VERBATIM)
    endif()
  endif()
endif()

# --- install / package ---------------------------------------------------------
install(TARGETS sdm
  BUNDLE  DESTINATION .
  RUNTIME DESTINATION bin)
qt_generate_deploy_app_script(TARGET sdm OUTPUT_SCRIPT _sdm_deploy_script NO_TRANSLATIONS NO_UNSUPPORTED_PLATFORM_ERROR)
install(SCRIPT "${_sdm_deploy_script}")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION share/doc/sdm)
if(WIN32)
  # MSVC runtime (msvcp140.dll, vcruntime140*.dll) next to sdm.exe, no VC redistributable needed
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin)
  include(InstallRequiredSystemLibraries)
endif()
