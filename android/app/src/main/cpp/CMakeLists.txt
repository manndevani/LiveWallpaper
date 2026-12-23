# The wallpaper engine: linux/gl.c and linux/config.c as they are, the shaders of
# shaders/glsl, and engine.c, which draws them on Android's surfaces.
cmake_minimum_required(VERSION 3.22)
project(livewall C)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)

# builtin_shaders.h, as linux/embed.sh makes it (which needs a Unix shell).
set(OUT "#pragma once\n")
foreach(NAME prelude epilogue aurora dunes nightsky wave ripples glowgrid)
  set(FILE "${ROOT}/shaders/glsl/${NAME}.glsl")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FILE}")
  file(READ "${FILE}" TEXT)
  string(REPLACE "\r" "" TEXT "${TEXT}")
  string(REGEX REPLACE "[ \t]*//[^\n]*" "" TEXT "${TEXT}") # comments stay out
  string(REPLACE "\\" "\\\\" TEXT "${TEXT}")
  string(REPLACE "\"" "\\\"" TEXT "${TEXT}")
  string(REPLACE "\n" "\\n\" \\\n    \"" TEXT "${TEXT}")
  string(TOUPPER "${NAME}" UPPER)
  string(APPEND OUT "#define SRC_${UPPER} \\\n    \"${TEXT}\"\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/builtin_shaders.h" CONTENT "${OUT}")

add_library(livewall SHARED engine.c "${ROOT}/linux/gl.c" "${ROOT}/linux/config.c")
target_include_directories(livewall PRIVATE "${ROOT}/linux" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(livewall PRIVATE _GNU_SOURCE LW_VERSION="${LW_VERSION}")
target_compile_options(livewall PRIVATE -std=c11 -O2 -Wall -Wextra -fvisibility=hidden -ffunction-sections -fdata-sections)
target_link_options(livewall PRIVATE -Wl,--gc-sections -Wl,-z,max-page-size=16384)
target_link_libraries(livewall android log jnigraphics EGL GLESv2 m)
