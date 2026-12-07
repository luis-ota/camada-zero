#include "core/platform_api.h"
#include <stdio.h>
#include <SDL2/SDL.h>
#include <GLES2/gl2.h>

static SDL_Window *g_window = NULL;
static SDL_GLContext g_gl_ctx = NULL;
static Uint64 g_perf_freq = 0;

bool platform_init(const char *title, int width, int height) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    Uint32 win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN;
    g_window = SDL_CreateWindow(
        title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        width, height,
        win_flags
    );
    if (!g_window) {
        /* Fallback to 16-bit depth if 24-bit fails on some EGL configs */
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
        g_window = SDL_CreateWindow(
            title,
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            width, height,
            win_flags
        );
    }
    if (!g_window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return false;
    }

    g_gl_ctx = SDL_GL_CreateContext(g_window);
    if (!g_gl_ctx) {
        fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_window);
        g_window = NULL;
        SDL_Quit();
        return false;
    }

    if (SDL_GL_SetSwapInterval(-1) != 0) {
        SDL_GL_SetSwapInterval(0);
    }
    SDL_ShowCursor(SDL_DISABLE);
    g_perf_freq = SDL_GetPerformanceFrequency();

    fprintf(stderr, "[Camada Zero] GL_RENDERER: %s\n", glGetString(GL_RENDERER));
    fprintf(stderr, "[Camada Zero] GL_VERSION:  %s\n", glGetString(GL_VERSION));
    return true;
}

void platform_shutdown(void) {
    if (g_gl_ctx) {
        SDL_GL_DeleteContext(g_gl_ctx);
        g_gl_ctx = NULL;
    }
    if (g_window) {
        SDL_DestroyWindow(g_window);
        g_window = NULL;
    }
    SDL_Quit();
}

void platform_swap_buffers(void) {
    if (g_window) {
        SDL_GL_SwapWindow(g_window);
    }
}

double platform_time_sec(void) {
    return (double)SDL_GetPerformanceCounter() / (double)(g_perf_freq ? g_perf_freq : 1);
}

void platform_sleep_ms(uint32_t ms) {
    SDL_Delay(ms);
}
