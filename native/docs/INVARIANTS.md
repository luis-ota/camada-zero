# Camada Zero — Formal Engine Invariants, Proofs & Counterexamples

This document catalogs the core mathematical, memory, concurrency, and gameplay invariants of the Camada Zero native C11 engine (`native/src/`), together with formal Z3 SMT proofs (`native/tests/invariants_z3.py`) and exhaustive/bounded C runtime verification (`native/tests/invariants_verify.c`).

Run both verifiers:
```bash
uv run --with z3-solver python native/tests/invariants_z3.py
make -C native test
```

---

## Summary Table

| ID | Subsystem | Invariant | Z3 Status | Counterexample / Guard |
|---|---|---|---|---|
| **I1** | `world/chunk.c` | Modulo chunk grid injectivity (`WORLD_CHUNK_GRID = 13`) | **PROVED** (`r <= 6`) | `r = 7` collides: `cx1 = -6` and `cx2 = +7` both map to slot `7` (`cz_clampi(r, 1, 6)` enforces safety). |
| **I2** | `render/mesher.c` | `uint16_t` IBO / vertex buffer capacity (`MAX_QUADS = 16383`) | **PROVED** (opaque) | `4096` double-sided cross-plants in one 16×16×16 section need `16384` quads (`+1` over limit); guarded by `*quad_count < MAX_QUADS_PER_PASS`. |
| **I3** | `gameplay/player.c` | AABB collision non-tunneling (`dt <= 0.05s`) | **PROVED** (full blocks) | Terminal fall `vy = -50 m/s`, `dt = 3/64 s` from `y0 = 337/32` tunnels a `0.5`-block slab at `[10.0, 10.5]`. |
| **I4** | `world/lighting.c` | Light nibble packing bijection & BFS `<= 14`-hop termination | **PROVED** | Original `LIGHT_Q_CAP = 4096` overflowed when seeding all sunlit air cells (`~19,712` cells/chunk); fixed by only seeding shadow-adjacent columns / ring buffer in `lighting.c`. |
| **I5** | `world/fluids.c` | Fluid spread monotonicity & termination (`water 0..7`, `lava 0..3`) | **PROVED** | Strictly increasing `meta + 1` terminates at `max_dist`. |
| **I6** | `gameplay/{inventory,crafting}.c` | Stack bounds `1..64`, `uint16_t` durability non-underflow, crafting conservation | **PROVED** | Guarded `if (dur > 0) dur--` eliminates wrap-around to `65535`; all 71 recipes verified in C. |
| **I7** | `core/world_api.h`, `world/blocks.c` | `chunk_idx(x,y,z) = (y<<8)\|(z<<4)\|x` bijection on `16×128×16` & valid Block/Item registries | **PROVED** | Exhaustively checked over all `32,768` coordinates and all `BLOCK_COUNT` / `ITEM_COUNT` entries. |
| **I8** | `gameplay/player.c` | Camera pitch clamping (`|pitch| <= 1.55 < pi/2`) | **PROVED** | `cos(pitch) >= 0.0207 > 0` prevents gimbal lock and zero-length horizontal forward vectors. |
| **I9** | `gameplay/raycast.c` | Amanatides & Woo DDA termination & zero-component division safety | **PROVED** | Unit ray has `max(|dx|,|dy|,|dz|) > 0.5 => min(t_delta) < 2.0`; near-zero components use `1e30f` sentinel (no `0/0` NaN). |
| **I10** | `world/world_save.c` | RLE worst-case output bound (`<= 2 * CHUNK_VOLUME`) & round-trip bijection | **PROVED** | `rle_encode` emits at most `65,536` bytes for `32,768`-byte arrays; `rle_decode(rle_encode(x)) == x`. |
| **I11** | `world/chunk.c` | Background worker thread-safety & GPU VBO eviction ownership | **AUDIT** | Worker thread only mutates thread-local `Chunk *` + immutable `world->seed` (data-race free). **Resource leak counterexample**: `install_chunk` calls `free(old)` without invoking `renderer_free_chunk_data` when streaming past 13 chunks. |

---

## Detailed Proofs & Counterexamples

### I1. Modulo Chunk Grid Injectivity (`src/world/chunk.c`)
- **Formula**: `slot_x = cz_mod_pos(cx, 13)`, `slot_z = cz_mod_pos(cz, 13)` over active window `[pcx - r, pcx + r]`.
- **Proof**: Z3 proves `UNSAT` for `cx1 != cx2` with `cx1 % 13 == cx2 % 13` when `1 <= r <= 6` (`2r + 1 <= 13`).
- **Counterexample (`r = 7`)**: For `pcx = 0`, `cx1 = -6` and `cx2 = +7` both map to `slot_x = 7`, causing silent slot eviction/corruption.
- **Enforcement**: `MAX_RENDER_RADIUS = 6` in `core/types.h` and `cz_clampi(render_radius, 1, MAX_RENDER_RADIUS)` in `world_update_streaming`.

