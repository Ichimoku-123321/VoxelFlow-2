cmake_minimum_required(VERSION 3.16)
project(voxelflow_master C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(VF_BUILD_PARKED "Build parked modules (combat, ai, almighty, weapon_sdf)" ON)

# Active engine layers (strict DAG order: L0 -> L4)
set(VF_CORE_SOURCES
    vf_core/src/vf_task_dag.c
)

set(VF_WORLD_SOURCES
    vf_world/src/world_bitmask.c
    vf_world/src/nav_solver.c
    vf_world/src/vf_world_blocks.c
    vf_world/src/vf_world_fluids_flora.c
    vf_world/src/vf_world_containers.c
    vf_world/src/vf_world_inv.c
    vf_world/src/vf_world_save.c
)

set(VF_REDSTONE_SOURCES
    vf_redstone/src/vf_world_redstone.c
)

set(VF_PHYSICS_SOURCES
    vf_physics/src/vf_phys_avx1.c
    vf_physics/src/vf_phys_avx2.c
    vf_physics/src/vf_world_body.c
    vf_physics/src/vf_world_player.c
)

set(VF_RENDER_SOURCES
    vf_render/src/vf_vk_core.c
    vf_render/src/vf_vk_pipelines.c
    vf_render/src/vf_vk_frame.c
    vf_render/src/vf_world_mesh.c
    vf_render/src/vf_world_draw.c
    vf_render/src/vf_ui.c
    vf_render/src/vf_menu_main.c
    vf_render/src/vf_menu_hud.c
    vf_render/src/vf_menu_inv.c
    vf_render/src/vf_menu_babbage.c
)

set(VF_APP_SOURCES
    vf_app/src/vf_cmd_io.c
    vf_app/src/vf_cmd_exec.c
    vf_app/src/vf_world_interact.c
)

set(VF_COMMON_SOURCES
    ${VF_CORE_SOURCES}
    ${VF_WORLD_SOURCES}
    ${VF_REDSTONE_SOURCES}
    ${VF_PHYSICS_SOURCES}
    ${VF_RENDER_SOURCES}
    ${VF_APP_SOURCES}
)

if(VF_BUILD_PARKED)
    list(APPEND VF_COMMON_SOURCES
        parked/vf_weapon_sdf/src/vf_sdf_svo.c
        parked/vf_combat/src/combat_core.c
        parked/vf_combat/src/simd_sse42.c
        parked/vf_combat/src/simd_avx1.c
        parked/vf_combat/src/simd_avx2.c
        parked/vf_combat/src/simd_avx512.c
        parked/vf_combat/src/vf_log.c
        parked/vf_combat/src/vf_dag.c
        parked/vf_combat/src/vf_net.c
        parked/vf_combat/src/vf_magic_ranged.c
        parked/vf_combat/src/vf_presets_json.c
        parked/vf_combat/src/vf_anim.c
        parked/vf_combat/src/vf_inventory.c
        parked/vf_combat/src/vf_duelist.c
        parked/vf_almighty/src/almighty_core.c
        parked/vf_ai/src/vf_ai_core.c
        parked/vf_ai/src/vf_ai_trainer.c
        parked/vf_ai/src/vf_commander.c
    )
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB VF_VK_SHADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/shaders/vk/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/shaders/vk/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/shaders/vk/*.comp"
)
set(VF_VK_SPV_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/include/vf_vk_spv.h")
add_custom_command(
    OUTPUT ${VF_VK_SPV_HEADER}
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/tools/compile_spv.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/shaders/vk" "${VF_VK_SPV_HEADER}"
    DEPENDS ${VF_VK_SHADERS} "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/tools/compile_spv.py"
    COMMENT "Compiling Vulkan 1.3 SPIR-V shaders -> vf_vk_spv.h"
    VERBATIM
)
add_custom_target(vf_vk_shaders DEPENDS ${VF_VK_SPV_HEADER})

add_library(voxelflow SHARED ${VF_COMMON_SOURCES})
add_dependencies(voxelflow vf_vk_shaders)

target_include_directories(voxelflow PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/vf_core/include
    ${CMAKE_CURRENT_SOURCE_DIR}/vf_world/include
    ${CMAKE_CURRENT_SOURCE_DIR}/vf_redstone/include
    ${CMAKE_CURRENT_SOURCE_DIR}/vf_physics/include
    ${CMAKE_CURRENT_SOURCE_DIR}/vf_render/include
    ${CMAKE_CURRENT_SOURCE_DIR}/vf_app/include
)
if(VF_BUILD_PARKED)
    target_include_directories(voxelflow PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_weapon_sdf/include
        ${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_combat/include
        ${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_almighty/include
        ${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_ai/include
    )
endif()

if(MSVC)
    target_compile_options(voxelflow PRIVATE /O2 /W4 /WX)
    if(VF_BUILD_PARKED)
        set_source_files_properties(parked/vf_combat/src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX")
        set_source_files_properties(parked/vf_combat/src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
        set_source_files_properties(parked/vf_combat/src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "/arch:AVX512")
    endif()
else()
    target_compile_options(voxelflow PRIVATE -O3 -Wall -Wextra -Werror -fno-math-errno)
    find_package(Threads REQUIRED)
    target_link_libraries(voxelflow PRIVATE m ${CMAKE_DL_LIBS} Threads::Threads)
    set_source_files_properties(vf_physics/src/vf_phys_avx1.c PROPERTIES COMPILE_OPTIONS "-mavx")
    set_source_files_properties(vf_physics/src/vf_phys_avx2.c PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    if(VF_BUILD_PARKED)
        set_source_files_properties(parked/vf_combat/src/simd_sse42.c  PROPERTIES COMPILE_OPTIONS "-msse4.2")
        set_source_files_properties(parked/vf_combat/src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "-mavx")
        set_source_files_properties(parked/vf_combat/src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "-mavx2")
        set_source_files_properties(parked/vf_combat/src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "-mavx512f")
    endif()
endif()

# Active Test Executables
add_executable(vf_world_nav_tests     vf_world/tests/test_world_nav.c)
add_executable(vf_render_tests        vf_render/tests/test_render.c)
add_executable(vf_redstone_tool_tests vf_redstone/tests/test_redstone_and_tools.c)
add_executable(vf_cmd_tests           vf_app/tests/test_cmd.c)
add_executable(vf_subspace_tests      vf_physics/tests/test_subspace.c)

set(VF_TEST_TARGETS vf_world_nav_tests vf_render_tests vf_redstone_tool_tests vf_cmd_tests vf_subspace_tests)

if(VF_BUILD_PARKED)
    add_executable(vf_horde_10k       parked/vf_combat/tests/test_horde_10k.c)
    add_executable(vf_almighty_tests  parked/vf_almighty/tests/test_almighty.c)
    add_executable(vf_ai_train        parked/vf_ai/tests/test_ai_train.c)
    add_executable(vf_commander_tests parked/vf_ai/tests/test_commander.c)
    list(APPEND VF_TEST_TARGETS vf_horde_10k vf_almighty_tests vf_ai_train vf_commander_tests)
    configure_file(parked/vf_combat/presets.json ${CMAKE_CURRENT_BINARY_DIR}/presets.json COPYONLY)
endif()

foreach(tgt ${VF_TEST_TARGETS})
    target_link_libraries(${tgt} PRIVATE voxelflow)
    if(NOT MSVC)
        target_link_libraries(${tgt} PRIVATE m ${CMAKE_DL_LIBS})
        target_compile_options(${tgt} PRIVATE -O3 -UNDEBUG -Wall -Wextra -Werror)
    endif()
endforeach()

enable_testing()
add_test(NAME world_nav_test     COMMAND vf_world_nav_tests)
add_test(NAME render_dod_test    COMMAND vf_render_tests)
add_test(NAME redstone_tool_test COMMAND vf_redstone_tool_tests)
add_test(NAME cmd_engine_test    COMMAND vf_cmd_tests)
add_test(NAME subspace_6dof_test COMMAND vf_subspace_tests)
if(VF_BUILD_PARKED)
    add_test(NAME horde_10k_combat_test COMMAND vf_horde_10k)
    add_test(NAME almighty_alife_test   COMMAND vf_almighty_tests)
endif()
