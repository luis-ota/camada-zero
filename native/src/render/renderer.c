#include "mesh.h"
#include "core/game.h"
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef struct {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
} RenderVert3D;

typedef struct {
    float horizon[3];
    float zenith[3];
    float fog[3];
    float sky_brightness;
    float sky_tint[3];
    float star_alpha;
} SkyColors;

extern void sky_compute_colors(float tod, SkyColors *out);
extern void sky_render(Renderer *r, const Camera *cam, const SkyColors *sc,
                       float time_of_day, float total_time);

extern void entity_render_visible(Renderer *r, const GameState *gs, float sky_brightness,
                                  const Camera *cam);

#define MAX_2D_QUADS 2048
#define MAX_2D_VERTS (MAX_2D_QUADS * 6)
#define MAX_VM_ITEM_VERTS 4096

typedef struct {
    GLuint prog;
    GLint u_vp, u_sec_origin, u_atlas;
    GLint u_sky_bright, u_sky_tint, u_fog_color, u_fog_start, u_fog_end, u_cam_pos;
} ChunkProg;

struct Renderer {
    int radius;
    bool ao;
    float res_scale;
    GLuint world_fbo, world_color, world_depth;
    GLuint upscale_prog;
    GLint upscale_pos;
    int world_w, world_h;
    bool scaled_frame;
    GLuint atlas_tex;
    uint8_t *atlas_rgba;

    /* Cached 3D extruded voxel mesh for held item/tool */
    int cached_item_tile;
    RenderVert3D item_mesh[MAX_VM_ITEM_VERTS];
    int item_mesh_verts;

    /* Split chunk shaders: opaque (no discard -> Mali Early-Z/FPK) + cutout/translucent */
    ChunkProg chunk_opaque;
    ChunkProg chunk_cutout;

    /* Basic 3D & 2D shader */
    GLuint basic_prog;
    GLint b_a_pos, b_a_uv, b_a_color;
    GLint b_u_mvp, b_u_atlas;

    GLuint dyn_vbo;
    RenderVert3D ui_verts[MAX_2D_VERTS];
    int ui_vert_count;
    bool in_2d;

