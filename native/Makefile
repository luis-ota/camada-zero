# Camada Zero - Native C11 + SDL2 + OpenGL ES 2.0 / Unkernel Makefile
# Targets:
#   make          -> host x86_64 binary (./camada-zero)
#   make r36s     -> R36S aarch64 binary (./camada-zero-r36s) using ../tools/r36s-cc.sh
#   make unkernel -> static aarch64-linux-musl binary (./camada-zero-unkernel) for pithings/unkernel web
#   make clean    -> remove all build artifacts

CC ?= gcc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -Isrc
LDFLAGS ?=
LDLIBS ?= -lSDL2 -lGLESv2 -lm -lpthread

R36S_CC := ../tools/r36s-cc.sh
R36S_CFLAGS := -std=c11 -O3 -ffast-math -Wall -Wextra -Wno-unused-parameter -Isrc -DCZ_PLATFORM_R36S
R36S_LDLIBS := -lSDL2 -lGLESv2 -lm -lpthread

ZIG_CC ?= $(HOME)/.local/bin/python-zig cc
UNKERNEL_CFLAGS := -target aarch64-linux-musl -mcpu=generic -std=c11 -O3 -ffast-math -Wall -Wextra -Wno-unused-parameter -Isrc -DCZ_PLATFORM_UNKERNEL
UNKERNEL_LDFLAGS := -target aarch64-linux-musl -mcpu=generic -static -s
UNKERNEL_LDLIBS := -lm -lpthread

TARGET ?= camada-zero
R36S_TARGET ?= camada-zero-r36s
UNKERNEL_TARGET ?= camada-zero-unkernel
BUILD_DIR ?= build/host
R36S_BUILD_DIR ?= build/r36s
UNKERNEL_BUILD_DIR ?= build/unkernel

COMMON_SRCS := \
	src/main.c \
	src/session.c \
	src/world/blocks.c \
	src/world/chunk.c \
	src/world/worldgen.c \
	src/world/lighting.c \
	src/world/fluids.c \
	src/world/world_save.c \
	src/render/atlas.c \
	src/render/entity_render.c \
	src/gameplay/player.c \
	src/gameplay/raycast.c \
	src/gameplay/inventory.c \
	src/gameplay/crafting.c \
	src/gameplay/dynamics.c \
	src/mobs/mobs.c \
	src/mobs/mob_ai.c \
	src/mobs/combat.c \
	src/ui_io/font.c \
	src/ui_io/hud.c \
	src/ui_io/menus.c \
	src/ui_io/autodemo.c

SRCS := \
	$(COMMON_SRCS) \
	src/platform/platform_sdl.c \
	src/render/mesher.c \
	src/render/renderer.c \
	src/render/sky.c \
	src/ui_io/input.c \
	src/ui_io/audio.c

UNKERNEL_SRCS := \
	$(COMMON_SRCS) \
	src/platform/platform_unkernel.c \
	src/platform/software_render.c

OBJS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRCS))
R36S_OBJS := $(patsubst src/%.c,$(R36S_BUILD_DIR)/%.o,$(SRCS))
UNKERNEL_OBJS := $(patsubst src/%.c,$(UNKERNEL_BUILD_DIR)/%.o,$(UNKERNEL_SRCS))
-include $(OBJS:.o=.d) $(R36S_OBJS:.o=.d) $(UNKERNEL_OBJS:.o=.d)
.DEFAULT_GOAL := all

# Rebuild objects from older checkouts without dependency files, and refresh
# all translation units when changing compiler options or target definitions.
$(OBJS) $(R36S_OBJS) $(UNKERNEL_OBJS): Makefile

.PHONY: all host r36s unkernel test bench clean

all: host

host: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

r36s: $(R36S_TARGET)

$(R36S_TARGET): $(R36S_OBJS)
	$(R36S_CC) -o $@ $^ $(R36S_LDLIBS)

$(R36S_BUILD_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(R36S_CC) $(R36S_CFLAGS) -MMD -MP -c $< -o $@

unkernel: $(UNKERNEL_TARGET)

$(UNKERNEL_TARGET): $(UNKERNEL_OBJS)
	$(ZIG_CC) $(UNKERNEL_LDFLAGS) -o $@ $^ $(UNKERNEL_LDLIBS)

$(UNKERNEL_BUILD_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(ZIG_CC) $(UNKERNEL_CFLAGS) -MMD -MP -c $< -o $@

WORLD_SRCS := \
	src/world/blocks.c \
	src/world/chunk.c \
	src/world/worldgen.c \
	src/world/lighting.c \
	src/world/fluids.c \
	src/world/world_save.c

CORE_SIM_SRCS := \
	$(WORLD_SRCS) \
	src/gameplay/player.c \
	src/gameplay/raycast.c \
	src/gameplay/inventory.c \
	src/gameplay/crafting.c \
	src/gameplay/dynamics.c \
	src/mobs/mobs.c \
	src/mobs/mob_ai.c \
	src/mobs/combat.c

TEST_HEADERS := $(wildcard src/core/*.h src/mobs/*.h src/render/*.h src/world/*.inc)
build/invariants_verify build/prop_tests build/bench build/software_doors: $(TEST_HEADERS) Makefile

test: build/invariants_verify build/prop_tests build/software_doors build/keys_sdl build/keys_evdev
	./build/invariants_verify
	./build/prop_tests
	./build/software_doors
	SDL_VIDEODRIVER=dummy ./build/keys_sdl
	./build/keys_evdev

build/keys_sdl build/keys_evdev: tests/keyboard.c $(TEST_HEADERS) Makefile
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDLIBS)

build/keys_sdl: $(filter-out src/main.c,$(SRCS))
build/keys_evdev: override CFLAGS += -DCZ_PLATFORM_UNKERNEL -DCZ_INPUT_TEST
build/keys_evdev: $(filter-out src/main.c,$(UNKERNEL_SRCS))

build/software_doors: tests/software_doors.c $(WORLD_SRCS) src/platform/software_render.c src/render/atlas.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lm -lpthread

build/invariants_verify: tests/invariants_verify.c $(CORE_SIM_SRCS)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lm -lpthread

build/prop_tests: tests/prop_tests.c src/session.c $(CORE_SIM_SRCS) src/render/atlas.c src/render/entity_render.c src/ui_io/input.c src/ui_io/font.c src/ui_io/autodemo.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) -lSDL2 -lm -lpthread

bench: build/bench
	./build/bench

build/bench: tests/bench.c $(WORLD_SRCS) src/gameplay/raycast.c
	@mkdir -p build
	$(CC) -std=c11 -O3 -ffast-math -ffunction-sections -Wl,--gc-sections -Wall -Wextra -Wno-unused-parameter -Isrc -o $@ $(filter %.c,$^) -lm -lpthread

clean:
	rm -rf build $(TARGET) $(R36S_TARGET) $(UNKERNEL_TARGET)
