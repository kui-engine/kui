/* api_tours/canvas_gl (C version). Same page (examples/api_tours/canvas_gl/page.html, shared by every language)
 * and the same checks as the C++ master (main.cpp next to that page). The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT)
 * come from the shared runtime (examples/c/runtime); this file is the whole example. */
/* API tour: the native GL canvas (kui_glcanvas_*). The page has one 320x240 <canvas> the host draws into with its own OpenGL calls: a
 * rotating triangle written in GLSL 1.30 (attribute / varying), three vertices in three colours, 4x multisampling. It is drawn inside the
 * frame callback (kui_glcanvas_set_draw_callback; continuous mode fires it every frame, request_frame asks for exactly one), and the
 * "Next background" button clears the canvas between kui_glcanvas_begin and kui_glcanvas_end, outside the callback. Every GL function is
 * fetched through kui_glcanvas_get_proc_address; no GL header or library is used. After drawing, the host reads the canvas back
 * (kui_canvas_read_pixels) and checks it point by point: the expected colours are worked out from the triangle's geometry (rotation,
 * aspect ratio, barycentric interpolation), not compared against a second copy of the same output. #tour-result ends as "PASS n/n"; the
 * case's pixel steps check the composited screen as well.
 *
 * Windows (WGL) and Linux (X11 / GLX) with a real GPU renderer have a native GL canvas. Elsewhere (macOS, the CPU rasterizer,
 * KUI_FORCE_CPU=1, a software OpenGL such as Mesa llvmpipe unless KUI_GL_CANVAS_ALLOW_SOFTWARE_GL=1 -- a switch for tests and
 * diagnostics only) kui_glcanvas_is_supported is 0, kui_glcanvas_get fails with KUI_ERR_NOT_SUPPORTED and the canvas stays free: the
 * page says "not supported", the GL checks are logged as skipped and the verdict is still PASS. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>

#define PI 3.14159265358979323846

static KuiWindow* g_window;
static KuiDocument* g_doc;
static KuiElement* g_canvas;
static KuiGLCanvas* g_gl;

/* ---- Self-check bookkeeping: count, log one <tr> per check, publish the verdict ---------- */

static int g_total;
static int g_failed;
static char g_failed_names[512];

static void log_row(const char* name, const char* result, const char* cell) {
    KuiElement* log = kuex_by_id(g_doc, "tour-log");
    KuiElement* row = NULL;
    if (!log) return;
    if (kui_document_create_element(g_doc, "tr", 0, &row) == KUI_OK) {
        kui_element_set_attribute(row, "data-check", 0, name, 0);
        kui_element_set_attribute(row, "data-result", 0, result, 0);
        if (strcmp(result, "ok") != 0 && strcmp(result, "skip") != 0) kui_element_class_list_add(row, "bad", 0);
        kuex_append_release(row, kuex_make_element(g_doc, "td", name, NULL));
        kuex_append_release(row, kuex_make_element(g_doc, "td", cell, NULL));
        kuex_append_release(log, row);
    }
    kui_element_release(log);
}

static void check(const char* name, int ok, const char* fmt, ...) {
    char detail[400];
    char cell[440];
    size_t used = strlen(g_failed_names);
    va_list args;

    g_total++;
    if (ok) {
        log_row(name, "ok", "ok");
        return;
    }
    va_start(args, fmt);
    vsnprintf(detail, sizeof detail, fmt, args);
    va_end(args);
    g_failed++;
    snprintf(g_failed_names + used, sizeof g_failed_names - used, "%s%s", used ? ", " : "", name);
    snprintf(cell, sizeof cell, "FAIL: %s", detail);
    fprintf(stderr, "tour check failed: %s: %s\n", name, detail);
    log_row(name, "fail", cell);
}

/* A check that cannot run here: logged, not counted. */
static void skip(const char* name, const char* why) {
    char cell[200];
    snprintf(cell, sizeof cell, "skipped: %s", why);
    log_row(name, "skip", cell);
}

static void finish(void) {
    char text[640];
    char number[16];
    KuiElement* result = kuex_by_id(g_doc, "tour-result");
    if (!result) return;
    if (g_failed == 0) {
        snprintf(text, sizeof text, "PASS %d/%d", g_total, g_total);
    } else {
        snprintf(text, sizeof text, "FAIL %d/%d: %s", g_failed, g_total, g_failed_names);
    }
    kui_element_set_text_content(result, text, 0);
    snprintf(number, sizeof number, "%d", g_total);
    kui_element_set_attribute(result, "data-total", 0, number, 0);
    snprintf(number, sizeof number, "%d", g_failed);
    kui_element_set_attribute(result, "data-failed", 0, number, 0);
    kui_element_set_attribute(result, "data-known", 0, "0", 0);
    kui_element_class_list_add(result, g_failed == 0 ? "pass" : "fail", 0);
    kui_element_release(result);
}

/* ---- GL functions: all fetched through kui_glcanvas_get_proc_address, typed here (no GL header needed) --------- */