    Camera cam;
    SkyColors sky;
    RenderStats stats;
};

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "[Renderer] Shader compile error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_program_attribs(const char *vs_src, const char *fs_src, bool bind_chunk_attribs) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    if (bind_chunk_attribs) {
        glBindAttribLocation(prog, 0, "a_pos");
        glBindAttribLocation(prog, 1, "a_uv");
        glBindAttribLocation(prog, 2, "a_tile");
        glBindAttribLocation(prog, 3, "a_light");
        glBindAttribLocation(prog, 4, "a_shade");
        glBindAttribLocation(prog, 5, "a_color");
    }
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), NULL, log);
        fprintf(stderr, "[Renderer] Program link error: %s\n", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static GLuint link_program(const char *vs_src, const char *fs_src) {
    return link_program_attribs(vs_src, fs_src, false);
}

static void init_chunk_prog(ChunkProg *cp, const char *fs_src);

static const char *CHUNK_VS =
    "#version 100\n"
    "precision highp float;\n"
    "attribute vec3 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "attribute float a_tile;\n"
    "attribute vec2 a_light;\n"
    "attribute float a_shade;\n"
    "attribute vec4 a_color;\n"
    "uniform mat4 u_vp;\n"
    "uniform vec3 u_sec_origin;\n"
    "uniform float u_sky_bright;\n"
    "uniform vec3 u_sky_tint;\n"
    "uniform float u_fog_start;\n"
    "uniform float u_fog_end;\n"
    "uniform vec3 u_cam_pos;\n"
    "varying mediump vec2 v_uv;\n"
    "varying lowp vec4 v_color;\n"
    "varying lowp float v_fog;\n"
    "void main() {\n"
    "    vec3 wpos = u_sec_origin + a_pos * 0.0625;\n"
    "    gl_Position = u_vp * vec4(wpos, 1.0);\n"
    "    float tx = mod(a_tile, 16.0);\n"
    "    float ty = floor(a_tile / 16.0);\n"
    "    v_uv = vec2(tx, ty) * 0.0625 + clamp(a_uv, 0.125, 15.875) * 0.00390625;\n"
    "    float sky = (a_light.x / 15.0) * u_sky_bright;\n"
    "    float blk = a_light.y / 15.0;\n"
    "    vec3 lsky = vec3(sky * 0.96, sky * 0.98, sky) * u_sky_tint;\n"
    "    vec3 lblk = vec3(blk * 1.08, blk * 0.80, blk * (0.28 + 0.24 * blk));\n"
    "    vec3 light_rgb = min(max(max(lsky, lblk), vec3(0.065)), vec3(1.0));\n"
    "    v_color = vec4(a_color.rgb * light_rgb * a_shade, a_color.a);\n"
    "    float dist = length(wpos - u_cam_pos);\n"
    "    float ff = clamp((dist - u_fog_start) / max(u_fog_end - u_fog_start, 1.0), 0.0, 1.0);\n"
    "    v_fog = ff * ff;\n"
    "}\n";

/* Opaque fragment shader: ZERO discard, direct texture2D -> Mali-G31 hardware Early-Z / FPK! */
static const char *CHUNK_OPAQUE_FS =
    "#version 100\n"
    "precision mediump float;\n"
    "uniform sampler2D u_atlas;\n"
    "uniform lowp vec3 u_fog_color;\n"
    "varying mediump vec2 v_uv;\n"
    "varying lowp vec4 v_color;\n"
    "varying lowp float v_fog;\n"
    "void main() {\n"
    "    lowp vec4 tex = texture2D(u_atlas, v_uv);\n"
    "    lowp vec3 col = mix(tex.rgb * v_color.rgb, u_fog_color, v_fog);\n"
    "    gl_FragColor = vec4(col, 1.0);\n"
    "}\n";

/* Cutout/translucent fragment shader: direct texture2D + alpha discard */
static const char *CHUNK_CUTOUT_FS =
    "#version 100\n"
    "precision mediump float;\n"
    "uniform sampler2D u_atlas;\n"
    "uniform lowp vec3 u_fog_color;\n"
    "varying mediump vec2 v_uv;\n"
    "varying lowp vec4 v_color;\n"
    "varying lowp float v_fog;\n"
    "void main() {\n"
    "    lowp vec4 tex = texture2D(u_atlas, v_uv);\n"
    "    if (tex.a < 0.1) discard;\n"
    "    lowp vec3 col = mix(tex.rgb * v_color.rgb, u_fog_color, v_fog);\n"
    "    gl_FragColor = vec4(col, tex.a * v_color.a);\n"
    "}\n";

static void init_chunk_prog(ChunkProg *cp, const char *fs_src) {
    cp->prog = link_program_attribs(CHUNK_VS, fs_src, true);
    cp->u_vp = glGetUniformLocation(cp->prog, "u_vp");
    cp->u_sec_origin = glGetUniformLocation(cp->prog, "u_sec_origin");
    cp->u_atlas = glGetUniformLocation(cp->prog, "u_atlas");
    cp->u_sky_bright = glGetUniformLocation(cp->prog, "u_sky_bright");
    cp->u_sky_tint = glGetUniformLocation(cp->prog, "u_sky_tint");
    cp->u_fog_color = glGetUniformLocation(cp->prog, "u_fog_color");
    cp->u_fog_start = glGetUniformLocation(cp->prog, "u_fog_start");
    cp->u_fog_end = glGetUniformLocation(cp->prog, "u_fog_end");
    cp->u_cam_pos = glGetUniformLocation(cp->prog, "u_cam_pos");
}

static const char *BASIC_VS =
    "#version 100\n"
    "precision highp float;\n"
    "attribute vec3 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec4 a_color;\n"
    "uniform mat4 u_mvp;\n"
    "varying mediump vec2 v_uv;\n"
    "varying lowp vec4 v_color;\n"
    "void main() {\n"
    "    gl_Position = u_mvp * vec4(a_pos, 1.0);\n"
    "    v_uv = a_uv;\n"
    "    v_color = a_color;\n"
    "}\n";

static const char *BASIC_FS =
    "#version 100\n"
    "precision mediump float;\n"
    "uniform sampler2D u_atlas;\n"
    "varying mediump vec2 v_uv;\n"
    "varying lowp vec4 v_color;\n"
    "void main() {\n"
    "    vec4 tex = texture2D(u_atlas, v_uv);\n"
    "    if (tex.a < 0.05) discard;\n"
    "    gl_FragColor = tex * v_color;\n"
    "}\n";

static void mat4_identity(Mat4 *m) {
    memset(m, 0, sizeof(*m));
    m->m[0] = m->m[5] = m->m[10] = m->m[15] = 1.0f;
}

static void mat4_mul(Mat4 *out, const Mat4 *a, const Mat4 *b) {
    Mat4 r;
    for (int c = 0; c < 4; c++) {
        for (int row = 0; row < 4; row++) {
            r.m[c * 4 + row] =
                a->m[0 * 4 + row] * b->m[c * 4 + 0] +
                a->m[1 * 4 + row] * b->m[c * 4 + 1] +
                a->m[2 * 4 + row] * b->m[c * 4 + 2] +
                a->m[3 * 4 + row] * b->m[c * 4 + 3];
        }
    }
    *out = r;
}

static void mat4_perspective(Mat4 *out, float fov_deg, float aspect, float znear, float zfar) {
    float f = 1.0f / tanf(fov_deg * (float)M_PI / 360.0f);
    memset(out, 0, sizeof(*out));
    out->m[0] = f / aspect;
    out->m[5] = f;
    out->m[10] = (zfar + znear) / (znear - zfar);
    out->m[11] = -1.0f;
    out->m[14] = (2.0f * zfar * znear) / (znear - zfar);
}

static void mat4_ortho(Mat4 *out, float l, float r, float b, float t, float n, float f) {
    memset(out, 0, sizeof(*out));
    out->m[0] = 2.0f / (r - l);
    out->m[5] = 2.0f / (t - b);
    out->m[10] = -2.0f / (f - n);
    out->m[12] = -(r + l) / (r - l);
    out->m[13] = -(t + b) / (t - b);
    out->m[14] = -(f + n) / (f - n);
    out->m[15] = 1.0f;
}

static void mat4_look_dir(Mat4 *out, Vec3 eye, Vec3 fwd, Vec3 up) {
    Vec3 f = fwd;
    float fl = vec3_len(f);
    if (fl > 1e-6f) f = vec3_scale(f, 1.0f / fl);

    /* s = normalize(f x up) */
    Vec3 s = {
        f.y * up.z - f.z * up.y,
        f.z * up.x - f.x * up.z,
        f.x * up.y - f.y * up.x
    };
    float sl = vec3_len(s);
    if (sl > 1e-6f) s = vec3_scale(s, 1.0f / sl);

    /* u = s x f */
    Vec3 u = {
        s.y * f.z - s.z * f.y,
        s.z * f.x - s.x * f.z,
        s.x * f.y - s.y * f.x
    };

    mat4_identity(out);
    out->m[0] = s.x;  out->m[4] = s.y;  out->m[8]  = s.z;
    out->m[1] = u.x;  out->m[5] = u.y;  out->m[9]  = u.z;
    out->m[2] = -f.x; out->m[6] = -f.y; out->m[10] = -f.z;
    out->m[12] = -vec3_dot(s, eye);
    out->m[13] = -vec3_dot(u, eye);
    out->m[14] = vec3_dot(f, eye);
}

static void extract_frustum(Camera *cam) {
    const float *m = cam->vp.m;
    /* Left, Right, Bottom, Top, Near, Far */
    for (int i = 0; i < 4; i++) {
        cam->frustum[0][i] = m[i * 4 + 3] + m[i * 4 + 0];
        cam->frustum[1][i] = m[i * 4 + 3] - m[i * 4 + 0];
        cam->frustum[2][i] = m[i * 4 + 3] + m[i * 4 + 1];
        cam->frustum[3][i] = m[i * 4 + 3] - m[i * 4 + 1];
        cam->frustum[4][i] = m[i * 4 + 3] + m[i * 4 + 2];
        cam->frustum[5][i] = m[i * 4 + 3] - m[i * 4 + 2];
    }
    for (int p = 0; p < 6; p++) {
        float len = sqrtf(cam->frustum[p][0] * cam->frustum[p][0] +
                          cam->frustum[p][1] * cam->frustum[p][1] +
                          cam->frustum[p][2] * cam->frustum[p][2]);
        if (len > 1e-6f) {
            cam->frustum[p][0] /= len;
            cam->frustum[p][1] /= len;
            cam->frustum[p][2] /= len;
            cam->frustum[p][3] /= len;
        }
    }
}

static bool aabb_in_frustum(const Camera *cam, float min_x, float min_y, float min_z,
                            float max_x, float max_y, float max_z) {
    for (int p = 0; p < 6; p++) {
        float px = (cam->frustum[p][0] >= 0.0f) ? max_x : min_x;
        float py = (cam->frustum[p][1] >= 0.0f) ? max_y : min_y;
        float pz = (cam->frustum[p][2] >= 0.0f) ? max_z : min_z;
        if (cam->frustum[p][0] * px + cam->frustum[p][1] * py +
            cam->frustum[p][2] * pz + cam->frustum[p][3] < 0.0f) {
            return false;
        }
    }
    return true;
}

/* A single oversized triangle avoids a diagonal seam and a per-frame VBO upload. */
static const char *UPSCALE_VS =
    "#version 100\n"
    "attribute vec2 a_pos;\n"
    "varying mediump vec2 v_uv;\n"
    "void main() {\n"
    "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
    "    v_uv = a_pos * 0.5 + 0.5;\n"
    "}\n";

static const char *UPSCALE_FS =
    "#version 100\n"
    "precision mediump float;\n"
    "uniform sampler2D u_world;\n"
    "varying mediump vec2 v_uv;\n"
    "void main() { gl_FragColor = texture2D(u_world, v_uv); }\n";

static void free_world_target(Renderer *r) {
    if (r->world_fbo) glDeleteFramebuffers(1, &r->world_fbo);
    if (r->world_depth) glDeleteRenderbuffers(1, &r->world_depth);
    if (r->world_color) glDeleteTextures(1, &r->world_color);
    r->world_fbo = r->world_depth = r->world_color = 0;
}

static void configure_world_target(Renderer *r) {
    int width = (int)(CZ_SCREEN_W * r->res_scale + 0.5f);
    int height = (int)(CZ_SCREEN_H * r->res_scale + 0.5f);
    /* Cache failures too: never retry allocation every frame on unsupported drivers. */
    if (width == r->world_w && height == r->world_h) return;
    free_world_target(r);
    r->world_w = width;
    r->world_h = height;
    if (width == CZ_SCREEN_W && height == CZ_SCREEN_H) return;

    if (!r->upscale_prog) {
        r->upscale_prog = link_program(UPSCALE_VS, UPSCALE_FS);
        if (!r->upscale_prog) goto fallback;
        r->upscale_pos = glGetAttribLocation(r->upscale_prog, "a_pos");
        glUseProgram(r->upscale_prog);
        glUniform1i(glGetUniformLocation(r->upscale_prog, "u_world"), 0);
    }

    glGenFramebuffers(1, &r->world_fbo);
    glGenTextures(1, &r->world_color);
    glGenRenderbuffers(1, &r->world_depth);
    if (!r->world_fbo || !r->world_color || !r->world_depth) goto fallback;
    glBindFramebuffer(GL_FRAMEBUFFER, r->world_fbo);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r->world_color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0,
                 GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r->world_color, 0);
    glBindTexture(GL_TEXTURE_2D, r->atlas_tex);
    glBindRenderbuffer(GL_RENDERBUFFER, r->world_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r->world_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) goto fallback;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    fprintf(stderr, "[Renderer] World %dx%d, HUD %dx%d\n", width, height, CZ_SCREEN_W, CZ_SCREEN_H);
    return;

fallback:
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    free_world_target(r);
    fprintf(stderr, "[Renderer] Scaling unavailable at %dx%d; using native resolution\n", width, height);
}

