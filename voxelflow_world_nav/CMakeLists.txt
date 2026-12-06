cmake_minimum_required(VERSION 3.16)
project(voxelflow_world_nav C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(voxelflow_world_nav SHARED
    src/world_bitmask.c
    src/nav_solver.c
)

target_include_directories(voxelflow_world_nav PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(voxelflow_world_nav PRIVATE /O2 /W4 /WX)
else()
    target_compile_options(voxelflow_world_nav PRIVATE -O3 -msse4.2 -Wall -Wextra -Werror -fno-math-errno)
endif()

add_executable(vf_world_nav_tests tests/test_world_nav.c)
target_link_libraries(vf_world_nav_tests PRIVATE voxelflow_world_nav)
if(NOT MSVC)
    target_link_libraries(vf_world_nav_tests PRIVATE m)
    target_compile_options(vf_world_nav_tests PRIVATE -O3 -msse4.2 -Wall -Wextra -Werror)
endif()

enable_testing()
add_test(NAME world_nav_dod_tests COMMAND vf_world_nav_tests)