#ifdef _WIN32
#define KGL __stdcall
#else
#define KGL
#endif

#define GL_COLOR_BUFFER_BIT 0x4000u
#define GL_TRIANGLES 0x0004u
#define GL_FLOAT 0x1406u
#define GL_ARRAY_BUFFER 0x8892u
#define GL_STATIC_DRAW 0x88E4u
#define GL_VERTEX_SHADER 0x8B31u
#define GL_FRAGMENT_SHADER 0x8B30u
#define GL_COMPILE_STATUS 0x8B81u
#define GL_LINK_STATUS 0x8B82u
#define GL_FRAMEBUFFER_BINDING 0x8CA6u
#define GL_VIEWPORT 0x0BA2u

#define KUI_GL_FUNCTIONS(X)                                                                                  \
    X(Viewport, "glViewport", void, (int, int, int, int))                                                    \
    X(ClearColor, "glClearColor", void, (float, float, float, float))                                        \
    X(Clear, "glClear", void, (unsigned))                                                                    \
    X(DrawArrays, "glDrawArrays", void, (unsigned, int, int))                                                \
    X(GetError, "glGetError", unsigned, (void))                                                              \
    X(GetIntegerv, "glGetIntegerv", void, (unsigned, int*))                                                  \
    X(CreateShader, "glCreateShader", unsigned, (unsigned))                                                  \
    X(ShaderSource, "glShaderSource", void, (unsigned, int, const char* const*, const int*))                 \
    X(CompileShader, "glCompileShader", void, (unsigned))                                                    \
    X(GetShaderiv, "glGetShaderiv", void, (unsigned, unsigned, int*))                                        \
    X(GetShaderInfoLog, "glGetShaderInfoLog", void, (unsigned, int, int*, char*))                            \
    X(CreateProgram, "glCreateProgram", unsigned, (void))                                                    \
    X(AttachShader, "glAttachShader", void, (unsigned, unsigned))                                            \
    X(BindAttribLocation, "glBindAttribLocation", void, (unsigned, unsigned, const char*))                   \
    X(LinkProgram, "glLinkProgram", void, (unsigned))                                                        \
    X(GetProgramiv, "glGetProgramiv", void, (unsigned, unsigned, int*))                                      \
    X(GetProgramInfoLog, "glGetProgramInfoLog", void, (unsigned, int, int*, char*))                          \
    X(UseProgram, "glUseProgram", void, (unsigned))                                                          \
    X(GetUniformLocation, "glGetUniformLocation", int, (unsigned, const char*))                              \
    X(Uniform1f, "glUniform1f", void, (int, float))                                                          \
    X(Uniform2f, "glUniform2f", void, (int, float, float))                                                   \
    X(GenBuffers, "glGenBuffers", void, (int, unsigned*))                                                    \
    X(BindBuffer, "glBindBuffer", void, (unsigned, unsigned))                                                \
    X(BufferData, "glBufferData", void, (unsigned, ptrdiff_t, const void*, unsigned))                        \
    X(EnableVertexAttribArray, "glEnableVertexAttribArray", void, (unsigned))                                \
    X(DisableVertexAttribArray, "glDisableVertexAttribArray", void, (unsigned))                              \
    X(VertexAttribPointer, "glVertexAttribPointer", void, (unsigned, int, unsigned, unsigned char, int, const void*)) \
    X(DeleteShader, "glDeleteShader", void, (unsigned))                                                      \
    X(DeleteProgram, "glDeleteProgram", void, (unsigned))                                                    \
    X(DeleteBuffers, "glDeleteBuffers", void, (int, const unsigned*))

static struct {
#define KUI_GL_MEMBER(name, symbol, ret, args) ret(KGL* name) args;
    KUI_GL_FUNCTIONS(KUI_GL_MEMBER)
#undef KUI_GL_MEMBER
} g_f;

static int g_functions;
static int g_functions_missing;

/* Fetches every function; returns how many could not be found. */
static int load_functions(void) {
    void* address;
    g_functions = 0;
    g_functions_missing = 0;
#define KUI_GL_LOAD(name, symbol, ret, args)                                         \
    {                                                                                \
        ++g_functions;                                                               \
        address = NULL;                                                              \
        if (kui_glcanvas_get_proc_address(g_gl, symbol, &address) != KUI_OK || !address) { \
            ++g_functions_missing;                                                   \
            address = NULL;                                                          \
        }                                                                            \
        *(void**)&g_f.name = address;                                                \
    }
    KUI_GL_FUNCTIONS(KUI_GL_LOAD)
#undef KUI_GL_LOAD
    return g_functions_missing;
}

/* ---- Shaders: GLSL 1.30 with the attribute / varying spelling ------------------------------------------------- */

static const char* const k_vertex_shader =
    "#version 130\n"
    "attribute vec2 aPos;\n"
    "attribute vec3 aColor;\n"
    "uniform float uAngle;\n"
    "uniform vec2 uScale;\n"
    "varying vec3 vColor;\n"
    "void main() {\n"
    "  float c = cos(uAngle);\n"
    "  float s = sin(uAngle);\n"
    "  vec2 p = vec2(c * aPos.x - s * aPos.y, s * aPos.x + c * aPos.y);\n"
    "  gl_Position = vec4(p * uScale, 0.0, 1.0);\n"
    "  vColor = aColor;\n"
    "}\n";