static void present_world(Renderer *r) {
    if (!r->scaled_frame) return;
    r->scaled_frame = false;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, CZ_SCREEN_W, CZ_SCREEN_H);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glUseProgram(r->upscale_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r->world_color);
    static const GLfloat triangle[] = {-1, -1, 3, -1, -1, 3};
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray((GLuint)r->upscale_pos);
    glVertexAttribPointer((GLuint)r->upscale_pos, 2, GL_FLOAT, GL_FALSE, 0, triangle);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisableVertexAttribArray((GLuint)r->upscale_pos);
    glBindTexture(GL_TEXTURE_2D, r->atlas_tex);
    r->stats.draw_calls++;
    r->stats.triangles_drawn++;
}

Renderer *renderer_create(void) {
    Renderer *r = (Renderer *)calloc(1, sizeof(Renderer));
    if (!r) return NULL;
    r->radius = 4;
    r->ao = true;
    r->res_scale = 1.0f;

    /* Generate and upload 256x256 crisp pixel-art atlas (retain RGBA for 3D item extrusion) */
    r->cached_item_tile = -1;
    r->atlas_rgba = (uint8_t *)malloc(ATLAS_W * ATLAS_H * 4);
    if (r->atlas_rgba) {
        atlas_generate_rgba(r->atlas_rgba);
        glGenTextures(1, &r->atlas_tex);
        glBindTexture(GL_TEXTURE_2D, r->atlas_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ATLAS_W, ATLAS_H, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, r->atlas_rgba);
    }

    init_chunk_prog(&r->chunk_opaque, CHUNK_OPAQUE_FS);
    init_chunk_prog(&r->chunk_cutout, CHUNK_CUTOUT_FS);

    r->basic_prog = link_program(BASIC_VS, BASIC_FS);
    r->b_a_pos = glGetAttribLocation(r->basic_prog, "a_pos");
    r->b_a_uv = glGetAttribLocation(r->basic_prog, "a_uv");
    r->b_a_color = glGetAttribLocation(r->basic_prog, "a_color");
    r->b_u_mvp = glGetUniformLocation(r->basic_prog, "u_mvp");
    r->b_u_atlas = glGetUniformLocation(r->basic_prog, "u_atlas");

    glGenBuffers(1, &r->dyn_vbo);
    mesher_init();

    return r;
}

void renderer_destroy(Renderer *r) {
    if (!r) return;
    mesher_shutdown();
    free_world_target(r);
    if (r->upscale_prog) glDeleteProgram(r->upscale_prog);
    if (r->dyn_vbo) glDeleteBuffers(1, &r->dyn_vbo);
    if (r->chunk_opaque.prog) glDeleteProgram(r->chunk_opaque.prog);
    if (r->chunk_cutout.prog) glDeleteProgram(r->chunk_cutout.prog);
    if (r->basic_prog) glDeleteProgram(r->basic_prog);
    if (r->atlas_tex) glDeleteTextures(1, &r->atlas_tex);
    free(r->atlas_rgba);
    free(r);
}

void renderer_set_render_distance(Renderer *r, int radius_chunks) {
    if (r) r->radius = cz_clampi(radius_chunks, 2, MAX_RENDER_RADIUS);
}

void renderer_set_ao(Renderer *r, bool enabled) {
    if (r) r->ao = enabled;
}

void renderer_set_resolution_scale(Renderer *r, float scale) {
    if (r) r->res_scale = cz_clampf(scale, 0.5f, 1.0f);
}

void renderer_free_chunk_data(Renderer *r, Chunk *c) {
    (void)r;
    mesher_free_chunk_data(c);
}

RenderStats renderer_get_stats(const Renderer *r) {
    return r ? r->stats : (RenderStats){0};
}

uint32_t renderer_get_atlas_tex(const Renderer *r) {
    return r ? (uint32_t)r->atlas_tex : 0;
}

void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count) {
    if (!r || !verts || vert_count <= 0) return;
    glUseProgram(r->basic_prog);
    glUniformMatrix4fv(r->b_u_mvp, 1, GL_FALSE, r->cam.vp.m);
    glUniform1i(r->b_u_atlas, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r->atlas_tex);

    glBindBuffer(GL_ARRAY_BUFFER, r->dyn_vbo);
    glBufferData(GL_ARRAY_BUFFER, vert_count * (GLsizeiptr)sizeof(RenderVert3D), verts, GL_STREAM_DRAW);

    glEnableVertexAttribArray((GLuint)r->b_a_pos);
    glEnableVertexAttribArray((GLuint)r->b_a_uv);
    glEnableVertexAttribArray((GLuint)r->b_a_color);
    glVertexAttribPointer((GLuint)r->b_a_pos, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVert3D), (const void *)0);
    glVertexAttribPointer((GLuint)r->b_a_uv, 2, GL_FLOAT, GL_FALSE, sizeof(RenderVert3D), (const void *)12);
    glVertexAttribPointer((GLuint)r->b_a_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RenderVert3D), (const void *)20);

    glDrawArrays(GL_TRIANGLES, 0, vert_count);
    r->stats.draw_calls++;
    r->stats.triangles_drawn += vert_count / 3;

    glDisableVertexAttribArray((GLuint)r->b_a_pos);
    glDisableVertexAttribArray((GLuint)r->b_a_uv);
    glDisableVertexAttribArray((GLuint)r->b_a_color);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

static AABB selection_bounds(const World *w, int32_t x, int32_t y, int32_t z) {
    AABB box = {x, y, z, x + 1, y + 1, z + 1};
    BlockId id = world_get_block(w, x, y, z);
    if (id == BLOCK_DOOR) {
        const int16_t *b = door_bounds(world_get_meta(w, x, y, z));
        box.min_x = x + b[0] / 16.0f;
        box.min_z = z + b[1] / 16.0f;
        box.max_x = x + b[2] / 16.0f;
        box.max_z = z + b[3] / 16.0f;
    } else if (id == BLOCK_BED || block_get_def(id)->shape == RENDER_SHAPE_SLAB) {
        box.max_y = y + 0.5f;
    }
    return box;
}

