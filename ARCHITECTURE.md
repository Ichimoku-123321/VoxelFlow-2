# VoxelFlow Engine — Architectural Specification (SSOT)

> **A massively over-engineered voxel engine & total overhaul written in C11, bridged into Minecraft 26.3 (Fabric) via Java 25 FFM API and SDL3.**

This document is the authoritative architectural contract for `engine_src/` and the Java FFM bridge (`VoxelFlowNative.java`). Every new subsystem (including `10/20`–`20/20`) must satisfy all compile-time, link-time, and runtime invariants defined below.

---

## 1. Technology Stack & System Boundaries

| Layer / Boundary | Technology | Responsibility |
| :--- | :--- | :--- |
| **Native Engine (`libvoxelflow.so`)** | C11 (`-O3 -Wall -Wextra -Werror -fno-math-errno`), SIMD (AVX1 / AVX2+FMA) | World state, voxel storage, greedy mesher, RGB/sky lighting, fluids, flora, redstone/Babbage VM, 6-DOF physics, renderer, UI/HUD, persistence |
| **GPU Backend** | Vulkan 1.3 + SPIR-V (`glslc`, 17 shaders compiled into `vf_vk_spv.h`) | Deferred G-buffer, lighting/bloom, sky & ephemerides, instanced flora, dynamic bodies, SDF/UI quad-batching |
| **Window & Raw Input** | SDL3 | Window management, Vulkan surface creation, raw keyboard/mouse input |
| **Host Bridge** | Minecraft 26.3 (Fabric), **Java 25 Foreign Function & Memory (FFM) API** | Thin native bridge (`VoxelFlowNative.java`), loading `libvoxelflow.so`, reading unobfuscated vanilla assets/data at runtime |

---

## 2. Vanilla Asset & Data Policy (Zero-Copy / No-Theft Rule)

* **Strict Prohibition:** Vanilla Minecraft textures (`.png`), models, audio (`.ogg`/`.wav`), or data files (`.json` recipes, tags, loot tables) must **never** be copied into or committed to this repository.
* **Runtime Ingestion Only:** All vanilla assets and game definitions are read **at runtime** on the user's machine from the local unobfuscated **Minecraft 26.3** client via Fabric `ResourceManager` or the local client JAR, then uploaded into C11 through FFM buffers (`vf_vk_upload_ui_tex`, `vf_vk_upload_sprite_rgba`, and registry/recipe loaders).
* **Allowed in Repository:**
  1. Procedural texture generators written in C (`vf_bb_texgen.c`, `resynth_all_tool_icons` in `vf_world_tools.c`, `upload_procedural_block`).
  2. Pure symbolic keys / string identifiers (e.g., `"iron_ingot"`, `"minecraft:crafting_table"`) resolved at runtime.
  3. Original VoxelFlow assets (GLSL/SPIR-V shaders, bitmap font tables, custom UI themes/layouts).

---

## 3. Strict 6-Layer DAG (`L0` to `L5`)

Dependencies are strictly unidirectional **top-down** (from `L5` down to `L0`). Upward `#include` directives and upward symbol references are **physically enforced** by two automated gates:

1. **Compile-Time Gate (`CMakeLists.txt`):** Each layer compiles as an isolated CMake `OBJECT` library (`vf_*_obj`) with `PRIVATE` `target_include_directories` exposing only its own layer and lower-ranked layers.
2. **Object / Symbol Gate (`ctest` running `arch_dag_guard_test`):** `engine_src/tools/check_arch_dag.py` inspects `nm -g --defined-only` and `nm -u` across every `.o` file in `L0..L5`. Any symbol reference where `rank(src) < rank(dst)` fails the build.

### Layer Hierarchy (Top-Down)

1. **L5 `vf_app`** (`vf_app_obj`) — initialization, fixed 64 TPS loop, save/load, LMB/RMB interaction, command console, and hook registration. Depends on `L0..L4`.
2. **L4 `vf_render`** (`vf_render_obj`) — Vulkan 1.3 backend, greedy mesher, floodfill lighting, scene/sky, `vf_ui`, menus, and HUD. Depends on `L0..L3`.
3. **L3 `vf_physics`** (`vf_physics_obj`) — SIMD AoSoA body pool, world/body collisions, 6-DOF subspace bodies, anchors, and hinges. Depends on `L0..L2`.
4. **L2 `vf_redstone`** (`vf_redstone_obj`) — DAG redstone compiler, tick solver, 8-bit Babbage VM, punchcards, and drums. Depends on `L0..L1`.
5. **L1 `vf_world`** (`vf_world_obj`) — SSOT block/item registry, 16x16x16 palette chunks and bitmasks, shapes, flora, fluids, containers, inventory, and tools. Depends on `L0`.
6. **L0 `vf_core`** (`vf_core_obj`) — zero external dependencies: compile-time SSOT IDs/masks, frame arena, and lock-free work-stealing DAG.

