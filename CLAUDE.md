# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

A 3D Nintendo 64 homebrew game built directly on libdragon + tiny3d. No pyrite64 engine — all code is hand-written C against the raw libraries.

Scott does not write code. Claude writes everything. Scott directs. Always explain what code does and why — the goal is learning, not just working output. Always plan before coding.

## Build

Builds run inside **MSYS2 bash** (`C:\msys64\usr\bin\bash.exe`). The SDK is shared by all the games and lives in `C:\dev\n64\sdk` (its `README.md` says how it is built and updated). The Makefile's `N64_INST` line names the dated build this game uses; run `make clean` after changing it.

```bash
# From MSYS2 bash, in the project directory
cd /c/dev/n64/test
make          # build game.z64
make run      # build and launch in Ares
make cart     # build, put it on the SummerCart and restart the console into it
make clean    # clean build artifacts
```

A ROM to give away is `make clean`, then `make REMOTE=0`: it leaves out the listener
that lets the PC restart the console (`C:\dev\n64\sdk\kit\remote.h`).

Claude invokes the build via PowerShell like this:
```powershell
& "C:\msys64\usr\bin\bash.exe" -lc "cd /c/dev/n64/test && make run"
```

## SDK Layout

| Path (MSYS2) | Contents |
|---|---|
| `/c/dev/n64/sdk/2026-12-15/bin/` | Tools: `make`, `mips64-elf-gcc`, `gltf_to_t3d`, `mkdfs`, `n64tool`, `mksprite`, `audioconv64` |
| `/c/dev/n64/sdk/2026-12-15/mips64-elf/lib/` | `libdragon.a`, `libdragonsys.a`, `libt3d.a` |
| `/c/dev/n64/sdk/2026-12-15/mips64-elf/include/` | `libdragon.h` and all libdragon headers |
| `/c/dev/n64/sdk/2026-12-15/mips64-elf/include/t3d/` | tiny3d headers: `t3d.h`, `t3dmath.h`, `t3dmodel.h`, `t3dskeleton.h`, `t3danim.h`, `tpx.h` |
| `/c/dev/n64/sdk/2026-12-15/include/n64.mk` | Core build system include |
| `/c/dev/n64/sdk/2026-12-15/include/t3d.mk` | Prepends `-lt3d` to linker flags, defines `T3D_GLTF_TO_3D` |

## Makefile Pattern

```makefile
export N64_INST = /c/dev/n64/sdk/2026-12-15
include $(N64_INST)/include/n64.mk
include $(N64_INST)/include/t3d.mk
```

`n64.mk` defines all compiler flags, tool paths, and pattern rules. The `.z64` pattern rule chains: `.c` → `.o` → `.elf` → `.z64`. A `.dfs` (Dragon File System archive) can optionally be embedded in the ROM for runtime asset loading.

## Project Structure

```
C:\dev\n64\test\
├── Makefile          # build system
├── CLAUDE.md         # this file
├── NOTES.md          # N64 concepts and learnings
├── DESIGN.md         # game design document
├── src/
│   └── main.c        # entry point and game loop
└── filesystem/       # contents become the ROM's DFS (rom:// prefix at runtime)
```

Assets added later:
```
├── assets/           # source assets (.glb models etc.) before conversion
└── filesystem/       # converted assets (.t3dm, .sprite, etc.) loaded at runtime
```

## Source Modules

The code separates **shared systems** (reused by many scenes) from **scenes**
(one screen each: a self-contained init/update/draw triple). The Makefile picks
up every `src/*.c` via wildcard, so new files need no Makefile change.

**Framework**
| File | Role |
|---|---|
| `main.c` | Boot sequence + the master loop (`scene_tick` + `mixer_try_play`). |
| `scene.c` / `scene.h` | Scene registry and dispatch. `scenes[]` is indexed by the `SCENE_*` constants (designated initializers + a `_Static_assert` keep index ↔ constant in sync). |

**Shared systems** (the "extract the common thing" modules)
| File | Role |
|---|---|
| `rng.{c,h}` | xorshift32 deterministic PRNG. One seed reproduces a whole run. Used by obstacles, phenomena, the seed lab. |
| `camera.{c,h}` | Camera right/up basis vectors from a look direction. Used by the cockpit frame and the signal bearing. |
| `flight.{c,h}` | First-person free-roam kinematics (steer / thrust / drag / bounds). Shared by the Void and Star Field stages. |
| `cockpit.{c,h}` | 3D cockpit frame + 2D HUD (oxygen, waveform, bearing console). |
| `signal.{c,h}` | Pioneer beacon: positional audio (pan/volume) + direction for the HUD. |
| `shapes.{c,h}` | Five hand-built obstacle meshes + `draw_shape()`. |
| `ghost.{c,h}` | Death-record persistence (EEPROM) + frozen-wreck rendering. |
| `obstacles.{c,h}`, `phenomena.{c,h}`, `player.{c,h}`, `starfield.{c,h}` | Rails-stage systems (obstacle field, gravity fields, ship model, background stars). |

**Scenes** — `scene_*.c`. Real game stages: `scene_void`, `scene_star_field`,
`scene_ice_moon`. The rest (`scene_rails`, `scene_seed`, `scene_synth`,
`scene_phenomena`, `scene_stargate`, `scene_ghost`, `scene_input`,
`scene_colossus`) are test/demo beds reached from `scene_select`.

## N64 + tiny3d Architecture

### The Hardware Pipeline

