# Copies minimal non-system runtime DLLs and ffmpeg/ffprobe next to physicscut.exe.
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
if(NOT DEFINED EXE OR NOT DEFINED STT_EXE OR NOT DEFINED OUT_DIR OR NOT DEFINED DEPS_BIN_DIR OR NOT DEFINED BIN_DIR)
  message(FATAL_ERROR "stage_portable.cmake requires EXE, STT_EXE, OUT_DIR, DEPS_BIN_DIR, and BIN_DIR")
endif()

function(stage_file src dst)
  if(NOT EXISTS "${dst}" OR "${src}" IS_NEWER_THAN "${dst}")
    file(COPY_FILE "${src}" "${dst}")
  endif()
endfunction()

# ggml's backend plugins are loaded at runtime, so resolve their imports too.
file(GLOB extra_modules "${OUT_DIR}/ggml-*.dll")

file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES "${EXE}" "${STT_EXE}"
  MODULES ${extra_modules}
  DIRECTORIES "${DEPS_BIN_DIR}" "${BIN_DIR}"
  RESOLVED_DEPENDENCIES_VAR resolved
  UNRESOLVED_DEPENDENCIES_VAR unresolved
  CONFLICTING_DEPENDENCIES_PREFIX conflicting
  PRE_EXCLUDE_REGEXES
    "^api-ms-.*"
    "^ext-ms-.*"
    "^vulkan-1\\.dll$"
  POST_EXCLUDE_REGEXES
    ".*[\\\\/][Ww][Ii][Nn][Dd][Oo][Ww][Ss][\\\\/].*"
)

foreach(dep IN LISTS resolved)
  get_filename_component(name "${dep}" NAME)
  if(NOT dep STREQUAL "${OUT_DIR}/${name}")
    stage_file("${dep}" "${OUT_DIR}/${name}")
  endif()
endforeach()

foreach(name IN LISTS conflicting_FILENAMES)
  if(EXISTS "${BIN_DIR}/${name}")
    stage_file("${BIN_DIR}/${name}" "${OUT_DIR}/${name}")
  endif()
endforeach()

# Prefer standalone static ffmpeg/ffprobe (e.g. WinGet Gyan.FFmpeg) over MSYS2's
# shared build, which would pull ~20 extra DLLs.
set(ffmpeg_hints)
if(DEFINED ENV{LOCALAPPDATA})
  file(GLOB winget_bins
    "$ENV{LOCALAPPDATA}/Microsoft/WinGet/Packages/*FFmpeg*/*/bin"
    "$ENV{LOCALAPPDATA}/Microsoft/WinGet/Links")
  list(APPEND ffmpeg_hints ${winget_bins})
endif()

foreach(tool ffmpeg ffprobe)
  unset(_tool_path CACHE)
  find_program(_tool_path
    NAMES ${tool}.exe
    HINTS ${ffmpeg_hints}
    NO_DEFAULT_PATH)
  if(NOT _tool_path)
    find_program(_tool_path NAMES ${tool}.exe)
  endif()
  if(_tool_path)
    file(REAL_PATH "${_tool_path}" _real_tool)
    stage_file("${_real_tool}" "${OUT_DIR}/${tool}.exe")
  else()
    message(STATUS "Portable staging: ${tool}.exe not found; place it beside physicscut.exe or on PATH")
  endif()
endforeach()