static void draw_block_wireframe(Renderer *r, AABB box) {
    float x0 = box.min_x - 0.004f, y0 = box.min_y - 0.004f, z0 = box.min_z - 0.004f;
    float x1 = box.max_x + 0.004f, y1 = box.max_y + 0.004f, z1 = box.max_z + 0.004f;
    uint8_t cr = 20, cg = 20, cb = 20, ca = 220;
    float uv = 0.03125f;
    RenderVert3D lines[24] = {
        {x0,y0,z0,uv,uv,cr,cg,cb,ca},{x1,y0,z0,uv,uv,cr,cg,cb,ca},
        {x1,y0,z0,uv,uv,cr,cg,cb,ca},{x1,y0,z1,uv,uv,cr,cg,cb,ca},
        {x1,y0,z1,uv,uv,cr,cg,cb,ca},{x0,y0,z1,uv,uv,cr,cg,cb,ca},
        {x0,y0,z1,uv,uv,cr,cg,cb,ca},{x0,y0,z0,uv,uv,cr,cg,cb,ca},

        {x0,y1,z0,uv,uv,cr,cg,cb,ca},{x1,y1,z0,uv,uv,cr,cg,cb,ca},
        {x1,y1,z0,uv,uv,cr,cg,cb,ca},{x1,y1,z1,uv,uv,cr,cg,cb,ca},
        {x1,y1,z1,uv,uv,cr,cg,cb,ca},{x0,y1,z1,uv,uv,cr,cg,cb,ca},
        {x0,y1,z1,uv,uv,cr,cg,cb,ca},{x0,y1,z0,uv,uv,cr,cg,cb,ca},

        {x0,y0,z0,uv,uv,cr,cg,cb,ca},{x0,y1,z0,uv,uv,cr,cg,cb,ca},
        {x1,y0,z0,uv,uv,cr,cg,cb,ca},{x1,y1,z0,uv,uv,cr,cg,cb,ca},
        {x1,y0,z1,uv,uv,cr,cg,cb,ca},{x1,y1,z1,uv,uv,cr,cg,cb,ca},
        {x0,y0,z1,uv,uv,cr,cg,cb,ca},{x0,y1,z1,uv,uv,cr,cg,cb,ca}
    };

    glUseProgram(r->basic_prog);
    glUniformMatrix4fv(r->b_u_mvp, 1, GL_FALSE, r->cam.vp.m);
    glUniform1i(r->b_u_atlas, 0);
    glBindTexture(GL_TEXTURE_2D, r->atlas_tex);
    glBindBuffer(GL_ARRAY_BUFFER, r->dyn_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(lines), lines, GL_STREAM_DRAW);
    glEnableVertexAttribArray((GLuint)r->b_a_pos);
    glEnableVertexAttribArray((GLuint)r->b_a_uv);
    glEnableVertexAttribArray((GLuint)r->b_a_color);
    glVertexAttribPointer((GLuint)r->b_a_pos, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVert3D), (const void *)0);
    glVertexAttribPointer((GLuint)r->b_a_uv, 2, GL_FLOAT, GL_FALSE, sizeof(RenderVert3D), (const void *)12);
    glVertexAttribPointer((GLuint)r->b_a_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RenderVert3D), (const void *)20);
    glLineWidth(2.0f);
    glDrawArrays(GL_LINES, 0, 24);
    r->stats.draw_calls++;
    glDisableVertexAttribArray((GLuint)r->b_a_pos);
    glDisableVertexAttribArray((GLuint)r->b_a_uv);
    glDisableVertexAttribArray((GLuint)r->b_a_color);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