### Bottom-Up Communication via `vf_world_hooks_t`

Lower layers (`L1..L4`) never call upper-layer functions directly. All upward notifications pass through the callback dispatch table `vf_world_hooks_t g_vf_hooks` (declared in `vf_world/include/vf_world_internal.h`), populated **exclusively** by `L5` (`vf_app_register_hooks()` in `vf_app/src/vf_app_init.c`):

* **L1 to L2:** `on_block_changed`, `is_rs_powered`, `free_punch_card`
* **L1/L2 to L3:** `on_body_block_changed`, `spawn_dropped_item`, `get_player_pos`, `get_cam_eye`, `on_hinge_detach`, `on_hinge_attach`
* **L1/L2 to L4:** `is_vk_active`, `upload_sprite_rgba`, `upload_ui_icon`, `upload_tex_meta`

---

## 4. Complete Module Map (`engine_src/`)

### `L0: vf_core` (`vf_core_obj` — includes: `L0`)
* `include/vf_ssot_ids.h` — zero-dependency compile-time constants (`VF_TEX_META_*`, `VF_RS_KIND_*`, `VF_RS8B_TEX_*`, `VF_UIMODE_*`, `VF_LIGHT_PROF_*`).
* `include/vf_task_dag.h` — lock-free frame arena and work-stealing task DAG API.
* `src/vf_arena.c` — 64-byte aligned bump-pointer frame arena.
* `src/vf_task_dag.c` — Chase-Lev work-stealing deques and multi-threaded DAG scheduler.

### `L1: vf_world` (`vf_world_obj` — includes: `L0, L1`)
* `include/vf_stone_world.h` — public FFM/engine API for world state, inventory, containers, and tools.
* `include/vf_world_internal.h` — `L1` internal structs (`stone_sec_t`), `vf_world_hooks_t`, and inline predicates.
* `include/vf_world_nav.h`, `src/world_bitmask.c`, `src/nav_solver.c` — 1-bit solidity bitmasks and fast voxel navigation.
* `include/vf_shape.h`, `src/vf_world_shape.c` — non-cube geometry and sub-box colliders (slabs, stairs, fences, trapdoors).
* `include/vf_flora.h`, `src/vf_world_flora.c` — flora simulation, farmland hydration, min-heap sapling scheduler, procedural trees.
* `include/vf_container.h`, `src/vf_world_containers.c`, `src/vf_world_cont_ui.c` — container pool, hopper/furnace ticks, chest lid animations, workstation recipe evaluation, and container UI clicks.
* `include/vf_tool.h`, `src/vf_world_tools.c` — alloy tool forging (8 ores), durability calculation, and procedural tool icon synthesis.
* `src/vf_world_state.c` — session state, timers, `g_dmg_hp`, block friction, and kinetic impact damage.
* `src/vf_world_defs.c`, `src/vf_world_registry.c` — SSOT `g_block_defs` catalog, `VF_*_RT_SPECS` tables, harvest LUT, and `tex_meta` builder.
* `src/vf_world_chunks.c` — 16x16x16 section hash table, dynamic bit-packed palettes, `get/set_block_world`, `get/set_block_body`.
* `src/vf_world_fluids.c` — falling-block gravity queue and layered water/lava fluid simulation.
* `src/vf_world_inv.c` — 36-slot player inventory, hotbar, cursor slot, and item dropping.

### `L2: vf_redstone` (`vf_redstone_obj` — includes: `L0..L2`)
* `include/vf_redstone.h`, `include/vf_redstone_internal.h` — redstone network, node, island, and event-wheel data structures.
* `include/vf_babbage.h` — 8-bit Babbage VM (ALU, registers, punchcards, drums, ISA encoders).
* `src/vf_rs_compiler.c` — dirty redstone graph compiler into flat evaluation netlists.
* `src/vf_rs_step.c` — deterministic redstone tick solver.
* `src/vf_rs_world.c` — world/body block synchronization with redstone nodes and drum UI bridge.
* `src/vf_bb_texgen.c` — procedural 16x16 texture generator for 8-bit logic blocks.

