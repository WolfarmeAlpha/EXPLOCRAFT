cmake_minimum_required(VERSION 3.22)
project(explocraft C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)

# Always optimise: a -O0 debug build would be far too slow for a game.
set(CMAKE_C_FLAGS_DEBUG "-O2")
set(CMAKE_CXX_FLAGS_DEBUG "-O2")

# raylib source is cloned into ./raylib by the GitHub Actions workflow.
set(RAYLIB_SRC ${CMAKE_CURRENT_SOURCE_DIR}/raylib/src)
if(NOT ANDROID_NDK)
  set(ANDROID_NDK ${CMAKE_ANDROID_NDK})
endif()
set(GLUE ${ANDROID_NDK}/sources/android/native_app_glue)

add_library(main SHARED
  main.cpp
  ${RAYLIB_SRC}/rcore.c
  ${RAYLIB_SRC}/rshapes.c
  ${RAYLIB_SRC}/rtextures.c
  ${RAYLIB_SRC}/rtext.c
  ${RAYLIB_SRC}/rmodels.c
  ${RAYLIB_SRC}/raudio.c
  ${RAYLIB_SRC}/utils.c
  ${GLUE}/android_native_app_glue.c)

target_compile_definitions(main PRIVATE PLATFORM_ANDROID GRAPHICS_API_OPENGL_ES2 RL_CULL_DISTANCE_NEAR=0.1 RL_CULL_DISTANCE_FAR=400.0 "rlSetClipPlanes(a,b)=")
target_include_directories(main PRIVATE ${RAYLIB_SRC} ${GLUE})
target_compile_options(main PRIVATE -ffunction-sections -fdata-sections -w)
target_link_options(main PRIVATE -u ANativeActivity_onCreate)
target_link_libraries(main log android EGL GLESv2 OpenSLES dl m c)
