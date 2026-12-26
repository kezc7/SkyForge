# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.25)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

project(
    SkyForge
    VERSION 2.0.0
    DESCRIPTION "Parallel C++23 Skyrim SE/AE/VR load-order, BSA, MO2 VFS, asset forensics, auto-ESL patcher, and interactive HTML5 atlas"
    LANGUAGES CXX RC
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

set(SF_WARNINGS /utf-8 /EHsc /Zc:preprocessor /permissive- /W4)

add_library(
    SkyForgeCore STATIC
    src/core/ZlibInflate.cpp
    src/core/LoadOrder.cpp
    src/core/BsaParser.cpp
    src/core/AssetInspector.cpp
    src/core/PluginParser.cpp
    src/core/ConflictAnalyzer.cpp
    src/core/PatchBuilder.cpp
    src/core/ReportGenerator.cpp
    src/core/DemoWorkspace.cpp
)
target_include_directories(SkyForgeCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(SkyForgeCore PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(SkyForgeCore PUBLIC ${SF_WARNINGS})

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/cli/version.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    @ONLY
)

add_executable(
    SkyForge
    src/cli/main.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
)
target_link_libraries(SkyForge PRIVATE SkyForgeCore)
target_compile_options(SkyForge PRIVATE ${SF_WARNINGS} $<$<CONFIG:Release>:/Z7>)
target_link_options(SkyForge PRIVATE $<$<CONFIG:Release>:/DEBUG:FULL /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%>)

if(BUILD_TESTING)
    find_package(Catch2 CONFIG REQUIRED)
    include(Catch)

    add_executable(SkyForgeTests tests/SkyForgeTests.cpp)
    target_link_libraries(SkyForgeTests PRIVATE SkyForgeCore Catch2::Catch2WithMain)
    target_compile_options(SkyForgeTests PRIVATE ${SF_WARNINGS})
    catch_discover_tests(SkyForgeTests)
endif()