static const char* const k_fragment_shader =
    "#version 130\n"
    "varying vec3 vColor;\n"
    "void main() {\n"
    "  gl_FragColor = vec4(vColor, 1.0);\n"
    "}\n";

/* ---- The triangle's geometry and colours (the expected pixels are worked out from these) --------------------- */

/* Model-space vertices (x right, y up, -1..1): A on top, B bottom-left, C bottom-right. */
static const double k_model[3][2] = {{0.0, 0.8}, {-0.7, -0.6}, {0.7, -0.6}};

typedef struct {
    int r, g, b;
} Rgb;
/* Two vertex-colour themes: rgb (red / green / blue) and warm (amber / rose / violet). */
static const Rgb k_themes[2][3] = {{{239, 68, 68}, {34, 197, 94}, {59, 130, 246}}, {{245, 158, 11}, {225, 29, 72}, {139, 92, 246}}};
static const char* const k_theme_names[2] = {"rgb", "warm"};
/* Two backgrounds: slate (#0f172a) and indigo (#312e81). */
static const Rgb k_backgrounds[2] = {{15, 23, 42}, {49, 46, 129}};
static const char* const k_background_names[2] = {"slate", "indigo"};

static int g_angle;            /* degrees, 0..359 */
static int g_continuous;       /* continuous mode is on (the C ABI has no getter, so the host remembers) */
static int g_theme;
static int g_background;
static int g_draws;            /* draw callbacks so far */
static int g_lost, g_restored, g_resized;
static uint32_t g_event_w, g_event_h;
static int g_small;            /* the bitmap is halved */

/* What the first draw callback saw (checked once the callback has returned). */
static struct {
    int seen, framebuffer_bound, viewport_full, error_clear, begin_refused, origin_bottom_left;
    uint32_t generation, frame_w, frame_h;
} g_cb;

static void canvas_size(uint32_t* w, uint32_t* h) {
    *w = 0;
    *h = 0;
    kui_canvas_get_backing_size(g_canvas, w, h);
}

/* Vertex i on screen (image coordinates, y down) at the given angle. */
static void vertex_px(int i, double angle_deg, double w, double h, double* x, double* y) {
    const double a = angle_deg * PI / 180.0;
    const double c = cos(a), s = sin(a);
    const double rx = c * k_model[i][0] - s * k_model[i][1];
    const double ry = s * k_model[i][0] + c * k_model[i][1];
    const double nx = rx * (h / w); /* the shader's uScale: turning does not squash the shape */
    *x = (nx + 1.0) / 2.0 * w;
    *y = (1.0 - ry) / 2.0 * h;
}

typedef struct {
    const char* name;
    double weights[3];
    int inside;
    double corner_x, corner_y; /* outside the triangle: position as a fraction of the bitmap */
} Sample;

static const Sample k_samples[] = {
    {"near A", {0.85, 0.075, 0.075}, 1, 0, 0},     {"near B", {0.075, 0.85, 0.075}, 1, 0, 0},
    {"near C", {0.075, 0.075, 0.85}, 1, 0, 0},     {"centre", {1.0 / 3, 1.0 / 3, 1.0 / 3}, 1, 0, 0},
    {"top-left corner", {0, 0, 0}, 0, 0.03, 0.03}, {"bottom-right corner", {0, 0, 0}, 0, 0.97, 0.97},
};

static void sample_expected(const Sample* sample, double angle_deg, uint32_t w, uint32_t h, int theme, int background, int* px,
                            int* py, Rgb* want) {
    double x = 0, y = 0, r = 0, g = 0, b = 0;
    int i;
    if (!sample->inside) {
        *px = (int)(sample->corner_x * w);
        *py = (int)(sample->corner_y * h);
        *want = k_backgrounds[background];
        return;
    }
    for (i = 0; i < 3; ++i) {
        double vx = 0, vy = 0;
        vertex_px(i, angle_deg, w, h, &vx, &vy);
        x += sample->weights[i] * vx;
        y += sample->weights[i] * vy;
        r += sample->weights[i] * k_themes[theme][i].r;
        g += sample->weights[i] * k_themes[theme][i].g;
        b += sample->weights[i] * k_themes[theme][i].b;
    }
    *px = (int)x;
    *py = (int)y;
    want->r = (int)(r + 0.5);
    want->g = (int)(g + 0.5);
    want->b = (int)(b + 0.5);
}

