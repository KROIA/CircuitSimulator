# make_portable.cmake
# Builds the portable folder of Circuit Simulator (I8; T-057) from an already built preset:
#   build/portable/<preset>/CircuitSim-<version>/   and   build/portable/<preset>/CircuitSim-<version>.zip
# Content: CircuitSim.exe, CircuitSimCli.exe, the non-Qt DLLs they load from the build folder, the Qt runtime
# (windeployqt: qwindows, the SVG image format and icon engine, the Schannel TLS backend for the update check's HTTPS
# (T-223), Qt translations de/en; no style plugin, T-214),
# the MSVC runtime (app-local), the `portable` marker, `Data/Examples/` with the example projects (T-146),
# `LICENSE.txt` (the MIT licence of Circuit Simulator, a copy of the repository's LICENSE; T-169; the installer shows it
# as its licence page) and `licenses/` with README.txt (every component with its version or commit and licence) and
# the licence texts.
#
# Run through tools/make_portable.bat (it sets up the Visual Studio environment and builds the apps first):
#   cmake -DPRESET=x64-Release -P tools/make_portable.cmake
# Needs the VS developer environment (dumpbin on PATH, VCToolsRedistDir for the MSVC runtime DLLs) and git.
cmake_minimum_required(VERSION 3.20)

if(NOT PRESET)
    set(PRESET x64-Release)
endif()
get_filename_component(SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(BINARY_DIR "${SOURCE_DIR}/build/${PRESET}")
set(CACHE_DIR "${SOURCE_DIR}/build/dependencies/cache")
set(TEMPLATE_DIR "${CMAKE_CURRENT_LIST_DIR}/portable")

# ---------------------------------------------------------------- inputs
if(NOT EXISTS "${BINARY_DIR}/CMakeCache.txt")
    message(FATAL_ERROR "Preset ${PRESET} is not configured (no ${BINARY_DIR}/CMakeCache.txt). Run build.bat ${PRESET} first.")
endif()
load_cache("${BINARY_DIR}" READ_WITH_PREFIX CACHE_ CMAKE_BUILD_TYPE Qt6Core_DIR CS_PROFILING)
if(NOT CACHE_CMAKE_BUILD_TYPE)
    message(FATAL_ERROR "CMAKE_BUILD_TYPE is not set in ${BINARY_DIR}/CMakeCache.txt")
endif()
set(BIN_DIR "${SOURCE_DIR}/build/${CACHE_CMAKE_BUILD_TYPE}")
get_filename_component(QT_PATH "${CACHE_Qt6Core_DIR}/../../.." ABSOLUTE)
set(WINDEPLOYQT "${QT_PATH}/bin/windeployqt.exe")
if(NOT EXISTS "${WINDEPLOYQT}")
    message(FATAL_ERROR "windeployqt not found: ${WINDEPLOYQT}")
endif()
execute_process(COMMAND "${QT_PATH}/bin/qtpaths.exe" --query QT_VERSION
    OUTPUT_VARIABLE QT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
string(REGEX MATCH "^[0-9]+\\.[0-9]+" QT_MAJOR_MINOR "${QT_VERSION}")

file(READ "${SOURCE_DIR}/CMakeLists.txt" _top)
string(REGEX MATCH "set\\(LIBRARY_VERSION \"([^\"]+)\"" _match "${_top}")
set(APP_VERSION "${CMAKE_MATCH_1}")
if(NOT APP_VERSION)
    message(FATAL_ERROR "LIBRARY_VERSION not found in ${SOURCE_DIR}/CMakeLists.txt")
endif()

set(EXE_SUFFIX "")
if(CACHE_CS_PROFILING)
    set(EXE_SUFFIX "_profile")
endif()
set(EXECUTABLES)
foreach(_app CircuitSim CircuitSimCli)
    set(_exe "${BIN_DIR}/${_app}${EXE_SUFFIX}.exe")
    if(NOT EXISTS "${_exe}")
        message(FATAL_ERROR "${_exe} is missing. Build the preset first.")
    endif()
    list(APPEND EXECUTABLES "${_exe}")
endforeach()

find_program(DUMPBIN dumpbin)
if(NOT DUMPBIN)
    message(FATAL_ERROR "dumpbin not found: run from a Visual Studio developer environment (make_portable.bat does this).")
endif()
find_program(GIT git)

set(PACKAGE_NAME "CircuitSim-${APP_VERSION}")
set(PORTABLE_ROOT "${SOURCE_DIR}/build/portable/${PRESET}")
set(OUT "${PORTABLE_ROOT}/${PACKAGE_NAME}")
set(LICENSES "${OUT}/licenses")
message(STATUS "Portable folder: ${OUT}")
message(STATUS "Qt ${QT_VERSION}: ${QT_PATH}")
if(NOT CACHE_CMAKE_BUILD_TYPE STREQUAL "Release")
    message(WARNING "${CACHE_CMAKE_BUILD_TYPE} build: it needs the debug runtime of Visual Studio, which may not be "
                    "redistributed. Use x64-Release for a folder you give away.")
endif()

file(REMOVE_RECURSE "${OUT}" "${PORTABLE_ROOT}/${PACKAGE_NAME}.zip")
file(MAKE_DIRECTORY "${OUT}" "${LICENSES}")

# ---------------------------------------------------------------- programs and their DLLs
file(COPY ${EXECUTABLES} DESTINATION "${OUT}")

# DLLs of the build folder the programs load (other than Qt's, which windeployqt deploys). Today the apps link every
# library statically, so this is normally empty; it keeps the folder complete when a dependency becomes a DLL.
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "dumpbin")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${DUMPBIN}")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${EXECUTABLES}
    DIRECTORIES "${BIN_DIR}" "${QT_PATH}/bin"
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    POST_EXCLUDE_REGEXES "[Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\][Ss][Yy][Ss][Tt][Ee][Mm]32"
    RESOLVED_DEPENDENCIES_VAR _resolved
    UNRESOLVED_DEPENDENCIES_VAR _unresolved)
