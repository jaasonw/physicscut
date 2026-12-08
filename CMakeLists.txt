cmake_minimum_required(VERSION 3.28)
project(physicscut VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Network)
find_package(whisper REQUIRED)
find_package(parakeet REQUIRED)
find_package(llama REQUIRED)
# llama.cpp's multimodal lib ships without a CMake package.
find_library(MTMD_LIBRARY mtmd REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

add_library(physicscut_flags INTERFACE)
target_compile_options(physicscut_flags INTERFACE
  -Wall -Wextra -Wpedantic -Werror
  -Wconversion -Wsign-conversion
  -Wdangling -Wdangling-gsl -Wreturn-stack-address
  -ftrivial-auto-var-init=pattern
  # Trap mode needs no sanitizer runtime, which mingw clang lacks.
  $<$<CONFIG:Debug>:-fsanitize=undefined -fsanitize-trap=undefined>)
if(APPLE)
  target_compile_definitions(physicscut_flags INTERFACE
    _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
else()
  target_compile_definitions(physicscut_flags INTERFACE _GLIBCXX_ASSERTIONS)
endif()

add_library(physicscut_core STATIC src/edit.cpp src/export_plan.cpp src/captions.cpp
  src/peaks.cpp)
target_link_libraries(physicscut_core PUBLIC physicscut_flags)
target_include_directories(physicscut_core PUBLIC src)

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
    src/stt.h src/stt.cpp src/diarizer.h src/diarizer.cpp
    src/remote_stt.h src/remote_stt.cpp
    src/waveform.h src/waveform.cpp src/history.h src/history.cpp
  RESOURCES assets/fonts/Geist.ttf assets/fonts/GeistMono.ttf)
# transcribe.cpp is loaded at runtime; only its header is needed here.
target_include_directories(physicscut_ui PRIVATE third_party/transcribe/include)
target_link_libraries(physicscut_ui PRIVATE Qt6::Quick Qt6::Network physicscut_core whisper parakeet
  llama ${MTMD_LIBRARY})

qt_add_executable(physicscut WIN32 src/main.cpp)
target_link_libraries(physicscut PRIVATE Qt6::Quick physicscut_uiplugin physicscut_flags)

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

qt_add_executable(remote_stt_test tests/remote_stt_test.cpp)
target_link_libraries(remote_stt_test PRIVATE Qt6::Test Qt6::Network physicscut_ui physicscut_core)
add_test(NAME remote_stt COMMAND remote_stt_test)

set(PHYSICSCUT_TEST_MODELS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/models CACHE PATH
  "Models for transcribe_test (point at a local copy when the source is on a slow share)")
qt_add_executable(transcribe_test tests/transcribe_test.cpp)
target_compile_definitions(transcribe_test PRIVATE
  PHYSICSCUT_MODELS_DIR="${PHYSICSCUT_TEST_MODELS_DIR}"
  PHYSICSCUT_SPEECH="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/speech.opus"
  PHYSICSCUT_TWO_SPEAKERS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/two_speakers.opus")
target_link_libraries(transcribe_test PRIVATE Qt6::Test Qt6::Quick physicscut_ui physicscut_core)
add_test(NAME transcribe COMMAND transcribe_test)

qt_add_executable(ui_test tests/ui_test.cpp)
target_compile_definitions(ui_test PRIVATE
  QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(ui_test PRIVATE Qt6::QuickTest physicscut_uiplugin physicscut_flags)
add_test(NAME ui COMMAND ui_test -o -,txt)
set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Qt's import scan walks the whole source tree (clips, models, build dirs):
# minutes over SMB. Qt is shared and Q_IMPORT_QML_PLUGIN pulls in our module.
set_target_properties(physicscut export_test remote_stt_test transcribe_test ui_test PROPERTIES
  QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
