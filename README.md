# FireWild

A wildfire-spread simulation whose real purpose is to **show the performance
difference between serial and parallel execution** of the same workload — serial
CPU, OpenMP, GPU compute shaders, and CUDA — on an interactive, visual benchmark.

The world is a grid of trees of varying height, moisture and fuel density over
procedurally generated terrain. Fire spreads as a probabilistic cellular
automaton biased by **wind** and **slope** (fire climbs). Trees are drawn with
hardware instancing and tinted by state: **green → burning (orange/red glow) →
black (charred)**.

![in action](docs/firewild.png)

## Why it's a fair benchmark

- **One shared kernel.** Every backend calls the same `step_cell()` (in
  `src/sim/spread.h`), so they do identical work.
- **Counter-based RNG.** Ignition randomness is a pure hash of
  `(x, y, tick, seed)` — no shared RNG state. The parallel backends are both
  lock-free *and* produce results bit-identical to the serial one, which makes
  the comparison honest and verifiable.
- **Double-buffered state.** A step reads the current grid buffer and writes the
  next, then swaps — no locks, no read/write hazards between cells.
- **Step time, not frame time.** The UI times just the `step()` call and reports
  **ms/step** and **M cells/s**. Toggle VSync off before benchmarking.

## Build

Needs a C++20 compiler, CMake ≥ 3.24, and system GLFW3 + GLM. Dear ImGui is
fetched automatically; glad (GL 4.6 core) and tinyobjloader are vendored.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/firewild
```

CUDA backend (optional, once the toolkit is installed):
`cmake -S . -B build -DFIREWILD_ENABLE_CUDA=ON`

## Controls

- **Left-drag** orbit · **scroll** zoom.
- Panel: pick the compute **Backend**, **Play/Pause/Step**, **Benchmark 200
  steps**, ignite, and tune wind / slope / base probability / burn time / grid
  size.
- `FIREWILD_AUTOPLAY=1 ./build/firewild` starts the fire running immediately
  (used for demos and screenshots).

## Layout

```
src/sim/      grid data, spread model (shared kernel), backends (serial, OpenMP)
src/render/   mesh + procedural/OBJ tree, terrain/water meshes, shaders,
              orbit camera, instanced + plain mesh renderers
src/core/     window (GLFW/GL/ImGui) and the App glue + benchmark UI
assets/       GLSL shaders; drop a real tree at assets/models/tree.obj to override
external/     vendored glad (GL 4.6 core) and tinyobjloader
```

## Roadmap

- [x] Serial + OpenMP CPU backends, instanced render, benchmark UI
- [x] Real tree model in `assets/models/tree.obj` (Kenney Nature Kit, CC0)
- [x] `std::thread` tiled backend (persistent worker pool)
- [x] Ground/terrain heightmesh + translucent water with shorelines
- [ ] GPU compute-shader backend (ping-pong SSBOs)
- [ ] CUDA backend with OpenGL interop (zero-copy into the instance buffer)
- [ ] In-app cross-backend determinism check (grid checksum)
- [ ] Click-to-ignite, grid-size sweep → CSV for scaling plots

### Measured so far (512×512, 300 steps, 16 hardware threads)

| backend     | ms/step | M cells/s | speedup | result        |
|-------------|--------:|----------:|--------:|---------------|
| Serial      |   2.808 |      93.4 |   1.00× | baseline      |
| OpenMP      |   0.561 |     467.7 |   5.01× | bit-identical |
| std::thread |   0.595 |     440.3 |   4.72× | bit-identical |

All backends produce the same grid checksum — the parallel versions are verified
equal to the serial reference, not merely faster. (~5× rather than ~16× is
expected: the automaton is memory-bandwidth-bound.)
```
