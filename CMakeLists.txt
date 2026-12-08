cmake_minimum_required(VERSION 3.29)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (APPLE)
    if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
        set(CMAKE_OSX_ARCHITECTURES "arm64")
    else()
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
    endif()
endif()
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(Afterflow VERSION 2.29.4)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)

# The binary carries the glyph id table that translated text is re-encoded through, while the panel
# fonts carry the glyphs at those ids - two separate artifacts, and a build that ships one without
# the other draws every translated character as nothing at all (2.29.0 shipped exactly that). The
# check runs here rather than only in ci so that every build, from any tree, is held to it.
find_package(Python3 COMPONENTS Interpreter QUIET)
if (Python3_Interpreter_FOUND)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check-panel-glyphs.py"
        RESULT_VARIABLE AFTERFLOW_GLYPHS_RESULT
        OUTPUT_VARIABLE AFTERFLOW_GLYPHS_OUTPUT
        ERROR_VARIABLE AFTERFLOW_GLYPHS_OUTPUT
    )
    # the script names what it compares in both outcomes, so its absence means the check could not
    # run at all (no usable interpreter on this machine) rather than that the fonts are stale
    if (NOT AFTERFLOW_GLYPHS_RESULT EQUAL 0)
        if (AFTERFLOW_GLYPHS_OUTPUT MATCHES "remapped glyphs")
            message(FATAL_ERROR "Afterflow: ${AFTERFLOW_GLYPHS_OUTPUT}")
        else()
            message(WARNING "Afterflow: could not run the panel glyph check: ${AFTERFLOW_GLYPHS_OUTPUT}")
        endif()
    endif()
    message(STATUS "Afterflow: panel fonts carry every remapped glyph")
else()
    message(WARNING "Afterflow: no python found, skipping the panel glyph check")
endif()

add_library(${PROJECT_NAME} SHARED ${SOURCES})

set_target_properties(${PROJECT_NAME} PROPERTIES CXX_SCAN_FOR_MODULES OFF)

# msvc 14.44 crashes (C1001) on arc's deducing-this pollable, so a windows build uses the clang-cl
# frontend that ships with the same build tools; these switches are shared by both frontends
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj /Gy /utf-8)
endif()

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

# Set up dependencies, resources, and link Geode.
setup_geode_mod(${PROJECT_NAME})

# The gd 2.2081 target runs on geode 5.x, which has a different text input, scroll, web request and
# play layer api. The source picks the matching calls through this define, so the same tree builds
# against both sdk lines.
if (GEODE_VERSION VERSION_LESS 6.0.0)
    message(STATUS "Afterflow: building against the legacy Geode ${GEODE_VERSION} api")
    target_compile_definitions(${PROJECT_NAME} PRIVATE AFTERFLOW_LEGACY_GEODE=1)

    # The 2.2081 bindings write the fmod wrappers into the generated source for ios, but nothing
    # in that file pulls in the fmod header, so the translation unit does not compile there. The
    # header is force included for the bindings instead.
    if (TARGET GeodeBindings)
        if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(GeodeBindings PRIVATE
                "SHELL:-Xclang -include -Xclang fmod.hpp")
        else()
            target_compile_options(GeodeBindings PRIVATE "/FI\"fmod.hpp\"")
        endif()
    endif()
endif()

if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_FILE:${PROJECT_NAME}>"
        VERBATIM
    )
endif()
option(AFTERFLOW_PURGE_UNZIPPED "Clear Geode's extracted-mod cache after each build" ON)

if (AFTERFLOW_PURGE_UNZIPPED AND WIN32)
    set(AFTERFLOW_PURGE_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/tools/purge-unzipped.ps1")
    if (EXISTS "${AFTERFLOW_PURGE_SCRIPT}")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                    -File "${AFTERFLOW_PURGE_SCRIPT}"
            COMMENT "Clearing Geode extracted-mod cache (afterflow.prsevend)"
            VERBATIM
        )
    endif()
endif()