static void draw_crack_overlay(Renderer *r, AABB box, float progress) {
    int stage = cz_clampi((int)(progress * 10.0f), 0, 9);
    uint8_t tile = (uint8_t)(80 + stage);
    float u0 = (float)(tile % ATLAS_COLS) * 0.0625f;
    float v0 = (float)(tile / ATLAS_COLS) * 0.0625f;
    float u1 = u0 + 0.0625f;
    float v1 = v0 + 0.0625f;

    float x0 = box.min_x - 0.005f, y0 = box.min_y - 0.005f, z0 = box.min_z - 0.005f;
    float x1 = box.max_x + 0.005f, y1 = box.max_y + 0.005f, z1 = box.max_z + 0.005f;

    float xs[2] = {x0, x1}, ys[2] = {y0, y1}, zs[2] = {z0, z1};
    static const int f[6][4][3] = {
        {{0,1,0},{0,1,1},{1,1,1},{1,1,0}},
        {{0,0,0},{1,0,0},{1,0,1},{0,0,1}},
        {{1,0,1},{1,0,0},{1,1,0},{1,1,1}},
        {{0,0,0},{0,0,1},{0,1,1},{0,1,0}},
        {{0,0,1},{1,0,1},{1,1,1},{0,1,1}},
        {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}
    };
    RenderVert3D verts[36];
    int idx = 0;
    for (int side = 0; side < 6; side++) {
        RenderVert3D q[4];
        for (int i = 0; i < 4; i++) {
            float u = (i == 0 || i == 3) ? u0 : u1;
            float v = (i >= 2) ? v0 : v1;
            q[i] = (RenderVert3D){
                xs[f[side][i][0]], ys[f[side][i][1]], zs[f[side][i][2]],
                u, v, 255, 255, 255, 210
            };
        }
        verts[idx++] = q[0]; verts[idx++] = q[1]; verts[idx++] = q[2];
        verts[idx++] = q[0]; verts[idx++] = q[2]; verts[idx++] = q[3];
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    renderer_draw_3d_tris(r, verts, 36);
}

/* Push a 3D viewmodel box transformed by (rx, ry, rz) + translation (ox, oy, oz) */
static void vm_push_box(RenderVert3D *out, int *cnt, int max_v,
                        float ox, float oy, float oz,
                        float rx, float ry, float rz,
                        float bx0, float by0, float bz0,
                        float bx1, float by1, float bz1,
                        uint8_t t_top, uint8_t t_side, uint8_t t_front, uint8_t t_bot,
                        float light_r, float light_g, float light_b,
                        uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba) {
    if (*cnt + 36 > max_v) return;
    float cx = cosf(rx), sx = sinf(rx);
    float cy = cosf(ry), sy = sinf(ry);
    float cz = cosf(rz), sz = sinf(rz);

    float xs[2] = {bx0, bx1}, ys[2] = {by0, by1}, zs[2] = {bz0, bz1};
    static const int f[6][4][3] = {
        {{0,1,0},{0,1,1},{1,1,1},{1,1,0}}, /* +Y top */
        {{0,0,0},{1,0,0},{1,0,1},{0,0,1}}, /* -Y bot */
        {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}, /* +X */
        {{0,0,0},{0,0,1},{0,1,1},{0,1,0}}, /* -X */
        {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, /* +Z front */
        {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}  /* -Z */
    };
    static const float fshade[6] = {1.00f, 0.56f, 0.78f, 0.84f, 0.92f, 0.72f};

    for (int side = 0; side < 6; side++) {
        uint8_t t = (side == 0) ? t_top : (side == 1) ? t_bot :
                    (side == 4 && t_front != 0) ? t_front : t_side;
        float u0 = 0.03125f, v0 = 0.03125f, u1 = 0.03125f, v1 = 0.03125f;
        if (t != 0) {
            u0 = (float)(t % ATLAS_COLS) * 0.0625f;
            v0 = (float)(t / ATLAS_COLS) * 0.0625f;
            u1 = u0 + 0.0625f;
            v1 = v0 + 0.0625f;
        }
        uint8_t cr = (uint8_t)cz_clampf((float)br * fshade[side] * light_r, 0.0f, 255.0f);
        uint8_t cg = (uint8_t)cz_clampf((float)bg * fshade[side] * light_g, 0.0f, 255.0f);
        uint8_t cb = (uint8_t)cz_clampf((float)bb * fshade[side] * light_b, 0.0f, 255.0f);

        RenderVert3D q[4];
        for (int i = 0; i < 4; i++) {
            float lx = xs[f[side][i][0]];
            float ly = ys[f[side][i][1]];
            float lz = zs[f[side][i][2]];
            /* Rotate Z -> X -> Y */
            float x1 = lx * cz - ly * sz;
            float y1 = lx * sz + ly * cz;
            float y2 = y1 * cx - lz * sx;
            float z2 = y1 * sx + lz * cx;
            float x3 = x1 * cy + z2 * sy;
            float z3 = -x1 * sy + z2 * cy;
            float u = (i == 0 || i == 3) ? u0 : u1;
            float v = (i >= 2) ? v0 : v1;
            q[i] = (RenderVert3D){ox + x3, oy + y2, oz + z3, u, v, cr, cg, cb, ba};
        }
        out[(*cnt)++] = q[0]; out[(*cnt)++] = q[1]; out[(*cnt)++] = q[2];
        out[(*cnt)++] = q[0]; out[(*cnt)++] = q[2]; out[(*cnt)++] = q[3];
    }
}

static inline bool atlas_px_opaque(const uint8_t *rgba, int tile, int x, int y) {
    if (!rgba || x < 0 || x >= 16 || y < 0 || y >= 16) return false;
    int tx = (tile % ATLAS_COLS) * ATLAS_TILE_PX + x;
    int ty = (tile / ATLAS_COLS) * ATLAS_TILE_PX + y;
    return rgba[(ty * ATLAS_W + tx) * 4 + 3] >= 128;
}

static void vm_push_quad_raw(RenderVert3D *out, int *cnt, int max_v,
                             RenderVert3D a, RenderVert3D b, RenderVert3D c, RenderVert3D d) {
    if (*cnt + 6 > max_v) return;
    out[(*cnt)++] = a; out[(*cnt)++] = b; out[(*cnt)++] = c;
    out[(*cnt)++] = a; out[(*cnt)++] = c; out[(*cnt)++] = d;
}

/* Extrude a 16x16 pixel-art atlas tile into a crisp 3D voxel mesh (cached per tile) */
static void build_extruded_item_mesh(Renderer *r, uint8_t tile) {
    if (!r || !r->atlas_rgba) return;
    if (r->cached_item_tile == (int)tile) return;
    r->cached_item_tile = (int)tile;
    r->item_mesh_verts = 0;

    const float px_sz = 1.0f / 16.0f;
    const float z0 = -0.042f, z1 = 0.042f;
    const float uv = 0.03125f;

    for (int py = 0; py < 16; py++) {
        for (int px = 0; px < 16; px++) {
            if (!atlas_px_opaque(r->atlas_rgba, tile, px, py)) continue;
            int tx = (tile % ATLAS_COLS) * ATLAS_TILE_PX + px;
            int ty = (tile / ATLAS_COLS) * ATLAS_TILE_PX + py;
            const uint8_t *p = &r->atlas_rgba[(ty * ATLAS_W + tx) * 4];
            uint8_t cr = p[0], cg = p[1], cb = p[2];

            /* Local item coordinates: X in [-0.5, 0.5], Y flipped so py=0 is top (+0.5) */
            float x0 = -0.5f + (float)px * px_sz;
            float x1 = x0 + px_sz;
            float y1 =  0.5f - (float)py * px_sz;
            float y0 = y1 - px_sz;

            /* Front (+Z) & Back (-Z) faces */
            vm_push_quad_raw(r->item_mesh, &r->item_mesh_verts, MAX_VM_ITEM_VERTS,
                (RenderVert3D){x0,y0,z1,uv,uv,cr,cg,cb,255},
                (RenderVert3D){x1,y0,z1,uv,uv,cr,cg,cb,255},
                (RenderVert3D){x1,y1,z1,uv,uv,cr,cg,cb,255},
                (RenderVert3D){x0,y1,z1,uv,uv,cr,cg,cb,255});

            uint8_t br = (uint8_t)((int)cr * 78 / 100);
            uint8_t bg = (uint8_t)((int)cg * 78 / 100);
            uint8_t bb = (uint8_t)((int)cb * 78 / 100);
            vm_push_quad_raw(r->item_mesh, &r->item_mesh_verts, MAX_VM_ITEM_VERTS,
                (RenderVert3D){x1,y0,z0,uv,uv,br,bg,bb,255},
                (RenderVert3D){x0,y0,z0,uv,uv,br,bg,bb,255},
                (RenderVert3D){x0,y1,z0,uv,uv,br,bg,bb,255},
                (RenderVert3D){x1,y1,z0,uv,uv,br,bg,bb,255});

            /* Extruded side edges only where neighbor pixel is transparent */
            if (!atlas_px_opaque(r->atlas_rgba, tile, px - 1, py)) {
                uint8_t sr = (uint8_t)((int)cr * 74 / 100), sg = (uint8_t)((int)cg * 74 / 100), sb = (uint8_t)((int)cb * 74 / 100);
                vm_push_quad_raw(r->item_mesh, &r->item_mesh_verts, MAX_VM_ITEM_VERTS,
                    (RenderVert3D){x0,y0,z0,uv,uv,sr,sg,sb,255},
                    (RenderVert3D){x0,y0,z1,uv,uv,sr,sg,sb,255},
                    (RenderVert3D){x0,y1,z1,uv,uv,sr,sg,sb,255},
                    (RenderVert3D){x0,y1,z0,uv,uv,sr,sg,sb,255});
            }
            if (!atlas_px_opaque(r->atlas_rgba, tile, px + 1, py)) {
                uint8_t sr = (uint8_t)((int)cr * 84 / 100), sg = (uint8_t)((int)cg * 84 / 100), sb = (uint8_t)((int)cb * 84 / 100);
                vm_push_quad_raw(r->item_mesh, &r->item_mesh_verts, MAX_VM_ITEM_VERTS,
                    (RenderVert3D){x1,y0,z1,uv,uv,sr,sg,sb,255},
                    (RenderVert3D){x1,y0,z0,uv,uv,sr,sg,sb,255},
                    (RenderVert3D){x1,y1,z0,uv,uv,sr,sg,sb,255},
                    (RenderVert3D){x1,y1,z1,uv,uv,sr,sg,sb,255});
            }
            if (!atlas_px_opaque(r->atlas_rgba, tile, px, py - 1)) {
                uint8_t tr = (uint8_t)((int)cr * 95 / 100), tg = (uint8_t)((int)cg * 95 / 100), tb = (uint8_t)((int)cb * 95 / 100);
                vm_push_quad_raw(r->item_mesh, &r->item_mesh_verts, MAX_VM_ITEM_VERTS,
                    (RenderVert3D){x0,y1,z0,uv,uv,tr,tg,tb,255},
                    (RenderVert3D){x0,y1,z1,uv,uv,tr,tg,tb,255},
                    (RenderVert3D){x1,y1,z1,uv,uv,tr,tg,tb,255},
                    (RenderVert3D){x1,y1,z0,uv,uv,tr,tg,tb,255});
            }
            if (!atlas_px_opaque(r->atlas_rgba, tile, px, py + 1)) {
                uint8_t dr = (uint8_t)((int)cr * 60 / 100), dg = (uint8_t)((int)cg * 60 / 100), db = (uint8_t)((int)cb * 60 / 100);
                vm_push_quad_raw(r->item_mesh, &r->item_mesh_verts, MAX_VM_ITEM_VERTS,
                    (RenderVert3D){x0,y0,z0,uv,uv,dr,dg,db,255},
                    (RenderVert3D){x1,y0,z0,uv,uv,dr,dg,db,255},
                    (RenderVert3D){x1,y0,z1,uv,uv,dr,dg,db,255},
                    (RenderVert3D){x0,y0,z1,uv,uv,dr,dg,db,255});
            }
        }
    }
}

static void draw_held_item(Renderer *r, const GameState *gs) {
    static RenderVert3D vm_buf[MAX_VM_ITEM_VERTS + 256];
    int vm_cnt = 0;

    const Player *p = &gs->player;
    const ItemStack *held = &p->inv.slots[p->inv.selected_hotbar];
    bool is_empty = (held->id == ITEM_NONE || held->count == 0);
    const ItemDef *idef = is_empty ? NULL : item_get_def(held->id);
    bool is_torch = (!is_empty && idef->places_block == BLOCK_TORCH);
    bool is_block = (!is_empty && !is_torch && idef->places_block != BLOCK_AIR);

    /* Sample world lighting at player eye so hand/item blends naturally with day/night/torches */
    uint8_t pl = world_get_light(gs->world, cz_floori(p->x), cz_floori(p->y + p->eye_height), cz_floori(p->z));
    float sky_l = ((float)light_get_sky(pl) / 15.0f) * r->sky.sky_brightness;
    float blk_l = (float)light_get_block(pl) / 15.0f;
    if (is_torch && blk_l < 0.85f) blk_l = 0.85f;
    float lr = cz_clampf(fmaxf(sky_l * r->sky.sky_tint[0], blk_l), 0.36f, 1.0f);
    float lg = cz_clampf(fmaxf(sky_l * r->sky.sky_tint[1], blk_l * 0.82f), 0.36f, 1.0f);
    float lb = cz_clampf(fmaxf(sky_l * r->sky.sky_tint[2], blk_l * 0.55f), 0.38f, 1.0f);

    /* Figure-8 walk bob + snappy Minecraft mining/attack swing arc */
    float bob_x = cosf(p->step_dist * 1.6f) * 0.022f;
    float bob_y = fabsf(sinf(p->step_dist * 1.6f)) * -0.028f;
    float sw_t = (p->swing_timer > 0.0f) ? cz_clampf(p->swing_timer * 3.5f, 0.0f, 1.0f) : 0.0f;
    float swing = sinf(sw_t * (float)M_PI);

    Mat4 proj;
    mat4_perspective(&proj, 65.0f, (float)CZ_SCREEN_W / (float)CZ_SCREEN_H, 0.05f, 10.0f);
    r->cam.vp = proj;

    /* 1. ALWAYS render the player's 3D right forearm + cyan shirt sleeve cuff
     * Positive arm_ry (+0.45) angles the front (-Z) fist INWARD from bottom-right
     * so the sleeve cuff frames the lower-right corner and the fist sits at ~(0.36, -0.34, -0.72). */
    float arm_ox = (is_empty ? 0.44f : 0.46f) + bob_x - swing * 0.16f;
    float arm_oy = (is_empty ? -0.38f : -0.41f) + bob_y + swing * 0.04f;
    float arm_oz = (is_empty ? -0.54f : -0.56f) - swing * 0.12f;
    float arm_rx = (is_empty ? 0.28f : 0.24f) - swing * 0.65f;
    float arm_ry = (is_empty ? 0.46f : 0.45f) + swing * 0.24f;
    float arm_rz = 0.16f + swing * 0.18f;

    /* Sleek skin forearm (front fist at local z = -0.20) */
    vm_push_box(vm_buf, &vm_cnt, MAX_VM_ITEM_VERTS + 256,
                arm_ox, arm_oy, arm_oz, arm_rx, arm_ry, arm_rz,
                -0.064f, -0.064f, -0.20f, 0.064f, 0.064f, 0.10f,
                0, 0, 0, 0, lr, lg, lb, 224, 174, 138, 255);
    /* Teal/cyan shirt sleeve cuff visibly framing bottom-right corner */
    vm_push_box(vm_buf, &vm_cnt, MAX_VM_ITEM_VERTS + 256,
                arm_ox, arm_oy, arm_oz, arm_rx, arm_ry, arm_rz,
                -0.072f, -0.072f, 0.09f, 0.072f, 0.072f, 0.28f,
                0, 0, 0, 0, lr, lg, lb, 44, 152, 168, 255);

    /* Fist world anchor (front tip of forearm in view space) */
    float fist_x = 0.365f + bob_x - swing * 0.16f;
    float fist_y = -0.335f + bob_y + swing * 0.04f;
    float fist_z = -0.715f - swing * 0.12f;

    /* 2. Render held 3D Torch, 3D Block, or 3D Extruded Voxel Item gripped right in the fist */
    if (is_torch) {
        float tx = fist_x - 0.01f;
        float ty = fist_y + 0.08f;
        float tz = fist_z - 0.01f;
        float trx = -0.14f - swing * 0.65f;
        float try_a = 0.25f;
        float trz = 0.10f;
        /* Wooden torch shaft */
        vm_push_box(vm_buf, &vm_cnt, MAX_VM_ITEM_VERTS + 256,
                    tx, ty, tz, trx, try_a, trz,
                    -0.022f, -0.13f, -0.022f, 0.022f, 0.09f, 0.022f,
                    0, 0, 0, 0, lr, lg, lb, 146, 102, 52, 255);
        /* Bright glowing ember & flame tip */
        vm_push_box(vm_buf, &vm_cnt, MAX_VM_ITEM_VERTS + 256,
                    tx, ty, tz, trx, try_a, trz,
                    -0.026f, 0.09f, -0.026f, 0.026f, 0.148f, 0.026f,
                    0, 0, 0, 0, 1.0f, 1.0f, 1.0f, 255, 224, 72, 255);
        /* Soft translucent flame halo */
        vm_push_box(vm_buf, &vm_cnt, MAX_VM_ITEM_VERTS + 256,
                    tx, ty, tz, trx, try_a, trz,
                    -0.046f, 0.08f, -0.046f, 0.046f, 0.175f, 0.046f,
                    0, 0, 0, 0, 1.0f, 1.0f, 1.0f, 255, 172, 42, 105);
    } else if (is_block) {
        const BlockDef *bdef = block_get_def(idef->places_block);
        float bx = fist_x - 0.02f;
        float by = fist_y + 0.07f;
        float bz = fist_z - 0.04f;
        float brx = 0.22f - swing * 0.70f;
        float bry = -0.68f + swing * 0.30f;
        float brz = 0.08f;
        vm_push_box(vm_buf, &vm_cnt, MAX_VM_ITEM_VERTS + 256,
                    bx, by, bz, brx, bry, brz,
                    -0.12f, -0.12f, -0.12f, 0.12f, 0.12f, 0.12f,
                    bdef->tile_top, bdef->tile_side, bdef->tile_front, bdef->tile_bottom,
                    lr, lg, lb, 255, 255, 255, 255);
    } else if (!is_empty && idef->icon_tile != 0) {
        /* 3D Extruded Pixel-Art Voxel Mesh pivoted at the handle grip inside the player's fist */
        build_extruded_item_mesh(r, idef->icon_tile);
        bool is_tool = (idef->tool_type != TOOL_NONE);
        float scale = is_tool ? 0.36f : 0.22f;

        /* Shift local pivot to lower-left handle grip (-0.25, -0.25) for tools so the fist grips the handle */
        float piv_x = is_tool ? -0.25f : 0.0f;
        float piv_y = is_tool ? -0.25f : -0.10f;

        float ix = fist_x - (is_tool ? 0.01f : 0.02f);
        float iy = fist_y + (is_tool ? 0.02f : 0.06f);
        float iz = fist_z - (is_tool ? 0.02f : 0.03f);

        /* Z=+0.62 stands diagonal handle nearly vertical; Y=-1.10 aims axe blade & pickaxe tip FORWARD (-Z) */
        float irz = is_tool ? (0.62f + swing * 0.18f) : 0.08f;
        float irx = is_tool ? (-0.12f - swing * 1.15f) : (0.14f - swing * 0.65f);
        float iry = is_tool ? (-1.10f - swing * 0.18f) : (-0.52f);

        float cx = cosf(irx), sx = sinf(irx);
        float cy = cosf(iry), sy = sinf(iry);
        float cz = cosf(irz), sz = sinf(irz);

        int n = r->item_mesh_verts;
        if (vm_cnt + n > MAX_VM_ITEM_VERTS + 256) n = (MAX_VM_ITEM_VERTS + 256) - vm_cnt;
        for (int i = 0; i < n; i++) {
            RenderVert3D v = r->item_mesh[i];
            float lx = (v.x - piv_x) * scale;
            float ly = (v.y - piv_y) * scale;
            float lz = v.z * scale;
            /* Rotate Z -> X -> Y */
            float x1 = lx * cz - ly * sz;
            float y1 = lx * sz + ly * cz;
            float y2 = y1 * cx - lz * sx;
            float z2 = y1 * sx + lz * cx;
            float x3 = x1 * cy + z2 * sy;
            float z3 = -x1 * sy + z2 * cy;
            v.x = ix + x3;
            v.y = iy + y2;
            v.z = iz + z3;
            v.r = (uint8_t)cz_clampf((float)v.r * lr, 0.0f, 255.0f);
            v.g = (uint8_t)cz_clampf((float)v.g * lg, 0.0f, 255.0f);
            v.b = (uint8_t)cz_clampf((float)v.b * lb, 0.0f, 255.0f);
            vm_buf[vm_cnt++] = v;
        }
    }

    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    renderer_draw_3d_tris(r, vm_buf, vm_cnt);
}

void renderer_begin_frame(Renderer *r, GameState *gs) {
    if (!r) return;
    memset(&r->stats, 0, sizeof(r->stats));

    bool draw_world = gs && gs->world && gs->ui.screen != SCREEN_TITLE && gs->ui.screen != SCREEN_NEW_WORLD;
    if (draw_world) configure_world_target(r);
    r->scaled_frame = draw_world && r->world_fbo != 0;
    if (r->scaled_frame) {
        glBindFramebuffer(GL_FRAMEBUFFER, r->world_fbo);
        glViewport(0, 0, r->world_w, r->world_h);
    } else {
        glViewport(0, 0, CZ_SCREEN_W, CZ_SCREEN_H);
    }

    if (gs && gs->world) {
        sky_compute_colors(gs->world->time_of_day, &r->sky);
        if (gs->player.head_underwater) {
            r->sky.fog[0] = 0.08f; r->sky.fog[1] = 0.22f; r->sky.fog[2] = 0.55f;
        } else if (gs->player.in_lava) {
            r->sky.fog[0] = 0.85f; r->sky.fog[1] = 0.28f; r->sky.fog[2] = 0.05f;
        }
        glClearColor(r->sky.horizon[0], r->sky.horizon[1], r->sky.horizon[2], 1.0f);
    } else {
        glClearColor(0.10f, 0.14f, 0.22f, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void renderer_render_world(Renderer *r, GameState *gs) {
    if (!r || !gs || !gs->world) return;
    World *w = gs->world;
    Player *p = &gs->player;

    /* Setup camera */
    r->cam.x = p->x;
    r->cam.y = p->y + p->eye_height;
    r->cam.z = p->z;
    r->cam.yaw = p->yaw;
    r->cam.pitch = p->pitch;
    r->cam.fov_deg = p->sprinting ? 75.0f : 70.0f;

    Vec3 fwd = {
        sinf(p->yaw) * cosf(p->pitch),
        sinf(p->pitch),
        -cosf(p->yaw) * cosf(p->pitch)
    };
    mat4_perspective(&r->cam.proj, r->cam.fov_deg,
                     (float)CZ_SCREEN_W / (float)CZ_SCREEN_H, 0.12f, 160.0f);
    mat4_look_dir(&r->cam.view, (Vec3){r->cam.x, r->cam.y, r->cam.z}, fwd, (Vec3){0, 1, 0});
    mat4_mul(&r->cam.vp, &r->cam.proj, &r->cam.view);
    extract_frustum(&r->cam);

    /* 1. Sky */
    sky_render(r, &r->cam, &r->sky, w->time_of_day, gs->total_time);

    /* 2. Budgeted chunk section meshing (max 1/frame during gameplay for locked 60 FPS) */
    const int max_mesh_budget = (gs->total_time < 1.0f) ? 2 : 1;
    for (int b = 0; b < max_mesh_budget; b++) {
        Chunk *best_c = NULL;
        int best_sec = -1;
        float best_dist_sq = 1e30f;

        for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
            Chunk *c = w->chunks[i];
            if (!c || !c->loaded || !c->generated) continue;
            if (c->light_dirty) {
                PROFILE_STAGE(&w->profile, light, lighting_compute_chunk(w, c));
            }
            if (abs(c->cx - w->center_cx) > r->radius || abs(c->cz - w->center_cz) > r->radius) continue;
            RenderChunkData *data = c->render_data;
            float x = (float)(c->cx * CHUNK_W), z = (float)(c->cz * CHUNK_D);
            float dx = x + 8 - p->x, dz = z + 8 - p->z;
            float d2 = dx * dx + dz * dz;
            for (int s = 0; s < CHUNK_SECTIONS; s++) {
                const SectionMesh *sm = data ? &data->sections[s] : NULL;
                bool refresh_ao = sm && sm->built && sm->ao != r->ao && !c->section_empty[s];
                if (!c->section_dirty[s] && !refresh_ao) continue;
                float y = (float)(s * SECTION_H);
                float dy = y + 8 - r->cam.y;
                float score = d2 + dy * dy;
                if (score >= best_dist_sq) continue;
                if (!aabb_in_frustum(&r->cam, x, y, z, x + CHUNK_W, y + SECTION_H, z + CHUNK_D))
                    score += 4096.0f;
                if (score < best_dist_sq) {
                    best_dist_sq = score;
                    best_c = c;
                    best_sec = s;
                }
            }
        }
        if (!best_c) break;
        PROFILE_STAGE(&w->profile, mesh, mesher_build_section(w, best_c, best_sec, r->ao));
        r->stats.chunks_meshed_this_frame++;
    }

    /* 3. Collect & Front-to-Back Sort Visible Chunk Sections for Mali-G31 Early-Z */
    typedef struct {
        SectionMesh *sm;
        float ox, oy, oz;
        float dist_sq;
    } VisibleSec;
    VisibleSec vis[WORLD_MAX_CHUNKS * CHUNK_SECTIONS];
    int vis_cnt = 0;

    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        Chunk *c = w->chunks[i];
        if (!c || !c->loaded || !c->render_data) continue;
        if (abs(c->cx - w->center_cx) > r->radius || abs(c->cz - w->center_cz) > r->radius) continue;

        RenderChunkData *rcd = (RenderChunkData *)c->render_data;
        float ox = (float)(c->cx * CHUNK_W);
        float oz = (float)(c->cz * CHUNK_D);
        float dx = (ox + 8.0f) - r->cam.x;
        float dz = (oz + 8.0f) - r->cam.z;
        float d2_xz = dx * dx + dz * dz;

        for (int s = 0; s < CHUNK_SECTIONS; s++) {
            if (c->section_empty[s]) continue;
            SectionMesh *sm = &rcd->sections[s];
            if (!sm->built || !(sm->quads[MESH_OPAQUE] || sm->quads[MESH_CUTOUT] || sm->quads[MESH_BLEND])) continue;
            float oy = (float)(s * SECTION_H);
            if (!aabb_in_frustum(&r->cam, ox, oy, oz, ox + 16.0f, oy + 16.0f, oz + 16.0f)) continue;
            float dy = (oy + 8.0f) - r->cam.y;
            vis[vis_cnt++] = (VisibleSec){sm, ox, oy, oz, d2_xz + dy * dy};
        }
    }

    /* Fast insertion sort ascending by distance (front-to-back for Early-Z rejection) */
    for (int i = 1; i < vis_cnt; i++) {
        VisibleSec key = vis[i];
        int j = i - 1;
        while (j >= 0 && vis[j].dist_sq > key.dist_sq) {
            vis[j + 1] = vis[j];
            j--;
        }
        vis[j + 1] = key;
    }

    float fog_end = (float)(r->radius * CHUNK_W);
    float fog_start = fog_end * 0.62f;
    if (p->head_underwater) { fog_start = 2.0f; fog_end = 18.0f; }
    else if (p->in_lava) { fog_start = 1.0f; fog_end = 6.0f; }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r->atlas_tex);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesher_get_quad_ibo());

    r->stats.sections_drawn = vis_cnt;
    for (int pass = 0; pass < MESH_PASSES; pass++) {
        if (pass == MESH_BLEND) {
            /* Draw entities behind glass and water before compositing those surfaces. */
            glEnable(GL_CULL_FACE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            entity_render_visible(r, gs, r->sky.sky_brightness, &r->cam);
        }
        for (GLuint a = 0; a < 6; a++) glEnableVertexAttribArray(a);
        ChunkProg *cp = (pass == MESH_OPAQUE) ? &r->chunk_opaque : &r->chunk_cutout;
        glUseProgram(cp->prog);
        glUniformMatrix4fv(cp->u_vp, 1, GL_FALSE, r->cam.vp.m);
        glUniform1i(cp->u_atlas, 0);
        glUniform1f(cp->u_sky_bright, r->sky.sky_brightness);
        glUniform3fv(cp->u_sky_tint, 1, r->sky.sky_tint);
        glUniform3fv(cp->u_fog_color, 1, r->sky.fog);
        glUniform1f(cp->u_fog_start, fog_start);
        glUniform1f(cp->u_fog_end, fog_end);
        glUniform3f(cp->u_cam_pos, r->cam.x, r->cam.y, r->cam.z);

        if (pass == MESH_OPAQUE) {
            glDisable(GL_BLEND);
            glEnable(GL_CULL_FACE);
        } else {
            glDisable(GL_CULL_FACE);
            if (pass == MESH_BLEND) glDepthMask(GL_FALSE);
        }

        for (int i = 0; i < vis_cnt; i++) {
            const VisibleSec *vs = &vis[pass == MESH_BLEND ? vis_cnt - 1 - i : i];
            uint16_t quads = vs->sm->quads[pass];
            GLuint vbo = vs->sm->vbo[pass];
            if (quads == 0 || vbo == 0) continue;

            glUniform3f(cp->u_sec_origin, vs->ox, vs->oy, vs->oz);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glVertexAttribPointer(0, 3, GL_SHORT,         GL_FALSE, sizeof(ChunkVertex), (const void *)0);
            glVertexAttribPointer(1, 2, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(ChunkVertex), (const void *)6);
            glVertexAttribPointer(2, 1, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(ChunkVertex), (const void *)8);
            glVertexAttribPointer(3, 2, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(ChunkVertex), (const void *)9);
            glVertexAttribPointer(4, 1, GL_UNSIGNED_BYTE, GL_TRUE,  sizeof(ChunkVertex), (const void *)11);
            glVertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, GL_TRUE,  sizeof(ChunkVertex), (const void *)12);

            glDrawElements(GL_TRIANGLES, quads * 6, GL_UNSIGNED_SHORT, 0);
            r->stats.draw_calls++;
            r->stats.triangles_drawn += quads * 2;
        }
    }

    glDepthMask(GL_TRUE);
    for (GLuint a = 0; a < 6; a++) glDisableVertexAttribArray(a);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glEnable(GL_CULL_FACE);

    /* 5. Block Selection Wireframe & Breaking Crack Overlay */
    if (p->target.hit) {
        AABB box = selection_bounds(w, p->target.bx, p->target.by, p->target.bz);
        draw_block_wireframe(r, box);
        if (p->breaking && p->break_progress > 0.0f) {
            draw_crack_overlay(r, box, p->break_progress);
        }
    }

    /* 6. First-person Held Item / Hand */
    draw_held_item(r, gs);
}

void renderer_end_frame(Renderer *r) {
    if (r) present_world(r);
}

/* ==================== 2D UI Batch Renderer ==================== */

static void flush_2d(Renderer *r) {
    if (!r || r->ui_vert_count == 0) return;

    Mat4 ortho;
    mat4_ortho(&ortho, 0.0f, (float)CZ_SCREEN_W, (float)CZ_SCREEN_H, 0.0f, -1.0f, 1.0f);

    glUseProgram(r->basic_prog);
    glUniformMatrix4fv(r->b_u_mvp, 1, GL_FALSE, ortho.m);
    glUniform1i(r->b_u_atlas, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, r->atlas_tex);

    glBindBuffer(GL_ARRAY_BUFFER, r->dyn_vbo);
    glBufferData(GL_ARRAY_BUFFER, r->ui_vert_count * (GLsizeiptr)sizeof(RenderVert3D),
                 r->ui_verts, GL_STREAM_DRAW);

    glEnableVertexAttribArray((GLuint)r->b_a_pos);
    glEnableVertexAttribArray((GLuint)r->b_a_uv);
    glEnableVertexAttribArray((GLuint)r->b_a_color);
    glVertexAttribPointer((GLuint)r->b_a_pos, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVert3D), (const void *)0);
    glVertexAttribPointer((GLuint)r->b_a_uv, 2, GL_FLOAT, GL_FALSE, sizeof(RenderVert3D), (const void *)12);
    glVertexAttribPointer((GLuint)r->b_a_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RenderVert3D), (const void *)20);

    glDrawArrays(GL_TRIANGLES, 0, r->ui_vert_count);
    r->stats.draw_calls++;
    r->ui_vert_count = 0;

    glDisableVertexAttribArray((GLuint)r->b_a_pos);
    glDisableVertexAttribArray((GLuint)r->b_a_uv);
    glDisableVertexAttribArray((GLuint)r->b_a_color);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void renderer_begin_2d(Renderer *r) {
    if (!r) return;
    present_world(r);
    r->in_2d = true;
    r->ui_vert_count = 0;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void renderer_draw_rect(Renderer *r, float x, float y, float w, float h,
                        uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    if (!r || !r->in_2d) return;
    if (r->ui_vert_count + 6 > MAX_2D_VERTS) flush_2d(r);
    float uv = 0.03125f; /* Solid white tile 0 */
    RenderVert3D *v = &r->ui_verts[r->ui_vert_count];
    v[0] = (RenderVert3D){x,     y,     0, uv, uv, cr, cg, cb, ca};
    v[1] = (RenderVert3D){x + w, y,     0, uv, uv, cr, cg, cb, ca};
    v[2] = (RenderVert3D){x + w, y + h, 0, uv, uv, cr, cg, cb, ca};
    v[3] = (RenderVert3D){x,     y,     0, uv, uv, cr, cg, cb, ca};
    v[4] = (RenderVert3D){x + w, y + h, 0, uv, uv, cr, cg, cb, ca};
    v[5] = (RenderVert3D){x,     y + h, 0, uv, uv, cr, cg, cb, ca};
    r->ui_vert_count += 6;
}

void renderer_draw_atlas_tile(Renderer *r, float x, float y, float w, float h, uint8_t tile,
                              uint8_t tint_r, uint8_t tint_g, uint8_t tint_b, uint8_t tint_a) {
    if (!r || !r->in_2d) return;
    if (r->ui_vert_count + 6 > MAX_2D_VERTS) flush_2d(r);
    float u0 = (float)(tile % ATLAS_COLS) * 0.0625f;
    float v0 = (float)(tile / ATLAS_COLS) * 0.0625f;
    float u1 = u0 + 0.0625f;
    float v1 = v0 + 0.0625f;
    RenderVert3D *v = &r->ui_verts[r->ui_vert_count];
    v[0] = (RenderVert3D){x,     y,     0, u0, v0, tint_r, tint_g, tint_b, tint_a};
    v[1] = (RenderVert3D){x + w, y,     0, u1, v0, tint_r, tint_g, tint_b, tint_a};
    v[2] = (RenderVert3D){x + w, y + h, 0, u1, v1, tint_r, tint_g, tint_b, tint_a};
    v[3] = (RenderVert3D){x,     y,     0, u0, v0, tint_r, tint_g, tint_b, tint_a};
    v[4] = (RenderVert3D){x + w, y + h, 0, u1, v1, tint_r, tint_g, tint_b, tint_a};
    v[5] = (RenderVert3D){x,     y + h, 0, u0, v1, tint_r, tint_g, tint_b, tint_a};
    r->ui_vert_count += 6;
}

void renderer_end_2d(Renderer *r) {
    if (!r || !r->in_2d) return;
    flush_2d(r);
    r->in_2d = false;
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}
