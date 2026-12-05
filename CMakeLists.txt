# Zerocart - dedicated to the public domain under CC0 1.0 (see LICENSE).
cmake_minimum_required(VERSION 3.10)
project(zerocart C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -pedantic)
endif()

# The emulator core: plain C99, no dependencies, no platform code.
add_library(zerocart_core
    src/core/apu.c
    src/core/cart.c
    src/core/cpu.c
    src/core/nes.c
    src/core/palette.c
    src/core/ppu.c
)
target_include_directories(zerocart_core PUBLIC src/core)

# Shared by the front-ends: our pixel font, the menu toolkit, a PNG writer.
# Plain C99 with no platform code, like the core.
add_library(zerocart_frontend_common
    frontends/common/font.c
    frontends/common/png.c
    frontends/common/ui.c
)
target_include_directories(zerocart_frontend_common PUBLIC frontends/common)
if(MSVC)
    target_compile_definitions(zerocart_frontend_common PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Headless runner: plays a ROM with scripted input and writes PNG screenshots.
add_executable(zerocart-headless tools/headless/main.c)
target_link_libraries(zerocart-headless PRIVATE zerocart_core zerocart_frontend_common)
if(MSVC)
    target_compile_definitions(zerocart-headless PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Desktop front-end (SDL2, zlib license). Uses the system's SDL2 when it has
# one. With ZEROCART_FETCH_SDL2=ON, SDL2's source is downloaded at configure time
# instead (into the build folder, never into the repository).
option(ZEROCART_SDL2 "Build the SDL2 desktop front-end" ON)
option(ZEROCART_FETCH_SDL2 "Download and build SDL2 instead of using the system's" OFF)
if(ZEROCART_SDL2)
    if(ZEROCART_FETCH_SDL2)
        include(FetchContent)
        FetchContent_Declare(SDL2
            URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.tar.gz
            URL_HASH SHA256=24b574f71c87a763f50704bbb630cbe38298d544a1f890f099a4696b1d6beba4)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST OFF CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(SDL2)
    else()
        find_package(SDL2 CONFIG QUIET)
    endif()

    if(TARGET SDL2::SDL2-static)
        set(ZEROCART_SDL2_LIB SDL2::SDL2-static)
    elseif(TARGET SDL2::SDL2)
        set(ZEROCART_SDL2_LIB SDL2::SDL2)
    endif()

    if(ZEROCART_SDL2_LIB)
        add_executable(zerocart
            frontends/sdl2/files.c
            frontends/sdl2/main.c
            frontends/sdl2/menu.c
            frontends/sdl2/menubar.c
            frontends/sdl2/settings.c
        )
        target_link_libraries(zerocart PRIVATE zerocart_core zerocart_frontend_common
                              ${ZEROCART_SDL2_LIB})
        if(TARGET SDL2::SDL2main)
            target_link_libraries(zerocart PRIVATE SDL2::SDL2main)
        endif()
        if(MSVC)
            target_compile_definitions(zerocart PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        message(STATUS "Zerocart: building the SDL2 front-end")
    else()
        message(STATUS "Zerocart: SDL2 not found, skipping the desktop front-end "
                       "(install SDL2, or configure with -DZEROCART_FETCH_SDL2=ON)")
    endif()
endif()

# Tests
include(CTest)
if(BUILD_TESTING)
    add_executable(cpu_test tests/cpu_test.c)
    target_link_libraries(cpu_test PRIVATE zerocart_core)
    add_test(NAME cpu_test COMMAND cpu_test)

    add_executable(system_test tests/system_test.c)
    target_link_libraries(system_test PRIVATE zerocart_core)
    add_test(NAME system_test COMMAND system_test)

    add_executable(mapper_test tests/mapper_test.c)
    target_link_libraries(mapper_test PRIVATE zerocart_core)
    add_test(NAME mapper_test COMMAND mapper_test)

    add_executable(ui_test tests/ui_test.c)
    target_link_libraries(ui_test PRIVATE zerocart_frontend_common)
    add_test(NAME ui_test COMMAND ui_test)

    # Opens the desktop app without a real display and runs a few frames.
    if(TARGET zerocart)
        add_test(NAME frontend_smoke COMMAND zerocart --frames 10)
        set_tests_properties(frontend_smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
    endif()

    # nestest is a third-party ROM and is not in this repository. Point
    # ZEROCART_NESTEST_DIR at a folder holding nestest.nes and nestest.log to
    # run it; otherwise the test reports as skipped.
    set(ZEROCART_NESTEST_DIR "" CACHE PATH "Folder with nestest.nes and nestest.log")
    add_executable(nestest_runner tests/nestest_runner.c)
    target_link_libraries(nestest_runner PRIVATE zerocart_core)
    if(ZEROCART_NESTEST_DIR)
        add_test(NAME nestest COMMAND nestest_runner
            "${ZEROCART_NESTEST_DIR}/nestest.nes" "${ZEROCART_NESTEST_DIR}/nestest.log")
    else()
        add_test(NAME nestest COMMAND nestest_runner)
    endif()
    set_tests_properties(nestest PROPERTIES SKIP_RETURN_CODE 77)
endif()