/* Reads the canvas back and compares it with the expected colours at every sample point; mismatches go into detail. */
static int canvas_matches(double angle_deg, int theme, int background, char* detail, size_t capacity) {
    uint32_t w = 0, h = 0;
    uint8_t* rgba;
    size_t used = 0;
    int all = 1;
    size_t i;
    canvas_size(&w, &h);
    if (w == 0 || h == 0) {
        snprintf(detail, capacity, "empty bitmap");
        return 0;
    }
    rgba = (uint8_t*)malloc((size_t)w * h * 4);
    if (!rgba) return 0;
    /* RGBA8, straight alpha, top row first: the rows need no flip (the canvas is opaque, so premultiplied and straight agree). */
    if (kui_canvas_read_pixels(g_canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, rgba, (size_t)w * h * 4, 0, &w, &h) != KUI_OK) {
        free(rgba);
        snprintf(detail, capacity, "read_pixels failed");
        return 0;
    }
    detail[0] = '\0';
    for (i = 0; i < sizeof k_samples / sizeof k_samples[0]; ++i) {
        int px = 0, py = 0;
        Rgb want = {0, 0, 0};
        const uint8_t* got;
        int tolerance;
        int ok;
        sample_expected(&k_samples[i], angle_deg, w, h, theme, background, &px, &py, &want);
        got = &rgba[((size_t)py * w + (size_t)px) * 4];
        tolerance = k_samples[i].inside ? 12 : 3;
        ok = abs(got[0] - want.r) <= tolerance && abs(got[1] - want.g) <= tolerance && abs(got[2] - want.b) <= tolerance && got[3] == 255;
        if (!ok) {
            all = 0;
            if (used < capacity)
                used += (size_t)snprintf(detail + used, capacity - used, "%s @(%d,%d) want (%d,%d,%d) got (%d,%d,%d,%d); ",
                                         k_samples[i].name, px, py, want.r, want.g, want.b, got[0], got[1], got[2], got[3]);
        }
    }
    free(rgba);
    return all;
}

/* ---- GL objects and one frame ----------------------------------------------------------------------------- */

static unsigned g_program, g_vbo;
static int g_loc_angle = -1, g_loc_scale = -1;
static uint32_t g_objects_generation;
static int g_objects_ready;
static char g_build_log[600];

static unsigned compile_shader(unsigned type, const char* source) {
    int ok = 0;
    const unsigned shader = g_f.CreateShader(type);
    g_f.ShaderSource(shader, 1, &source, NULL);
    g_f.CompileShader(shader);
    g_f.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[400] = {0};
        size_t used = strlen(g_build_log);
        g_f.GetShaderInfoLog(shader, sizeof log, NULL, log);
        snprintf(g_build_log + used, sizeof g_build_log - used, "%s: %s ", type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        g_f.DeleteShader(shader);
        return 0;
    }
    return shader;
}

static int build_objects(uint32_t generation) {
    unsigned vs, fs, program;
    int linked = 0;
    g_build_log[0] = '\0';
    g_program = 0;
    g_vbo = 0;
    vs = compile_shader(GL_VERTEX_SHADER, k_vertex_shader);
    fs = compile_shader(GL_FRAGMENT_SHADER, k_fragment_shader);
    if (!vs || !fs) return 0;
    program = g_f.CreateProgram();
    g_f.AttachShader(program, vs);
    g_f.AttachShader(program, fs);
    g_f.BindAttribLocation(program, 0, "aPos");
    g_f.BindAttribLocation(program, 1, "aColor");
    g_f.LinkProgram(program);
    g_f.DeleteShader(vs);
    g_f.DeleteShader(fs);
    g_f.GetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[400] = {0};
        g_f.GetProgramInfoLog(program, sizeof log, NULL, log);
        snprintf(g_build_log, sizeof g_build_log, "link: %s", log);
        g_f.DeleteProgram(program);
        return 0;
    }
    g_program = program;
    g_loc_angle = g_f.GetUniformLocation(program, "uAngle");
    g_loc_scale = g_f.GetUniformLocation(program, "uScale");
    g_f.GenBuffers(1, &g_vbo);
    g_objects_generation = generation;
    g_objects_ready = g_loc_angle >= 0 && g_loc_scale >= 0 && g_vbo != 0;
    return g_objects_ready;
}

