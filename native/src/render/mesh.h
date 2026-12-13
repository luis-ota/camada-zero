#ifndef CZ_RENDER_MESH_H
#define CZ_RENDER_MESH_H

#include "core/render_api.h"
#include <GLES2/gl2.h>

enum { MESH_OPAQUE, MESH_CUTOUT, MESH_BLEND, MESH_PASSES };

/* North, east, south, west. Opening rotates around the same corner.
 * Bounds are min X/Z, max X/Z in sixteenths of a block. */
static inline const int16_t *door_bounds(uint8_t meta) {
    static const int16_t bounds[4][4] = {
        {0, 0, 16, 3}, {13, 0, 16, 16}, {0, 13, 16, 16}, {0, 0, 3, 16}
    };
    return bounds[((meta & 3) + ((meta & 0x04) != 0)) & 3];
}

typedef struct {
    GLuint vbo[MESH_PASSES];
    uint16_t quads[MESH_PASSES];
    bool built;
    bool ao;
} SectionMesh;

typedef struct {
    SectionMesh sections[CHUNK_SECTIONS];
} RenderChunkData;

void mesher_init(void);
void mesher_shutdown(void);
GLuint mesher_get_quad_ibo(void);
void mesher_build_section(const World *w, Chunk *c, int sec_y, bool ao_enabled);
void mesher_free_chunk_data(Chunk *c);

#endif
