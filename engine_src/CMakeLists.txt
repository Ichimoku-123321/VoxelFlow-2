cmake_minimum_required(VERSION 3.16)
project(voxelflow_master C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(VF_BUILD_PARKED "Build parked modules (combat, ai, almighty, weapon_sdf)" ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Vulkan 1.3 SPIR-V shader codegen (belongs to L4 vf_render)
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

# =====================================================================
# STRICT 6-LAYER DAG OBJECT LIBRARIES (Compile-Time Include Isolation)
# L0 vf_core -> L1 vf_world -> L2 vf_redstone -> L3 vf_physics -> L4 vf_render -> L5 vf_app
# =====================================================================
set(INC_L0 "${CMAKE_CURRENT_SOURCE_DIR}/vf_core/include")
set(INC_L1 "${CMAKE_CURRENT_SOURCE_DIR}/vf_world/include")
set(INC_L2 "${CMAKE_CURRENT_SOURCE_DIR}/vf_redstone/include")
set(INC_L3 "${CMAKE_CURRENT_SOURCE_DIR}/vf_physics/include")
set(INC_L4 "${CMAKE_CURRENT_SOURCE_DIR}/vf_render/include")
set(INC_L5 "${CMAKE_CURRENT_SOURCE_DIR}/vf_app/include")

add_library(vf_core_obj OBJECT
    vf_core/src/vf_arena.c
    vf_core/src/vf_task_dag.c
)
target_include_directories(vf_core_obj PRIVATE ${INC_L0})

add_library(vf_world_obj OBJECT
    vf_world/src/world_bitmask.c
    vf_world/src/nav_solver.c
    vf_world/src/vf_world_state.c
    vf_world/src/vf_world_shape.c
    vf_world/src/vf_world_defs.c
    vf_world/src/vf_world_registry.c
    vf_world/src/vf_world_chunks.c
    vf_world/src/vf_world_tools.c
    vf_world/src/vf_world_flora.c
    vf_world/src/vf_world_fluids.c
    vf_world/src/vf_world_containers.c
    vf_world/src/vf_world_cont_ui.c
    vf_world/src/vf_world_inv.c
)
target_include_directories(vf_world_obj PRIVATE ${INC_L0} ${INC_L1})

add_library(vf_redstone_obj OBJECT
    vf_redstone/src/vf_rs_nodes.c
    vf_redstone/src/vf_rs_compiler.c
    vf_redstone/src/vf_rs_step.c
    vf_redstone/src/vf_bb_texgen.c
    vf_redstone/src/vf_rs_world.c
)
target_include_directories(vf_redstone_obj PRIVATE ${INC_L0} ${INC_L1} ${INC_L2})

add_library(vf_physics_obj OBJECT
    vf_physics/src/vf_phys_avx1.c
    vf_physics/src/vf_phys_collide.c
    vf_physics/src/vf_phys_avx2.c
    vf_physics/src/vf_phys_world_glue.c
    vf_physics/src/vf_subspace_body.c
    vf_physics/src/vf_subspace_sensors.c
    vf_physics/src/vf_subspace_joints.c
    vf_physics/src/vf_subspace_aero.c
    vf_physics/src/vf_subspace_coupler.c
    vf_physics/src/vf_subspace_ray.c
    vf_physics/src/vf_subspace_interact.c
)
target_include_directories(vf_physics_obj PRIVATE ${INC_L0} ${INC_L1} ${INC_L2} ${INC_L3})

add_library(vf_render_obj OBJECT
    vf_render/src/vf_vk_core.c
    vf_render/src/vf_vk_mem.c
    vf_render/src/vf_vk_swapchain.c
    vf_render/src/vf_vk_pipelines.c
    vf_render/src/vf_vk_world_init.c
    vf_render/src/vf_vk_upload.c
    vf_render/src/vf_vk_pass.c
    vf_render/src/vf_vk_frame.c
    vf_render/src/vf_render_light.c
    vf_render/src/vf_render_mesh.c
    vf_render/src/vf_render_scene.c
    vf_render/src/vf_render_sky.c
    vf_render/src/vf_render_draw.c
    vf_render/src/vf_ui.c
    vf_render/src/vf_ui_text.c
    vf_render/src/vf_ui_widgets.c
    vf_render/src/vf_menu_main.c
    vf_render/src/vf_menu_hud.c
    vf_render/src/vf_menu_inv.c
    vf_render/src/vf_menu_cont.c
    vf_render/src/vf_menu_babbage.c
    vf_render/src/vf_menu_console.c
)
add_dependencies(vf_render_obj vf_vk_shaders)
target_include_directories(vf_render_obj PRIVATE ${INC_L0} ${INC_L1} ${INC_L2} ${INC_L3} ${INC_L4})

add_library(vf_app_obj OBJECT
    vf_app/src/vf_app_init.c
    vf_app/src/vf_app_tick.c
    vf_app/src/vf_app_save.c
    vf_app/src/vf_app_save_body.c
    vf_app/src/vf_app_load.c
    vf_app/src/vf_cmd_io.c
    vf_app/src/vf_cmd_parse.c
    vf_app/src/vf_cmd_exec.c
    vf_app/src/vf_cmd_query.c
    vf_app/src/vf_console.c
    vf_app/src/vf_app_break.c
    vf_app/src/vf_app_use.c
    vf_app/src/vf_app_place.c
)
target_include_directories(vf_app_obj PRIVATE ${INC_L0} ${INC_L1} ${INC_L2} ${INC_L3} ${INC_L4} ${INC_L5})

set(VF_ACTIVE_OBJS vf_core_obj vf_world_obj vf_redstone_obj vf_physics_obj vf_render_obj vf_app_obj)
set(VF_LINK_OBJECTS
    $<TARGET_OBJECTS:vf_core_obj>
    $<TARGET_OBJECTS:vf_world_obj>
    $<TARGET_OBJECTS:vf_redstone_obj>
    $<TARGET_OBJECTS:vf_physics_obj>
    $<TARGET_OBJECTS:vf_render_obj>
    $<TARGET_OBJECTS:vf_app_obj>
)

if(VF_BUILD_PARKED)
    add_library(vf_parked_obj OBJECT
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
    target_include_directories(vf_parked_obj PRIVATE
        ${INC_L0} ${INC_L1}
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_weapon_sdf/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_combat/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_almighty/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_ai/include"
    )
    list(APPEND VF_ACTIVE_OBJS vf_parked_obj)
    list(APPEND VF_LINK_OBJECTS $<TARGET_OBJECTS:vf_parked_obj>)
endif()

# Shared engine library for Java FFM & tests
add_library(voxelflow SHARED ${VF_LINK_OBJECTS})
target_include_directories(voxelflow PUBLIC ${INC_L0} ${INC_L1} ${INC_L2} ${INC_L3} ${INC_L4} ${INC_L5})
if(VF_BUILD_PARKED)
    target_include_directories(voxelflow PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_weapon_sdf/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_combat/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_almighty/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/parked/vf_ai/include"
    )
endif()

if(MSVC)
    foreach(obj ${VF_ACTIVE_OBJS})
        target_compile_options(${obj} PRIVATE /O2 /W4 /WX)
    endforeach()
    if(VF_BUILD_PARKED)
        set_source_files_properties(parked/vf_combat/src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX")
        set_source_files_properties(parked/vf_combat/src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
        set_source_files_properties(parked/vf_combat/src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "/arch:AVX512")
    endif()
else()
    foreach(obj ${VF_ACTIVE_OBJS})
        target_compile_options(${obj} PRIVATE -O3 -Wall -Wextra -Werror -fno-math-errno)
    endforeach()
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
add_executable(rs_helm_imu_test       tests/rs_helm_imu_test.c)
add_executable(subspace_actuators_test tests/subspace_actuators_test.c)
add_executable(subspace_interact_test  tests/subspace_interact_test.c)
add_executable(console_cmd_test        tests/console_cmd_test.c)

set(VF_TEST_TARGETS vf_world_nav_tests vf_render_tests vf_redstone_tool_tests vf_cmd_tests vf_subspace_tests rs_helm_imu_test subspace_actuators_test subspace_interact_test console_cmd_test)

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
add_test(NAME world_nav_test      COMMAND vf_world_nav_tests)
add_test(NAME render_dod_test     COMMAND vf_render_tests)
add_test(NAME redstone_tool_test  COMMAND vf_redstone_tool_tests)
add_test(NAME cmd_engine_test     COMMAND vf_cmd_tests)
add_test(NAME subspace_6dof_test  COMMAND vf_subspace_tests)
add_test(NAME rs_helm_imu_test    COMMAND rs_helm_imu_test)
add_test(NAME subspace_actuators_test COMMAND subspace_actuators_test)
add_test(NAME subspace_interact_test  COMMAND subspace_interact_test)
add_test(NAME console_cmd_test        COMMAND console_cmd_test)
add_test(NAME arch_dag_guard_test COMMAND ${Python3_EXECUTABLE}
         "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_arch_dag.py"
         "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
if(VF_BUILD_PARKED)
    add_test(NAME horde_10k_combat_test COMMAND vf_horde_10k)
    add_test(NAME almighty_alife_test   COMMAND vf_almighty_tests)
endif()
