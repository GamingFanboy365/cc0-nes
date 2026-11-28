# cc0-nes - dedicated to the public domain under CC0 1.0 (see LICENSE).
cmake_minimum_required(VERSION 3.10)
project(cc0nes C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -pedantic)
endif()

# The emulator core: plain C99, no dependencies, no platform code.
add_library(cc0nes_core
    src/core/cpu.c
)
target_include_directories(cc0nes_core PUBLIC src/core)

# Tests
include(CTest)
if(BUILD_TESTING)
    add_executable(cpu_test tests/cpu_test.c)
    target_link_libraries(cpu_test PRIVATE cc0nes_core)
    add_test(NAME cpu_test COMMAND cpu_test)

    # nestest is a third-party ROM and is not in this repository. Point
    # CC0NES_NESTEST_DIR at a folder holding nestest.nes and nestest.log to
    # run it; otherwise the test reports as skipped.
    set(CC0NES_NESTEST_DIR "" CACHE PATH "Folder with nestest.nes and nestest.log")
    add_executable(nestest_runner tests/nestest_runner.c)
    target_link_libraries(nestest_runner PRIVATE cc0nes_core)
    if(CC0NES_NESTEST_DIR)
        add_test(NAME nestest COMMAND nestest_runner
            "${CC0NES_NESTEST_DIR}/nestest.nes" "${CC0NES_NESTEST_DIR}/nestest.log")
    else()
        add_test(NAME nestest COMMAND nestest_runner)
    endif()
    set_tests_properties(nestest PROPERTIES SKIP_RETURN_CODE 77)
endif()