set(PROJECT_DLLS)
foreach(_dll ${_resolved})
    get_filename_component(_name "${_dll}" NAME)
    get_filename_component(_dir "${_dll}" DIRECTORY)
    file(TO_CMAKE_PATH "${_dir}" _dir)
    if(_name MATCHES "^Qt6" OR _name MATCHES "^(msvcp|vcruntime|concrt)140")
        continue()	# windeployqt
    endif()
    if(_dir STREQUAL BIN_DIR)
        list(APPEND PROJECT_DLLS "${_dll}")
    else()
        message(STATUS "Not copied (outside the build folder): ${_dll}")
    endif()
endforeach()
if(_unresolved)
    message(WARNING "Unresolved DLLs of the programs: ${_unresolved}")
endif()
if(PROJECT_DLLS)
    file(COPY ${PROJECT_DLLS} DESTINATION "${OUT}")
endif()
message(STATUS "Project DLLs: ${PROJECT_DLLS}")

# ---------------------------------------------------------------- Qt runtime and MSVC runtime
set(_deploy_inputs)
foreach(_file ${EXECUTABLES} ${PROJECT_DLLS})
    get_filename_component(_name "${_file}" NAME)
    list(APPEND _deploy_inputs "${OUT}/${_name}")
endforeach()
if(CACHE_CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_qt_build --debug)
else()
    set(_qt_build --release)
