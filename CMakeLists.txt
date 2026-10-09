cmake_minimum_required(VERSION 3.28)
project(pbsub VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick)
find_package(whisper REQUIRED)
find_package(parakeet REQUIRED)
find_package(llama REQUIRED)
# llama.cpp's multimodal lib ships without a CMake package.
find_library(MTMD_LIBRARY mtmd REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

add_library(pbsub_flags INTERFACE)
target_compile_options(pbsub_flags INTERFACE
  -Wall -Wextra -Wpedantic -Werror
  -Wconversion -Wsign-conversion
  -Wdangling -Wdangling-gsl -Wreturn-stack-address
  -ftrivial-auto-var-init=pattern
  # Trap mode needs no sanitizer runtime, which mingw clang lacks.
  $<$<CONFIG:Debug>:-fsanitize=undefined -fsanitize-trap=undefined>)
target_compile_definitions(pbsub_flags INTERFACE _GLIBCXX_ASSERTIONS)

add_library(pbsub_core STATIC src/edit.cpp src/export_plan.cpp src/captions.cpp
  src/peaks.cpp)
target_link_libraries(pbsub_core PUBLIC pbsub_flags)
target_include_directories(pbsub_core PUBLIC src)

# QML lives in a static module so tests can import it too.
qt_add_library(pbsub_ui STATIC)
set_source_files_properties(src/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(pbsub_ui
  URI Pbsub
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Pbsub
  QML_FILES src/Main.qml src/Theme.qml src/Btn.qml src/Check.qml src/Select.qml src/Toggle.qml
    src/TitleBar.qml src/TimelineBar.qml src/ExportDialog.qml
    src/CaptionsPanel.qml
  SOURCES src/timeline.h src/timeline.cpp src/exporter.h src/exporter.cpp
    src/caption_list.h src/caption_list.cpp src/transcriber.h src/transcriber.cpp
    src/stt.h src/stt.cpp src/diarizer.h src/diarizer.cpp
    src/waveform.h src/waveform.cpp src/history.h src/history.cpp
  RESOURCES assets/fonts/Geist.ttf assets/fonts/GeistMono.ttf)
# transcribe.cpp is loaded at runtime; only its header is needed here.
target_include_directories(pbsub_ui PRIVATE third_party/transcribe/include)
target_link_libraries(pbsub_ui PRIVATE Qt6::Quick pbsub_core whisper parakeet
  llama ${MTMD_LIBRARY})

qt_add_executable(pbsub WIN32 src/main.cpp)
target_link_libraries(pbsub PRIVATE Qt6::Quick pbsub_uiplugin pbsub_flags)

enable_testing()
add_executable(edit_test tests/edit_test.cpp)
target_link_libraries(edit_test PRIVATE pbsub_core)
add_test(NAME edit COMMAND edit_test)
add_executable(export_plan_test tests/export_plan_test.cpp)
target_link_libraries(export_plan_test PRIVATE pbsub_core)
add_test(NAME export_plan COMMAND export_plan_test)
add_executable(captions_test tests/captions_test.cpp)
target_link_libraries(captions_test PRIVATE pbsub_core)
add_test(NAME captions COMMAND captions_test)

find_package(Qt6 REQUIRED COMPONENTS QuickTest Test)
qt_add_executable(export_test tests/export_test.cpp)
target_link_libraries(export_test PRIVATE Qt6::Test Qt6::Quick pbsub_ui pbsub_core)
add_test(NAME export COMMAND export_test)

set(PBSUB_TEST_MODELS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/models CACHE PATH
  "Models for transcribe_test (point at a local copy when the source is on a slow share)")
qt_add_executable(transcribe_test tests/transcribe_test.cpp)
target_compile_definitions(transcribe_test PRIVATE
  PBSUB_MODELS_DIR="${PBSUB_TEST_MODELS_DIR}"
  PBSUB_SPEECH="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/speech.opus"
  PBSUB_TWO_SPEAKERS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/two_speakers.opus")
target_link_libraries(transcribe_test PRIVATE Qt6::Test Qt6::Quick pbsub_ui pbsub_core)
add_test(NAME transcribe COMMAND transcribe_test)

qt_add_executable(ui_test tests/ui_test.cpp)
target_compile_definitions(ui_test PRIVATE
  QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_link_libraries(ui_test PRIVATE Qt6::QuickTest pbsub_uiplugin pbsub_flags)
add_test(NAME ui COMMAND ui_test -o -,txt)
set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Qt's import scan walks the whole source tree (clips, models, build dirs):
# minutes over SMB. Qt is shared and Q_IMPORT_QML_PLUGIN pulls in our module.
set_target_properties(pbsub export_test transcribe_test ui_test PROPERTIES
  QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
