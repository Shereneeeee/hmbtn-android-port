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

add_library(hmbtn_port SHARED
    main.cpp
    ps1_crash_logger.cpp
    ps1_memory.cpp
    ps1_gte.cpp
    ps1_gpu_gles3.cpp
    ps1_spu_aaudio.cpp
    ps1_cdrom_assets.cpp
    ps1_pad.cpp
    ps1_touch_overlay.cpp
    ps1_credit_overlay.cpp
    hmbtn_exe_loader.cpp
    hmbtn_game.cpp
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
    android
    log
    dl
    EGL
    GLESv3
    aaudio
    mediandk
)
