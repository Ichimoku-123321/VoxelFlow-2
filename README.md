# VoxelFlow C11 DOD Core (Master Bundle)

Монолитное C11-ядро (AoSoA, Multi-SIMD SSE4.2/AVX1/AVX2/AVX-512F, без ООП и без аллокаций в горячем пути):

- `voxelflow_combat/` — боёвка v2 (8 каналов статусов, Timing Wheel, фазы атаки, пул снарядов, JSON-пресеты, глобальный логгер, DAG-детектор циклов, 20B неткод, JNI).
- `voxelflow_world_nav/` — 512-байтные 1-битные секции мира, 3D DDA рейкаст, плоский 16×16 Spatial Hash, Flow Fields, A* и блуждание мобов.
- `voxelflow_render/` — OpenGL 4.6 AZDO/DSA бэкенд, GLSL 460 шейдеры, побитовый мешер, BC1 8:1 компрессор, 8 КБ/секция RGB Flood-Fill свет и точные Mixin-заготовки под NeoForge 1.21.1.
- `voxelflow_almighty/` — макро-слой «Всевышнего» (AoSoA<8> 64×64, «Прайм» 0–100%, динамическая реакция ИИ, океанские барьеры и молнии).

## Быстрая сборка и прогон тестов (Arch Linux)
```fish
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```