### `L3: vf_physics` (`vf_physics_obj` — includes: `L0..L3`)
* `include/vf_phys_pool.h`, `include/vf_physics_internal.h` — AoSoA rigid/item body pool (`vf_phys_tile8_t`, 8 bodies per SIMD tile).
* `include/vf_subspace.h`, `src/vf_subspace_body.c` — 6-DOF subspace bodies (vehicles/contraptions), anchors, hinges, and drydock mode.
* `src/vf_phys_avx1.c` (`-mavx`), `src/vf_phys_avx2.c` (`-mavx2 -mfma`) — SIMD physics integration and runtime CPU dispatch.
* `src/vf_phys_collide.c` (`-mavx`) — world/shape collision resolution and spatial-hash body-body collisions.
* `src/vf_phys_world_glue.c` — falling-block resting bake, buoyancy/fluid physics, and interpolated camera eye helpers.

### `L4: vf_render` (`vf_render_obj` — includes: `L0..L4`)
* `include/vf_vk_backend.h`, `include/vf_vk_internal.h`, `include/vf_vk_spv.h` *(auto-generated)* — Vulkan 1.3 backend contract and SPIR-V binaries.
* `src/vf_vk_core.c`, `src/vf_vk_mem.c`, `src/vf_vk_swapchain.c` — Vulkan instance/device bootstrap, memory/image/mipmap allocators, and swapchain lifecycle.
* `src/vf_vk_pipelines.c`, `src/vf_vk_world_init.c` — graphics/compute pipeline builders and world/UI descriptor sets.
* `src/vf_vk_upload.c`, `src/vf_vk_pass.c`, `src/vf_vk_frame.c` — SSBO/texture uploaders, deferred G-buffer/lighting passes, and frame recording.
* `include/vf_render.h`, `include/vf_render_internal.h` — mesh vertex/face structs, frustum planes, and GPU instance descriptors.
* `src/vf_render_light.c` — cross-section RGB + Sky BFS floodfill solver.
* `src/vf_render_mesh.c` — multi-threaded greedy mesher for cubes, fluids, and custom shapes.
* `src/vf_render_scene.c`, `src/vf_render_sky.c`, `src/vf_render_draw.c` — dynamic body instances, hierarchical occlusion sync, sun/moon ephemerides, and `vf_stone_draw`.
* `include/vf_ui.h`, `include/vf_ui_internal.h`, `src/vf_ui.c`, `src/vf_ui_text.c`, `src/vf_ui_widgets.c` — immediate-mode Vulkan UI engine, UTF-8 Cyrillic/Latin glyph batcher, themes, and interactive widgets.
* `include/vf_menu.h`, `include/vf_menu_internal.h`, `src/vf_menu_main.c`, `src/vf_menu_hud.c`, `src/vf_menu_inv.c`, `src/vf_menu_cont.c`, `src/vf_menu_babbage.c` — main menu, HUD, inventory/creative/alloy forge, container screens, and Babbage drum editor.

### `L5: vf_app` (`vf_app_obj` — includes: `L0..L5`)
* `include/vf_app_internal.h`, `include/vf_cmd.h` — `VFS2` save format tags (`RDST`, `BABB`, `FLUD`, `TOOL`) and command console API.
* `src/vf_app_init.c` — engine initialization and `vf_world_hooks_t` registration.
* `src/vf_app_tick.c` — fixed 64 TPS simulation step, raycasting, and cross-layer tick orchestration.
* `src/vf_app_break.c`, `src/vf_app_use.c`, `src/vf_app_place.c` — separated LMB mining/pick-block, RMB interaction (containers, redstone, tools, buckets), and block placement.
* `src/vf_app_save.c`, `src/vf_app_load.c` — atomic world persistence (`world.vfs.tmp` renamed into place) and deserialization.
* `src/vf_cmd_io.c`, `src/vf_cmd_exec.c` — command parser and execution handlers.

### Parked Modules (`engine_src/parked/`, `-DVF_BUILD_PARKED=ON`)
Pre-built C11/SIMD subsystems awaiting integration in phases `10/20`–`19/20`:
* `parked/vf_combat` — SIMD combat engine (SSE4.2 / AVX1 / AVX2 / AVX-512), duelists, ranged magic, presets.
* `parked/vf_weapon_sdf` — SVO/SDF weapon geometry.
* `parked/vf_ai` — AI training and tactical commander.
* `parked/vf_almighty` — A-Life world simulation.

