# VoxelFlow

High-performance voxel engine written in **pure C11 (Data-Oriented Design, zero C++)**, bridged into **Minecraft 26.3 (Fabric)** via **Java 25 FFM API** and **SDL3** (zero JNI).

Built and profiled for older desktop hardware (**Intel Xeon E3-1270 AVX1** + **NVIDIA GeForce GTX 1060 3GB** on Arch Linux).

## Architecture

- **Pure C11 DOD Core (`engine_src/`)**: flat cache-aligned arrays, bitmasks, power-of-2 bit shifts, zero hot-path allocations, compiled with `-std=c11 -Wall -Wextra -Werror`.
- **Vulkan 1.3 Deferred Renderer (`engine_src/voxelflow_render/`)**:
  - Multithreaded greedy mesher with 1-bit occupancy culling (`512 B` per 16×16×16 section).
  - Deferred G-Buffer + HDR GGX lighting + Bloom + Auto-Exposure + **AgX** tonemapping.
  - Analytical single-quad **3D isometric block icons** in the UI shader (`vk_ui.frag`).
  - Live **V-Sync** toggle (`FIFO` / `IMMEDIATE` / `MAILBOX`) and configurable FPS cap.
- **64 TPS Physics & Gravity (`vf_phys_avx1.c`)**:
  - Fixed `1/64 s` (`0.015625f`) timestep with interpolated rendering.
  - AoSoA<8> SIMD physics pool (`4096` dynamic bodies) + flat O(N) **Spatial Hash Grid** (`4096` buckets, zero malloc).
  - Power-of-2 dropped item stack merging and ring-buffer gravity chain collapse (`sand`, `red_sand`, `gravel`, 16× `concrete_powder`).
- **DOD Fluid Simulation**:
  - Lazy per-section fluid buffers (`0` CPU cost on dry/settled sections) with double-buffered 512 B active bitmasks.
  - Water & lava flow cadences, infinite water sources, lava+water reactions (obsidian/cobblestone/stone), clustered lava centroid lights, and real 16-frame animated Minecraft strips (`water_still`, `water_flow`, `lava_still`, `lava_flow`).
- **Fabric 26.3 Wrapper (`src/main/`)**:
  - Zero-JNI native bridge using Java 25 `java.lang.foreign` (FFM API) + SDL3 input/windowing.
  - Zero Mojang binary assets committed — block metadata and textures are loaded at runtime / via local parser (`parse_pantry_cubes.py`) from the user's own `client.jar`.

## Controls

- `W A S D` / `Space` / `Shift` / `Ctrl` — Move / Jump / Descend / Sprint
- `V` — Toggle Fly
- `E` — Inventory & Creative Catalog (`ТВЁРДЫЕ` / `ФИЗИКА` / `ЖИДКОСТИ` / `СВЕТ`) + `[X]` Trash (`Shift+LMB` clears all)
- `~` — Dev Panel (Time of day, `1X / 60X / 300X`, Creative ↔ Survival toggle, All-Blocks burst stress test)
- `LMB` / `RMB` / `MMB` — Break / Place / Pick Block
- `Q` — Throw item | `[` / `]` — Cycle block

## Building (Linux)

Prerequisites: `gcc`/`clang`, `cmake`, `glslangValidator` (Vulkan SDK), `python3`, JDK 25, and a local Minecraft `client.jar` placed in `pantry/client.jar`.

```bash
# 1. Generate local block header from your own Minecraft client.jar
python3 engine_src/voxelflow_render/tools/parse_pantry_cubes.py \
  pantry/client.jar \
  engine_src/voxelflow_render/include/vf_pantry_cubes.h

# 2. Build the C11 native engine
cmake -S engine_src -B engine_src/build
cmake --build engine_src/build -j$(nproc)

# 3. Copy libvoxelflow.so into Fabric natives & run
SO=$(find engine_src/build -name 'libvoxelflow.so' -print -quit)
mkdir -p src/main/resources/natives/linux-x86_64 build/resources/main/natives/linux-x86_64 run
cp -f "$SO" src/main/resources/natives/linux-x86_64/libvoxelflow.so
cp -f "$SO" build/resources/main/natives/linux-x86_64/libvoxelflow.so
cp -f "$SO" run/libvoxelflow.so

./gradlew runClient
```

## Repository Layout

- `engine_src/` — C11 DOD engine (`voxelflow_render`, `voxelflow_combat`, `voxelflow_world_nav`, `voxelflow_almighty`, `voxelflow_ai`)
- `src/main/` — Fabric 26.3 mod, Mixins, and Java 25 FFM bindings
- `vf_log_filter.py` — Console log filter helper
