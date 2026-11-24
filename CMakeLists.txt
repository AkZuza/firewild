cmake_minimum_required(VERSION 3.24)
project(firewild LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(FIREWILD_ENABLE_CUDA "Build the CUDA simulation backend (needs the CUDA toolkit)" OFF)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
find_package(glfw3 REQUIRED)
find_package(glm REQUIRED)
find_package(OpenGL REQUIRED)
find_package(OpenMP REQUIRED)

include(FetchContent)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.92.9
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(imgui)   # no CMakeLists in imgui -> just populates sources

# glad (GL 4.6 core loader, generated into external/)
add_library(glad STATIC external/glad/src/gl.c)
target_include_directories(glad PUBLIC external/glad/include)

# Dear ImGui (core + GLFW/OpenGL3 backends) built as a static library
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC glfw)

# ---------------------------------------------------------------------------
# firewild executable
# ---------------------------------------------------------------------------
file(GLOB_RECURSE FIREWILD_SOURCES CONFIGURE_DEPENDS src/*.cpp)

# The CUDA backend (src/sim/cuda_sim.cu) is compiled in only when enabled, so a
# toolkit-less build is unaffected.
if(FIREWILD_ENABLE_CUDA)
    enable_language(CUDA)
    set(CMAKE_CUDA_STANDARD 17)
    set(CMAKE_CUDA_STANDARD_REQUIRED ON)
    file(GLOB_RECURSE FIREWILD_CUDA_SOURCES CONFIGURE_DEPENDS src/*.cu)
    list(APPEND FIREWILD_SOURCES ${FIREWILD_CUDA_SOURCES})
endif()

add_executable(firewild ${FIREWILD_SOURCES})

target_include_directories(firewild PRIVATE
    src
    external/tinyobjloader)

target_link_libraries(firewild PRIVATE
    glad
    imgui
    glfw
    glm::glm
    OpenGL::GL
    OpenMP::OpenMP_CXX)

# Let the app find shaders/models from the source tree during development.
target_compile_definitions(firewild PRIVATE
    FIREWILD_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")

if(FIREWILD_ENABLE_CUDA)
    target_compile_definitions(firewild PRIVATE FIREWILD_HAS_CUDA=1)
    # "native" (CMake >= 3.24) targets the GPU in this machine; override with
    # -DCMAKE_CUDA_ARCHITECTURES=86 etc. for a fixed target.
    if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
        set_target_properties(firewild PROPERTIES CUDA_ARCHITECTURES native)
    endif()
    message(STATUS "firewild: CUDA backend ENABLED")
else()
    message(STATUS "firewild: CUDA backend disabled (set -DFIREWILD_ENABLE_CUDA=ON once nvcc is installed)")
endif()
