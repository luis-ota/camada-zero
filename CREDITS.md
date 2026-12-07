# Credits & Design Notes

Camada Zero was written from scratch in C11 with zero external assets.

## Procedural Assets

- **Textures**: Generated pixel-by-pixel at startup in `native/src/render/atlas.c` (`256×256` RGBA atlas, `16×16` tiles).
- **Audio**: Synthesized in real time (`22050 Hz` stereo S16_LE) in `native/src/ui_io/audio.c` and `native/src/platform/platform_unkernel.c`.
- **Font**: Built-in bitmap font in `native/src/ui_io/font.c`.

## Technology & Inspiration

- **[pithings/unkernel](https://github.com/pithings/unkernel)** — Real Linux kernel compiled to WebAssembly, powering the browser-playable GitHub Pages edition.
- **SDL2 & OpenGL ES 2.0** — Hardware rendering, audio, and gamepad support on the R36S (ARM Mali-G31) and Linux desktops.
- **Zig (`zig cc`)** — Cross-compilation toolchain for both `aarch64-linux-gnu` (R36S) and static `aarch64-linux-musl` (`unkernel`).

## License

MIT License — Copyright (c) 2026 Luis. See [LICENSE](LICENSE).
