# SPDX-License-Identifier: GPL-3.0-or-later
#
# FetchQt.cmake - download the official prebuilt Qt 6 binaries (qtbase + requested add-on modules)
# from the Qt online repository at configure time, so nobody has to install Qt manually.
#
# Only CMake is needed: Updates.xml is parsed here, every archive is verified against its SHA-1 file
# and extracted with CMake's built-in libarchive (7z).
#
#   sdm_fetch_qt(VERSION 6.12.1 MODULES qtserialport qtserialbus CACHE_DIR <dir> RESULT_VAR <var>)
#
# <var> receives the Qt prefix directory (the one containing lib/cmake/Qt6).

include_guard(GLOBAL)

set(SDM_QT_REPOSITORY "https://download.qt.io/online/qtsdkrepository" CACHE STRING
  "Base URL of the Qt online SDK repository (a mirror can be used)")


function(_sdm_qt_download url file)
  set(options)
  set(oneValue SHA1)
  cmake_parse_arguments(ARG "${options}" "${oneValue}" "" ${ARGN})
  if(ARG_SHA1)
    set(hash_args EXPECTED_HASH SHA1=${ARG_SHA1})
  endif()
  file(DOWNLOAD "${url}" "${file}" STATUS st TLS_VERIFY ON ${hash_args})
  list(GET st 0 code)
  if(NOT code EQUAL 0)
    list(GET st 1 msg)
    file(REMOVE "${file}")
    message(FATAL_ERROR "FetchQt: download failed: ${url}\n  ${msg}")
  endif()
endfunction()


# Extracts <tag>value</tag> from an xml fragment
function(_sdm_xml_tag xml tag out)
  if(xml MATCHES "<${tag}>([^<]*)</${tag}>")
    set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
  else()
    set(${out} "" PARENT_SCOPE)
  endif()
endfunction()


# Returns the <PackageUpdate> block of the package <name> from Updates.xml content
function(_sdm_qt_package_block xml name out)
  string(FIND "${xml}" "<Name>${name}</Name>" pos)
  if(pos EQUAL -1)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  string(SUBSTRING "${xml}" ${pos} -1 tail)
  string(FIND "${tail}" "</PackageUpdate>" end)
  string(SUBSTRING "${tail}" 0 ${end} block)
  set(${out} "${block}" PARENT_SCOPE)
endfunction()


