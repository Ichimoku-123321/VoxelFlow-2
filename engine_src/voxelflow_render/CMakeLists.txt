cmake_minimum_required(VERSION 3.16)
project(voxelflow_render C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Note: build via top-level engine_src/CMakeLists.txt (includes SPIR-V shader codegen)
add_library(voxelflow_render INTERFACE)
target_include_directories(voxelflow_render INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
