cmake_minimum_required(VERSION 3.22)
project(hyperviper-animal-company VERSION 0.1.0 LANGUAGES CXX)
if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "Build with build.bat, which sets up the Android NDK.")
endif()
set(IMGUI extern/imgui)
add_library(hyperviper-animal-company SHARED
    src/entry.cpp src/mod.cpp src/mods.cpp src/ui.cpp src/game.cpp src/il2cpp.cpp
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp)
target_compile_features(hyperviper-animal-company PRIVATE cxx_std_20)
target_include_directories(hyperviper-animal-company SYSTEM PRIVATE ${IMGUI})
target_compile_options(hyperviper-animal-company PRIVATE -fvisibility=hidden -ffile-prefix-map=${CMAKE_SOURCE_DIR}=.)
set_source_files_properties(src/entry.cpp src/mod.cpp src/mods.cpp src/ui.cpp src/game.cpp src/il2cpp.cpp
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
# A menu must never close the game, so ImGui's own checks are left out
target_compile_definitions(hyperviper-animal-company PRIVATE NDEBUG IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
target_link_options(hyperviper-animal-company PRIVATE -s -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,--exclude-libs,ALL -Wl,--gc-sections)
target_link_libraries(hyperviper-animal-company PRIVATE log)
