# CMake generated Testfile for 
# Source directory: /home/ichimoku/dev/voxelflow/engine_src
# Build directory: /home/ichimoku/dev/voxelflow/engine_src/build_ubsan
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(horde_10k_combat_test "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_horde_10k")
set_tests_properties(horde_10k_combat_test PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_horde_10k" _BACKTRACE_TRIPLES "/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;132;add_test;/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;0;")
add_test(world_nav_test "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_world_nav_tests")
set_tests_properties(world_nav_test PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_world_nav_tests" _BACKTRACE_TRIPLES "/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;133;add_test;/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;0;")
add_test(render_dod_test "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_render_tests")
set_tests_properties(render_dod_test PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_render_tests" _BACKTRACE_TRIPLES "/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;134;add_test;/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;0;")
add_test(almighty_alife_test "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_almighty_tests")
set_tests_properties(almighty_alife_test PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_almighty_tests" _BACKTRACE_TRIPLES "/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;135;add_test;/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;0;")
add_test(micro_ai_es_test "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_ai_train" "vf_commander_tests")
set_tests_properties(micro_ai_es_test PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/home/ichimoku/dev/voxelflow/engine_src/build_ubsan/vf_ai_train" _BACKTRACE_TRIPLES "/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;136;add_test;/home/ichimoku/dev/voxelflow/engine_src/CMakeLists.txt;0;")