/* Draws one frame: clear to the background, turn the triangle g_angle degrees. Shared by the callback and begin / end. */
static void render(const KuiGLCanvasFrame* frame) {
    float vertices[15];
    const Rgb* bg = &k_backgrounds[g_background];
    int i;
    if (!g_objects_ready || g_objects_generation != frame->context_generation) build_objects(frame->context_generation);
    g_f.Viewport(0, 0, (int)frame->width, (int)frame->height);
    g_f.ClearColor(bg->r / 255.0f, bg->g / 255.0f, bg->b / 255.0f, 1.0f);
    g_f.Clear(GL_COLOR_BUFFER_BIT);
    if (!g_objects_ready) return;
    for (i = 0; i < 3; ++i) {
        vertices[i * 5 + 0] = (float)k_model[i][0];
        vertices[i * 5 + 1] = (float)k_model[i][1];
        vertices[i * 5 + 2] = k_themes[g_theme][i].r / 255.0f;
        vertices[i * 5 + 3] = k_themes[g_theme][i].g / 255.0f;
        vertices[i * 5 + 4] = k_themes[g_theme][i].b / 255.0f;
    }
    g_f.UseProgram(g_program);
    g_f.Uniform1f(g_loc_angle, (float)(g_angle * PI / 180.0));
    g_f.Uniform2f(g_loc_scale, (float)frame->height / (float)frame->width, 1.0f);
    g_f.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    g_f.BufferData(GL_ARRAY_BUFFER, sizeof vertices, vertices, GL_STATIC_DRAW);
    g_f.EnableVertexAttribArray(0);
    g_f.EnableVertexAttribArray(1);
    g_f.VertexAttribPointer(0, 2, GL_FLOAT, 0, 5 * sizeof(float), (const void*)(size_t)0);
    g_f.VertexAttribPointer(1, 3, GL_FLOAT, 0, 5 * sizeof(float), (const void*)(size_t)(2 * sizeof(float)));
    g_f.DrawArrays(GL_TRIANGLES, 0, 3);
    g_f.DisableVertexAttribArray(0);
    g_f.DisableVertexAttribArray(1);
    g_f.BindBuffer(GL_ARRAY_BUFFER, 0);
    g_f.UseProgram(0);
}

/* The draw callback: KUI calls it once per frame that was asked for, with the GL context current, the canvas framebuffer bound and
 * the state at its documented defaults. */
static void on_draw(KuiGLCanvas* gl, const KuiGLCanvasFrame* frame, void* user_data) {
    (void)user_data;
    ++g_draws;
    if (!g_cb.seen) {
        int bound = -1;
        int viewport[4] = {-1, -1, -1, -1};
        KuiGLCanvasFrame ignored;
        g_cb.seen = 1;
        g_f.GetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
        g_f.GetIntegerv(GL_VIEWPORT, viewport);
        g_cb.framebuffer_bound = bound == (int)frame->framebuffer;
        g_cb.viewport_full = viewport[0] == 0 && viewport[1] == 0 && viewport[2] == (int)frame->width && viewport[3] == (int)frame->height;
        g_cb.error_clear = g_f.GetError() == 0;
        memset(&ignored, 0, sizeof ignored);
        ignored.struct_size = sizeof ignored;
        g_cb.begin_refused = kui_glcanvas_begin(gl, &ignored) != KUI_OK; /* no begin inside the callback */
        g_cb.generation = frame->context_generation;
        g_cb.frame_w = frame->width;
        g_cb.frame_h = frame->height;
        g_cb.origin_bottom_left = frame->origin_bottom_left != 0;
    }
    if (g_continuous) g_angle = (g_angle + 2) % 360; /* only continuous frames turn; a single requested frame uses the angle the host set */
    render(frame);
}

/* Context events: a new size needs a redraw; a lost context takes every GL object with it, so rebuild after RESTORED. */
static void on_event(KuiGLCanvas* gl, KuiGLCanvasEvent event, uint32_t width, uint32_t height, void* user_data) {
    (void)user_data;
    switch (event) {
    case KUI_GLCANVAS_EVENT_LOST:
        ++g_lost;
        g_objects_ready = 0;
        break;
    case KUI_GLCANVAS_EVENT_RESTORED:
        ++g_restored;
        g_objects_ready = 0;
        kui_glcanvas_request_frame(gl);
        break;
    case KUI_GLCANVAS_EVENT_RESIZED:
        ++g_resized;
        g_event_w = width;
        g_event_h = height;
        kui_glcanvas_request_frame(gl);
        break;
    }
}

/* Draws one frame between begin and end, outside the callback. */
static int draw_explicit(void) {
    KuiGLCanvasFrame frame;
    memset(&frame, 0, sizeof frame);
    frame.struct_size = sizeof frame;
    if (kui_glcanvas_begin(g_gl, &frame) != KUI_OK) return 0;
    render(&frame);
    return kui_glcanvas_end(g_gl) == KUI_OK;
}

/* ---- The readouts ------------------------------------------------------------------------------------------- */

static void refresh_readout(void) {
    char text[160];
    uint32_t w = 0, h = 0;
    if (!g_gl) return;
    canvas_size(&w, &h);
    snprintf(text, sizeof text, "state=%s | angle=%d | theme=%s | bg=%s | size=%ux%u", g_continuous ? "running" : "paused", g_angle,
             k_theme_names[g_theme], k_background_names[g_background], (unsigned)w, (unsigned)h);
    kuex_set_text(g_doc, "gl-out", text);
    snprintf(text, sizeof text, "draws=%d", g_draws);
    kuex_set_text(g_doc, "gl-draws", text);
    snprintf(text, sizeof text, "events: lost=%d restored=%d resized=%d", g_lost, g_restored, g_resized);
    kuex_set_text(g_doc, "gl-events", text);
}

static void tick(void* user_data) {
    (void)user_data;
    refresh_readout();
}

/* ---- The checks ------------------------------------------------------------------------------------------------ */

static const char* const k_no_gl = "no native GL canvas on this platform / renderer";

