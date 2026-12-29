# Only the public checkout ships the importer. Keep all tools and their
# dependencies outside the normal standalone C++ build.
set(RED_ROM "" CACHE FILEPATH "User-supplied unmodified English Red .gb for translation")
option(RED_REFERENCE_TESTS "Compare with an independently installed PyBoy 2.9.1" OFF)

if(RED_REFERENCE_TESTS AND (NOT RED_ROM OR NOT BUILD_TESTING))
    message(FATAL_ERROR "Reference comparisons require BUILD_TESTING and RED_ROM in a separate import build.")
endif()
if(RED_TRANSLATED_DIR AND RED_ROM)
    message(FATAL_ERROR "Two game sources selected. Use a fresh build directory with either RED_TRANSLATED_DIR or RED_ROM.")
endif()
if(RED_TRANSLATED_DIR OR (NOT RED_ROM AND IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/translated"))
    return()
endif()

if(RED_ROM)
    if(NOT EXISTS "${RED_ROM}" OR IS_DIRECTORY "${RED_ROM}")
        message(FATAL_ERROR "RED_ROM does not point to an existing file.")
    endif()
    file(SHA256 "${RED_ROM}" RED_SHA256)
    if(NOT RED_SHA256 STREQUAL "5ca7ba01642a3b27b0cc0b5349b52792795b62d3ed977e98a09390659af96b7b")
        message(FATAL_ERROR "This revision is unsupported. Supply the original English Red cartridge.")
    endif()
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
else()
    set(RED_CORE_ONLY ON)
    if(BUILD_TESTING)
        find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
    endif()
endif()
if(BUILD_TESTING AND TARGET Python3::Interpreter)
    add_test(NAME translator COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/translator.py")
endif()
if(RED_CORE_ONLY)
    if(BUILD_TESTING AND TARGET Python3::Interpreter AND NOT CMAKE_CROSSCOMPILING)
        add_test(NAME source_configuration COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/source_configuration.py"
            "${CMAKE_COMMAND}" "${CMAKE_GENERATOR}" "${CMAKE_GENERATOR_PLATFORM}" "${CMAKE_GENERATOR_TOOLSET}")
    endif()
    return()
endif()

function(red_import)
    set(layout "${CMAKE_CURRENT_SOURCE_DIR}/layout/red.tsv")
    add_custom_command(OUTPUT "${PRIVATE_DIR}/done.stamp"
        BYPRODUCTS ${TRANSLATION} "${PRIVATE_DIR}/translation.txt" "${PRIVATE_DIR}/INDEX.md"
                   "${PRIVATE_DIR}/memory.hpp" "${PRIVATE_DIR}/MEMORY.md"
                   "${PRIVATE_DIR}/app_icon.hpp" "${PRIVATE_DIR}/pokered.ico"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/translate.py"
                --rom "${RED_ROM}" --layout "${layout}" --out "${PRIVATE_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PRIVATE_DIR}/done.stamp"
        DEPENDS tools/translate.py tools/app_icon.py tools/sm83.py tools/validate_flow.py tools/memory_names.py
                "${layout}" layout/memory.tsv "${RED_ROM}"
        COMMENT "Translating the private cartridge to C++" VERBATIM)
    add_custom_target(translate DEPENDS "${PRIVATE_DIR}/done.stamp")
endfunction()

function(red_desktop_test)
    add_test(NAME desktop COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/sdl.py" "$<TARGET_FILE:pokered>")
endfunction()

if(RED_REFERENCE_TESTS)
    function(red_reference_tests)
        add_executable(red_move_reference tests/move_reference.cpp)
        target_link_libraries(red_move_reference PRIVATE red_program)
        add_test(NAME reference_moves COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/move_reference.py" --rom "${RED_ROM}"
            --runner "$<TARGET_FILE:red_move_reference>" --exact)
        foreach(name IN ITEMS squirtle bulbasaur)
            add_test(NAME reference_${name} COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/reference.py" --rom "${RED_ROM}"
                --runner "$<TARGET_FILE:red_replay>" --exact
                --input "${CMAKE_CURRENT_SOURCE_DIR}/tests/${name}.txt")
        endforeach()
        add_test(NAME reference COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/reference.py" --rom "${RED_ROM}"
            --runner "$<TARGET_FILE:red_replay>" --exact --through resume)
    endfunction()
endif()
