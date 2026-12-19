cmake_minimum_required(VERSION 3.28)
project(physicscut VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PHYSICSCUT_PORTABLE "Stage portable runtime DLLs and ffmpeg beside the executable" ON)
set(PHYSICSCUT_DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build/deps/install" CACHE PATH
  "ggml, whisper.cpp, llama.cpp and transcribe.cpp from scripts/build-deps.sh")

# Default Windows builds use MSYS2 clang64 static Qt when available.
if(WIN32 AND NOT CMAKE_PREFIX_PATH AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug"
   AND EXISTS "C:/msys64/clang64/qt6-static")
  list(PREPEND CMAKE_PREFIX_PATH "C:/msys64/clang64/qt6-static" "C:/msys64/clang64")
endif()

# MSYS2's static Qt plays video through Media Foundation only, which fails on
# AV1. scripts/build-static-qt-ffmpeg.sh builds a copy with the FFmpeg backend.
set(PHYSICSCUT_QT_DIR "$ENV{PHYSICSCUT_QT_DIR}" CACHE PATH
  "Static Qt with the FFmpeg media backend, used instead of MSYS2 qt6-static")
if(PHYSICSCUT_QT_DIR)
  list(TRANSFORM CMAKE_PREFIX_PATH REPLACE "^.*/qt6-static$" "${PHYSICSCUT_QT_DIR}")
  # Qt's FindFFmpeg otherwise looks where the Qt copy was built.
  set(FFMPEG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ffmpeg-lgpl/windows-x86_64-clang64"
    CACHE PATH "FFmpeg the Qt FFmpeg media backend links")
endif()

list(PREPEND CMAKE_PREFIX_PATH "${PHYSICSCUT_DEPS_DIR}")
if(APPLE)
  set(CMAKE_BUILD_RPATH "@executable_path")
elseif(UNIX)
  set(CMAKE_BUILD_RPATH "$ORIGIN")
endif()

