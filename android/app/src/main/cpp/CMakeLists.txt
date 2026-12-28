cmake_minimum_required(VERSION 3.22.1)
project(driftless_audio LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Ensure Opus and Oboe always run with -O3 even in Debug APK builds for zero-lag audio
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O3")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O3")

include(FetchContent)

# Google Oboe (AAudio low-latency backend)
FetchContent_Declare(
    oboe
    GIT_REPOSITORY https://github.com/google/oboe.git
    GIT_TAG 1.9.3
    GIT_SHALLOW TRUE
)

# Xiph Opus (Decoder + In-Band FEC + PLC)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    opus
    GIT_REPOSITORY https://github.com/xiph/opus.git
    GIT_TAG v1.5.2
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(oboe opus)

add_library(driftless_audio SHARED
    audio_engine.cpp
    mic_capture.cpp
    net_receiver.cpp
    jni_bridge.cpp
)

target_include_directories(driftless_audio PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../common
)

target_compile_options(driftless_audio PRIVATE -O3 -Wall -Wextra)

target_link_libraries(driftless_audio PRIVATE
    oboe
    opus
    android
    log
)