### I2. `uint16_t` IBO & Vertex Capacity per 16×16×16 Section (`src/render/mesher.c`)
- **Proof**: `MAX_QUADS_PER_PASS = 16383` implies `max_vertex_index = 4 * 16383 - 1 = 65531 <= 65535` (`UINT16_MAX`). For opaque cubes, a 3D checkerboard (2,048 cubes × 6 faces = 12,288 quads = 49,152 vertices) strictly fits inside `16,383` quads.
- **Counterexample**: Filling all `4,096` cells of a section with double-sided cross-plants (`4` quads/cell) requires `16,384` quads — exceeding `MAX_QUADS_PER_PASS` by 1 quad.
- **Enforcement**: Every quad emitter in `mesher.c` enforces a hard cap `quad_count < MAX_QUADS_PER_PASS` before writing vertices.

### I3. AABB Physics Tunneling Bound (`src/gameplay/player.c`)
- **Proof**: With `dt <= 0.05s` (`main.c`):
  - Horizontal motion (`v <= 11.0 m/s`, player width `0.6`) moves `dx <= 0.55 < 1.6`, so tunneling a `1.0`-wide wall is `UNSAT`.
  - Vertical freefall (`|vy| <= 50.0 m/s`, player height `1.8`) moves `|dy| <= 2.5 < 2.8`, so tunneling a full `1.0`-thick floor is `UNSAT`.
- **Counterexample (half-block slab)**: At `vy = -50.0 m/s`, `dt = 3/64 s` (`0.046875s`), starting at `y0 = 337/32` (`10.53125`, just above a `0.5`-tall slab at `[10.0, 10.5]`), the player lands at `y1 = 8.1875` with head `y1 + 1.8 = 9.9875 < 10.0`, skipping cleanly past the slab.
- **Mitigation**: Either cap terminal velocity to `-35.0 m/s` (`|dy| <= 1.75 < 2.3`) or substep vertical AABB sweeps whenever `|dy| > 0.45f`.

### I4. Light Nibble Packing & BFS Termination (`src/world/lighting.c`)
- **Proof**: `((sky & 0xF) << 4) | (blk & 0xF)` is formally proved a bijection on `[0,15] × [0,15]`. Each BFS hop reduces light by `atten >= 1` from `<= 15` and only enqueues when `new_light > 1`, proving termination in `<= 14` hops.
- **Queue Overflow Counterexample (found during audit)**: Seeding every sunlit air voxel (`~77` vertical air layers × `256` columns = `19,712` cells) into a fixed `sky_q[4096]` overflows after ~3 Z-rows, dropping horizontal skylight propagation for the rest of the chunk. Fixed by seeding only cells adjacent to darker neighbors (or using a `32,768`-entry ring buffer).

### I5–I10. Fluids, Inventory/Crafting, Chunk Indexing, Camera, DDA Raycast, RLE Save/Load
- **I5 (Fluids)**: Water (`max_dist = 7`) and Lava (`max_dist = 3`) strictly increment `meta` on horizontal spread and terminate at `max_dist`.
- **I6 (Inventory & Crafting)**: Guarded `uint16_t` durability decrement cannot underflow; crafting deducts exact ingredient counts and produces exact outputs across all 71 recipes (`invariants_verify.c`).
- **I7 (Indexing & Registries)**: `chunk_idx(x,y,z)` is an exact bijection onto `[0, 32767]`; all 62 blocks and all items have non-empty names, valid tile indices `< 256`, and valid stack/drop bounds.
- **I8 (Camera Pitch)**: Clamping `pitch` to `[-1.55, +1.55]` keeps `cos(pitch) >= 0.0207 > 0`, eliminating gimbal lock.
- **I9 (Raycast DDA)**: Unit direction vectors always have at least one component `> 0.5`, guaranteeing `min(t_delta) < 2.0` and finite termination; near-zero components use `1e30f` to avoid `0/0` NaNs.
- **I10 (RLE Save/Load)**: Worst-case alternating bytes emit `2 * CHUNK_VOLUME = 65,536` bytes, matching the allocated buffer size in `world_save.c`.

### I11. Background Chunk Worker Concurrency Audit (`src/world/chunk.c`)
- **Thread-Safety**: `chunk_worker_main` allocates a fresh `Chunk *c`, reads only immutable `world->seed`, and hands ownership of `c` back to the main thread through a mutex-protected ring buffer (`we->done`). Zero shared mutable state is accessed without `we->mtx`.
- **Known Eviction Leak**: When `install_chunk` evicts an `old` chunk slot, `free(old)` does not call `renderer_free_chunk_data(renderer, old)` because `World` does not hold a `Renderer *` reference. Future cleanup: attach a chunk-eviction callback `void (*on_chunk_evict)(void *ctx, Chunk *c)` to `World`.