```
CPU (MIPS R4300) — runs your C code
  ↓ rspq display list (queued commands)
RSP (Reality Signal Processor) — tiny3d runs here; transforms vertices, applies lighting
  ↓ triangle commands
RDP (Reality Display Processor) — rasterizes triangles, applies textures, writes pixels
  ↓
Framebuffer (RDRAM) → TV output
```

### Frame Structure

Every frame follows this pattern:

```c
rdpq_attach(display_get(), display_get_zbuf()); // target the current framebuffer
t3d_frame_start();                              // reset RSP state
t3d_viewport_attach(&viewport);                 // load camera/projection matrices
t3d_screen_clear_color(...);
t3d_screen_clear_depth();
// ... draw calls ...
rdpq_detach_show();                             // flip to screen
```

### Triple Buffering and Matrix Safety

libdragon uses 3 framebuffers. While the TV displays buffer A, the CPU writes buffer B, and the RSP may still be reading buffer C. Matrices passed to `t3d_matrix_push()` are DMA'd by the RSP asynchronously — the CPU must not overwrite them until the RSP is done. Solution: allocate one matrix per framebuffer via `malloc_uncached()` and index by frame.

```c
T3DMat4FP *modelMats = malloc_uncached(sizeof(T3DMat4FP) * 3);
// each frame: write to modelMats[display_get_index()]
```

### Display Lists (rspq blocks)

Static geometry can be recorded once and replayed every frame:

```c
rspq_block_t *block = NULL;
if (!block) {
    rspq_block_begin();
    // ... t3d draw calls ...
    block = rspq_block_end();
}
rspq_block_run(block); // replay each frame
```

### Vertex Format

```c
// T3DVertPacked holds TWO vertices (interleaved for RSP DMA efficiency)
T3DVertPacked verts[N]; // N = ceil(vertex_count / 2)

verts[0] = (T3DVertPacked){
    .posA = {x, y, z},           // s16, world units
    .normA = t3d_vert_pack_normal(&normalVec), // 5.6.5 packed
    .rgbaA = 0xRRGGBBAA,
    .stA   = {u, v},             // 10.5 fixed-point pixel coords
    // posB, normB, rgbaB, stB for second vertex
};

t3d_vert_load(verts, 0, vertexCount); // count = individual vertices (not packed structs)
t3d_tri_draw(0, 1, 2);               // index into vertex cache (0-69)
t3d_tri_sync();                       // required after last triangle batch
```

Vertices must be in `malloc_uncached()` memory before passing to `t3d_vert_load`.

### Key Draw Flags

```c
t3d_state_set_drawflags(
    T3D_FLAG_DEPTH      |  // enable depth buffer (Z-test)
    T3D_FLAG_SHADED     |  // use vertex colors
    T3D_FLAG_CULL_BACK     // cull back faces (CCW = front)
);
// T3D_FLAG_NO_LIGHT disables normal-based lighting, uses raw vertex color
```

### Lighting

```c
t3d_light_set_ambient(colorRGBA8);                // always active
t3d_light_set_directional(0, colorRGBA8, &dir);  // up to 7 directional or point lights
t3d_light_set_count(1);                           // how many non-ambient lights
// directional lights must be re-set after each t3d_viewport_attach (they depend on view matrix)
```

## GLB Export Pipeline (Blender → .t3dm)

Stage geometry requires a two-step export. Do NOT skip either step — the failures are silent.

**Step 1 — Export from Blender with `export_materials='NONE'`:**
```python
win = bpy.context.window_manager.windows[0]
with bpy.context.temp_override(window=win, active_object=mesh_objects[0]):
    bpy.ops.export_scene.gltf(
        filepath=out_path,
        export_format='GLB',
        use_selection=True,
        export_apply=True,
        export_normals=True,
        export_attributes=True,   # exports COLOR_0 vertex colors (Blender 5.1 name)
        export_yup=False,
        export_materials='NONE',  # MUST be NONE — see below
    )
```

**Step 2 — Patch material index, then convert:**
```bash
python patch_glb_material.py input.glb patched.glb
gltf_to_t3d patched.glb output.t3dm --base-scale=1
```

**Why `NONE` + patch:** `gltf_to_t3d` requires `"material"` on every primitive or it silently skips all geometry (output is a valid but empty 65-byte `.t3dm` — no error). `export_materials='NONE'` removes that field but is required to preserve vertex colors: `'PLACEHOLDER'` and `'EXPORT'` suppress `COLOR_0` export unless the Blender material node tree explicitly references vertex color, which stage materials don't.

**Why `--base-scale=1`:** The default scale of 64 overflows int16 for any coordinate > ~512 units. Stage geometry is large — always use `--base-scale=1` for stage files.

**Diagnosing a broken export:** Run `python inspect_glb.py file.glb` — if any primitive shows `material=None`, the patch step was skipped or failed.

## Reference Repos (local)

| Repo | Path |
|---|---|
| libdragon source (now Reality Dev Kit), the version we build with | `C:\dev\n64\sdk\src\realitydevkit` |
| tiny3d source + examples, the version we build with | `C:\dev\n64\sdk\src\tiny3d` |
| pyrite64 (reference only) | `C:\repos\pyrite64` |

The tiny3d examples at `C:\dev\n64\sdk\src\tiny3d\examples\` are the best reference for API usage. Start with `00_quad\main.c` for manual geometry, `01_model\main.c` for model loading.

## External Reference

https://n64squid.com/homebrew/libdragon/
