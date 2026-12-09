cmake_minimum_required(VERSION 3.16)
project(voxelflow_master C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(VF_COMMON_SOURCES
    voxelflow_combat/src/combat_core.c
    voxelflow_combat/src/simd_sse42.c
    voxelflow_combat/src/simd_avx1.c
    voxelflow_combat/src/simd_avx2.c
    voxelflow_combat/src/simd_avx512.c
    voxelflow_combat/src/vf_log.c
    voxelflow_combat/src/vf_dag.c
    voxelflow_combat/src/vf_net.c
    voxelflow_combat/src/vf_magic_ranged.c
    voxelflow_combat/src/vf_presets_json.c
    voxelflow_combat/src/vf_anim.c
    voxelflow_combat/src/vf_inventory.c
    voxelflow_combat/src/vf_duelist.c
    voxelflow_world_nav/src/world_bitmask.c
    voxelflow_world_nav/src/nav_solver.c
    voxelflow_render/src/vf_sdf_svo.c
    voxelflow_render/src/vf_ui.c
    voxelflow_render/src/vf_menu_main.c
    voxelflow_render/src/vf_menu_hud.c
    voxelflow_render/src/vf_menu_inv.c
    voxelflow_render/src/vf_menu_babbage.c
    voxelflow_render/src/vf_vk_core.c
    voxelflow_render/src/vf_vk_pipelines.c
    voxelflow_render/src/vf_vk_frame.c
    voxelflow_render/src/vf_world_blocks.c
    voxelflow_render/src/vf_world_mesh.c
    voxelflow_render/src/vf_world_draw.c
    voxelflow_render/src/vf_world_fluids_flora.c
    voxelflow_render/src/vf_world_containers.c
    voxelflow_render/src/vf_world_redstone.c
    voxelflow_render/src/vf_world_player.c
    voxelflow_render/src/vf_world_inv.c
    voxelflow_render/src/vf_world_interact.c
    voxelflow_render/src/vf_world_save.c
    voxelflow_render/src/vf_world_body.c
    voxelflow_render/src/vf_cmd_io.c
    voxelflow_render/src/vf_cmd_exec.c
    voxelflow_render/src/vf_phys_avx1.c
    voxelflow_render/src/vf_phys_avx2.c
    voxelflow_render/src/vf_task_dag.c
    voxelflow_almighty/src/almighty_core.c
    voxelflow_ai/src/vf_ai_core.c
    voxelflow_ai/src/vf_ai_trainer.c
    voxelflow_ai/src/vf_commander.c
)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB VF_VK_SHADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/shaders/vk/*.vert"
                       "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/shaders/vk/*.frag"
                       "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/shaders/vk/*.comp")
set(VF_VK_SPV_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/include/vf_vk_spv.h")
add_custom_command(
    OUTPUT ${VF_VK_SPV_HEADER}
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/tools/compile_spv.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/shaders/vk" "${VF_VK_SPV_HEADER}"
    DEPENDS ${VF_VK_SHADERS} "${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/tools/compile_spv.py"
    COMMENT "Compiling Vulkan 1.3 SPIR-V shaders -> vf_vk_spv.h"
    VERBATIM
)
add_custom_target(vf_vk_shaders DEPENDS ${VF_VK_SPV_HEADER})

add_library(voxelflow SHARED ${VF_COMMON_SOURCES})

add_dependencies(voxelflow vf_vk_shaders)
target_include_directories(voxelflow PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_combat/include
    ${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_world_nav/include
    ${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_render/include
    ${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_almighty/include
    ${CMAKE_CURRENT_SOURCE_DIR}/voxelflow_ai/include
)

if(MSVC)
    target_compile_options(voxelflow PRIVATE /O2 /W4 /WX)
    set_source_files_properties(voxelflow_combat/src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX")
    set_source_files_properties(voxelflow_combat/src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    set_source_files_properties(voxelflow_combat/src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "/arch:AVX512")
else()
    target_compile_options(voxelflow PRIVATE -O3 -Wall -Wextra -Werror -fno-math-errno)
    find_package(Threads REQUIRED)
    target_link_libraries(voxelflow PRIVATE m ${CMAKE_DL_LIBS} Threads::Threads)
    set_source_files_properties(voxelflow_combat/src/simd_sse42.c  PROPERTIES COMPILE_OPTIONS "-msse4.2")
    set_source_files_properties(voxelflow_combat/src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "-mavx")
    set_source_files_properties(voxelflow_render/src/vf_phys_avx1.c  PROPERTIES COMPILE_OPTIONS "-mavx")
    set_source_files_properties(voxelflow_render/src/vf_phys_avx2.c  PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    set_source_files_properties(voxelflow_combat/src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "-mavx2")
    set_source_files_properties(voxelflow_combat/src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "-mavx512f")
endif()

# Standalone Test Executables
add_executable(vf_horde_10k voxelflow_combat/tests/test_horde_10k.c)
target_link_libraries(vf_horde_10k PRIVATE voxelflow)

add_executable(vf_world_nav_tests voxelflow_world_nav/tests/test_world_nav.c)
target_link_libraries(vf_world_nav_tests PRIVATE voxelflow)

add_executable(vf_render_tests voxelflow_render/tests/test_render.c)
target_link_libraries(vf_render_tests PRIVATE voxelflow)

add_executable(vf_redstone_tool_tests voxelflow_render/tests/test_redstone_and_tools.c)
target_link_libraries(vf_redstone_tool_tests PRIVATE voxelflow)

add_executable(vf_cmd_tests voxelflow_render/tests/test_cmd.c)
target_link_libraries(vf_cmd_tests PRIVATE voxelflow)

add_executable(vf_subspace_tests voxelflow_render/tests/test_subspace.c)
target_link_libraries(vf_subspace_tests PRIVATE voxelflow)

add_executable(vf_almighty_tests voxelflow_almighty/tests/test_almighty.c)
target_link_libraries(vf_almighty_tests PRIVATE voxelflow)

add_executable(vf_ai_train voxelflow_ai/tests/test_ai_train.c)
target_link_libraries(vf_ai_train PRIVATE voxelflow)

add_executable(vf_commander_tests voxelflow_ai/tests/test_commander.c)
target_link_libraries(vf_commander_tests PRIVATE voxelflow)

if(NOT MSVC)
    foreach(tgt vf_horde_10k vf_world_nav_tests vf_render_tests vf_redstone_tool_tests vf_cmd_tests vf_subspace_tests vf_almighty_tests vf_ai_train vf_commander_tests)
        target_link_libraries(${tgt} PRIVATE m ${CMAKE_DL_LIBS})
        target_compile_options(${tgt} PRIVATE -O3 -UNDEBUG -Wall -Wextra -Werror)
    endforeach()
endif()

configure_file(voxelflow_combat/presets.json ${CMAKE_CURRENT_BINARY_DIR}/presets.json COPYONLY)

enable_testing()
add_test(NAME horde_10k_combat_test COMMAND vf_horde_10k)
add_test(NAME world_nav_test        COMMAND vf_world_nav_tests)
add_test(NAME render_dod_test       COMMAND vf_render_tests)
add_test(NAME redstone_tool_test    COMMAND vf_redstone_tool_tests)
add_test(NAME cmd_engine_test       COMMAND vf_cmd_tests)
add_test(NAME subspace_6dof_test    COMMAND vf_subspace_tests)
add_test(NAME almighty_alife_test   COMMAND vf_almighty_tests)