static void skip_gl_checks(void) {
    static const char* const names[] = {"glcanvas.not_a_canvas", "glcanvas.locked", "glcanvas.info", "glcanvas.proc_address",
                                        "glcanvas.begin_end", "glcanvas.program", "glcanvas.draw_pixels", "glcanvas.request_frame",
                                        "glcanvas.frame_state", "glcanvas.continuous", "glcanvas.resize", "glcanvas.events"};
    size_t i;
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) skip(names[i], k_no_gl);
}

/* Unsupported: is_supported is 0, get fails with NOT_SUPPORTED, and the canvas stays free for 2D. */
static void check_unsupported(void) {
    KuiGLCanvasOptions options;
    KuiGLCanvas* gl = NULL;
    KuiCanvas2D* c2d = NULL;
    KuiStatus status;
    memset(&options, 0, sizeof options);
    options.struct_size = sizeof options;
    status = kui_glcanvas_get(g_canvas, &options, &gl);
    check("glcanvas.support", status == KUI_ERR_NOT_SUPPORTED && gl == NULL, "kui_glcanvas_get returned %d although is_supported is 0", (int)status);
    if (gl) kui_glcanvas_release(gl);
    status = kui_canvas2d_get(g_canvas, &c2d);
    check("glcanvas.unsupported_not_locked", status == KUI_OK && c2d != NULL,
          "a canvas that could not get a native GL context must stay free for 2D (status %d)", (int)status);
    if (c2d) kui_canvas2d_release(c2d);
    kuex_set_text(g_doc, "gl-status", "Native GL canvas: not supported on this platform or renderer - GL checks skipped");
    kuex_set_text(g_doc, "gl-info-out", "GL info: not available");
    skip_gl_checks();
    finish();
}

/* Creates the context, reads the info, loads the functions, registers the callbacks. Returns 1 when the rest can run. */
static int acquire(void) {
    KuiGLCanvasOptions options;
    KuiGLCanvasInfo info;
    KuiStatus status;
    KuiElement* body = NULL;
    KuiGLCanvas* none = NULL;
    KuiCanvas2D* c2d = NULL;
    void* unknown = NULL;
    int missing, unknown_ok, have_info;
    uint32_t expected_samples;
    char text[400];

    memset(&options, 0, sizeof options);
    options.struct_size = sizeof options;
    options.msaa_samples = 4;
    status = kui_glcanvas_get(g_canvas, &options, &g_gl);
    check("glcanvas.support", status == KUI_OK && g_gl != NULL, "is_supported is 1 but kui_glcanvas_get returned %d", (int)status);
    if (status != KUI_OK || !g_gl) {
        g_gl = NULL;
        return 0;
    }
    kuex_set_text(g_doc, "gl-status", "Native GL canvas: available");
    kuex_set_text(g_doc, "btn-run", "Resume"); /* continuous mode starts later, after the opening checks */

    /* a <body> is not a canvas */
    if (kui_document_body(g_doc, &body) == KUI_OK && body) {
        status = kui_glcanvas_get(body, NULL, &none);
        kui_element_release(body);
    }
    check("glcanvas.not_a_canvas", status == KUI_ERR_INVALID_ARG && none == NULL, "status %d", (int)status);
    if (none) kui_glcanvas_release(none);

    status = kui_canvas2d_get(g_canvas, &c2d);
    check("glcanvas.locked", status != KUI_OK && c2d == NULL, "a canvas with a native GL context must not hand out a 2D context (status %d)",
          (int)status);
    if (c2d) kui_canvas2d_release(c2d);

    memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    have_info = kui_glcanvas_get_info(g_gl, &info) == KUI_OK;
    if (have_info) {
        snprintf(text, sizeof text, "GL info: %s | %s | %s | maxTex=%u | samples=%u/%u", info.gl_version, info.gl_renderer, info.gl_vendor,
                 (unsigned)info.max_texture_size, (unsigned)info.samples, (unsigned)info.max_samples);
    } else {
        snprintf(text, sizeof text, "GL info: unavailable");
    }
    kuex_set_text(g_doc, "gl-info-out", text);
    expected_samples = info.max_samples >= 4 ? 4 : (info.max_samples >= 2 ? info.max_samples : 0);
    check("glcanvas.info",
          have_info && info.gl_version[0] != '\0' && info.gl_renderer[0] != '\0' && info.max_texture_size >= 1024 &&
              info.samples == expected_samples,
          "version %s maxTex %u samples %u want %u", info.gl_version, (unsigned)info.max_texture_size, (unsigned)info.samples,
          (unsigned)expected_samples);

    missing = load_functions();
    /* An unknown name: on Windows (WGL) it is always KUI_ERR_NOT_FOUND. On Linux (GLX) glXGetProcAddress may return a non-NULL
     * entry point for any name (kui_c.h section 21), so KUI_OK with an address is right there too. */
    status = kui_glcanvas_get_proc_address(g_gl, "glThisFunctionDoesNotExist", &unknown);
#ifdef _WIN32
    unknown_ok = status == KUI_ERR_NOT_FOUND && unknown == NULL;
#else
    unknown_ok = (status == KUI_ERR_NOT_FOUND && unknown == NULL) || (status == KUI_OK && unknown != NULL);
#endif
    check("glcanvas.proc_address", missing == 0 && unknown_ok, "%d of %d functions missing; unknown name handled=%d", missing,
          g_functions, unknown_ok);
    kui_glcanvas_set_draw_callback(g_gl, on_draw, NULL, NULL);
    kui_glcanvas_set_event_callback(g_gl, on_event, NULL, NULL);
    return missing == 0;
}

