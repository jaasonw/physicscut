cmake_minimum_required(VERSION 3.28)
project(pbsub VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick)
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

qt_add_executable(pbsub WIN32 src/main.cpp)
set_source_files_properties(src/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(pbsub
  URI Pbsub
  QML_FILES src/Main.qml src/Theme.qml)
target_link_libraries(pbsub PRIVATE Qt6::Quick pbsub_flags)
