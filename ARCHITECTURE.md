# VoxelFlow-2 Architecture Passport

Read this file first before modifying any code.

## Target Hardware & Engine Constraints
- **Stack:** Pure C11 + Vulkan 1.3 + Java 21 FFM bridge (ZERO C++, ZERO OOP, ZERO OpenGL 4.6, ZERO `malloc` in the 64 TPS tick).
- **Target Hardware:** Intel Xeon E3-1270 (SSE4.2 + AVX1; NO mandatory AVX2/AVX-512/BMI2) + GTX 1060 3GB (NO ReBAR).
- **Simulation:** Fixed 64 TPS (`TICK_DT = 1.0f / 64.0f`), Data-Oriented Design (SoA/AoSoA).
- **Signals & Actuators:** 8-bit redstone `0..255` (`redstone_wire` = 16 blocks, zero logical decay, visual `wire_dist`). Directional actuators use signed `int8_t` (`0` = stop/center, `+1..+127` = fwd/CW, `-1..-128` = rev/CCW). No copper.

## The 5 Iron Laws
1. **Strict Acyclic DAG (top-down only):**
   `vf_app (L4) -> vf_render (L3) -> [vf_redstone | vf_physics] (L2) -> vf_world (L1) -> vf_core (L0)`
   Lower layers NEVER `#include` higher layers. Sibling L2 domains NEVER reach into each other's internals; `vf_app` wires them together.
2. **Single Owner per State:** `vf_world` owns `g_secs`/containers/save, `vf_redstone` owns `g_rs`/Babbage drums, `vf_physics` owns `g_phys`/`g_bodies`, `vf_render` owns `g_vk`/UI, `vf_app` owns `g_cmd`/interact/FFM.
3. **SSOT:** Block properties, shapes, and texture layers live ONLY in `vf_block_def_t` + GPU `ssbo_tex_meta` (binding 13).
4. **Pure Vulkan 1.3:** All shaders live in `engine_src/vf_render/shaders/vk/` and compile to `vf_vk_spv.h`.
5. **File Size Cap:** Every hand-written `.c` and `.h` file MUST stay `<= 500` lines.

## Active Module Map (`engine_src/`)
- `vf_core/`     — L0: task DAG, core math/utilities (zero dependencies).
- `vf_world/`    — L1: chunks `g_secs`, block registry, fluids/flora, containers, inventory, VFS3 save, nav/bitmask.
- `vf_redstone/` — L2: 8-bit redstone graph (`vf_redstone.h`), Babbage drum VM (`vf_babbage.h`), punch cards.
- `vf_physics/`  — L2: AVX1/AVX2 item/player physics, 6-DOF subspace bodies (`body_id > 0`), anchor, hinge_360.
- `vf_render/`   — L3: Vulkan 1.3 backend (`vf_vk_*`), SPIR-V shaders, greedy mesher, dynamic instances, UI/menus (read-only access to world/sim).
- `vf_app/`      — L4: player interaction, FIFO/epoll command engine (`vf_cmd_*`), Java FFM integration.
- `parked/`      — Deferred modules kept compiling (`vf_combat`, `vf_ai`, `vf_almighty`, `vf_weapon_sdf`). Do NOT modify unless explicitly requested.

## Mandatory Verification Gate
1. `cmake --build engine_src/build -j$(nproc)` (`-Wall -Wextra -Werror`, zero warnings).
2. `ctest --test-dir engine_src/build --output-on-failure` (100% PASS).
3. Cross-check all FFM symbols in `VoxelFlowNative.java` vs `nm -D engine_src/build/libvoxelflow.so` (0 missing).
4. `./gradlew compileJava` (`BUILD SUCCESSFUL`).
