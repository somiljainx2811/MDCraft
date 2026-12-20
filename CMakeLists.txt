# MDCraft - a Markdown notes app with a word-processor feel (a vault of plain .md files).
# Native C++17: GLFW (window/input) + wgpu-native (WebGPU -> Vulkan) + a small immediate-mode UI.
#
#   cmake -B build -DCMAKE_BUILD_TYPE=Release -DPROJECT_DEPS_DIR=/path/to/deps
#   cmake --build build
#
# Or run scripts/fedora-setup.sh, which does all of that (including fetching the dependencies).

cmake_minimum_required(VERSION 3.20)
project(mdcraft CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- GLFW ---------------------------------------------------------------------------------
include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
# Linux: build both X11 and Wayland backends; GLFW picks at run time.
if(UNIX AND NOT APPLE)
    find_program(MDCRAFT_WAYLAND_SCANNER wayland-scanner)
    if(MDCRAFT_WAYLAND_SCANNER)
        set(_mdcraft_wayland_default ON)
    else()
        set(_mdcraft_wayland_default OFF)
    endif()
    option(MDCRAFT_WAYLAND "Build GLFW's native Wayland backend (in addition to X11)" ${_mdcraft_wayland_default})
    set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND ${MDCRAFT_WAYLAND} CACHE BOOL "" FORCE)
    message(STATUS "GLFW backends: X11=ON Wayland=${MDCRAFT_WAYLAND}")
endif()
FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(glfw)

# --- Shared dependency directory (wgpu-native, stb, json, fonts) ---------------------------------
set(PROJECT_DEPS_DIR "${CMAKE_SOURCE_DIR}/../../Project_Dependency" CACHE PATH
    "Directory containing wgpu-native, stb, nlohmann and fonts")
get_filename_component(PROJECT_DEPS_DIR "${PROJECT_DEPS_DIR}" ABSOLUTE)
if(NOT EXISTS "${PROJECT_DEPS_DIR}")
    message(FATAL_ERROR "PROJECT_DEPS_DIR does not exist: ${PROJECT_DEPS_DIR}\n"
        "Run scripts/fedora-setup.sh, or set it: cmake -B build -DPROJECT_DEPS_DIR=/path/to/deps")
endif()

if(WIN32)
    set(_wgpu_default_name "wgpu-windows-x86_64-msvc-release")
