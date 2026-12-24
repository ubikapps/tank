# SPHIGS 3D Tank

An interactive 3D tank originally written in C for a final-year university computer graphics module many years ago using **SPHIGS** (*Simple PHIGS*, from Foley, van Dam, Feiner & Hughes's *Computer Graphics: Principles and Practice*).

To keep the original coursework program ([`tank.c`](tank.c)) compiling and running unmodified today, this repository includes a lightweight, pure-C software implementation of the SPHIGS graphics pipeline with both a **native Windows (Win32)** backend and a **WebAssembly (WASM)** backend.

## Overview

The tank is constructed as a hierarchical SPHIGS structure network with articulated parts animated via in-place structure element editing (`SPH_label`, `SPH_moveElementPointerToLabel`, `SPH_deleteElement`, and `SPH_setModXform`):

```text
TANK (rotates as a whole around Y)
├── TURRET (rotates independently around Y)
│   ├── GUN (octagonal prism barrel; elevates/depresses around Z, -2° to 25°)
│   └── TURRETBASE
├── TOPBASE
└── WHEELBASE
```

The scene is rendered at `750 × 500` in perspective projection with a point light source, flat-lit shading (`LIT_FLAT`), and `forestgreen` geometry.

## Controls

| Action | Native Windows (`tank.exe`) | WebAssembly (`web/index.html`) |
| --- | --- | --- |
| Rotate whole tank left / right | `,` / `.` | `,` / `.` (or on-screen buttons) |
| Rotate turret left / right | `a` / `d` or `←` / `→` | `a` / `d` or `←` / `→` |
| Raise / lower gun barrel | `w` / `s` or `↑` / `↓` | `w` / `s` or `↑` / `↓` |
| Reset pose | — | `r` |
| Quit | `q` or `Esc` | — |

*(Note: in the original `tank.c` loop, ensure Caps Lock is off when using letter keys on Windows.)*

## Building & Running

### Native Windows (`tank.exe`)

Run `build.bat` from the repository root:

```bat
build.bat
tank.exe
```

`build.bat` automatically detects and uses the first available C compiler on your `PATH`:

- `gcc` (MinGW)
- `zig cc`
- `python -m ziglang cc`
- MSVC `cl`

For automated or headless verification on Windows, `sphigs_win32.c` also supports optional environment variables:

- `SPHIGS_TEST_KEYS` — sequence of key characters to feed automatically (e.g., `,,,,aaaawwwwq`)
- `SPHIGS_SCREENSHOT` — path to write a 24-bit BMP snapshot before exiting
- `SPHIGS_HEADLESS` — when set alongside `SPHIGS_TEST_KEYS`, renders offscreen without opening a window

### WebAssembly (`web/tank.wasm`)

Requires Python with [`ziglang`](https://pypi.org/project/ziglang/) installed (`pip install ziglang`):

```bat
build_wasm.bat
```

This compiles `tank.c` (unmodified, with `-Dmain=tank_main`), `sphigs_core.c`, and `sphigs_wasm.c` to a standalone `wasm32-wasi` reactor module at `web\tank.wasm` with zero external runtime dependencies.

To test it in a browser, serve the `web/` directory over local HTTP (browsers block `fetch()` of `.wasm` files over `file://`):

```bat
cd web
python -m http.server 8000
```

Then open `http://localhost:8000` in your browser. The demo page supports continuous key/button input as well as live switching of tank color, background color, and rendering mode (`LIT_FLAT`, `FLAT`, `WIREFRAME`).

## Project Structure

| File | Description |
| --- | --- |
| `tank.c` | Original university C coursework defining the 3D tank geometry, camera, structure hierarchy, and keyboard control loop. |
| `sphigslocal.h` | Compatibility header declaring the SPHIGS types, constants, and API functions used by `tank.c`. |
| `sphigs_core.c` | Platform-independent pure-C SPHIGS implementation: viewing orientation/mapping matrices, structure store and traversal, homogeneous frustum clipping, Z-buffered triangle rasterizer, flat/lit shading, wireframe drawing, and color lookup. |
| `sphigs_win32.c` | Native Win32 platform backend (double-buffered GDI DIBSection window, keyboard/arrow queue, and headless BMP capture). |
| `sphigs_wasm.c` | WebAssembly platform backend exporting `tank_init`, `tank_reset`, `tank_key`, `tank_set_color_rgb`, `tank_set_rendering_mode`, framebuffer accessors, and angle getters. |
| `build.bat` | Windows native build script (`tank.exe`). |
| `build_wasm.bat` | WebAssembly build script (`web/tank.wasm`). |
| `web/index.html` | Standalone HTML5 Canvas viewer and interactive controls for `tank.wasm`. |
| `web/TankWasmCanvas.kt` | Reference Kotlin Multiplatform (Compose for Web / `wasmJs`) composable for embedding `tank.wasm`. |
