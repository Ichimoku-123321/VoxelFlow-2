cmake_minimum_required(VERSION 3.16)
project(voxelflow_almighty C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(voxelflow_almighty SHARED
    src/almighty_core.c
)

target_include_directories(voxelflow_almighty PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(voxelflow_almighty PRIVATE /O2 /W4 /WX)
else()
    target_compile_options(voxelflow_almighty PRIVATE -O3 -msse4.2 -Wall -Wextra -Werror -fno-math-errno)
endif()

add_executable(vf_almighty_tests tests/test_almighty.c)
target_link_libraries(vf_almighty_tests PRIVATE voxelflow_almighty)
if(NOT MSVC)
    target_link_libraries(vf_almighty_tests PRIVATE m)
    target_compile_options(vf_almighty_tests PRIVATE -O3 -msse4.2 -Wall -Wextra -Werror)
endif()

enable_testing()
add_test(NAME almighty_dod_tests COMMAND vf_almighty_tests)
