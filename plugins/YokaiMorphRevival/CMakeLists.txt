cmake_minimum_required(VERSION 3.21)
project(YokaiMorphRevival VERSION 4.1.1 LANGUAGES C CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Windows x64 MSVC toolchain is required.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Force static CRT (/MT) across all targets so the DLL has ONLY KERNEL32.dll dependency.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_compile_definitions(_CRT_SECURE_NO_WARNINGS ZYCORE_STATIC_BUILD ZYDIS_STATIC_BUILD)
add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)

set(YMR_OUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/out" CACHE PATH "Plugin and test output")

# Vendored SafetyHook + Zydis static library (zero external runtime dependencies)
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

# Core plugin engine library shared identically between YokaiMorphRevival.dll and test_yokai_morph.exe
add_library(yokai_morph_core STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aob_patterns_generated.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aob_resolver.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aob_resolver.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/soul_cores_84_default.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/config_and_catalog.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/config_and_catalog.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/v3_ui_shared_state.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/owned_soul_core_inventory.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/owned_soul_core_inventory.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/loadout_store.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/loadout_store.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/soul_core_stat_scaler.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/soul_core_stat_scaler.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/input_lt_remap.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/input_lt_remap.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/summon_and_reiryoku.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/summon_and_reiryoku.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/proxy_morph_controller.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/proxy_morph_controller.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/action_arbiter.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/action_arbiter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/burst_counter_controller.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/burst_counter_controller.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gs_skill_revival.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gs_skill_revival.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/dx12_overlay_hook.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/dx12_overlay_hook.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/combat_hud_renderer.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/combat_hud_renderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shrine_attunement_menu.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shrine_attunement_menu.cpp"
)
target_include_directories(yokai_morph_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(yokai_morph_core PRIVATE /W4 /WX /MT)
target_link_libraries(yokai_morph_core PUBLIC safetyhook_static)
target_sources(yokai_morph_core PRIVATE src/style99/author_canvas.c)
set_source_files_properties(src/style99/author_canvas.c PROPERTIES COMPILE_OPTIONS "/std:c11")


# Nioh 3 v2.02.0 plugin DLL (loaded automatically by dinput8.dll NIOH3-Plugin-Loader v1.0.2)
add_library(YokaiMorphRevival SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin_main.cpp"
)
target_include_directories(YokaiMorphRevival PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(YokaiMorphRevival PRIVATE /W4 /WX /MT)
target_link_libraries(YokaiMorphRevival PRIVATE yokai_morph_core)
set_target_properties(YokaiMorphRevival PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${YMR_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${YMR_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${YMR_OUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${YMR_OUT_DIR}"
    LIBRARY_OUTPUT_DIRECTORY_RELEASE "${YMR_OUT_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib"
    ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_BINARY_DIR}/lib"
)
add_custom_command(TARGET YokaiMorphRevival POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config/YokaiMorphRevival.ini"
        "${YMR_OUT_DIR}/YokaiMorphRevival.ini"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config/YokaiMorphRevival_soul_cores_84.json"
        "${YMR_OUT_DIR}/YokaiMorphRevival_soul_cores_84.json"
    COMMENT "Copying YokaiMorphRevival.ini and YokaiMorphRevival_soul_cores_84.json to ${YMR_OUT_DIR}"
)

# Standalone C++ unit test + live text.bin AOB verification + DLL ABI smoke executable
add_executable(test_yokai_morph
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_yokai_morph.cpp"
)
target_include_directories(test_yokai_morph PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${PLUGIN_THIRD_PARTY_DIR}"
)
target_compile_options(test_yokai_morph PRIVATE /W4 /WX /MT)
target_link_libraries(test_yokai_morph PRIVATE yokai_morph_core)
set_target_properties(test_yokai_morph PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${YMR_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${YMR_OUT_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${YMR_OUT_DIR}"
)
