cmake_minimum_required(VERSION 3.22)
project(rumble C)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# SDL3 diunduh otomatis saat build pertama. Versinya harus sama dengan Java di app/src/main/java/org/libsdl.
include(FetchContent)
FetchContent_Declare(sdl3
  URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.2.8.zip
  URL_HASH SHA256=50efc4716a134dd7d4f0dd8ea8d5774db9afd238c523ebb915568e32659ead6d)
FetchContent_MakeAvailable(sdl3)

# Optimasi lebih agresif untuk engine dan frontend (-O3 + LTO)
# LTO lewat lld; CMAKE_INTERPROCEDURAL_OPTIMIZATION di CMake 3.22 bisa memaksa ld.gold
add_compile_options(-O3 -flto=thin -funroll-loops -fomit-frame-pointer)
if(ANDROID AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  add_compile_options(-march=armv8-a+simd)
endif()
add_link_options(-flto=thin)

# Engine: source di folder utama repo
set(NR_BUILD_SDL OFF CACHE BOOL "" FORCE)
set(NR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../.. nr EXCLUDE_FROM_ALL)

if(ANDROID)
  add_library(main SHARED android_main.c)
else()
  add_executable(main android_main.c)
endif()
# Renderer GPU (OpenGL ES 3), dipakai ulang dari frontend PC
set(NR_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
target_sources(main PRIVATE
  ${NR_ROOT}/src/platform/sdl2/vb_opengl.c ${NR_ROOT}/src/platform/video.c
  ${NR_ROOT}/src/ui/canvas.c ${NR_ROOT}/src/ui/font8x8.c
  ${CMAKE_CURRENT_SOURCE_DIR}/debugkit/debugkit.c)
target_include_directories(main PRIVATE ${NR_ROOT}/src ${CMAKE_CURRENT_SOURCE_DIR}/debugkit)
target_compile_definitions(main PRIVATE NR_SDL3 NR_GLES)
target_link_libraries(main nrcore SDL3::SDL3 $<$<BOOL:${ANDROID}>:log>)
