cmake_minimum_required(VERSION 3.16)
project(voxelflow_render C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(voxelflow_render SHARED
    src/render_mesher.c
    src/render_light_bc1.c
    src/gl46_backend.c
)

target_include_directories(voxelflow_render PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(voxelflow_render PRIVATE /O2 /W4 /WX)
else()
    target_compile_options(voxelflow_render PRIVATE -O3 -msse4.2 -Wall -Wextra -Werror -fno-math-errno)
    target_link_libraries(voxelflow_render PRIVATE ${CMAKE_DL_LIBS})
endif()

add_executable(vf_render_tests tests/test_render.c)
target_link_libraries(vf_render_tests PRIVATE voxelflow_render)
if(NOT MSVC)
    target_link_libraries(vf_render_tests PRIVATE m ${CMAKE_DL_LIBS})
    target_compile_options(vf_render_tests PRIVATE -O3 -msse4.2 -Wall -Wextra -Werror)
endif()

enable_testing()
add_test(NAME render_dod_tests COMMAND vf_render_tests)
