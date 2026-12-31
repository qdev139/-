# Synca for Geometry Dash 2.2091 / Geode 6.x (separate package).
# The main CMakeLists.txt in the repo root stays the GD 2.2081 / Geode 5.x build.
# This one builds the same src/ but retargets mod.json in a staging folder inside the
# build dir, because setup_geode_mod always reads mod.json next to its CMakeLists.
# Build: tools/build_2091.ps1 (output: build-2091/dd3v.synca.geode)
cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(InputBufferStudio VERSION 1.84.5)

set(SYNCA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
cmake_path(NORMAL_PATH SYNCA_ROOT)
set(SYNCA_GD_VERSION "2.2091")
set(SYNCA_GEODE_VERSION "6.1.0")

set(STAGE "${CMAKE_BINARY_DIR}/stage")
file(MAKE_DIRECTORY "${STAGE}")

# mod.json with the geode / gd fields rewritten
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SYNCA_ROOT}/mod.json")
file(READ "${SYNCA_ROOT}/mod.json" MOD_JSON)
string(JSON MOD_JSON SET "${MOD_JSON}" "geode" "\"${SYNCA_GEODE_VERSION}\"")
string(JSON MOD_JSON SET "${MOD_JSON}" "gd" "{\"win\": \"${SYNCA_GD_VERSION}\", \"android\": \"${SYNCA_GD_VERSION}\"}")
# More Icons has no Geode 6 headers here: the 2.2091 package goes without it (src/mode_icons.cpp)
string(JSON MOD_JSON REMOVE "${MOD_JSON}" "dependencies" "hiimjustin000.more_icons")
file(WRITE "${STAGE}/mod.json.tmp" "${MOD_JSON}")
configure_file("${STAGE}/mod.json.tmp" "${STAGE}/mod.json" COPYONLY)

foreach(f logo.png about.md changelog.md support.md)
    if (EXISTS "${SYNCA_ROOT}/${f}")
        configure_file("${SYNCA_ROOT}/${f}" "${STAGE}/${f}" COPYONLY)
    endif()
endforeach()

# resources/: a junction on Windows so it never goes stale, a copy elsewhere
if (NOT EXISTS "${STAGE}/resources")
    if (CMAKE_HOST_WIN32)
        file(TO_NATIVE_PATH "${STAGE}/resources" _link)
        file(TO_NATIVE_PATH "${SYNCA_ROOT}/resources" _target)
        execute_process(COMMAND cmd /c mklink /J "${_link}" "${_target}" OUTPUT_QUIET)
    else()
        file(COPY "${SYNCA_ROOT}/resources" DESTINATION "${STAGE}")
    endif()
endif()

file(WRITE "${STAGE}/CMakeLists.txt.tmp" "
file(GLOB SOURCES CONFIGURE_DEPENDS \"${SYNCA_ROOT}/src/*.cpp\")
file(GLOB STUDIO_HEADERS CONFIGURE_DEPENDS \"${SYNCA_ROOT}/src/*.inc\" \"${SYNCA_ROOT}/src/*.hpp\")
set_source_files_properties(\${STUDIO_HEADERS} PROPERTIES HEADER_FILE_ONLY TRUE)
add_library(\${PROJECT_NAME} SHARED \${SOURCES} \${STUDIO_HEADERS})
target_include_directories(\${PROJECT_NAME} PRIVATE \"${SYNCA_ROOT}/src\")
target_compile_definitions(\${PROJECT_NAME} PRIVATE SYNCA_GD2091=1)
if (SORA_SELFTEST)   # a test build only (tools/selftest): plays a list of commands and saves pictures of the menu
    target_sources(\${PROJECT_NAME} PRIVATE \"${SYNCA_ROOT}/tools/selftest/selftest.cpp\")
    set_source_files_properties(\"${SYNCA_ROOT}/tools/selftest/selftest.cpp\" PROPERTIES COMPILE_DEFINITIONS SORA_SELFTEST=1)
endif()
if (MSVC)
    target_compile_options(\${PROJECT_NAME} PRIVATE \"/FI${SYNCA_ROOT}/src/geode_compat.hpp\")
else()
    target_compile_options(\${PROJECT_NAME} PRIVATE -include \"${SYNCA_ROOT}/src/geode_compat.hpp\")
endif()
add_subdirectory(\$ENV{GEODE_SDK} \${CMAKE_BINARY_DIR}/geode)
setup_geode_mod(\${PROJECT_NAME} DONT_INSTALL)   # never into the 2.2081 game
if (WIN32)
    target_link_libraries(\${PROJECT_NAME} mfplat mfreadwrite mfuuid)
endif()
")
configure_file("${STAGE}/CMakeLists.txt.tmp" "${STAGE}/CMakeLists.txt" COPYONLY)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set GEODE_SDK to a Geode 6.x SDK")
endif()

add_subdirectory("${STAGE}" "${CMAKE_BINARY_DIR}/synca")
