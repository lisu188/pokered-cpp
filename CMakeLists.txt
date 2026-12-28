cmake_minimum_required(VERSION 3.24)
project(pokered_cpp VERSION 0.1.0 LANGUAGES CXX)
include(CTest)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(RED_ROM "" CACHE FILEPATH "User-supplied unmodified English Red .gb")
option(RED_BUILD_SDL "Build the SDL3 desktop application" ON)
option(RED_FETCH_SDL "Fetch a pinned SDL3 release if missing" OFF)
option(RED_REFERENCE_TESTS "Compare with an independently installed PyBoy 2.9.1" OFF)

add_library(red_core STATIC
    src/game.cpp src/display.cpp src/audio.cpp src/save.cpp src/native.cpp
    src/overworld.cpp src/battle.cpp src/inventory.cpp src/math.cpp
    src/memory.cpp src/movement.cpp)
target_include_directories(red_core PUBLIC include)
if(MSVC)
    target_compile_options(red_core PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(red_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_executable(red_tests tests/core.cpp)
    target_link_libraries(red_tests PRIVATE red_core)
    add_test(NAME core COMMAND red_tests)
    add_test(NAME translator COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/translator.py")
endif()

if(NOT RED_ROM)
    message(STATUS "No RED_ROM supplied. Only the cartridge-independent library and tests are available.")
    return()
endif()
if(NOT EXISTS "${RED_ROM}")
    message(FATAL_ERROR "RED_ROM does not point to an existing file.")
endif()
file(SHA256 "${RED_ROM}" RED_SHA256)
if(NOT RED_SHA256 STREQUAL "5ca7ba01642a3b27b0cc0b5349b52792795b62d3ed977e98a09390659af96b7b")
    message(FATAL_ERROR "This revision is unsupported. Supply the original English Red cartridge.")
endif()

set(PRIVATE_DIR "${CMAKE_CURRENT_BINARY_DIR}/translated")
set(TRANSLATION "${PRIVATE_DIR}/assets.cpp")
foreach(i RANGE 0 64)
    if(i LESS 10)
        set(i "0${i}")
    endif()
    list(APPEND TRANSLATION "${PRIVATE_DIR}/bank${i}.cpp")
endforeach()
set(LAYOUT "${CMAKE_CURRENT_SOURCE_DIR}/layout/red.tsv")
add_custom_command(OUTPUT "${PRIVATE_DIR}/done.stamp"
    BYPRODUCTS ${TRANSLATION} "${PRIVATE_DIR}/translation.txt" "${PRIVATE_DIR}/INDEX.md"
               "${PRIVATE_DIR}/memory.hpp" "${PRIVATE_DIR}/MEMORY.md"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/translate.py"
            --rom "${RED_ROM}" --layout "${LAYOUT}" --out "${PRIVATE_DIR}"
    COMMAND "${CMAKE_COMMAND}" -E touch "${PRIVATE_DIR}/done.stamp"
    DEPENDS tools/translate.py tools/sm83.py tools/validate_flow.py tools/memory_names.py
            "${LAYOUT}" layout/memory.tsv "${RED_ROM}"
    COMMENT "Translating the private cartridge to C++" VERBATIM)
add_custom_target(translate DEPENDS "${PRIVATE_DIR}/done.stamp")
add_library(red_program STATIC ${TRANSLATION})
add_dependencies(red_program translate)
target_link_libraries(red_program PUBLIC red_core)
if(MSVC)
    target_compile_options(red_program PRIVATE /bigobj /utf-8)
endif()

if(BUILD_TESTING)
    add_executable(red_replay tests/replay.cpp)
    add_executable(red_routines tests/routines.cpp)
    target_link_libraries(red_routines PRIVATE red_program)
    add_test(NAME routine_equivalence COMMAND red_routines)
    foreach(test IN ITEMS maps species)
        add_executable(red_${test} tests/${test}.cpp)
        target_link_libraries(red_${test} PRIVATE red_program)
        add_test(NAME ${test} COMMAND red_${test})
    endforeach()
    target_link_libraries(red_replay PRIVATE red_program)
    add_test(NAME gameplay COMMAND red_replay "${CMAKE_CURRENT_SOURCE_DIR}/tests/opening.txt")
    if(RED_REFERENCE_TESTS)
        add_test(NAME reference COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/reference.py" --rom "${RED_ROM}"
            --runner "$<TARGET_FILE:red_replay>" --exact --through resume)
    endif()
endif()

if(RED_BUILD_SDL)
    find_package(SDL3 3.2 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3 AND RED_FETCH_SDL)
        include(FetchContent)
        if(MSVC)
            FetchContent_Declare(SDL3vc
                URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-devel-3.4.18-VC.zip
                URL_HASH SHA256=78d84602ae616cfe26b33a73b7d3b9b6b56e8a6650e53d92c9c6ca938f747acd)
            FetchContent_MakeAvailable(SDL3vc)
            find_package(SDL3 3.2 CONFIG REQUIRED PATHS "${sdl3vc_SOURCE_DIR}/cmake" NO_DEFAULT_PATH)
        else()
            # The desktop app does not use SDL's X11 input simulation support.
            set(SDL_X11_XTEST OFF CACHE BOOL "Use XTEST in a fetched SDL build")
            FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
                                 GIT_TAG release-3.4.18 GIT_SHALLOW TRUE)
            FetchContent_MakeAvailable(SDL3)
        endif()
    endif()
    if(NOT TARGET SDL3::SDL3)
        message(FATAL_ERROR "Install the SDL3 development package, set SDL3_DIR, or enable RED_FETCH_SDL.")
    endif()
    add_executable(pokered WIN32 src/main.cpp)
    target_link_libraries(pokered PRIVATE red_program SDL3::SDL3)
    if(MSVC)
        target_compile_options(pokered PRIVATE /W4 /utf-8 /permissive-)
    endif()
    if(WIN32 AND TARGET SDL3::SDL3-shared)
        add_custom_command(TARGET pokered POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:SDL3::SDL3-shared>" "$<TARGET_FILE_DIR:pokered>" VERBATIM)
    endif()
    install(TARGETS pokered RUNTIME DESTINATION .)
    if(BUILD_TESTING)
        add_executable(red_controller tests/controller.cpp)
        target_link_libraries(red_controller PRIVATE red_program SDL3::SDL3)
        if(MSVC)
            target_compile_options(red_controller PRIVATE /W4 /utf-8 /permissive-)
        endif()
        if(WIN32 AND TARGET SDL3::SDL3-shared)
            add_dependencies(red_controller pokered)
        endif()
        add_test(NAME controller COMMAND red_controller "${CMAKE_CURRENT_SOURCE_DIR}/tests/opening.txt")
        set_tests_properties(controller PROPERTIES ENVIRONMENT
            "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy;SDL_RENDER_DRIVER=software")
    endif()
    if(BUILD_TESTING)
        add_test(NAME desktop COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/sdl.py" "$<TARGET_FILE:pokered>")
    endif()
    if(WIN32 AND TARGET SDL3::SDL3-shared)
        install(FILES "$<TARGET_FILE:SDL3::SDL3-shared>" DESTINATION .)
    endif()
endif()
