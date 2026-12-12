cmake_minimum_required(VERSION 3.22.1)
project(hmbtn_port LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    add_compile_options(-O3 -march=armv8-a+simd)
endif()

add_library(native_app_glue STATIC
    ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c
)
target_include_directories(native_app_glue PUBLIC
    ${ANDROID_NDK}/sources/android/native_app_glue
)

# PCSX-ReARMed is built by CI and dropped into jniLibs as libretro.so.
set(RETRO_CORE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/../jniLibs/${ANDROID_ABI}/libretro.so")
if(NOT EXISTS "${RETRO_CORE_LIB}")
    message(FATAL_ERROR
        "Missing libretro.so at ${RETRO_CORE_LIB}. "
        "Build PCSX-ReARMed (ndk-build, APP_ABI=${ANDROID_ABI}) and copy the resulting libretro.so there.")
endif()
add_library(retro_core SHARED IMPORTED)
set_target_properties(retro_core PROPERTIES IMPORTED_LOCATION "${RETRO_CORE_LIB}")

add_library(hmbtn_port SHARED
    main.cpp
    ps1_crash_logger.cpp
    ps1_pad.cpp
    ps1_touch_overlay.cpp
    ps1_credit_overlay.cpp
    hmbtn_asset_installer.cpp
    hmbtn_game.cpp
    retro_core.cpp
    retro_audio.cpp
    retro_video.cpp
)

target_include_directories(hmbtn_port PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ANDROID_NDK}/sources/android/native_app_glue
)

target_link_options(hmbtn_port PRIVATE
    "SHELL:-Wl,-u,ANativeActivity_onCreate"
)

target_link_libraries(hmbtn_port
    native_app_glue
    retro_core
    android
    log
    dl
    EGL
    GLESv3
    aaudio
)