# Prefer static archives (.a) over import libs (.dll.a) when building against
# static Qt so zlib/png/freetype/harfbuzz/pcre2/b2/brotli link into the exe.
if(WIN32 AND "${CMAKE_PREFIX_PATH}" MATCHES "qt6-static")
  set(CMAKE_FIND_LIBRARY_SUFFIXES .a .dll.a)
  set(PKG_CONFIG_ARGN "--static")
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Network)
find_package(whisper REQUIRED)
find_package(parakeet REQUIRED)
find_package(llama REQUIRED)
# llama.cpp's multimodal lib and transcribe.cpp ship without CMake packages.
find_library(MTMD_LIBRARY mtmd REQUIRED)
find_library(MTMD_HASH_LIBRARY vendor-hash REQUIRED)
find_library(TRANSCRIBE_LIBRARY transcribe REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

add_library(physicscut_flags INTERFACE)
target_compile_options(physicscut_flags INTERFACE
  -Wall -Wextra -Wpedantic -Werror
  -Wconversion -Wsign-conversion
  -Wdangling -Wdangling-gsl -Wreturn-stack-address
  -ftrivial-auto-var-init=pattern
  # Trap mode needs no sanitizer runtime, which mingw clang lacks.
  $<$<CONFIG:Debug>:-fsanitize=undefined -fsanitize-trap=undefined>)
if(MINGW)
  # No libc++.dll or libunwind.dll beside the exe.
  target_link_options(physicscut_flags INTERFACE -static-libstdc++ -static-libgcc)
endif()
# Static deps (FFmpeg) carry DWARF; a shipped exe doesn't need it.
if(NOT APPLE)
  target_link_options(physicscut_flags INTERFACE $<$<CONFIG:Release>:-s>)
endif()
if(APPLE)
  target_compile_definitions(physicscut_flags INTERFACE
    _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
else()
  target_compile_definitions(physicscut_flags INTERFACE
    _GLIBCXX_ASSERTIONS
    _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
endif()

add_library(physicscut_core STATIC src/edit.cpp src/export_plan.cpp src/captions.cpp
  src/peaks.cpp)
target_link_libraries(physicscut_core PUBLIC physicscut_flags)
target_include_directories(physicscut_core PUBLIC src)

# Wire format shared by the app and physicscut-stt.
add_library(physicscut_api STATIC src/stt_api.cpp)
target_link_libraries(physicscut_api PUBLIC Qt6::Core physicscut_core)

# QML lives in a static module so tests can import it too.
qt_add_library(physicscut_ui STATIC)
set_source_files_properties(src/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(physicscut_ui
  URI Physicscut
  # Nested under qml/ so Physicscut/ does not collide with physicscut on APFS.
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/qml/Physicscut
  QML_FILES src/Main.qml src/Theme.qml src/Btn.qml src/Check.qml src/Select.qml src/Toggle.qml
    src/TitleBar.qml src/TimelineBar.qml src/ExportDialog.qml
    src/CaptionsPanel.qml
  SOURCES src/timeline.h src/timeline.cpp src/exporter.h src/exporter.cpp
    src/caption_list.h src/caption_list.cpp src/transcriber.h src/transcriber.cpp
    src/remote_stt.h src/remote_stt.cpp
    src/waveform.h src/waveform.cpp src/history.h src/history.cpp
    src/thumbs.h src/thumbs.cpp
  RESOURCES assets/fonts/Geist.ttf assets/fonts/GeistMono.ttf)
target_link_libraries(physicscut_ui PRIVATE Qt6::Quick Qt6::Network physicscut_core
  physicscut_api)

# Local speech-to-text server; the app starts it for local models.
qt_add_executable(physicscut-stt src/stt_server.cpp src/stt.cpp src/diarizer.cpp)
target_include_directories(physicscut-stt PRIVATE src third_party/transcribe/include)
target_link_libraries(physicscut-stt PRIVATE Qt6::Network physicscut_api physicscut_core
  physicscut_flags whisper parakeet ${MTMD_LIBRARY} ${MTMD_HASH_LIBRARY} llama
  ${TRANSCRIBE_LIBRARY} ggml::ggml)

qt_add_executable(physicscut WIN32 src/main.cpp)
target_link_libraries(physicscut PRIVATE Qt6::Quick physicscut_uiplugin physicscut_flags)
add_dependencies(physicscut physicscut-stt)

get_target_property(PHYSICSCUT_QT_TYPE Qt6::Core TYPE)
if(PHYSICSCUT_QT_TYPE STREQUAL "STATIC_LIBRARY")
  find_package(Qt6 6.8 REQUIRED COMPONENTS
    QmlCore Multimedia QuickControls2 QuickControls2Basic
    QuickDialogs2 QuickLayouts)
  set(PHYSICSCUT_STATIC_QML_PLUGINS
    Qt6::Multimedia
    Qt6::Network
    Qt6::qmlplugin Qt6::qmlplugin_init
    Qt6::modelsplugin Qt6::modelsplugin_init
    Qt6::qtqmlcoreplugin Qt6::qtqmlcoreplugin_init
    Qt6::qtquick2plugin Qt6::qtquick2plugin_init
    Qt6::quickwindow Qt6::quickwindow_init
    Qt6::qtquickcontrols2plugin Qt6::qtquickcontrols2plugin_init
    Qt6::qtquickcontrols2implplugin Qt6::qtquickcontrols2implplugin_init
    Qt6::qtquickcontrols2basicstyleplugin Qt6::qtquickcontrols2basicstyleplugin_init
    Qt6::qtquickcontrols2basicstyleimplplugin Qt6::qtquickcontrols2basicstyleimplplugin_init
    Qt6::qtquicktemplates2plugin Qt6::qtquicktemplates2plugin_init
    Qt6::qtquickdialogsplugin Qt6::qtquickdialogsplugin_init
    Qt6::qtquickdialogs2quickimplplugin Qt6::qtquickdialogs2quickimplplugin_init
    Qt6::qquicklayoutsplugin Qt6::qquicklayoutsplugin_init
    Qt6::quickmultimedia Qt6::quickmultimedia_init)
  if(WIN32)
    # harfbuzz-config.cmake hardcodes its DLL; switch to libharfbuzz.a so
    # harfbuzz, freetype, glib, png, zlib, brotli, bz2, and pcre2 all link in.
    find_library(HARFBUZZ_STATIC_LIB libharfbuzz.a)
    if(TARGET harfbuzz::harfbuzz AND HARFBUZZ_STATIC_LIB)
      set_target_properties(harfbuzz::harfbuzz PROPERTIES
        IMPORTED_LOCATION "${HARFBUZZ_STATIC_LIB}"
        IMPORTED_IMPLIB "${HARFBUZZ_STATIC_LIB}")
      foreach(_hb_dep freetype bz2 png16 z brotlidec brotlicommon
                      glib-2.0 intl iconv pcre2-8 graphite2)
        find_library(_hb_lib_${_hb_dep} NAMES lib${_hb_dep}.a ${_hb_dep})
        if(_hb_lib_${_hb_dep})
          list(APPEND _hb_deps ${_hb_lib_${_hb_dep}})
        endif()
      endforeach()
      # On the target, not the app, so every test that pulls harfbuzz links.
      set_property(TARGET harfbuzz::harfbuzz APPEND PROPERTY
        INTERFACE_LINK_LIBRARIES ${_hb_deps} usp10 rpcrt4 shlwapi)
    endif()
  endif()
  target_link_libraries(physicscut PRIVATE ${PHYSICSCUT_STATIC_QML_PLUGINS})
  if(TARGET Qt6::QFFmpegMediaPlugin)
    set(PHYSICSCUT_MEDIA_PLUGINS EXCLUDE Qt6::QWindowsMediaPlugin)
  else()
    message(WARNING "Static Qt has no FFmpeg media backend: AV1 will not "
      "play in the preview. See scripts/build-static-qt-ffmpeg.sh.")
  endif()
  # Use native Windows Schannel TLS (no OpenSSL DLLs) and skip unused image
  # format plugins (jpeg/tiff/webp).
  qt_import_plugins(physicscut
    EXCLUDE_BY_TYPE imageformats tls
    INCLUDE Qt6::QSchannelBackendPlugin ${PHYSICSCUT_MEDIA_PLUGINS})
endif()

# ggml and its backend plugins load from beside the exe (tests share the dir).
# Of the CPU variants, ship the baseline and AVX2 ones.
if(WIN32)
  file(GLOB PHYSICSCUT_GGML_LIBS "${PHYSICSCUT_DEPS_DIR}/bin/ggml*.dll")
else()
  file(GLOB PHYSICSCUT_GGML_LIBS
    "${PHYSICSCUT_DEPS_DIR}/lib/libggml*${CMAKE_SHARED_LIBRARY_SUFFIX}*"
    "${PHYSICSCUT_DEPS_DIR}/lib/libggml*.so"
    "${PHYSICSCUT_DEPS_DIR}/bin/libggml*.so")
endif()
set(_ggml_cpu ${PHYSICSCUT_GGML_LIBS})
list(FILTER _ggml_cpu INCLUDE REGEX "ggml-cpu-(x64|haswell)\\.")
list(FILTER PHYSICSCUT_GGML_LIBS EXCLUDE REGEX "ggml-cpu-")
list(APPEND PHYSICSCUT_GGML_LIBS ${_ggml_cpu})
add_custom_command(TARGET physicscut-stt POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PHYSICSCUT_GGML_LIBS}
    $<TARGET_FILE_DIR:physicscut-stt>
  COMMENT "Staging ggml next to physicscut-stt")

if(WIN32 AND PHYSICSCUT_PORTABLE)
  get_filename_component(PHYSICSCUT_TOOLCHAIN_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
  add_custom_command(TARGET physicscut POST_BUILD
    COMMAND ${CMAKE_COMMAND}
      -DEXE=$<TARGET_FILE:physicscut>
      -DSTT_EXE=$<TARGET_FILE:physicscut-stt>
      -DOUT_DIR=$<TARGET_FILE_DIR:physicscut>
      -DDEPS_BIN_DIR=${PHYSICSCUT_DEPS_DIR}/bin
      -DBIN_DIR=${PHYSICSCUT_TOOLCHAIN_BIN_DIR}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage_portable.cmake
    COMMENT "Staging portable runtime next to physicscut.exe")
endif()

enable_testing()
add_executable(edit_test tests/edit_test.cpp)
target_link_libraries(edit_test PRIVATE physicscut_core)
add_test(NAME edit COMMAND edit_test)
add_executable(export_plan_test tests/export_plan_test.cpp)
target_link_libraries(export_plan_test PRIVATE physicscut_core)
add_test(NAME export_plan COMMAND export_plan_test)
add_executable(captions_test tests/captions_test.cpp)
target_link_libraries(captions_test PRIVATE physicscut_core)
add_test(NAME captions COMMAND captions_test)

find_package(Qt6 REQUIRED COMPONENTS QuickTest Test)
qt_add_executable(export_test tests/export_test.cpp)
target_link_libraries(export_test PRIVATE Qt6::Test Qt6::Quick physicscut_ui physicscut_core)
add_test(NAME export COMMAND export_test)

qt_add_executable(stt_api_test tests/stt_api_test.cpp)
target_link_libraries(stt_api_test PRIVATE Qt6::Test physicscut_api physicscut_flags)
add_test(NAME stt_api COMMAND stt_api_test)

qt_add_executable(stt_server_test tests/stt_server_test.cpp)
target_compile_definitions(stt_server_test PRIVATE
  PHYSICSCUT_MODELS_DIR="${PHYSICSCUT_TEST_MODELS_DIR}"
  PHYSICSCUT_SPEECH="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/speech.opus")
target_link_libraries(stt_server_test PRIVATE Qt6::Test Qt6::Network physicscut_api
  physicscut_core physicscut_flags)
add_dependencies(stt_server_test physicscut-stt)
add_test(NAME stt_server COMMAND stt_server_test)

qt_add_executable(remote_stt_test tests/remote_stt_test.cpp)
target_link_libraries(remote_stt_test PRIVATE Qt6::Test Qt6::Network physicscut_ui physicscut_api
  physicscut_core)
add_test(NAME remote_stt COMMAND remote_stt_test)

set(PHYSICSCUT_TEST_MODELS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/models CACHE PATH
  "Models for transcribe_test (point at a local copy when the source is on a slow share)")
qt_add_executable(transcribe_test tests/transcribe_test.cpp)
target_compile_definitions(transcribe_test PRIVATE
  PHYSICSCUT_MODELS_DIR="${PHYSICSCUT_TEST_MODELS_DIR}"
  PHYSICSCUT_SPEECH="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/speech.opus"
  PHYSICSCUT_TWO_SPEAKERS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/two_speakers.opus")
target_link_libraries(transcribe_test PRIVATE Qt6::Test Qt6::Quick physicscut_ui physicscut_core)
add_dependencies(transcribe_test physicscut-stt)
add_test(NAME transcribe COMMAND transcribe_test)

qt_add_executable(ui_test tests/ui_test.cpp)
target_compile_definitions(ui_test PRIVATE
  QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(ui_test PRIVATE Qt6::QuickTest physicscut_uiplugin physicscut_flags)
if(PHYSICSCUT_QT_TYPE STREQUAL "STATIC_LIBRARY")
  target_link_libraries(ui_test PRIVATE ${PHYSICSCUT_STATIC_QML_PLUGINS}
    Qt6::QuickTestplugin Qt6::QuickTestplugin_init)
  qt_import_plugins(ui_test
    EXCLUDE_BY_TYPE imageformats tls
    INCLUDE Qt6::QSchannelBackendPlugin Qt6::QOffscreenIntegrationPlugin)
endif()
add_test(NAME ui COMMAND ui_test -o -,txt)
set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Qt's import scan walks the whole source tree (clips, models, build dirs):
# minutes over SMB. Qt is shared and Q_IMPORT_QML_PLUGIN pulls in our module.
set_target_properties(physicscut export_test remote_stt_test transcribe_test ui_test PROPERTIES
  QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
if(PHYSICSCUT_QT_TYPE STREQUAL "STATIC_LIBRARY")
  # Same plugin trim as the app; static libtiff's own deps aren't linked.
  foreach(_t export_test remote_stt_test transcribe_test physicscut-stt stt_api_test stt_server_test)
    qt_import_plugins(${_t} EXCLUDE_BY_TYPE imageformats tls
      INCLUDE Qt6::QSchannelBackendPlugin)
  endforeach()
endif()
