cmake_minimum_required(VERSION 3.20)

project(
    prism
    VERSION 0.1.0
    DESCRIPTION "High-performance zero-copy CLI archive and file inspector"
    LANGUAGES CXX
)
find_package(ZLIB REQUIRED)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(prism src/main.cpp src/cli.cpp
    src/core/mapped_file.cpp
    src/tui/terminal_guard.cpp
    src/tui/keyboard.cpp
    src/tui/renderer.cpp
    src/tui/archive_view.cpp
    src/formats/detector.cpp
    src/formats/image.cpp
    src/formats/archive.cpp
    src/formats/tar.cpp
    src/formats/zip.cpp
    src/engine/unpacker.cpp
    src/platform/fs_ops.cpp
    src/simd/newline.cpp
    src/tui/hex_view.cpp
    )

add_executable(prism_bench
    tests/bench_simd.cpp
    src/simd/newline.cpp
)
target_include_directories(prism_bench PRIVATE include src)
target_compile_options(prism_bench PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wold-style-cast -Wconversion
)

target_include_directories(prism PRIVATE
    include
    src
)

target_link_libraries(prism PRIVATE ZLIB::ZLIB)

target_compile_options(prism PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wnon-virtual-dtor
    -Wold-style-cast
    -Wconversion
)

option(ENABLE_SANITIZERS "Enable Address and Undefined Behavior Sanitizers" OFF)

if(ENABLE_SANITIZERS)
    message(STATUS "Sanitizers ENABLED (ASan + UBSan)")
    target_compile_options(prism PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(prism PRIVATE -fsanitize=address,undefined)
endif()

include(GNUInstallDirs)
install(TARGETS prism
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)