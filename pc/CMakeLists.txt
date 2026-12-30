cmake_minimum_required(VERSION 3.18)
project(driftless_pc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig QUIET)
find_package(Threads REQUIRED)

if(PkgConfig_FOUND AND NOT WIN32)
    pkg_check_modules(OPUS opus)
    pkg_check_modules(PULSE_SIMPLE libpulse-simple)
endif()

if(NOT OPUS_FOUND)
    message(STATUS "System libopus-dev not found; fetching official Xiph Opus v1.5.2...")
    include(FetchContent)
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
    FetchContent_MakeAvailable(opus)
endif()

if(WIN32)
    add_executable(driftless-pc src/windows/main.cpp)
    target_include_directories(driftless-pc PRIVATE ../common)
    target_compile_definitions(driftless-pc PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(driftless-pc PRIVATE opus ws2_32 ole32 bcrypt uuid)
    option(DRIFTLESS_BUILD_TESTS "Build Windows sender tests" ON)
    if(DRIFTLESS_BUILD_TESTS)
        enable_testing()
        add_executable(windows-stream-test tests/windows_stream.cpp)
        target_include_directories(windows-stream-test PRIVATE ../common src/windows)
        target_link_libraries(windows-stream-test PRIVATE opus)
        add_test(NAME windows-stream COMMAND windows-stream-test)
    endif()
    return()
endif()

add_executable(driftless-pc
    src/main.cpp
    src/pulse_capture.cpp
    src/pulse_mic.cpp
    src/opus_codec.cpp
    src/net_sender.cpp
)

target_include_directories(driftless-pc PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../common
)

target_compile_options(driftless-pc PRIVATE -O3 -Wall -Wextra)

if(OPUS_FOUND)
    target_include_directories(driftless-pc PRIVATE ${OPUS_INCLUDE_DIRS})
    target_link_libraries(driftless-pc PRIVATE ${OPUS_LIBRARIES})
else()
    target_link_libraries(driftless-pc PRIVATE opus)
endif()

if(PULSE_SIMPLE_FOUND)
    target_compile_definitions(driftless-pc PRIVATE DRIFTLESS_USE_PULSE_HEADERS=1)
    target_include_directories(driftless-pc PRIVATE ${PULSE_SIMPLE_INCLUDE_DIRS})
    target_link_libraries(driftless-pc PRIVATE ${PULSE_SIMPLE_LIBRARIES})
else()
    message(STATUS "System libpulse-dev not found; using dynamic libpulse-simple.so.0 loader.")
    target_compile_definitions(driftless-pc PRIVATE DRIFTLESS_USE_PULSE_HEADERS=0)
endif()

target_link_libraries(driftless-pc PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