function(sdm_fetch_qt)
  cmake_parse_arguments(ARG "" "VERSION;CACHE_DIR;RESULT_VAR" "MODULES" ${ARGN})

  string(REPLACE "." "" ver_nodot "${ARG_VERSION}")

  # host specific repository layout
  if(WIN32)
    set(host     "windows_x86")
    set(arch     "win64_msvc2022_64")
    set(arch_dir "msvc2022_64")
    set(subrepos "qt6_${ver_nodot}_msvc2022_64" "qt6_${ver_nodot}")   # 6.10+ split repos, older single repo
  elseif(APPLE)
    set(host     "mac_x64")
    set(arch     "clang_64")
    set(arch_dir "macos")
    set(subrepos "qt6_${ver_nodot}")
  elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(host     "linux_arm64")
    set(arch     "linux_gcc_arm64")
    set(arch_dir "gcc_arm64")
    set(subrepos "qt6_${ver_nodot}")
  else()
    set(host     "linux_x64")
    set(arch     "linux_gcc_64")
    set(arch_dir "gcc_64")
    set(subrepos "qt6_${ver_nodot}")
  endif()

  set(install_dir "${ARG_CACHE_DIR}/qt")
  set(prefix      "${install_dir}/${ARG_VERSION}/${arch_dir}")
  string(JOIN "," wanted ${ARG_MODULES})
  # the number is the layout version: raise it when the extraction changes, so existing downloads are extracted again
  set(stamp       "${prefix}/.sdm-fetchqt-2-${wanted}.stamp")

  if(EXISTS "${stamp}" AND EXISTS "${prefix}/lib/cmake/Qt6/Qt6Config.cmake")
    set(${ARG_RESULT_VAR} "${prefix}" PARENT_SCOPE)
    return()
  endif()

  set(dl_dir "${ARG_CACHE_DIR}/download/${ARG_VERSION}-${arch}")
  file(MAKE_DIRECTORY "${dl_dir}")

  # find the repository that contains the package list for this arch
  set(repo "")
  foreach(sub IN LISTS subrepos)
    set(url "${SDM_QT_REPOSITORY}/${host}/desktop/qt6_${ver_nodot}/${sub}")
    file(DOWNLOAD "${url}/Updates.xml" "${dl_dir}/Updates.xml" STATUS st TLS_VERIFY ON)
    list(GET st 0 code)
    if(code EQUAL 0)
      file(READ "${dl_dir}/Updates.xml" xml)
      if(xml MATCHES "<Name>qt\\.qt6\\.${ver_nodot}\\.${arch}</Name>")
        set(repo "${url}")
        break()
      endif()
    endif()
  endforeach()
  if(repo STREQUAL "")
    message(FATAL_ERROR "FetchQt: Qt ${ARG_VERSION} (${arch}) not found in ${SDM_QT_REPOSITORY}/${host}. "
                        "Set SDM_QT_VERSION to an available version or SDM_QT_DIR to an installed Qt.")
  endif()

  # package -> archive name filter (regex on archive file name)
  set(packages "qt.qt6.${ver_nodot}.${arch}")
  set(filter_qt.qt6.${ver_nodot}.${arch} "^(qtbase|icu)-")
  foreach(mod IN LISTS ARG_MODULES)
    list(APPEND packages "qt.qt6.${ver_nodot}.addons.${mod}.${arch}")
    set(filter_qt.qt6.${ver_nodot}.addons.${mod}.${arch} ".")
  endforeach()

  file(MAKE_DIRECTORY "${install_dir}")
  foreach(pkg IN LISTS packages)
    _sdm_qt_package_block("${xml}" "${pkg}" block)
    if(block STREQUAL "")
      message(FATAL_ERROR "FetchQt: package ${pkg} not found in ${repo}/Updates.xml")
    endif()
    _sdm_xml_tag("${block}" "Version" pkg_version)
    _sdm_xml_tag("${block}" "DownloadableArchives" archives)
    string(REPLACE "," ";" archives "${archives}")
    foreach(archive IN LISTS archives)
      string(STRIP "${archive}" archive)
      if(NOT archive MATCHES "${filter_${pkg}}")
        continue()
      endif()
      set(url  "${repo}/${pkg}/${pkg_version}${archive}")
      set(file "${dl_dir}/${archive}")
      _sdm_qt_download("${url}.sha1" "${file}.sha1")
      file(READ "${file}.sha1" sha1)
      string(REGEX MATCH "[0-9a-fA-F]+" sha1 "${sha1}")
      if(NOT EXISTS "${file}")
        message(STATUS "FetchQt: downloading ${archive}")
      endif()
      _sdm_qt_download("${url}" "${file}" SHA1 ${sha1})   # skips the transfer if the file exists with this hash
      message(STATUS "FetchQt: extracting ${archive}")
      # Older archives contain <version>/<arch_dir>/..., Qt 6.10+ archives are flat (bin, lib, ...)
      set(stage "${dl_dir}/stage")
      file(REMOVE_RECURSE "${stage}")
      file(ARCHIVE_EXTRACT INPUT "${file}" DESTINATION "${stage}")
      if(IS_DIRECTORY "${stage}/${ARG_VERSION}/${arch_dir}")
        set(stage_root "${stage}/${ARG_VERSION}/${arch_dir}")
      else()
        set(stage_root "${stage}")
      endif()
      # the ICU archive (Linux) holds just the libicu*.so files: they belong next to libQt6Core (RUNPATH $ORIGIN)
      if(archive MATCHES "^icu-")
        set(dest "${prefix}/lib")
      else()
        set(dest "${prefix}")
      endif()
      file(MAKE_DIRECTORY "${dest}")
      file(COPY "${stage_root}/" DESTINATION "${dest}")
      file(REMOVE_RECURSE "${stage}")
    endforeach()
  endforeach()

  if(NOT EXISTS "${prefix}/lib/cmake/Qt6/Qt6Config.cmake")
    message(FATAL_ERROR "FetchQt: extraction did not produce ${prefix}/lib/cmake/Qt6/Qt6Config.cmake")
  endif()

  # mark the open source edition for qmake based tools (same as the Qt installer does)
  set(qconfig "${prefix}/mkspecs/qconfig.pri")
  if(EXISTS "${qconfig}")
    file(READ "${qconfig}" content)
    string(REGEX REPLACE "QT_EDITION = [^\n]*" "QT_EDITION = OpenSource" content "${content}")
    string(REGEX REPLACE "QT_LICHECK = [^\n]*" "QT_LICHECK =" content "${content}")
    file(WRITE "${qconfig}" "${content}")
  endif()

  file(WRITE "${stamp}" "${ARG_VERSION} ${arch} ${wanted}\n")
  set(${ARG_RESULT_VAR} "${prefix}" PARENT_SCOPE)
endfunction()