/* Phase A (at start, before the event loop): build the objects, draw angle 0 between begin and end, read back and check. */
static void phase_explicit(void) {
    KuiGLCanvasFrame frame, nested;
    uint32_t w = 0, h = 0;
    char detail[600];
    int end_alone, began;
    memset(&frame, 0, sizeof frame);
    frame.struct_size = sizeof frame;
    memset(&nested, 0, sizeof nested);
    nested.struct_size = sizeof nested;
    end_alone = kui_glcanvas_end(g_gl) != KUI_OK; /* end without begin */
    began = kui_glcanvas_begin(g_gl, &frame) == KUI_OK;
    if (began) {
        int bound = -1, nested_refused, state_ok, ended;
        nested_refused = kui_glcanvas_begin(g_gl, &nested) != KUI_OK;
        g_f.GetIntegerv(GL_FRAMEBUFFER_BINDING, &bound);
        canvas_size(&w, &h);
        state_ok = bound == (int)frame.framebuffer && frame.origin_bottom_left && frame.context_generation >= 1 && frame.width == w &&
                   frame.height == h;
        render(&frame);
        ended = kui_glcanvas_end(g_gl) == KUI_OK;
        check("glcanvas.begin_end", end_alone && nested_refused && state_ok && ended,
              "end alone refused=%d nested refused=%d state ok=%d ended=%d", end_alone, nested_refused, state_ok, ended);
    } else {
        check("glcanvas.begin_end", 0, "kui_glcanvas_begin refused outside the frame callback");
    }
    check("glcanvas.program", g_objects_ready, "%s", g_build_log[0] ? g_build_log : "program or buffer missing");
    canvas_matches(g_angle, g_theme, g_background, detail, sizeof detail);
    check("glcanvas.draw_pixels", detail[0] == '\0', "%s", detail);
}

/* Phase B: one frame through request_frame. Baseline: callbacks + 1, and the picture is turned 15 degrees. */
static int g_draws_before_step;
static int g_angle_before_step;

static void phase_step_start(void* user_data) {
    (void)user_data;
    g_draws_before_step = g_draws;
    g_angle_before_step = g_angle;
    g_angle = (g_angle + 15) % 360;
    kui_glcanvas_request_frame(g_gl);
}

static void phase_step_check(void* user_data) {
    char detail[600];
    int one_frame = g_draws == g_draws_before_step + 1;
    int matches;
    (void)user_data;
    matches = canvas_matches(g_angle, g_theme, g_background, detail, sizeof detail);
    check("glcanvas.request_frame", one_frame && matches && g_angle == (g_angle_before_step + 15) % 360,
          "callbacks %d (want 1) angle %d %s", g_draws - g_draws_before_step, g_angle, detail);
}

/* Phase C: continuous mode; the callbacks come one after another, and the state the first one saw is checked now. */
static int g_draws_at_continuous;

static void phase_continuous_start(void* user_data) {
    (void)user_data;
    g_draws_at_continuous = g_draws;
    g_continuous = 1;
    kui_glcanvas_set_continuous(g_gl, 1);
    kuex_set_text(g_doc, "btn-run", "Pause");
}

static void phase_continuous_check(void* user_data) {
    uint32_t w = 0, h = 0;
    const int frames = g_draws - g_draws_at_continuous;
    (void)user_data;
    canvas_size(&w, &h);
    check("glcanvas.continuous", g_continuous && frames >= 5, "callbacks in the window: %d", frames);
    check("glcanvas.frame_state",
          g_cb.seen && g_cb.framebuffer_bound && g_cb.viewport_full && g_cb.error_clear && g_cb.begin_refused && g_cb.generation >= 1 &&
              g_cb.frame_w == w && g_cb.frame_h == h && g_cb.origin_bottom_left,
          "seen=%d fb=%d viewport=%d error clear=%d begin refused=%d size %ux%u", g_cb.seen, g_cb.framebuffer_bound, g_cb.viewport_full,
          g_cb.error_clear, g_cb.begin_refused, (unsigned)g_cb.frame_w, (unsigned)g_cb.frame_h);
}

/* Phase D: change the bitmap size. Stop continuous mode, halve it (Resized event, new size, the redrawn picture is right), then restore. */
static int g_resized_before;

static void phase_resize_start(void* user_data) {
    (void)user_data;
    kui_glcanvas_set_continuous(g_gl, 0);
    g_continuous = 0;
    g_resized_before = g_resized;
    kui_canvas_set_backing_size(g_canvas, 160, 120);
    g_small = 1;
}

