#ifndef CZ_CORE_PLATFORM_API_H
#define CZ_CORE_PLATFORM_API_H

#include "types.h"

/* Thin platform abstraction supporting both:
 *  - R36S & Desktop (SDL2 + OpenGL ES 2.0 via src/platform/platform_sdl.c)
 *  - pithings/unkernel on GitHub Pages (/dev/fb0 + evdev + /dev/dsp via platform_unkernel.c)
 */

bool platform_init(const char *title, int width, int height);
void platform_shutdown(void);
void platform_swap_buffers(void);
double platform_time_sec(void);
void platform_sleep_ms(uint32_t ms);

#endif /* CZ_CORE_PLATFORM_API_H */
