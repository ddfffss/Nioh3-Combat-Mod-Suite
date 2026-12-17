cmake_minimum_required(VERSION 3.21)
project(UnrestrictedSkillSlots VERSION 3.2.0 LANGUAGES C CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Windows x64 MSVC toolchain is required.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Force static CRT (/MT) across all targets so the DLL has zero VCRUNTIME140/MSVCP140 dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_compile_definitions(_CRT_SECURE_NO_WARNINGS ZYCORE_STATIC_BUILD ZYDIS_STATIC_BUILD)
add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8> $<$<COMPILE_LANGUAGE:C,CXX>:/Brepro>)
add_link_options(/Brepro /INCREMENTAL:NO)
set(CMAKE_STATIC_LINKER_FLAGS "${CMAKE_STATIC_LINKER_FLAGS} /Brepro")

set(USS_OUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/out" CACHE PATH "Directory for the plugin and its tests")

# Minimal vendored SafetyHook + Zydis static library (zero spdlog/fmt/json/zlib bloat)
set(PLUGIN_THIRD_PARTY_DIR "${PLUGIN_THIRD_PARTY_DIR}")
if(NOT EXISTS "${PLUGIN_THIRD_PARTY_DIR}/safetyhook.cpp")
    set(PLUGIN_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")
endif()
if(NOT EXISTS "${PLUGIN_THIRD_PARTY_DIR}/Zydis.c" OR NOT EXISTS "${PLUGIN_THIRD_PARTY_DIR}/Zydis.h")
    message(FATAL_ERROR "Missing Zydis amalgamation (Zydis.c / Zydis.h) in ${PLUGIN_THIRD_PARTY_DIR}. "
        "See plugins/third_party/README.md to download official zyantific/zydis v4.x amalgamation.")
endif()
add_library(safetyhook_static STATIC
    "${PLUGIN_THIRD_PARTY_DIR}/Zydis.c"
    "${PLUGIN_THIRD_PARTY_DIR}/safetyhook.cpp"
)
target_include_directories(safetyhook_static PUBLIC
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(safetyhook_static PRIVATE /W0 /MT)

# Core slot-aware filter library shared identically between plugin DLL and standalone unit tests
add_library(uss_core STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/skill_menu.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/skill_scroll.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/slot_filter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/slot_filter.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/dispatcher_slot_table.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aob_scanner.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/lfmb_reader.hpp"
)
target_include_directories(uss_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(uss_core PRIVATE /W4 /WX /MT)
target_link_libraries(uss_core PUBLIC safetyhook_static)

# Nioh 3 v3.0.1.0 plugin DLL (loaded automatically by dinput8.dll NIOH3-Plugin-Loader v1.0.2)
add_library(UnrestrictedSkillSlots SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin_main.cpp"
)
target_include_directories(UnrestrictedSkillSlots PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(UnrestrictedSkillSlots PRIVATE /W4 /WX /MT)
target_link_libraries(UnrestrictedSkillSlots PRIVATE uss_core)
set_target_properties(UnrestrictedSkillSlots PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${USS_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${USS_OUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${USS_OUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${USS_OUT_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib"
    ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_BINARY_DIR}/lib"
)
# Standalone C++ unit test + live text.bin AOB verification executable
add_executable(test_slot_filter
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_slot_filter.cpp"
)
target_include_directories(test_slot_filter PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(test_slot_filter PRIVATE /W4 /WX /MT)
target_link_libraries(test_slot_filter PRIVATE uss_core)
add_dependencies(test_slot_filter UnrestrictedSkillSlots)
add_executable(test_skill_scroll tests/test_skill_scroll.cpp)
target_compile_options(test_skill_scroll PRIVATE /W4 /WX /MT)
target_link_libraries(test_skill_scroll PRIVATE uss_core)
set_target_properties(test_skill_scroll PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}")
add_executable(test_scroll_callbacks tests/test_scroll_callbacks.cpp)
target_include_directories(test_scroll_callbacks PRIVATE src "${PLUGIN_THIRD_PARTY_DIR}")
target_compile_options(test_scroll_callbacks PRIVATE /W4 /WX /MT)
target_link_libraries(test_scroll_callbacks PRIVATE safetyhook_static)
set_target_properties(test_scroll_callbacks PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}")
add_executable(test_skill_menu tests/test_skill_menu.cpp)
target_include_directories(test_skill_menu PRIVATE src "${PLUGIN_THIRD_PARTY_DIR}")
target_compile_options(test_skill_menu PRIVATE /W4 /WX /MT)
target_link_libraries(test_skill_menu PRIVATE safetyhook_static)
set_target_properties(test_skill_menu PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}")
add_executable(test_directory tests/test_directory.cpp)
# These tests include the private callbacks in their translation units.
# Also track the .cpp files when MSVC's localized include output is unavailable.
set_property(SOURCE tests/test_directory.cpp tests/test_skill_menu.cpp APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/skill_menu.cpp")
set_property(SOURCE tests/test_scroll_callbacks.cpp APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/skill_scroll.cpp")
target_include_directories(test_directory PRIVATE src "${PLUGIN_THIRD_PARTY_DIR}")
target_compile_options(test_directory PRIVATE /W4 /WX /MT)
target_link_libraries(test_directory PRIVATE safetyhook_static)
set_target_properties(test_directory PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}")
set_target_properties(test_slot_filter PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${USS_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${USS_OUT_DIR}"
)

add_executable(test_staff_ui tests/test_staff_ui.cpp)
target_include_directories(test_staff_ui PRIVATE src "${PLUGIN_THIRD_PARTY_DIR}")
target_compile_options(test_staff_ui PRIVATE /W4 /WX /MT)
target_link_libraries(test_staff_ui PRIVATE uss_core)
add_library(tab_fixture SHARED tests/probe.cpp)
target_include_directories(tab_fixture PRIVATE src "${PLUGIN_THIRD_PARTY_DIR}")
target_compile_options(tab_fixture PRIVATE /W4 /WX /MT)
target_link_libraries(tab_fixture PRIVATE uss_core)
add_executable(test_layout tests/check_layout.cpp)
target_include_directories(test_layout PRIVATE src "${PLUGIN_THIRD_PARTY_DIR}")
target_compile_options(test_layout PRIVATE /W4 /WX /MT)
target_link_libraries(test_layout PRIVATE uss_core)
set_target_properties(test_staff_ui tab_fixture test_layout PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${USS_OUT_DIR}")
