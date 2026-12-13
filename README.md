# Camada Zero

An original first-person voxel sandbox built from scratch in **C11**, targeting **60 FPS** on the **R36S** handheld (RK3326, Mali-G31, OpenGL ES 2.0 + SDL2 at 640×480) and playable directly in modern web browsers via **[pithings/unkernel](https://github.com/pithings/unkernel)** (a real Linux kernel compiled to WebAssembly).

**[Play in Browser (GitHub Pages)](https://luis-ota.github.io/camada-zero/)**

Every texture, UI glyph, and sound effect is generated procedurally in C at runtime. No external images, audio files, fonts, or third-party game assets are used.

## Screenshots (Real R36S Hardware, 640×480)

| | |
|---|---|
| <img src="screenshots/title.png" width="320" alt="Title screen" /> | <img src="screenshots/day.png" width="320" alt="Daytime terrain and HUD" /> |
| Title Screen | Daytime Forest, Mobs & HUD |
| <img src="screenshots/crafting.png" width="320" alt="Inventory and crafting" /> | <img src="screenshots/night.png" width="320" alt="Night and torch lighting" /> |
| Inventory & Recipe Book Crafting | Night Sky & Torch Lighting |

## Features

- **Infinite-feel chunked voxel world**: `16×128×16` chunks (8 vertical sections), multi-biome terrain generation (Plains, Forest, Desert, Taiga, Mountains, Swamp, Ocean), 3D caves, ores, trees, water & lava flow, and sky/block lighting.
- **Survival & Creative modes**: Health, hunger, saturation, oxygen underwater, armor defense, XP levels, fall/fire/lava damage, and Creative flight.
- **61+ blocks & 100+ items**: Tools and armor across Wood, Stone, Iron, Gold, and Diamond tiers, 2×2 & 3×3 gamepad-friendly recipe crafting, smelting furnaces, chests, TNT, and crops.
- **Mobs & combat**: Passive mobs (Pig, Cow, Sheep, Chicken) and hostile mobs (Zombie, Skeleton, Creeper, Spider) with AI state machines, bow & arrows, and dropped item physics.
- **Day/night cycle**: Dynamic sky gradient, sun, moon, starfield, distance fog, and torch/glowstone/lava lighting.
- **Dual platform backends**:
  - **R36S / Linux Desktop**: Hardware-accelerated OpenGL ES 2.0 + SDL2 (`src/platform/platform_sdl.c`).
  - **Browser (`unkernel`)**: Static `aarch64-linux-musl` binary using `/dev/fb0` software raycaster, `/dev/input/event*` evdev input, and ALSA `/dev/snd/pcmC0D0p` audio (`src/platform/platform_unkernel.c`, `src/platform/software_render.c`).

## Controls

### R36S / Gamepad

| Input | Action |
|---|---|
| Left Stick | Move |
| Right Stick | Look |
| A | Jump / Swim up / Confirm |
| B | Sprint / Back / Cancel |
| R1 / R2 | Break block / Attack |
| L1 | Use the targeted block or place the held item |
| L2 | Sneak; hold while pressing L1 to place next to an interactive block |
| X | Open inventory and crafting, or Creative catalog |
| D-Pad Left / Right | Previous / next hotbar slot |
| D-Pad Up / Down | Toggle HUD / toggle sneak |
| SELECT | Toggle telemetry |
| START | Pause menu |
| SELECT + START | Save and quit |

**Doors and beds:** Tap L1 on either door panel to open or close it. Step out of the doorway before closing. Use a bed with two clear blocks overhead to set your respawn point. At night this also advances the world to morning.

**Storage:** In a chest or furnace, use A to select and move a stack or Y to quickly transfer it. A full destination leaves the remainder in place. Smelting continues while the furnace screen is open.

**Saves:** The game keeps one Continue slot per save directory. Use `--save-dir PATH` for independent worlds. The game reads earlier player saves, preserves dropped items on reload, and stores settings in `settings.cfg` on exit. `--autodemo` runs without saving the demo world.

### Nether and The End

1. At a crafting table, combine **6 Cobblestone, 2 Redstone Dust and 1 Iron Ingot** to make a Nether Gate. Place the block in the Overworld, then aim at it and tap L1 (right click). A gate is a single block, not a frame.
2. Take an iron pickaxe or better. In the Nether, look west of the arrival pad for an exposed Ember Ore seam. Collect **4 Ember Ore and 4 Cinderstone**. Slagbacks charge and Cinder Pods attack at range. Use the gate at `(8, 71, 5)` to go home.
3. Combine those materials and **1 Redstone Dust** at a crafting table. Place and activate the End Gate in the Overworld.
4. In The End, watch the Shard Orrery's health bar. Back away from the pulse, dodge the volley, then strike during recovery. In Survival the return gate unlocks after victory. Collect the Star Core at your feet if your inventory was full. In Creative you may leave at any time.

Beds set your spawn only in the Overworld. Death returns you there; dropped items stay in their own dimension. Continue restores the current dimension and guardian health. Each dimension has independent terrain per seed. Keep a backup before opening a save in a newer build: older builds cannot read the expanded player record.

### Desktop / Browser (Keyboard & Mouse)

| Input | Action |
|---|---|
| `W` `A` `S` `D` | Move |
| Mouse (click canvas) or `I` `J` `K` `L` | Look |
| `Space` / `Enter` | Jump / Confirm |
| `Left Shift` | Sprint / Cancel |
| `Left Ctrl` | Sneak |
| `Left Click` / `X` / `F` | Break / Attack |
| `Right Click` / `C` / `R` | Place / Use |
| `Q` / `E` or Scroll | Previous / Next hotbar slot |
| `Tab` | Inventory / Crafting |
| `Y` | Quick transfer in a chest or furnace |
| `F3` | Toggle FPS telemetry |
| `Esc` | Pause |

## Building from Source

### Host (Linux x86_64)

Requires `gcc`, `SDL2`, and `GLESv2` development headers:

```sh
cd native
make host
./camada-zero
```

### R36S (`aarch64-linux-gnu`)

Uses `tools/r36s-cc.sh` (Zig cross-compiler + R36S sysroot stubs):

```sh
cd native
make r36s
```

The R36S defaults to a 480×360 world, a 640×480 HUD and a three-chunk render radius. Use Settings → Resolution Scale to select 1.00× for native terrain or 0.50× for fewer world pixels. Existing settings take priority.

On ArkOS systems with both the legacy Wayland and newer GBM Mali libraries, launch with `bash tools/r36s-gbm.sh native/camada-zero-r36s --save-dir PATH`. The wrapper resolves SDL's legacy filename to the same driver already used by EGL, GLES and GBM for this process only. Set `CZ_SYSTEM_MALI=1` to bypass it. The SSH helper `tools/r36s-run.sh` includes this workaround automatically.

For frame-rate comparisons, run `./camada-zero-r36s --autodemo` on the handheld. The 15-second route reports elapsed-time FPS. Compare the same render distance and world resolution; the HUD remains at 640×480 at all scales. `make test` runs simulation and property checks on a Linux host; `make bench` measures CPU and file I/O, not GPU frame rate.

Use `--explore-bench` for a 120-second Creative flyover across 960 blocks eastward with lateral turns. It generates terrain without reading or writing world saves. The log reports four 30-second windows, overall frame times, frames that installed chunks, and frames that crossed chunk boundaries. These groups can overlap. Percentiles use millisecond ceilings (capped at 1000 ms); `over_33ms` counts frames longer than 1/30 second. Timings include buffer swaps, not physical display refreshes.

Use `--storage-bench --save-dir PATH` to test the actual storage device. The game creates a fresh `storage-XXXXXX` subdirectory, prints its path and leaves it for inspection. It places 30 red wool blocks, saves at 30 and 60 seconds, reloads at the turnaround and verifies each block on the way back. A successful run reports `STORAGE edited=30 verified=30` and `EXPLORE_COMPLETE`. Checkpoint timings include synchronous writes; reload time includes rebuilding the initial terrain.

`TRACE` lines report milliseconds on crossings and slow frames. `read`, `write`, `wait`, `light`, `gen` and `free` are parts of streaming; `bg` is the completed writer's elapsed time and overlaps gameplay. `relight` tracks block edits, `mesh` is included in `draw`, and `swap` measures presentation. Do not add overlapping times.

`--realms-bench --save-dir PATH` creates another isolated save, enters both dimensions, reloads twice, uses automated melee attacks against the guardian and checks that exactly one Star Core travels home. The test supplies gates and a sword and keeps the player invulnerable. Look for `REALMS_COMPLETE`. The property suite tests crafting, gate selection, void physics, death and partially completed encounters separately.

### Browser (`unkernel` static `aarch64-linux-musl` + Vite)

1. Build the static `aarch64-linux-musl` binary:

```sh
cd native
make unkernel
cp camada-zero-unkernel ../web/public/camada-zero-unkernel
```

2. Run or build the web app with [Bun](https://bun.sh):

```sh
cd web
bun install
bun run dev
```

> **Note:** Browser playability requires WebAssembly JSPI (Chrome/Edge 137+, Firefox 153+, Safari 27+).

## License

MIT License — see [LICENSE](LICENSE).