endif()
# Plugins: platforms/qwindows, iconengines/qsvgicon, imageformats/qsvg, tls/qschannelbackend (T-223: the update check
# talks HTTPS to GitHub; Schannel is Windows' own TLS, so no OpenSSL is shipped). Skipped: the styles (the app uses the
# built-in Fusion style, T-214; the modern Windows style ignored the dark palette on Windows 10), touch input (generic),
# network information, the OpenSSL and certificate-only TLS backends, the GIF, ICO and JPEG image formats, the D3D/DXC
# shader compilers and the software OpenGL (Qt Widgets draw with the raster engine).
execute_process(
    COMMAND "${WINDEPLOYQT}" ${_qt_build}
        --dir "${OUT}"
        --no-compiler-runtime
        --translations de,en
        --skip-plugin-types generic,networkinformation,styles
        --exclude-plugins qgif,qico,qjpeg,qopensslbackend,qcertonlybackend
        --no-system-d3d-compiler
        --no-system-dxc-compiler
        --no-opengl-sw
        --no-ffmpeg
        --no-quick-import
        ${_deploy_inputs}
    RESULT_VARIABLE _result)
if(NOT _result EQUAL 0)
    message(FATAL_ERROR "windeployqt failed (${_result})")
endif()
# T-223: without the TLS backend every HTTPS request fails (the update check would fail silently).
file(GLOB _tls "${OUT}/tls/qschannelbackend*.dll")
if(NOT _tls)
    message(FATAL_ERROR "tls/qschannelbackend.dll was not deployed: the update check needs it for HTTPS.")
endif()
# The MSVC runtime, app-local: the redistributable DLLs of the Visual Studio toolset that built the programs
# (VCToolsRedistDir is set by vcvarsall). windeployqt --compiler-runtime would only add the vc_redist installer.
if(CACHE_CMAKE_BUILD_TYPE STREQUAL "Debug")
    file(GLOB _crt "$ENV{VCToolsRedistDir}/debug_nonredist/x64/Microsoft.VC*.DebugCRT/*.dll")
else()
    file(GLOB _crt "$ENV{VCToolsRedistDir}/x64/Microsoft.VC*.CRT/*.dll")
endif()
if(NOT _crt)
    message(FATAL_ERROR "MSVC runtime DLLs not found under VCToolsRedistDir='$ENV{VCToolsRedistDir}'. Run from a "
                        "Visual Studio developer environment (make_portable.bat does this).")
endif()
file(COPY ${_crt} DESTINATION "${OUT}")

file(TOUCH "${OUT}/portable")

# ---------------------------------------------------------------- example projects
# The user data folder of a portable folder is its `Data` (AppFolders::userDataDirectory, T-147); File > Open Example
# lists the projects in its `Examples`. One source of truth: core/resources/examples, whose files are also built in
# as resources (the menu's fallback). The installer (T-148) takes them from `Data/Examples` of this folder.
file(GLOB EXAMPLE_PROJECTS "${SOURCE_DIR}/core/resources/examples/*.csim")
if(NOT EXAMPLE_PROJECTS)
    message(FATAL_ERROR "No example projects (*.csim) in ${SOURCE_DIR}/core/resources/examples")
endif()
file(COPY ${EXAMPLE_PROJECTS} DESTINATION "${OUT}/Data/Examples")
list(LENGTH EXAMPLE_PROJECTS _example_count)
message(STATUS "Example projects: ${_example_count} in Data/Examples")

