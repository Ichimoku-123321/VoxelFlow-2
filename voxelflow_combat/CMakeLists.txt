cmake_minimum_required(VERSION 3.16)
project(voxelflow_combat C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(VF_BUILD_JNI "Build JNI bridge for Java 21 / NeoForge" ON)

set(VF_CORE_SOURCES
    src/combat_core.c
    src/simd_sse42.c
    src/simd_avx1.c
    src/simd_avx2.c
    src/simd_avx512.c
    src/vf_log.c
    src/vf_dag.c
    src/vf_net.c
    src/vf_anim.c
    src/vf_inventory.c
    src/vf_duelist.c
)

if(VF_BUILD_JNI)
    find_package(JNI QUIET)
    if(JNI_FOUND)
        list(APPEND VF_CORE_SOURCES src/vf_jni.c)
    else()
        message(STATUS "JNI not found; building standalone C11 core without JNI bridge")
    endif()
endif()

add_library(voxelflow_combat SHARED ${VF_CORE_SOURCES})

target_include_directories(voxelflow_combat PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(VF_BUILD_JNI AND JNI_FOUND)
    target_compile_definitions(voxelflow_combat PRIVATE VF_BUILD_JNI=1)
    target_include_directories(voxelflow_combat PRIVATE ${JNI_INCLUDE_DIRS})
endif()

if(MSVC)
    target_compile_options(voxelflow_combat PRIVATE /O2 /W4 /WX)
    set_source_files_properties(src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX")
    set_source_files_properties(src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    set_source_files_properties(src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "/arch:AVX512")
else()
    target_compile_options(voxelflow_combat PRIVATE -O3 -Wall -Wextra -Werror -fno-math-errno)
    set_source_files_properties(src/simd_sse42.c  PROPERTIES COMPILE_OPTIONS "-msse4.2")
    set_source_files_properties(src/simd_avx1.c   PROPERTIES COMPILE_OPTIONS "-mavx")
    set_source_files_properties(src/simd_avx2.c   PROPERTIES COMPILE_OPTIONS "-mavx2")
    set_source_files_properties(src/simd_avx512.c PROPERTIES COMPILE_OPTIONS "-mavx512f")
endif()

add_executable(vf_combat_tests tests/test_combat.c)
target_link_libraries(vf_combat_tests PRIVATE voxelflow_combat)
if(NOT MSVC)
    target_link_libraries(vf_combat_tests PRIVATE m)
    target_compile_options(vf_combat_tests PRIVATE -O3 -Wall -Wextra -Werror)
endif()

enable_testing()
add_test(NAME combat_dod_tests COMMAND vf_combat_tests)
