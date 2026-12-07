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
| L1 / L2 | Place block / Use / Sneak (L2) |
| X / Y | Previous / Next hotbar slot |
| D-Pad | Hotbar / Menu navigation |
| SELECT | Open Inventory / Crafting |
| START | Pause menu |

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
