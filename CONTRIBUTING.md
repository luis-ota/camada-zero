# Contributing to Camada Zero

Thank you for your interest in contributing to **Camada Zero**!

## Guidelines

1. **Language**: All source code, comments, documentation, UI strings, and commit messages must be in **English** (keep the brand name "Camada Zero").
2. **Zero external copyrighted assets**: Do not add textures, sounds, fonts, or models from third-party games. All assets must remain procedural or original MIT-compatible work.
3. **Architecture boundaries**:
   - Keep `native/src/core/` free of SDL2, OpenGL ES 2.0, and Linux framebuffer headers.
   - Hardware/OS specifics belong in `native/src/platform/` (`platform_sdl.c` for R36S/desktop, `platform_unkernel.c` & `software_render.c` for `unkernel`).
4. **Compiler warnings**: All C11 code must compile cleanly with `-std=c11 -Wall -Wextra` on both host (`gcc`) and `aarch64-linux-musl` (`zig cc`).
5. **Web tooling**: Use `bun` for managing and building `web/`.

## Local Verification

```sh
# 1. Host build
cd native && make host

# 2. Unkernel static aarch64 build
make unkernel

# 3. Web build
cd ../web && bun install && bunx tsc --noEmit && bun run build
```