static void phase_resize_check(void* user_data) {
    char detail[600];
    uint32_t w = 0, h = 0;
    int event_ok, size_ok, matches;
    (void)user_data;
    canvas_size(&w, &h);
    event_ok = g_resized == g_resized_before + 1 && g_event_w == 160 && g_event_h == 120;
    size_ok = w == 160 && h == 120;
    matches = canvas_matches(g_angle, g_theme, g_background, detail, sizeof detail);
    check("glcanvas.resize", event_ok && size_ok && matches, "events +%d last %ux%u size %ux%u %s", g_resized - g_resized_before,
          (unsigned)g_event_w, (unsigned)g_event_h, (unsigned)w, (unsigned)h, detail);
    kui_canvas_set_backing_size(g_canvas, 320, 240);
    g_small = 0;
}

static void phase_resize_back_check(void* user_data) {
    char detail[600];
    uint32_t w = 0, h = 0;
    int matches, size_ok;
    (void)user_data;
    canvas_size(&w, &h);
    matches = canvas_matches(g_angle, g_theme, g_background, detail, sizeof detail);
    size_ok = w == 320 && h == 240;
    check("glcanvas.events", g_resized == g_resized_before + 2 && g_lost == 0 && g_restored == 0 && size_ok && matches,
          "resized %d lost %d restored %d %s", g_resized - g_resized_before, g_lost, g_restored, detail);
    g_continuous = 1;
    kui_glcanvas_set_continuous(g_gl, 1);
    kuex_set_text(g_doc, "btn-run", "Pause");
    refresh_readout();
    finish();
}

/* ---- Panel buttons ---------------------------------------------------------------------------------------------- */

static void on_run(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!g_gl) return;
    g_continuous = !g_continuous;
    kui_glcanvas_set_continuous(g_gl, g_continuous);
    kuex_set_text(g_doc, "btn-run", g_continuous ? "Pause" : "Resume");
    refresh_readout();
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!g_gl) return;
    g_angle = (g_angle + 15) % 360;
    kui_glcanvas_request_frame(g_gl);
    refresh_readout();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!g_gl) return;
    g_angle = 0;
    kui_glcanvas_request_frame(g_gl);
    refresh_readout();
}

static void on_color(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!g_gl) return;
    g_theme = (g_theme + 1) % 2;
    kui_glcanvas_request_frame(g_gl);
    refresh_readout();
}

static void on_background(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!g_gl) return;
    g_background = (g_background + 1) % 2;
    draw_explicit();
    refresh_readout();
}

static void on_size(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!g_gl) return;
    g_small = !g_small;
    kui_canvas_set_backing_size(g_canvas, g_small ? 160 : 320, g_small ? 120 : 240);
    refresh_readout();
}

/* The same theme toggle as every other tour: the two themes differ only in data-theme on the root element. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length);
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

static int ready(const KuiCExampleHost* host) {
    int failed = 0;
    int supported = 0;
    KuiTimerId id;
    g_window = host->window;
    g_doc = host->document;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    failed |= kuex_on(g_doc, "btn-run", "click", on_run, NULL);
    failed |= kuex_on(g_doc, "btn-step", "click", on_step, NULL);
    failed |= kuex_on(g_doc, "btn-reset", "click", on_reset, NULL);
    failed |= kuex_on(g_doc, "btn-color", "click", on_color, NULL);
    failed |= kuex_on(g_doc, "btn-bg", "click", on_background, NULL);
    failed |= kuex_on(g_doc, "btn-size", "click", on_size, NULL);

    g_canvas = kuex_by_id(g_doc, "cv-gl");
    if (!g_canvas) {
        check("glcanvas.page", 0, "#cv-gl missing");
        finish();
        return failed;
    }
    kui_glcanvas_is_supported(g_window, &supported);
    if (!supported) {
        check_unsupported();
        return failed;
    }
    if (!acquire()) {
        skip_gl_checks();
        finish();
        return failed;
    }
    phase_explicit();
    refresh_readout();
    kui_platform_set_interval(tick, NULL, 100, &id);
    /* After the event loop starts: one requested frame, then continuous mode, then the bitmap size; each is checked afterwards. */
    kui_platform_set_timeout(phase_step_start, NULL, 150, &id);
    kui_platform_set_timeout(phase_step_check, NULL, 450, &id);
    kui_platform_set_timeout(phase_continuous_start, NULL, 500, &id);
    kui_platform_set_timeout(phase_continuous_check, NULL, 1000, &id);
    kui_platform_set_timeout(phase_resize_start, NULL, 1050, &id);
    kui_platform_set_timeout(phase_resize_check, NULL, 1350, &id);
    kui_platform_set_timeout(phase_resize_back_check, NULL, 1650, &id);
    return failed;
}

static const KuiCExampleSpec k_example = {
    "kui_api_canvas_gl",
    "KUI API — Native GL canvas",
    1100, 780,
    0,
    "api_tours/canvas_gl/page.html",
    ready,
    NULL,
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
