#ifndef CZ_RENDER_MESH_H
#define CZ_RENDER_MESH_H

#include "core/render_api.h"
#include <GLES2/gl2.h>

enum { MESH_OPAQUE, MESH_CUTOUT, MESH_BLEND, MESH_PASSES };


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