# ---------------------------------------------------------------- licences
function(git_commit dir out)
    set(${out} "" PARENT_SCOPE)
    if(GIT AND EXISTS "${dir}/.git")
        execute_process(COMMAND "${GIT}" -C "${dir}" rev-parse HEAD
            OUTPUT_VARIABLE _hash OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        set(${out} "${_hash}" PARENT_SCOPE)
    endif()
endfunction()

git_commit("${SOURCE_DIR}" APP_COMMIT)
if(GIT AND APP_COMMIT)
    execute_process(COMMAND "${GIT}" -C "${SOURCE_DIR}" status --porcelain --untracked-files=no
        OUTPUT_VARIABLE _dirty OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(_dirty)
        string(APPEND APP_COMMIT " with local changes")
    endif()
else()
    set(APP_COMMIT "unknown")
endif()
string(TIMESTAMP BUILD_DATE "%Y-%m-%d")

set(TABLE_ROWS)
set(MISSING_LICENCES)
function(add_row component version licence files)
    string(REPLACE ";" ", " files "${files}")
    set(_row "${component}\n    Version:  ${version}\n    Licence:  ${licence}\n    File(s):  ${files}\n")
    set(TABLE_ROWS "${TABLE_ROWS}${_row}\n" PARENT_SCOPE)
endfunction()

# Circuit Simulator itself (MIT licence, T-169: LICENSE.txt at the root of the folder and in CircuitSimulator.txt),
# the font and the runtimes
if(EXISTS "${SOURCE_DIR}/LICENSE")
    configure_file("${SOURCE_DIR}/LICENSE" "${OUT}/LICENSE.txt" COPYONLY)
    file(READ "${SOURCE_DIR}/LICENSE" APP_LICENCE)
    set(_app_licence_files "CircuitSimulator.txt" "../LICENSE.txt")
else()
    message(WARNING "${SOURCE_DIR}/LICENSE not found: LICENSE.txt is missing (the installer needs it).")
    list(APPEND MISSING_LICENCES "Circuit Simulator (LICENSE not found)")
    set(APP_LICENCE "The licence text (LICENSE) was missing when this folder was built.")
    set(_app_licence_files "CircuitSimulator.txt")
endif()
configure_file("${TEMPLATE_DIR}/CircuitSimulator.txt.in" "${LICENSES}/CircuitSimulator.txt" @ONLY)
file(COPY "${SOURCE_DIR}/licenses/NotoSans-OFL.txt" "${TEMPLATE_DIR}/MSVC-Runtime.txt" DESTINATION "${LICENSES}")
add_row("Circuit Simulator ${APP_VERSION} (Alex Krieg)" "commit ${APP_COMMIT}"
        "MIT" "${_app_licence_files}")
add_row("Noto Sans font, Regular and Bold (Noto Project Authors; built into the program)" "fonts of core/resources/fonts"
        "SIL Open Font License 1.1" "NotoSans-OFL.txt")

# Qt: licence, source note, the third-party licence texts of the modules used
file(MAKE_DIRECTORY "${LICENSES}/Qt")
file(COPY "${SOURCE_DIR}/licenses/LGPL-3.0.txt" "${SOURCE_DIR}/licenses/GPL-3.0.txt" DESTINATION "${LICENSES}/Qt")
file(GLOB _qt_files RELATIVE "${OUT}" "${OUT}/Qt6*.dll" "${OUT}/*/q*.dll" "${OUT}/translations/qt*.qm")
list(SORT _qt_files)
set(QT_FILES)
foreach(_file ${_qt_files})
    string(REPLACE "/" "\\" _file "${_file}")
    string(APPEND QT_FILES "    ${_file}\n")
endforeach()
string(REGEX REPLACE "\n$" "" QT_FILES "${QT_FILES}")
# The Qt modules deployed (Qt6<Module>.dll) and the Qt source modules they come from.
file(GLOB _qt_dlls RELATIVE "${OUT}" "${OUT}/Qt6*.dll")
set(QT_MODULES)
set(_source_modules qtbase)
foreach(_dll ${_qt_dlls})
    string(REGEX REPLACE "^Qt6(.*)\\.dll$" "\\1" _module "${_dll}")
    if(CACHE_CMAKE_BUILD_TYPE STREQUAL "Debug")
        string(REGEX REPLACE "d$" "" _module "${_module}")	# Qt6Cored.dll
    endif()
    list(APPEND QT_MODULES "${_module}")
    if(_module STREQUAL "Svg")
        list(APPEND _source_modules qtsvg)
    elseif(_module MATCHES "^(Qml|Quick)")
        list(APPEND _source_modules qtdeclarative)
    endif()
endforeach()
list(REMOVE_DUPLICATES _source_modules)
list(SORT QT_MODULES)
string(REPLACE ";" ", " QT_MODULE_LIST "${QT_MODULES}")
string(REPLACE ";" ", " QT_SOURCE_MODULES "${_source_modules};qttranslations")
get_filename_component(_qt_src "${QT_PATH}/../Src" ABSOLUTE)
set(_qt_licence_files "Qt/LGPL-3.0.txt" "Qt/GPL-3.0.txt" "Qt/SOURCE.txt")
configure_file("${TEMPLATE_DIR}/Qt-SOURCE.txt.in" "${LICENSES}/Qt/SOURCE.txt" @ONLY)
foreach(_module ${_source_modules})
    if(EXISTS "${_qt_src}/${_module}/LICENSES")
        file(GLOB _texts "${_qt_src}/${_module}/LICENSES/*.txt")
        list(FILTER _texts EXCLUDE REGEX "(LicenseRef-Qt-Commercial|GFDL)")
        file(COPY ${_texts} DESTINATION "${LICENSES}/Qt/${_module}")
        list(APPEND _qt_licence_files "Qt/${_module}/")
    else()
        message(WARNING "No Qt source at ${_qt_src}: licences/Qt/${_module} is missing (install the Qt sources).")
        list(APPEND MISSING_LICENCES "Qt/${_module} (third-party licence texts; Qt sources not installed)")
    endif()
endforeach()
add_row("Qt ${QT_VERSION} (The Qt Company; modules ${QT_MODULE_LIST}; dynamically linked)"
        "${QT_VERSION}" "GNU LGPL version 3 (LGPL-3.0-only); third-party parts: see Qt/SOURCE.txt" "${_qt_licence_files}")
add_row("Microsoft Visual C++ runtime (app-local)" "Visual Studio 2022 redistributable"
        "Microsoft Software License Terms (Distributable Code)" "MSVC-Runtime.txt")

# Libraries fetched by CMake (build/dependencies/cache/<dir>-src). Each is linked into the programs (statically today).
#   library(<name> <cache dir> <licence label> <url> <source licence files...>)
# The licence files are copied as <name>.txt (or <name>/<file> when there are several); with none, a placeholder
# says so and the library is listed as missing.
function(library name dir label url)
    set(_src "${CACHE_DIR}/${dir}-src")
    if(NOT EXISTS "${_src}")
        message(WARNING "${name}: ${_src} not found")
        set(MISSING_LICENCES ${MISSING_LICENCES} "${name} (source not fetched)" PARENT_SCOPE)
        return()
    endif()
    git_commit("${_src}" _commit)
    if(_commit)
        set(_version "commit ${_commit}")
    else()
        set(_version "${LIB_VERSION_${name}}")
    endif()
    set(_found)
    foreach(_candidate ${ARGN})
        if(EXISTS "${_src}/${_candidate}")
            list(APPEND _found "${_candidate}")
        endif()
    endforeach()
    list(LENGTH _found _count)
    set(_files)
    if(_count EQUAL 1)
        configure_file("${_src}/${_found}" "${LICENSES}/${name}.txt" COPYONLY)
        set(_files "${name}.txt")
    elseif(_count GREATER 1)
        foreach(_file ${_found})
            get_filename_component(_base "${_file}" NAME)
            configure_file("${_src}/${_file}" "${LICENSES}/${name}/${_base}" COPYONLY)
            list(APPEND _files "${name}/${_base}")
        endforeach()
    else()
        file(WRITE "${LICENSES}/${name}.txt"
            "${name}\n${url}\n${_version}\n\n"
            "The source of this library has no licence file at this commit.\n"
            "Licence: not stated yet${LIB_HINT_${name}}.\n")
        set(_files "${name}.txt (placeholder)")
        set(label "not stated (no licence file in the source)${LIB_HINT_${name}}")
        set(MISSING_LICENCES ${MISSING_LICENCES} "${name}" PARENT_SCOPE)
    endif()
    if(NOT label)
        set(label "see the licence file")
    endif()
    add_row("${name} (${url})" "${_version}" "${label}" "${_files}")
    set(TABLE_ROWS "${TABLE_ROWS}" PARENT_SCOPE)
endfunction()

# What the README of a library without a licence file says (shown with the placeholder).
set(LIB_HINT_CrashReport "; its README says MIT")
set(LIB_HINT_RibbonWidget "; its README says GNU LGPL v3.0 and names a LICENSE.md that is missing, and its icons are from icons8.com")
# Libraries fetched as an archive (no git commit).
set(LIB_VERSION_Boost.Nowide "v11.3.1 (release archive nowide_standalone_v11.3.1.tar.gz)")

library(AppSettings appsettings "" "https://github.com/KROIA/AppSettings" LICENSE LICENSE.md LICENSE.txt)
library(CommandLineParser commandlineparser "" "https://github.com/KROIA/CommandLineParser" LICENSE LICENSE.md LICENSE.txt)
library(CrashReport crashreport "" "https://github.com/KROIA/CrashReport" LICENSE LICENSE.md LICENSE.txt)
library(Logger logger "" "https://github.com/KROIA/Logger" LICENSE LICENSE.md LICENSE.txt)
library(QtLLM qtllm "" "https://github.com/KROIA/QtLLM" LICENSE LICENSE.md LICENSE.txt)
library(RibbonWidget ribbonwidget "" "https://github.com/KROIA/RibbonWidget" LICENSE LICENSE.md LICENSE.txt)
library(ScriptHost scripthost "MIT" "https://github.com/KROIA/ScriptHost (fetched by QtLLM; the script engine of the programs, T-202)" LICENSE LICENSE.md LICENSE.txt)
library(Eigen eigen "Mozilla Public License 2.0 (MPL-2.0); see Eigen/COPYING.README for the few files under other licences"
        "https://gitlab.com/libeigen/eigen (tag 3.4.0; header-only)"
        COPYING.MPL2 COPYING.README COPYING.BSD COPYING.APACHE COPYING.MINPACK COPYING.LGPL COPYING.GPL)
library(OpenXLSX openxlsx "BSD 3-Clause" "https://github.com/troldal/OpenXLSX (branch master)" LICENSE.md LICENSE)
library(pugixml pugixml_fetch "MIT" "https://github.com/zeux/pugixml (tag v1.15; fetched by OpenXLSX)" LICENSE.md LICENSE)
library(miniz miniz_fetch "MIT" "https://github.com/richgel999/miniz (tag 3.0.2; fetched by OpenXLSX)" LICENSE)
library(Boost.Nowide nowide_fetch "Boost Software License 1.0" "https://github.com/boostorg/nowide (fetched by OpenXLSX)" LICENSE)
if(CACHE_CS_PROFILING)
    library(easy_profiler easy_profiler "MIT or Apache 2.0 (dual licence)" "https://github.com/yse/easy_profiler (tag v2.1.0)"
            LICENSE.MIT LICENSE.APACHE)
endif()

set(COMPONENT_TABLE "${TABLE_ROWS}")
string(REGEX REPLACE "\n+$" "" COMPONENT_TABLE "${COMPONENT_TABLE}")
configure_file("${TEMPLATE_DIR}/README.txt.in" "${LICENSES}/README.txt" @ONLY)

# ---------------------------------------------------------------- zip and summary
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${PACKAGE_NAME}.zip" --format=zip "${PACKAGE_NAME}"
    WORKING_DIRECTORY "${PORTABLE_ROOT}" RESULT_VARIABLE _result)
if(NOT _result EQUAL 0)
    message(WARNING "Could not write ${PACKAGE_NAME}.zip")
endif()

if(MISSING_LICENCES)
    string(REPLACE ";" ", " _missing "${MISSING_LICENCES}")
    message(WARNING "No licence file for: ${_missing} (placeholders written; see licenses/README.txt)")
endif()
message(STATUS "Done: ${OUT}")
message(STATUS "      ${PORTABLE_ROOT}/${PACKAGE_NAME}.zip")
