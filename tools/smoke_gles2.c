#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <SDL.h>
#include <GLES2/gl2.h>

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "Shader compile error: %s\n", log);
        return 0;
    }
    return s;
}

int main(int argc, char **argv) {
    int duration_ms = 3500;
    if (argc > 1) {
        duration_ms = atoi(argv[1]);
        if (duration_ms < 500) duration_ms = 500;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_version compiled, linked;
    SDL_VERSION(&compiled);
    SDL_GetVersion(&linked);
    printf("SDL compiled=%d.%d.%d linked=%d.%d.%d\n",
           compiled.major, compiled.minor, compiled.patch,
           linked.major, linked.minor, linked.patch);
    printf("Video driver: %s\n", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "(null)");
    printf("Audio driver: %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "(null)");

    int num_joys = SDL_NumJoysticks();
    printf("Joysticks detected: %d\n", num_joys);
    for (int i = 0; i < num_joys; i++) {
        char guid_str[64];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid_str, sizeof(guid_str));
        SDL_Joystick *j = SDL_JoystickOpen(i);
        printf("  [%d] name='%s' guid=%s is_gc=%d axes=%d btns=%d hats=%d\n",
               i, SDL_JoystickNameForIndex(i), guid_str, SDL_IsGameController(i),
               j ? SDL_JoystickNumAxes(j) : -1,
               j ? SDL_JoystickNumButtons(j) : -1,
               j ? SDL_JoystickNumHats(j) : -1);
        if (j) SDL_JoystickClose(j);
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);

    SDL_Window *win = SDL_CreateWindow(
        "Camada Zero GLES2 Smoke Test",
        SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        640, 480,
        SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN
    );
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) {
        fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(win, &w, &h);
    SDL_GL_SetSwapInterval(1);

    printf("Drawable: %dx%d\n", w, h);
    printf("GL_VENDOR:   %s\n", (const char *)glGetString(GL_VENDOR));
    printf("GL_RENDERER: %s\n", (const char *)glGetString(GL_RENDERER));
    printf("GL_VERSION:  %s\n", (const char *)glGetString(GL_VERSION));
    printf("GLSL:        %s\n", (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
    fflush(stdout);

    const char *vs_src =
        "attribute vec2 a_pos;\n"
        "attribute vec3 a_col;\n"
        "uniform float u_angle;\n"
        "varying vec3 v_col;\n"
        "void main() {\n"
        "  float c = cos(u_angle);\n"
        "  float s = sin(u_angle);\n"
        "  vec2 p = vec2(a_pos.x * c - a_pos.y * s, a_pos.x * s + a_pos.y * c);\n"
        "  gl_Position = vec4(p.x * 0.75, p.y, 0.0, 1.0);\n"
        "  v_col = a_col;\n"
        "}\n";

    const char *fs_src =
        "precision mediump float;\n"
        "varying vec3 v_col;\n"
        "void main() {\n"
        "  gl_FragColor = vec4(v_col, 1.0);\n"
        "}\n";

    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "a_pos");
    glBindAttribLocation(prog, 1, "a_col");
    glLinkProgram(prog);
    GLint u_angle = glGetUniformLocation(prog, "u_angle");

    const GLfloat verts[] = {
         0.0f,  0.7f,  1.0f, 0.2f, 0.2f,
        -0.7f, -0.6f,  0.2f, 1.0f, 0.3f,
         0.7f, -0.6f,  0.2f, 0.5f, 1.0f,
    };

    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);

    glViewport(0, 0, w, h);

    Uint32 t0 = SDL_GetTicks();
    int frames = 0;
    while ((int)(SDL_GetTicks() - t0) < duration_ms) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) goto done;
        }
        float t = (SDL_GetTicks() - t0) * 0.001f;
        glClearColor(0.10f, 0.16f, 0.28f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glUseProgram(prog);
        glUniform1f(u_angle, t * 1.5f);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), (void *)0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), (void *)(2 * sizeof(GLfloat)));
        glDrawArrays(GL_TRIANGLES, 0, 3);

        SDL_GL_SwapWindow(win);
        frames++;
    }

done:
    Uint32 elapsed = SDL_GetTicks() - t0;
    printf("Rendered %d frames in %u ms (%.1f FPS)\n", frames, elapsed,
           elapsed > 0 ? (frames * 1000.0f / elapsed) : 0.0f);
    fflush(stdout);

    glDeleteBuffers(1, &vbo);
    glDeleteProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