elseif(UNIX AND NOT APPLE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(_wgpu_default_name "wgpu-linux-aarch64-release")
    else()
        set(_wgpu_default_name "wgpu-linux-x86_64-release")
    endif()
else()
    set(_wgpu_default_name "wgpu-native")
endif()
set(WGPU_NATIVE_DIR "${PROJECT_DEPS_DIR}/${_wgpu_default_name}" CACHE PATH "Extracted wgpu-native release")
set(WGPU_NATIVE_INCLUDE_DIR "${WGPU_NATIVE_DIR}/include/webgpu" CACHE PATH "Directory with webgpu.h / wgpu.h")
set(WGPU_NATIVE_LIB_DIR "${WGPU_NATIVE_DIR}/lib" CACHE PATH "Directory with the wgpu-native binary")
if(NOT EXISTS "${WGPU_NATIVE_INCLUDE_DIR}/wgpu.h")
    message(FATAL_ERROR "wgpu.h not found at ${WGPU_NATIVE_INCLUDE_DIR}/wgpu.h (expected ${WGPU_NATIVE_DIR})")
endif()

set(STB_DIR "${PROJECT_DEPS_DIR}/stb" CACHE PATH "Directory with stb_truetype.h and stb_image.h")
foreach(_h stb_truetype.h stb_image.h)
    if(NOT EXISTS "${STB_DIR}/${_h}")
        message(FATAL_ERROR "${_h} not found in ${STB_DIR}")
    endif()
endforeach()

set(NLOHMANN_JSON_DIR "${PROJECT_DEPS_DIR}/nlohmann" CACHE PATH "Directory with json.hpp")
if(NOT EXISTS "${NLOHMANN_JSON_DIR}/json.hpp")
    message(FATAL_ERROR "json.hpp not found in ${NLOHMANN_JSON_DIR}")
endif()

find_package(Threads REQUIRED)

add_executable(mdcraft
    src/main.cpp
    src/util/process.cpp
    src/util/clipboard_image.cpp
    src/window/window.cpp
    src/gpu/gpu_context.cpp
    src/ui/ui_renderer.cpp
    src/notes/markdown.cpp
    src/notes/editor.cpp
    src/notes/editor_view.cpp
    src/notes/image_cache.cpp
    src/notes/vault.cpp
    src/notes/app.cpp
    src/notes/app_extras.cpp
    src/notes/app_state.cpp
    src/notes/panes_chrome.cpp
    src/notes/panes_home.cpp
    src/notes/panes_settings.cpp
    src/notes/panes_dock.cpp
    src/notes/panes_note.cpp
    src/notes/panes_misc.cpp
)

target_include_directories(mdcraft PRIVATE src "${WGPU_NATIVE_INCLUDE_DIR}" "${STB_DIR}" "${NLOHMANN_JSON_DIR}")
target_compile_definitions(mdcraft PRIVATE GLFW_INCLUDE_NONE)
if(UNIX AND NOT APPLE AND MDCRAFT_WAYLAND)
    target_compile_definitions(mdcraft PRIVATE MDCRAFT_HAS_WAYLAND)
endif()
target_link_directories(mdcraft PRIVATE ${WGPU_NATIVE_LIB_DIR})
target_link_libraries(mdcraft PRIVATE glfw Threads::Threads)

# --- Fonts ---------------------------------------------------------------------------------------
# Every .ttf / .otf in the fonts folder is copied next to the binary (src/assets/fonts/), and the folder itself is
# also searched at run time - so a font you drop into Project_Dependency/fonts shows up in Settings > Fonts after
# pressing "Rescan", without rebuilding.
set(MDCRAFT_FONT_DIR "${PROJECT_DEPS_DIR}/fonts" CACHE PATH "Directory containing the UI fonts (add your own here)")
target_compile_definitions(mdcraft PRIVATE MDCRAFT_FONT_DIR="${MDCRAFT_FONT_DIR}")
file(GLOB _mdcraft_fonts "${MDCRAFT_FONT_DIR}/*.ttf" "${MDCRAFT_FONT_DIR}/*.otf")
if(NOT _mdcraft_fonts)
    message(WARNING "No fonts found in ${MDCRAFT_FONT_DIR} - the system fonts will be used instead")
endif()
foreach(_font_file ${_mdcraft_fonts})
    get_filename_component(_font_name "${_font_file}" NAME)
    add_custom_command(TARGET mdcraft POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:mdcraft>/src/assets/fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_font_file}" "$<TARGET_FILE_DIR:mdcraft>/src/assets/fonts/${_font_name}")
endforeach()

if(WIN32)
    target_link_libraries(mdcraft PRIVATE "${WGPU_NATIVE_LIB_DIR}/wgpu_native.dll.lib" userenv ws2_32 bcrypt advapi32 ntdll)
    add_custom_command(TARGET mdcraft POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WGPU_NATIVE_LIB_DIR}/wgpu_native.dll" "$<TARGET_FILE_DIR:mdcraft>")
elseif(UNIX AND NOT APPLE)
    if(EXISTS "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.a")
        target_link_libraries(mdcraft PRIVATE "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.a")
    elseif(EXISTS "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.so")
        target_link_libraries(mdcraft PRIVATE "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.so")
        set_target_properties(mdcraft PROPERTIES BUILD_RPATH "${WGPU_NATIVE_LIB_DIR}" INSTALL_RPATH "$ORIGIN")
        add_custom_command(TARGET mdcraft POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WGPU_NATIVE_LIB_DIR}/libwgpu_native.so" "$<TARGET_FILE_DIR:mdcraft>")
    else()
        message(FATAL_ERROR "Neither libwgpu_native.a nor libwgpu_native.so found in ${WGPU_NATIVE_LIB_DIR}")
    endif()
    target_link_libraries(mdcraft PRIVATE m dl)
endif()

# --- Tests: cmake -DMDCRAFT_BUILD_TESTS=ON, then ctest ----------------------------------------------
option(MDCRAFT_BUILD_TESTS "Build the unit tests" OFF)
if(MDCRAFT_BUILD_TESTS)
    enable_testing()
    foreach(t markdown editor dock vault)
        add_executable(test_${t} tests/test_${t}.cpp src/notes/markdown.cpp src/notes/editor.cpp src/notes/vault.cpp)
        target_include_directories(test_${t} PRIVATE src ${NLOHMANN_JSON_DIR})
        target_compile_features(test_${t} PRIVATE cxx_std_17)
        add_test(NAME ${t} COMMAND test_${t})
    endforeach()
endif()