---

## 5. Engineering Invariants (DOD & Guardrails)

1. **500-Line Ceiling:** Every active `.c` and `.h` file in `vf_core..vf_app` must remain at or under 500 lines (excluding auto-generated `vf_vk_spv.h` and `vf_pantry_cubes.h`). Enforced as a **hard failure** in `arch_dag_guard_test`.
2. **Honest Filenames:** Every `.c` filename must match its layer prefix (`vf_<layer>_<domain>.c`) and single responsibility.
3. **Data-Oriented Design:** Hot structures are cache-line aligned (`_Alignas(64)`), physics bodies use AoSoA (8 bodies per tile), hash tables and ring buffers use power-of-two capacities (`& (CAP - 1)`), and zero `malloc/free` calls are permitted inside the 64 TPS tick or render frame loop.
4. **Zero-Warning Build:** `-Wall -Wextra -Werror` is enforced across all active and test targets.
5. **Java 25 FFM Parity:** Every `vf_*` symbol bound in `src/main/java/com/voxelflow/nativebridge/VoxelFlowNative.java` must be exported by `libvoxelflow.so`.

---

## 6. Mandatory Pre-Commit Verification Gate

Before every commit, run CMake configure and build in Release mode (`cmake -S engine_src -B engine_src/build -DCMAKE_BUILD_TYPE=Release && cmake --build engine_src/build -j`), run `ctest --test-dir engine_src/build --output-on-failure`, and verify Java compilation with `./gradlew compileJava`.

Active `ctest` suite (8/8 required):
1. `world_nav_test` — solidity bitmasks and voxel navigation (`L1`).
2. `render_dod_test` — render DOD layouts and `VFS2` save/load round-trip (`L4/L5`).
3. `redstone_tool_test` — redstone compilation/ticking, Babbage VM, and alloy tool forging (`L1/L2`).
4. `cmd_engine_test` — console command parser and handlers (`L5`).
5. `subspace_6dof_test` — 6-DOF subspace bodies, anchors, and hinges (`L3/L5`).
6. `arch_dag_guard_test` — **0 upward symbol dependencies via `nm` (`L0..L5`) and 0 active files over 500 lines**.
7. `horde_10k_combat_test` — `parked/vf_combat` regression.
8. `almighty_alife_test` — `parked/vf_almighty` regression.

---

## 7. Module Roadmap (`1/20`–`20/20`)

* **Completed (`1/20`–`9/20`):**
  `1/20` Solid Blocks, `2/20` Gravity Blocks, `3/20` Custom Shapes, `4/20` Containers & Workstations, `5/20` Flora & Trees, `6/20` RGB/Sky Light, `7/20` Fluids & Buckets, `8/20` Redstone + 8-bit Babbage VM + 6-DOF Subspace, `9/20` Harvest Tools & Alloy Forging.
* **Planned / Next (`10/20`–`20/20`):**
  * `18/20 MATERIAL` — ingots, ore nuggets, dyes, smithing templates, music discs, books, and a **toggleable, data-driven recipe engine** (3x3 / 2x2 crafting, smelting, stonecutting, smithing) fed from local Minecraft 26.3 runtime data.
  * `14/20 FOOD` — food items, hunger/saturation, health regeneration.
  * `13/20 ARMOR` — 4 armor slots, shield/offhand, leather dyeing, elytra, damage reduction.
  * `10/20 WEAPON_MELEE` + `11/20 WEAPON_RANGED` + `12/20 AMMO` — melee/ranged combat and projectiles (wiring `parked/vf_combat`).
  * `15/20 POTION` — status effects and brewing stand logic.
  * `16/20 UTILITY_SPECIAL` — spyglass, compasses, clocks, maps, fishing rod, lead, totem of undying, goat horn.
  * `17/20 VEHICLE` — boats, rafts, minecarts.
  * `19/20 MOBS / SPAWN_EGG` — live entities over `vf_phys_pool` + `parked/vf_ai` + `parked/vf_almighty`.
  * `20/20 CUSTOM_HUD` — customizable HUD/UI layer engine over `vf_ui` (layering, drag-repositioning, and scaling of hotbar, HP, hunger, and armor).