/* api_tours/canvas2d (C version). Same page (examples/api_tours/canvas2d/page.html, shared by every language)
 * and the same checks as the C++ master (main.cpp next to that page). The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT)
 * come from the shared runtime (examples/c/runtime); this file is the whole example. */
/* API tour: the Canvas 2D calls (kui_canvas2d_*, kui_canvas_*). The page has nine <canvas> elements (200x100); the host draws into
 * them -- shapes and line styles, gradients, text and measure_text, pixel and file images (with a get / put image data round trip),
 * path objects handed over in one call versus call by call (the two halves must be byte-identical), state / compositing / shadow / clip,
 * a timer animation, the bitmap size, and the second part: a pattern tiled from an offscreen canvas, a filter, the canvas drawn onto
 * itself as an element source, a BMP decoded from memory, a path copied and added again -- then reads pixels back and checks them one
 * by one (the expected values are worked out from
 * the drawing calls, not compared against a second copy of the same output). #tour-result ends as "PASS n/n"; the case's pixel steps
 * check the screen as well; the buttons change what is drawn and redraw it. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS /* getenv / fopen for the image file the host writes */
#endif
#include "kui_c_example_dom.h"

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>

#define PI_F 3.14159265358979f

static KuiDocument* g_doc;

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
        if (strcmp(result, "ok") != 0) kui_element_class_list_add(row, "bad", 0);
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

/* ---- The nine canvases and what they draw now (the buttons change these) ----------------- */

enum { SHAPES, GRAD, TEXT, IMAGE, PATH, COMP, ANIM, SIZE, MORE, PANES };
static const char* const g_ids[PANES] = {"cv-shapes", "cv-grad", "cv-text", "cv-image", "cv-path",
                                         "cv-comp",   "cv-anim", "cv-size", "cv-more"};

static KuiElement* g_el[PANES];
static KuiCanvas2D* g_ctx[PANES];

static int g_fill_red = 1;     /* Shapes: colour of the first rectangle */
static int g_swap;             /* Gradients: the linear gradient's ends swapped */
static int g_align;            /* Text: textAlign of the aligned word (0 start / 1 center / 2 right) */
static int g_shift;            /* Images: rotates the 2x2 pixel image */
static int g_evenodd;          /* Paths: fill rule of the star */
static int g_op;               /* Compositing: composite operation of the blue square */
static int g_running = 1;      /* Animation: running or paused */
static int g_frames;           /* Animation: frames drawn so far */
static int g_frames_at_start;
static uint32_t g_size_w = 200; /* Backing size: bitmap width (the height is half of it) */
static int g_rep;              /* More: the pattern's repetition */
static int g_filter;           /* More: the filter of the right square */
static char g_more_filter[64]; /* More: the filter string read back while drawing (shown in the readout) */
static char g_image_path[512];
static unsigned char g_bmp[54 + 8 * 24]; /* the 8x8 teal BMP: written to a file (image_load_file) and decoded from memory */
static int g_bad_calls;        /* canvas calls that did not return KUI_OK (reported as one failed check) */

static const char* const g_aligns[] = {"start", "center", "right"};
static const char* const g_ops[] = {"source-over", "multiply", "lighter", "xor"};
static const KuiCanvasCompositeOp g_op_values[4] = {KUI_CANVAS_COMPOSITE_SOURCE_OVER, KUI_CANVAS_COMPOSITE_MULTIPLY,
                                                    KUI_CANVAS_COMPOSITE_LIGHTER, KUI_CANVAS_COMPOSITE_XOR};
static const char* const g_corner_names[4] = {"#ff0000", "#00ff00", "#0000ff", "#ffff00"};
static const uint8_t g_corners[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}};
static const char* const g_reps[4] = {"repeat", "repeat-x", "repeat-y", "no-repeat"};
static const KuiCanvasRepetition g_rep_values[4] = {KUI_CANVAS_REPEAT, KUI_CANVAS_REPEAT_X, KUI_CANVAS_REPEAT_Y,
                                                    KUI_CANVAS_NO_REPEAT};
static const char* const g_filters[3] = {"grayscale(1)", "invert(1)", "none"};

static void ok_call(KuiStatus status, const char* what) {
    if (status == KUI_OK) return;
    g_bad_calls++;
    fprintf(stderr, "canvas2d call failed: %s -> %d\n", what, (int)status);
}
#define OK(expr) ok_call((expr), #expr)

static void fill_style(KuiCanvas2D* c, const char* css) { OK(kui_canvas2d_set_fill_style_css(c, css, 0)); }
static void stroke_style(KuiCanvas2D* c, const char* css) { OK(kui_canvas2d_set_stroke_style_css(c, css, 0)); }

/* A pixel read back, and comparisons. */
typedef struct {
    int r, g, b, a;
} Px;

static Px px(KuiCanvas2D* c, int x, int y) {
    uint8_t data[4] = {0, 0, 0, 0};
    Px p;
    kui_canvas2d_get_image_data(c, x, y, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, data, sizeof data, 4);
    p.r = data[0];
    p.g = data[1];
    p.b = data[2];
    p.a = data[3];
    return p;
}

static int is(Px p, int r, int g, int b, int a, int tol) {
    return abs(p.r - r) <= tol && abs(p.g - g) <= tol && abs(p.b - b) <= tol && abs(p.a - a) <= tol;
}

static const char* text_of(Px p, char* buf) {
    snprintf(buf, 32, "(%d,%d,%d,%d)", p.r, p.g, p.b, p.a);
    return buf;
}

/* A block of the canvas as RGBA (tightly packed); the caller's buffer must hold w * h * 4 bytes. */
static int read_block(KuiCanvas2D* c, int x, int y, uint32_t w, uint32_t h, uint8_t* out) {
    return kui_canvas2d_get_image_data(c, x, y, w, h, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, out, (size_t)w * h * 4, 0) == KUI_OK;
}

static int matrix_is(KuiCanvas2D* c, float a, float b, float cc, float d, float e, float f) {
    KuiCanvasMatrix m;
    memset(&m, 0, sizeof m);
    if (kui_canvas2d_get_transform(c, &m) != KUI_OK) return 0;
    return fabsf(m.a - a) < 1e-3f && fabsf(m.b - b) < 1e-3f && fabsf(m.c - cc) < 1e-3f && fabsf(m.d - d) < 1e-3f &&
           fabsf(m.e - e) < 1e-3f && fabsf(m.f - f) < 1e-3f;
}

static KuiRect rect_of(float x, float y, float w, float h) {
    KuiRect r;
    r.x = x;
    r.y = y;
    r.width = w;
    r.height = h;
    return r;
}

/* ---- How each canvas is drawn ------------------------------------------------------------- */

static void draw_shapes(void) {
    KuiCanvas2D* c = g_ctx[SHAPES];
    const float dash[2] = {8, 4};
    const float radius[1] = {12};
    OK(kui_canvas2d_reset(c));
    OK(kui_canvas2d_set_fill_color(c, g_fill_red ? 0xef4444ffu : 0xf97316ffu));
    OK(kui_canvas2d_fill_rect(c, 8, 8, 40, 40));
    OK(kui_canvas2d_clear_rect(c, 20, 20, 16, 16));
    stroke_style(c, "#3b82f6");
    OK(kui_canvas2d_set_line_width(c, 6));
    OK(kui_canvas2d_stroke_rect(c, 62, 8, 40, 40));
    fill_style(c, "#22c55e");
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_round_rect(c, 116, 8, 40, 40, radius, 1));
    OK(kui_canvas2d_fill(c, KUI_CANVAS_FILL_NONZERO));
    fill_style(c, "#a855f7");
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_arc(c, 178, 28, 16, 0, 2 * PI_F, 0));
    OK(kui_canvas2d_fill(c, KUI_CANVAS_FILL_NONZERO));
    stroke_style(c, "#f59e0b");
    OK(kui_canvas2d_set_line_width(c, 4));
    OK(kui_canvas2d_stroke(c));
    /* dashed line: 8 on, 4 off, 3 wide */
    OK(kui_canvas2d_set_stroke_color(c, 0x0f172affu));
    OK(kui_canvas2d_set_line_width(c, 3));
    OK(kui_canvas2d_set_line_dash(c, dash, 2));
    OK(kui_canvas2d_set_line_dash_offset(c, 0));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 8, 64));
    OK(kui_canvas2d_line_to(c, 100, 64));
    OK(kui_canvas2d_stroke(c));
    OK(kui_canvas2d_set_line_dash(c, NULL, 0));
    /* round and butt caps */
    stroke_style(c, "#e11d48");
    OK(kui_canvas2d_set_line_width(c, 10));
    OK(kui_canvas2d_set_line_cap(c, KUI_CANVAS_LINE_CAP_ROUND));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 126, 64));
    OK(kui_canvas2d_line_to(c, 150, 64));
    OK(kui_canvas2d_stroke(c));
    stroke_style(c, "#0ea5e9");
    OK(kui_canvas2d_set_line_cap(c, KUI_CANVAS_LINE_CAP_BUTT));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 126, 84));
    OK(kui_canvas2d_line_to(c, 150, 84));
    OK(kui_canvas2d_stroke(c));
    /* bevel join */
    stroke_style(c, "#7c3aed");
    OK(kui_canvas2d_set_line_width(c, 6));
    OK(kui_canvas2d_set_line_join(c, KUI_CANVAS_LINE_JOIN_BEVEL));
    OK(kui_canvas2d_set_miter_limit(c, 2));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 165, 92));
    OK(kui_canvas2d_line_to(c, 180, 70));
    OK(kui_canvas2d_line_to(c, 195, 92));
    OK(kui_canvas2d_stroke(c));
}

static KuiCanvasGradient* gradient2(KuiCanvasGradient* g, uint32_t from, uint32_t to) {
    if (!g) return NULL;
    OK(kui_canvas_gradient_add_color_stop(g, 0, from));
    OK(kui_canvas_gradient_add_color_stop(g, 1, to));
    return g;
}

static void draw_gradients(void) {
    KuiCanvas2D* c = g_ctx[GRAD];
    KuiCanvasGradient* g = NULL;
    OK(kui_canvas2d_reset(c));
    OK(kui_canvas_gradient_create_linear(6, 0, 62, 0, &g));
    gradient2(g, g_swap ? 0x3b82f6ffu : 0xef4444ffu, g_swap ? 0xef4444ffu : 0x3b82f6ffu);
    OK(kui_canvas2d_set_fill_gradient(c, g));
    OK(kui_canvas_gradient_release(g)); /* the context keeps its own reference */
    OK(kui_canvas2d_fill_rect(c, 6, 10, 56, 80));
    OK(kui_canvas_gradient_create_radial(100, 50, 4, 100, 50, 36, &g));
    gradient2(g, 0xfde047ffu, 0x7c3aedffu);
    OK(kui_canvas2d_set_fill_gradient(c, g));
    OK(kui_canvas_gradient_release(g));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_arc(c, 100, 50, 36, 0, 2 * PI_F, 0));
    OK(kui_canvas2d_fill(c, KUI_CANVAS_FILL_NONZERO));
    OK(kui_canvas_gradient_create_conic(0, 169, 50, &g));
    OK(kui_canvas_gradient_add_color_stop(g, 0, 0xef4444ffu));
    OK(kui_canvas_gradient_add_color_stop(g, 0.25f, 0xeab308ffu));
    OK(kui_canvas_gradient_add_color_stop(g, 0.5f, 0x22c55effu));
    OK(kui_canvas_gradient_add_color_stop(g, 0.75f, 0x3b82f6ffu));
    OK(kui_canvas_gradient_add_color_stop(g, 1, 0xef4444ffu));
    OK(kui_canvas2d_set_fill_gradient(c, g));
    OK(kui_canvas_gradient_release(g));
    OK(kui_canvas2d_fill_rect(c, 140, 10, 58, 80));
    OK(kui_canvas_gradient_create_linear(0, 0, 200, 0, &g));
    gradient2(g, 0x0ea5e9ffu, 0xa855f7ffu);
    OK(kui_canvas2d_set_stroke_gradient(c, g));
    OK(kui_canvas_gradient_release(g));
    OK(kui_canvas2d_set_line_width(c, 4));
    OK(kui_canvas2d_stroke_rect(c, 2, 2, 196, 96));
}

static float text_width(KuiCanvas2D* c, const char* text) {
    KuiCanvasTextMetrics m;
    memset(&m, 0, sizeof m);
    m.struct_size = sizeof m;
    OK(kui_canvas2d_measure_text(c, text, 0, &m));
    return m.width;
}

/* The bar under the aligned word is as wide as measure_text says; its position follows textAlign
 * (start: from the anchor, center: centred on it, right: ending at it). */
static void draw_text(void) {
    KuiCanvas2D* c = g_ctx[TEXT];
    float width;
    float left;
    OK(kui_canvas2d_reset(c));
    fill_style(c, "#0f172a");
    OK(kui_canvas2d_set_font(c, "bold 18px sans-serif", 0));
    OK(kui_canvas2d_fill_text(c, "KUI canvas", 0, 8, 24, 0));
    OK(kui_canvas2d_set_font(c, "20px sans-serif", 0));
    stroke_style(c, "#2563eb");
    OK(kui_canvas2d_set_line_width(c, 1));
    OK(kui_canvas2d_stroke_text(c, "outline", 0, 8, 50, 0));
    OK(kui_canvas2d_set_font(c, "16px sans-serif", 0));
    OK(kui_canvas2d_set_text_align(c, g_align == 0 ? KUI_CANVAS_TEXT_ALIGN_START
                                      : g_align == 1 ? KUI_CANVAS_TEXT_ALIGN_CENTER
                                                     : KUI_CANVAS_TEXT_ALIGN_RIGHT));
    OK(kui_canvas2d_fill_text(c, "Align", 0, 100, 76, 0));
    width = text_width(c, "Align");
    left = g_align == 0 ? 100.0f : g_align == 1 ? 100.0f - width / 2 : 100.0f - width;
    fill_style(c, "#f97316");
    OK(kui_canvas2d_fill_rect(c, left, 82, width, 3));
    OK(kui_canvas2d_set_text_align(c, KUI_CANVAS_TEXT_ALIGN_START));
    OK(kui_canvas2d_set_text_baseline(c, KUI_CANVAS_TEXT_BASELINE_MIDDLE));
    fill_style(c, "#0f172a");
    OK(kui_canvas2d_set_font(c, "14px sans-serif", 0));
    OK(kui_canvas2d_fill_text(c, "compressed sample text goes here", 0, 8, 94, 90));
}

static void draw_images(void) {
    KuiCanvas2D* c = g_ctx[IMAGE];
    static uint8_t copy[60 * 60 * 4];
    uint8_t pixels[16];
    KuiCanvasImage* image = NULL;
    KuiRect dst;
    KuiRect src;
    int index;
    OK(kui_canvas2d_reset(c));
    OK(kui_canvas2d_set_image_smoothing(c, 0));
    for (index = 0; index < 4; ++index) memcpy(pixels + index * 4, g_corners[(index + g_shift) % 4], 4);
    OK(kui_canvas_image_create_rgba(pixels, 2, 2, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image));
    dst = rect_of(6, 6, 60, 60);
    OK(kui_canvas2d_draw_image(c, image, NULL, &dst));
    OK(kui_canvas_image_release(image));
    OK(kui_canvas2d_set_image_smoothing(c, 1));
    image = NULL;
    if (kui_canvas_image_load_file(c, g_image_path, 0, &image) == KUI_OK) {
        dst = rect_of(72, 6, 60, 60);
        OK(kui_canvas2d_draw_image(c, image, NULL, &dst));
        src = rect_of(0, 0, 4, 4);
        dst = rect_of(72, 70, 24, 24);
        OK(kui_canvas2d_draw_image(c, image, &src, &dst));
        OK(kui_canvas_image_release(image));
    } else {
        g_bad_calls++;
    }
    /* read the pixel image back and write it on the right (get / put image data round trip) */
    if (read_block(c, 6, 6, 60, 60, copy)) {
        OK(kui_canvas2d_put_image_data(c, copy, 60, 60, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 138, 6, NULL));
    } else {
        g_bad_calls++;
    }
}

/* The five-pointed star {5/2}: vertices at -90 + 144 k degrees. */
static void star_points(float cx, float cy, float radius, float out[5][2]) {
    int k;
    for (k = 0; k < 5; ++k) {
        float angle = (-90.0f + 144.0f * (float)k) * PI_F / 180.0f;
        out[k][0] = cx + radius * cosf(angle);
        out[k][1] = cy + radius * sinf(angle);
    }
}

/* The star as a verb stream (move, 4 lines, close) for the batch calls. */
static void star_stream(float cx, float cy, float radius, uint8_t verbs[6], float points[10]) {
    float p[5][2];
    int k;
    star_points(cx, cy, radius, p);
    verbs[0] = KUI_CANVAS_PATH_MOVE_TO;
    for (k = 1; k < 5; ++k) verbs[k] = KUI_CANVAS_PATH_LINE_TO;
    verbs[5] = KUI_CANVAS_PATH_CLOSE;
    for (k = 0; k < 5; ++k) {
        points[k * 2] = p[k][0];
        points[k * 2 + 1] = p[k][1];
    }
}

/* The small decorations drawn with thin strokes under and beside the star: 10 verbs, 45 numbers. */
static const uint8_t g_decor_verbs[10] = {KUI_CANVAS_PATH_MOVE_TO,    KUI_CANVAS_PATH_QUAD_TO,  KUI_CANVAS_PATH_CUBIC_TO,
                                          KUI_CANVAS_PATH_ARC_TO,     KUI_CANVAS_PATH_ELLIPSE,  KUI_CANVAS_PATH_RECT,
                                          KUI_CANVAS_PATH_ROUND_RECT, KUI_CANVAS_PATH_MOVE_TO,  KUI_CANVAS_PATH_ARC,
                                          KUI_CANVAS_PATH_CLOSE};
static const float g_decor_points[45] = {4, 92, 16, 82, 28, 92, 34, 100, 44, 84, 50, 92, 58, 92, 58, 98, 4,
                                         70, 92, 7, 4, 0.3f, 0, 6.2831855f, 0, 82, 86, 6, 6, 90, 84, 8, 12, 3, 3, 3, 3,
                                         90, 66, 90, 66, 4, 0, 6.2831855f, 0};

/* Left half: path objects (verbs handed over in one call). Right half: the same shapes one call at a time. */
static void draw_paths(void) {
    KuiCanvas2D* c = g_ctx[PATH];
    float p[5][2];
    uint8_t star_verbs[6];
    float star_pts[10];
    KuiCanvasPath* star = NULL;
    KuiCanvasPath* decor = NULL;
    KuiCanvasPath* triangle = NULL;
    const KuiCanvasFillRule rule = g_evenodd ? KUI_CANVAS_FILL_EVENODD : KUI_CANVAS_FILL_NONZERO;
    int k;
    OK(kui_canvas2d_reset(c));
    star_points(50, 45, 38, p);
    star_stream(50, 45, 38, star_verbs, star_pts);
    OK(kui_canvas_path_create(&star));
    OK(kui_canvas_path_append(star, star_verbs, 6, star_pts, 10));
    OK(kui_canvas_path_create(&decor));
    OK(kui_canvas_path_append(decor, g_decor_verbs, 10, g_decor_points, 45));
    OK(kui_canvas_path_create(&triangle));
    OK(kui_canvas_path_add_svg(triangle, "M 4 4 L 24 4 L 4 24 Z", 0));

    fill_style(c, "#6366f1");
    OK(kui_canvas2d_fill_path(c, star, rule));
    stroke_style(c, "#0f766e");
    OK(kui_canvas2d_set_line_width(c, 1.5f));
    OK(kui_canvas2d_stroke_path(c, decor));
    fill_style(c, "#16a34a");
    OK(kui_canvas2d_fill_path(c, triangle, KUI_CANVAS_FILL_NONZERO));
    OK(kui_canvas_path_release(star));
    OK(kui_canvas_path_release(decor));
    OK(kui_canvas_path_release(triangle));

    OK(kui_canvas2d_save(c));
    OK(kui_canvas2d_translate(c, 100, 0));
    fill_style(c, "#6366f1");
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, p[0][0], p[0][1]));
    for (k = 1; k < 5; ++k) OK(kui_canvas2d_line_to(c, p[k][0], p[k][1]));
    OK(kui_canvas2d_close_path(c));
    OK(kui_canvas2d_fill(c, rule));
    stroke_style(c, "#0f766e");
    OK(kui_canvas2d_set_line_width(c, 1.5f));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 4, 92));
    OK(kui_canvas2d_quadratic_curve_to(c, 16, 82, 28, 92));
    OK(kui_canvas2d_bezier_curve_to(c, 34, 100, 44, 84, 50, 92));
    OK(kui_canvas2d_arc_to(c, 58, 92, 58, 98, 4));
    OK(kui_canvas2d_ellipse(c, 70, 92, 7, 4, 0.3f, 0, 2 * PI_F, 0));
    OK(kui_canvas2d_rect(c, 82, 86, 6, 6));
    {
        const float corner[1] = {3};
        OK(kui_canvas2d_round_rect(c, 90, 84, 8, 12, corner, 1));
    }
    OK(kui_canvas2d_move_to(c, 90, 66));
    OK(kui_canvas2d_arc(c, 90, 66, 4, 0, 2 * PI_F, 0));
    OK(kui_canvas2d_close_path(c));
    OK(kui_canvas2d_stroke(c));
    fill_style(c, "#16a34a");
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 4, 4));
    OK(kui_canvas2d_line_to(c, 24, 4));
    OK(kui_canvas2d_line_to(c, 4, 24));
    OK(kui_canvas2d_close_path(c));
    OK(kui_canvas2d_fill(c, KUI_CANVAS_FILL_NONZERO));
    OK(kui_canvas2d_restore(c));
}

static void draw_composite(void) {
    KuiCanvas2D* c = g_ctx[COMP];
    KuiCanvasMatrix m;
    KuiCanvasPath* circle = NULL;
    const uint8_t circle_verb[1] = {KUI_CANVAS_PATH_ARC};
    const float circle_points[6] = {30, 84, 13, 0, 6.2831855f, 0};
    OK(kui_canvas2d_reset(c));
    fill_style(c, "#ff0000");
    OK(kui_canvas2d_fill_rect(c, 6, 10, 40, 40));
    OK(kui_canvas2d_set_composite_op(c, g_op_values[g_op]));
    fill_style(c, "#0000ff");
    OK(kui_canvas2d_fill_rect(c, 26, 30, 40, 40));
    OK(kui_canvas2d_set_composite_op(c, KUI_CANVAS_COMPOSITE_SOURCE_OVER));
    /* half transparent */
    OK(kui_canvas2d_set_global_alpha(c, 0.5f));
    fill_style(c, "#00ff00");
    OK(kui_canvas2d_fill_rect(c, 78, 10, 36, 36));
    OK(kui_canvas2d_set_global_alpha(c, 1));
    /* drop shadow */
    OK(kui_canvas2d_set_shadow(c, 0, 8, 8, 0x000000ffu));
    fill_style(c, "#1e3a8a");
    OK(kui_canvas2d_fill_rect(c, 128, 10, 30, 30));
    OK(kui_canvas2d_set_shadow(c, 0, 0, 0, 0x00000000u));
    /* translate / rotate / scale */
    OK(kui_canvas2d_save(c));
    OK(kui_canvas2d_translate(c, 170, 76));
    OK(kui_canvas2d_rotate(c, PI_F / 4));
    OK(kui_canvas2d_scale(c, 1.5f, 1));
    fill_style(c, "#f97316");
    OK(kui_canvas2d_fill_rect(c, -10, -10, 20, 20));
    OK(kui_canvas2d_restore(c));
    /* set_transform then transform: net translation (102, 70) */
    OK(kui_canvas2d_save(c));
    m.a = 1; m.b = 0; m.c = 0; m.d = 1; m.e = 96; m.f = 70;
    OK(kui_canvas2d_set_transform(c, &m));
    m.e = 6; m.f = 0;
    OK(kui_canvas2d_transform(c, &m));
    fill_style(c, "#a855f7");
    OK(kui_canvas2d_fill_rect(c, 0, 0, 16, 16));
    OK(kui_canvas2d_reset_transform(c));
    OK(kui_canvas2d_restore(c));
    /* circular clip from a path object */
    OK(kui_canvas_path_create(&circle));
    OK(kui_canvas_path_append(circle, circle_verb, 1, circle_points, 6));
    OK(kui_canvas2d_save(c));
    OK(kui_canvas2d_clip_path(c, circle, KUI_CANVAS_FILL_NONZERO));
    fill_style(c, "#14b8a6");
    OK(kui_canvas2d_fill_rect(c, 0, 60, 70, 40));
    OK(kui_canvas2d_restore(c));
    OK(kui_canvas_path_release(circle));
}

/* One animation frame: the ball moves along x (12..188), the baseline stays at y = 80. */
static float ball_x(int frame) {
    int phase = (frame * 5) % 352;
    return 12.0f + (float)(phase < 176 ? phase : 352 - phase);
}

static void draw_anim(void) {
    KuiCanvas2D* c = g_ctx[ANIM];
    OK(kui_canvas2d_clear_rect(c, 0, 0, 200, 100));
    stroke_style(c, "#94a3b8");
    OK(kui_canvas2d_set_line_width(c, 2));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 0, 80));
    OK(kui_canvas2d_line_to(c, 200, 80));
    OK(kui_canvas2d_stroke(c));
    fill_style(c, "#ef4444");
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_arc(c, ball_x(g_frames), 50, 10, 0, 2 * PI_F, 0));
    OK(kui_canvas2d_fill(c, KUI_CANVAS_FILL_NONZERO));
}

static void draw_size(void) {
    KuiCanvas2D* c = g_ctx[SIZE];
    uint32_t bw = 0, bh = 0;
    float w, h, s;
    kui_canvas_get_backing_size(g_el[SIZE], &bw, &bh);
    w = (float)bw;
    h = (float)bh;
    s = w / 200.0f;
    OK(kui_canvas2d_reset(c));
    fill_style(c, "#e2e8f0");
    OK(kui_canvas2d_fill_rect(c, 0, 0, w, h));
    fill_style(c, "#d946ef");
    OK(kui_canvas2d_fill_rect(c, 0, 0, 20 * s, 20 * s));
    stroke_style(c, "#0ea5e9");
    OK(kui_canvas2d_set_line_width(c, 4 * s));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 0, h / 2));
    OK(kui_canvas2d_line_to(c, w, h / 2));
    OK(kui_canvas2d_move_to(c, w / 2, 0));
    OK(kui_canvas2d_line_to(c, w / 2, h));
    OK(kui_canvas2d_stroke(c));
}

/* The second part: on the left a pattern tiled from an 8x8 tile drawn on an offscreen canvas (a fill and a thick stroked
 * line); in the middle two squares of one colour, the right one through a filter; at the top right this canvas's own top-left
 * corner at twice the size (an element source, drawn onto itself) and a BMP decoded from memory; at the bottom two triangles
 * from one path copied and added again with a translation. */
static const uint8_t g_tri_verbs[4] = {KUI_CANVAS_PATH_MOVE_TO, KUI_CANVAS_PATH_LINE_TO, KUI_CANVAS_PATH_LINE_TO,
                                       KUI_CANVAS_PATH_CLOSE};
static const float g_tri_points[6] = {80, 90, 100, 50, 120, 90};
static const KuiCanvasMatrix g_shift56 = {1, 0, 0, 1, 56, 0};

static void draw_more(void) {
    KuiCanvas2D* c = g_ctx[MORE];
    KuiCanvas2D* offscreen = NULL;
    KuiCanvasImage* tile = NULL;
    KuiCanvasImage* decoded = NULL;
    KuiCanvasPattern* pattern = NULL;
    KuiCanvasPath* tri = NULL;
    KuiCanvasPath* pair = NULL;
    size_t length = 0;
    KuiRect src = rect_of(4, 4, 16, 16), zoom = rect_of(140, 4, 32, 32), where = rect_of(176, 4, 20, 20);
    OK(kui_canvas2d_reset(c));
    /* the tile: sky top-left 4x4, amber bottom-right 4x4, the rest transparent */
    OK(kui_canvas_offscreen_create(8, 8, &offscreen));
    if (offscreen) {
        OK(kui_canvas2d_set_fill_color(offscreen, 0x0ea5e9ffu));
        OK(kui_canvas2d_fill_rect(offscreen, 0, 0, 4, 4));
        OK(kui_canvas2d_set_fill_color(offscreen, 0xf59e0bffu));
        OK(kui_canvas2d_fill_rect(offscreen, 4, 4, 4, 4));
        OK(kui_canvas_offscreen_to_image(offscreen, &tile));
        OK(kui_canvas2d_release(offscreen)); /* destroys the offscreen canvas; the image keeps its pixels */
    }
    if (tile) {
        OK(kui_canvas_pattern_create(tile, g_rep_values[g_rep], &pattern));
        if (pattern) {
            OK(kui_canvas2d_set_fill_pattern(c, pattern));
            OK(kui_canvas_pattern_release(pattern)); /* the context keeps its own reference */
            pattern = NULL;
        }
        OK(kui_canvas2d_fill_rect(c, 4, 4, 60, 60));
        OK(kui_canvas_pattern_create(tile, KUI_CANVAS_REPEAT, &pattern));
        if (pattern) {
            OK(kui_canvas2d_set_stroke_pattern(c, pattern));
            OK(kui_canvas_pattern_release(pattern));
        }
        OK(kui_canvas_image_release(tile));
    }
    OK(kui_canvas2d_set_line_width(c, 8));
    OK(kui_canvas2d_begin_path(c));
    OK(kui_canvas2d_move_to(c, 4, 82));
    OK(kui_canvas2d_line_to(c, 64, 82));
    OK(kui_canvas2d_stroke(c));
    /* the filter: the same colour without and with it */
    OK(kui_canvas2d_set_fill_color(c, 0xe11d48ffu));
    OK(kui_canvas2d_fill_rect(c, 72, 4, 28, 28));
    OK(kui_canvas2d_set_filter_css(c, g_filters[g_filter], 0));
    OK(kui_canvas2d_fill_rect(c, 104, 4, 28, 28));
    g_more_filter[0] = '\0';
    OK(kui_canvas2d_get_state_string(c, KUI_CANVAS_STATE_FILTER, g_more_filter, sizeof g_more_filter, &length));
    OK(kui_canvas2d_set_filter_css(c, "none", 0));
    /* an element source: this canvas's own (4, 4, 16, 16) at twice the size, not smoothed (a pixel becomes 2x2) */
    OK(kui_canvas2d_set_image_smoothing(c, 0));
    OK(kui_canvas2d_draw_element(c, g_el[MORE], &src, &zoom));
    OK(kui_canvas2d_set_image_smoothing(c, 1));
    /* an encoded image decoded from memory */
    OK(kui_canvas_image_create_encoded(g_bmp, sizeof g_bmp, &decoded));
    if (decoded) {
        OK(kui_canvas2d_draw_image(c, decoded, NULL, &where));
        kui_canvas_image_release(decoded);
    }
    /* a path copied, and the original added to the copy moved 56 to the right */
    OK(kui_canvas_path_create(&tri));
    if (tri) {
        OK(kui_canvas_path_append(tri, g_tri_verbs, 4, g_tri_points, 6));
        OK(kui_canvas_path_clone(tri, &pair));
        if (pair) {
            OK(kui_canvas_path_add_path(pair, tri, &g_shift56));
            OK(kui_canvas2d_set_fill_color(c, 0x6366f1ffu));
            OK(kui_canvas2d_fill_path(c, pair, KUI_CANVAS_FILL_NONZERO));
            kui_canvas_path_release(pair);
        }
        kui_canvas_path_release(tri);
    }
}

static void set_more_text(void) {
    char text[128];
    snprintf(text, sizeof text, "repetition=%s | filter=%s", g_reps[g_rep], g_more_filter);
    kuex_set_text(g_doc, "more-out", text);
}

/* ---- Self-check ---------------------------------------------------------------------------- */

typedef struct {
    int min_x, max_x, min_y, max_y, count;
} Ink;

static uint8_t g_scan[200 * 100 * 4];

/* Bounding box of the pixels whose alpha is clearly not 0 (max is the last inked pixel, so the right edge is max + 1). */
static Ink ink_of(KuiCanvas2D* c) {
    Ink ink = {100000, -1, 100000, -1, 0};
    int x, y;
    read_block(c, 0, 0, 200, 100, g_scan);
    for (y = 0; y < 100; ++y) {
        for (x = 0; x < 200; ++x) {
            if (g_scan[((size_t)y * 200 + x) * 4 + 3] <= 64) continue;
            ink.count++;
            if (x < ink.min_x) ink.min_x = x;
            if (x > ink.max_x) ink.max_x = x;
            if (y < ink.min_y) ink.min_y = y;
            if (y > ink.max_y) ink.max_y = y;
        }
    }
    return ink;
}

static void check_context(void) {
    int all = 1;
    int same = 0;
    int pane;
    KuiCanvas2D* again = NULL;
    KuiElement* not_canvas;
    KuiCanvas2D* none = NULL;
    KuiStatus status = KUI_OK;
    for (pane = 0; pane < PANES; ++pane) all = all && g_ctx[pane] != NULL;
    /* the same canvas always gives the same state: translate through the first handle, read back through a second one */
    if (all && kui_canvas2d_get(g_el[ANIM], &again) == KUI_OK && again) {
        kui_canvas2d_translate(g_ctx[ANIM], 3, 4);
        same = matrix_is(again, 1, 0, 0, 1, 3, 4);
        kui_canvas2d_reset_transform(g_ctx[ANIM]);
        kui_canvas2d_release(again);
    }
    check("canvas2d.context", all && same, "all %d, same state through a second handle %d", all, same);
    not_canvas = kuex_by_id(g_doc, "tour-result");
    if (not_canvas) {
        status = kui_canvas2d_get(not_canvas, &none);
        kui_element_release(not_canvas);
    }
    check("canvas2d.not_a_canvas", status == KUI_ERR_INVALID_ARG, "status %d", (int)status);
}

static void check_shapes(void) {
    KuiCanvas2D* c = g_ctx[SHAPES];
    Px red = px(c, 12, 12), hole = px(c, 28, 28), ring = px(c, 62, 28), inner = px(c, 82, 28);
    Px green = px(c, 136, 28), corner = px(c, 117, 9), disc = px(c, 178, 28), rim = px(c, 194, 28);
    Px on1 = px(c, 12, 64), gap = px(c, 17, 64), on2 = px(c, 24, 64);
    Px round_cap = px(c, 123, 64), butt_cap = px(c, 123, 84), butt_body = px(c, 138, 84);
    char b[8][32];
    check("canvas2d.rects",
          is(red, 239, 68, 68, 255, 3) && hole.a == 0 && is(ring, 59, 130, 246, 255, 3) && inner.a == 0 &&
              is(green, 34, 197, 94, 255, 3) && corner.a == 0 && is(disc, 168, 85, 247, 255, 3) &&
              is(rim, 245, 158, 11, 255, 3),
          "red %s hole %s ring %s inner %s green %s corner %s disc %s rim %s", text_of(red, b[0]), text_of(hole, b[1]),
          text_of(ring, b[2]), text_of(inner, b[3]), text_of(green, b[4]), text_of(corner, b[5]), text_of(disc, b[6]),
          text_of(rim, b[7]));
    check("canvas2d.line_styles",
          on1.a == 255 && gap.a == 0 && on2.a == 255 && round_cap.a == 255 && butt_cap.a == 0 && butt_body.a == 255,
          "dash %d/%d/%d caps %d/%d/%d", on1.a, gap.a, on2.a, round_cap.a, butt_cap.a, butt_body.a);
}

static void check_gradients(void) {
    KuiCanvas2D* c = g_ctx[GRAD];
    Px lin_left = px(c, 8, 50), lin_right = px(c, 59, 50), centre = px(c, 100, 50), edge = px(c, 130, 50);
    Px below = px(c, 169, 86), left = px(c, 142, 50), above = px(c, 169, 14), right = px(c, 194, 50);
    char b[8][32];
    int linear_ok = is(lin_left, 231, 71, 76, 255, 12) && is(lin_right, 67, 127, 238, 255, 12);
    int radial_ok = is(centre, 253, 224, 71, 255, 6) && is(edge, 146, 87, 209, 255, 16);
    int conic_ok = is(below, 234, 179, 8, 255, 20) && is(left, 34, 197, 94, 255, 20) && is(above, 59, 130, 246, 255, 20) &&
                   is(right, 239, 68, 68, 255, 20);
    check("canvas2d.gradients", linear_ok && radial_ok && conic_ok, "linear %s%s radial %s%s conic %s%s%s%s",
          text_of(lin_left, b[0]), text_of(lin_right, b[1]), text_of(centre, b[2]), text_of(edge, b[3]),
          text_of(below, b[4]), text_of(left, b[5]), text_of(above, b[6]), text_of(right, b[7]));
}

static void check_arguments(void) {
    KuiCanvas2D* c = g_ctx[ANIM];
    KuiCanvasPath* scratch = NULL;
    KuiCanvasGradient* g = NULL;
    /* text that does not parse: a CSS colour, a font, SVG path data (KUI_ERR_PARSE), state unchanged */
    int bad_color = kui_canvas2d_set_fill_style_css(c, "not a color", 0) == KUI_ERR_PARSE;
    int bad_font = kui_canvas2d_set_font(c, "nonsense", 0) == KUI_ERR_PARSE;
    int bad_svg = 0, stray = 0, good_svg = 0;
    KuiStatus nan, width, alpha, stop;
    if (kui_canvas_path_create(&scratch) == KUI_OK) {
        bad_svg = kui_canvas_path_add_svg(scratch, "M 0 0 L 4", 0) == KUI_ERR_PARSE;
        stray = kui_canvas_path_add_svg(scratch, "M 0 0 Q 5 5 7 7 !", 0) == KUI_ERR_PARSE; /* a stray character must not hang the parser */
        good_svg = kui_canvas_path_add_svg(scratch, "M 0 0 L 4 0 L 4 4 Z", 0) == KUI_OK;
        kui_canvas_path_release(scratch);
    }
    check("canvas2d.parse_errors", bad_color && bad_font && bad_svg && stray && good_svg,
          "colour %d font %d svg %d stray %d good %d", bad_color, bad_font, bad_svg, stray, good_svg);
    /* values the HTML spec would ignore are errors here */
    nan = kui_canvas2d_fill_rect(c, nanf(""), 0, 1, 1);
    width = kui_canvas2d_set_line_width(c, 0);
    alpha = kui_canvas2d_set_global_alpha(c, 1.5f);
    stop = KUI_OK;
    if (kui_canvas_gradient_create_linear(0, 0, 10, 0, &g) == KUI_OK) {
        stop = kui_canvas_gradient_add_color_stop(g, 1.5f, 0);
        kui_canvas_gradient_release(g);
    }
    check("canvas2d.invalid_args",
          nan == KUI_ERR_INVALID_ARG && width == KUI_ERR_INVALID_ARG && alpha == KUI_ERR_INVALID_ARG &&
              stop == KUI_ERR_INVALID_ARG,
          "NaN %d width 0 %d alpha 1.5 %d stop 1.5 %d", (int)nan, (int)width, (int)alpha, (int)stop);
}

static void check_text(void) {
    KuiCanvas2D* c = g_ctx[ANIM];
    KuiCanvasTextMetrics wide, narrow, empty;
    Ink ink;
    float want_left, want_right, want_top;
    int metrics_ok, ink_ok, align_ok = 1, mode;
    char seen[96] = "";
    static uint8_t band[200 * 24 * 4];
    int title_ink = 0, painted = 0, right_most = -1;
    size_t i;
    int x, y;
    OK(kui_canvas2d_reset(c));
    OK(kui_canvas2d_set_font(c, "bold 24px sans-serif", 0));
    fill_style(c, "#000000");
    memset(&wide, 0, sizeof wide);
    wide.struct_size = sizeof wide;
    narrow = wide;
    empty = wide;
    OK(kui_canvas2d_measure_text(c, "MMMM", 0, &wide));
    OK(kui_canvas2d_measure_text(c, "iiii", 0, &narrow));
    OK(kui_canvas2d_measure_text(c, "", 0, &empty));
    OK(kui_canvas2d_fill_text(c, "MMMM", 0, 20, 60, 0));
    ink = ink_of(c);
    want_left = 20.0f - wide.actual_left;
    want_right = 20.0f + wide.actual_right;
    want_top = 60.0f - wide.actual_ascent;
    metrics_ok = wide.width > narrow.width && narrow.width > 0 && empty.width == 0 && wide.font_ascent > 0 && wide.actual_ascent > 0;
    ink_ok = ink.count > 0 && fabsf((float)ink.min_x - want_left) <= 2.5f && fabsf((float)(ink.max_x + 1) - want_right) <= 2.5f &&
             fabsf((float)ink.min_y - want_top) <= 2.5f;
    check("canvas2d.text_metrics", metrics_ok && ink_ok, "widths %.0f/%.0f/%.0f ink x %d..%d want %.0f..%.0f top %d want %.0f",
          wide.width, narrow.width, empty.width, ink.min_x, ink.max_x + 1, want_left, want_right, ink.min_y, want_top);

    /* the three textAlign values: where the glyphs really land relative to the anchor (ink only, no measure_text) */
    for (mode = 0; mode < 3; ++mode) {
        Ink a;
        float mid;
        int here;
        size_t used = strlen(seen);
        OK(kui_canvas2d_clear_rect(c, 0, 0, 200, 100));
        OK(kui_canvas2d_set_text_align(c, mode == 0 ? KUI_CANVAS_TEXT_ALIGN_START : mode == 1 ? KUI_CANVAS_TEXT_ALIGN_CENTER
                                                                                               : KUI_CANVAS_TEXT_ALIGN_RIGHT));
        OK(kui_canvas2d_fill_text(c, "Align", 0, 100, 60, 0));
        a = ink_of(c);
        mid = (float)(a.min_x + a.max_x + 1) / 2.0f;
        here = a.count > 0 && (mode == 0 ? fabsf((float)a.min_x - 100.0f) <= 4.0f
                               : mode == 1 ? fabsf(mid - 100.0f) <= 4.0f
                                           : fabsf((float)(a.max_x + 1) - 100.0f) <= 4.0f);
        align_ok = align_ok && here;
        snprintf(seen + used, sizeof seen - used, "%s%d..%d", mode ? " " : "", a.min_x, a.max_x + 1);
    }
    check("canvas2d.text_align", align_ok, "ink %s", seen);
    /* the visible panel's text has ink, and the squeezed line stays within its max width */
    if (read_block(g_ctx[TEXT], 0, 86, 200, 14, band)) {
        for (y = 0; y < 14; ++y) {
            for (x = 0; x < 200; ++x) {
                if (band[((size_t)y * 200 + x) * 4 + 3] > 64) {
                    painted++;
                    if (x > right_most) right_most = x;
                }
            }
        }
    }
    if (read_block(g_ctx[TEXT], 0, 4, 120, 24, band)) {
        for (i = 3; i < (size_t)120 * 24 * 4; i += 4) title_ink += band[i] > 64 ? 1 : 0;
    }
    check("canvas2d.text_drawn", title_ink > 60 && painted > 30 && right_most <= 99,
          "title ink %d squeezed line ink %d rightmost %d", title_ink, painted, right_most);
    OK(kui_canvas2d_reset(c));
}

static uint8_t g_left_half[100 * 100 * 4];
static uint8_t g_right_half[100 * 100 * 4];
static uint8_t g_block_a[200 * 100 * 4];
static uint8_t g_block_b[200 * 100 * 4];

static void check_paths(void) {
    KuiCanvas2D* c = g_ctx[PATH];
    KuiCanvas2D* s = g_ctx[ANIM];
    int equal, strip = 0, x, y;
    Px star_mid, arm, tri, star_mid2, solid, hollow, arm_tip;
    uint8_t verbs[6];
    float pts[10];
    KuiCanvasPath* star = NULL;
    int appended;
    char b[4][32];
    read_block(c, 0, 0, 100, 100, g_left_half);
    read_block(c, 100, 0, 100, 100, g_right_half);
    equal = memcmp(g_left_half, g_right_half, sizeof g_left_half) == 0;
    for (y = 80; y < 100; ++y) {
        for (x = 0; x < 100; ++x) strip += g_left_half[((size_t)y * 100 + x) * 4 + 3] != 0 ? 1 : 0;
    }
    check("canvas2d.path_batch", equal && strip > 20, "halves equal %d decor pixels %d", equal, strip);
    star_mid = px(c, 50, 45);
    arm = px(c, 50, 15);
    tri = px(c, 8, 8);
    star_mid2 = px(c, 150, 45);
    check("canvas2d.path_shapes",
          is(star_mid, 99, 102, 241, 255, 3) && is(arm, 99, 102, 241, 255, 3) && is(tri, 22, 163, 74, 255, 3) &&
              is(star_mid2, 99, 102, 241, 255, 3),
          "star %s arm %s svg triangle %s twin %s", text_of(star_mid, b[0]), text_of(arm, b[1]), text_of(tri, b[2]),
          text_of(star_mid2, b[3]));
    /* fill rule: the star's centre is empty under even-odd and solid under non-zero (each drawn on the scratch canvas) */
    star_stream(100, 50, 40, verbs, pts);
    kui_canvas_path_create(&star);
    kui_canvas_path_append(star, verbs, 6, pts, 10);
    OK(kui_canvas2d_reset(s));
    fill_style(s, "#000000");
    OK(kui_canvas2d_fill_path(s, star, KUI_CANVAS_FILL_NONZERO));
    solid = px(s, 100, 50);
    OK(kui_canvas2d_clear_rect(s, 0, 0, 200, 100));
    OK(kui_canvas2d_fill_path(s, star, KUI_CANVAS_FILL_EVENODD));
    hollow = px(s, 100, 50);
    arm_tip = px(s, 100, 17);
    check("canvas2d.fill_rule", solid.a == 255 && hollow.a == 0 && arm_tip.a == 255,
          "non-zero centre %s even-odd centre %s arm %s", text_of(solid, b[0]), text_of(hollow, b[1]), text_of(arm_tip, b[2]));
    /* the same star appended to the current path in one call, then filled */
    OK(kui_canvas2d_clear_rect(s, 0, 0, 200, 100));
    OK(kui_canvas2d_fill_path(s, star, KUI_CANVAS_FILL_NONZERO));
    read_block(s, 0, 0, 200, 100, g_block_a);
    OK(kui_canvas2d_clear_rect(s, 0, 0, 200, 100));
    OK(kui_canvas2d_begin_path(s));
    OK(kui_canvas2d_append_path(s, verbs, 6, pts, 10));
    OK(kui_canvas2d_fill(s, KUI_CANVAS_FILL_NONZERO));
    read_block(s, 0, 0, 200, 100, g_block_b);
    appended = memcmp(g_block_a, g_block_b, sizeof g_block_a) == 0 && g_block_a[(50 * 200 + 100) * 4 + 3] == 255;
    check("canvas2d.append_path", appended, "append_path then fill equals fill_path %d", appended);
    /* clipping with the current path */
    OK(kui_canvas2d_reset(s));
    OK(kui_canvas2d_save(s));
    OK(kui_canvas2d_begin_path(s));
    OK(kui_canvas2d_rect(s, 10, 10, 20, 20));
    OK(kui_canvas2d_clip(s, KUI_CANVAS_FILL_NONZERO));
    fill_style(s, "#000000");
    OK(kui_canvas2d_fill_rect(s, 0, 0, 200, 100));
    OK(kui_canvas2d_restore(s));
    check("canvas2d.clip_current_path", px(s, 15, 15).a == 255 && px(s, 50, 50).a == 0 && px(s, 5, 5).a == 0,
          "inside %d outside %d/%d", px(s, 15, 15).a, px(s, 50, 50).a, px(s, 5, 5).a);
    kui_canvas_path_release(star);
    OK(kui_canvas2d_reset(s));
}

static void check_composite(void) {
    KuiCanvas2D* c = g_ctx[COMP];
    KuiCanvas2D* s = g_ctx[ANIM];
    Px red_only = px(c, 12, 16), overlap = px(c, 36, 40), blue_only = px(c, 60, 64);
    Px results[3];
    Px half, shadow, body, rotated, moved, clipped, outside;
    const KuiCanvasCompositeOp ops[3] = {KUI_CANVAS_COMPOSITE_MULTIPLY, KUI_CANVAS_COMPOSITE_LIGHTER, KUI_CANVAS_COMPOSITE_XOR};
    char b[4][32];
    int i;
    check("canvas2d.composite", is(red_only, 255, 0, 0, 255, 3) && is(overlap, 0, 0, 255, 255, 3) && is(blue_only, 0, 0, 255, 255, 3),
          "red %s overlap %s blue %s", text_of(red_only, b[0]), text_of(overlap, b[1]), text_of(blue_only, b[2]));
    /* the other composite operations: drawn on the scratch canvas, the overlap read back */
    for (i = 0; i < 3; ++i) {
        OK(kui_canvas2d_reset(s));
        fill_style(s, "#ff0000");
        OK(kui_canvas2d_fill_rect(s, 6, 10, 40, 40));
        OK(kui_canvas2d_set_composite_op(s, ops[i]));
        fill_style(s, "#0000ff");
        OK(kui_canvas2d_fill_rect(s, 26, 30, 40, 40));
        results[i] = px(s, 36, 40);
    }
    check("canvas2d.composite_ops", is(results[0], 0, 0, 0, 255, 3) && is(results[1], 255, 0, 255, 255, 3) && results[2].a == 0,
          "multiply %s lighter %s xor %s", text_of(results[0], b[0]), text_of(results[1], b[1]), text_of(results[2], b[2]));
    OK(kui_canvas2d_reset(s));
    half = px(c, 96, 28);
    shadow = px(c, 162, 44);
    body = px(c, 140, 22);
    rotated = px(c, 170, 76);
    check("canvas2d.alpha_shadow",
          is(half, 0, 255, 0, 128, 2) && is(shadow, 0, 0, 0, 255, 3) && is(body, 30, 58, 138, 255, 3) &&
              is(rotated, 249, 115, 22, 255, 3),
          "alpha %s shadow %s body %s rotated %s", text_of(half, b[0]), text_of(shadow, b[1]), text_of(body, b[2]),
          text_of(rotated, b[3]));
    moved = px(c, 110, 78);
    clipped = px(c, 30, 84);
    outside = px(c, 50, 92);
    check("canvas2d.clip_transform", is(moved, 168, 85, 247, 255, 3) && is(clipped, 20, 184, 166, 255, 3) && outside.a == 0,
          "transformed square %s clip inside %s clip outside %s", text_of(moved, b[0]), text_of(clipped, b[1]),
          text_of(outside, b[2]));
}

static void check_transform(void) {
    KuiCanvas2D* c = g_ctx[ANIM];
    KuiCanvasMatrix m;
    int composed, set, scaled, restored, identity, rotated, drawn, cleared;
    OK(kui_canvas2d_reset(c));
    OK(kui_canvas2d_translate(c, 10, 20));
    m.a = 1; m.b = 0; m.c = 0; m.d = 1; m.e = 5; m.f = 5;
    OK(kui_canvas2d_transform(c, &m));
    composed = matrix_is(c, 1, 0, 0, 1, 15, 25);
    m.a = 2; m.d = 3; m.e = 7; m.f = 8;
    OK(kui_canvas2d_set_transform(c, &m));
    set = matrix_is(c, 2, 0, 0, 3, 7, 8);
    OK(kui_canvas2d_save(c));
    OK(kui_canvas2d_scale(c, 2, 2));
    scaled = matrix_is(c, 4, 0, 0, 6, 7, 8);
    OK(kui_canvas2d_restore(c));
    restored = matrix_is(c, 2, 0, 0, 3, 7, 8);
    OK(kui_canvas2d_reset_transform(c));
    identity = matrix_is(c, 1, 0, 0, 1, 0, 0);
    OK(kui_canvas2d_rotate(c, PI_F / 2));
    rotated = matrix_is(c, 0, 1, -1, 0, 0, 0);
    /* reset clears the bitmap and the state */
    OK(kui_canvas2d_reset(c));
    fill_style(c, "#ff0000");
    OK(kui_canvas2d_fill_rect(c, 0, 0, 10, 10));
    OK(kui_canvas2d_translate(c, 3, 4));
    drawn = px(c, 5, 5).a == 255;
    OK(kui_canvas2d_reset(c));
    cleared = px(c, 5, 5).a == 0 && matrix_is(c, 1, 0, 0, 1, 0, 0);
    check("canvas2d.transform", composed && set && scaled && restored && identity && rotated,
          "composed %d set %d scaled %d restored %d identity %d rotated %d", composed, set, scaled, restored, identity, rotated);
    check("canvas2d.reset", drawn && cleared, "drawn %d cleared %d", drawn, cleared);
}

static void check_images(void) {
    KuiCanvas2D* c = g_ctx[IMAGE];
    Px tl = px(c, 21, 21), tr = px(c, 51, 21), bl = px(c, 21, 51), br = px(c, 51, 51);
    Px whole = px(c, 102, 36), cropped = px(c, 84, 82);
    KuiCanvasImage* file = NULL;
    KuiCanvasImage* missing = NULL;
    KuiCanvasImage* remote = NULL;
    uint32_t iw = 0, ih = 0;
    int file_ok, missing_fails, remote_fails, all_clear = 1;
    uint8_t outside[4 * 4 * 4];
    size_t i;
    char b[4][32];
    check("canvas2d.image_pixels",
          is(tl, 255, 0, 0, 255, 1) && is(tr, 0, 255, 0, 255, 1) && is(bl, 0, 0, 255, 255, 1) && is(br, 255, 255, 0, 255, 1),
          "quadrants %s%s%s%s", text_of(tl, b[0]), text_of(tr, b[1]), text_of(bl, b[2]), text_of(br, b[3]));
    file_ok = kui_canvas_image_load_file(c, g_image_path, 0, &file) == KUI_OK && file &&
              kui_canvas_image_get_size(file, &iw, &ih) == KUI_OK && iw == 8 && ih == 8;
    if (file) kui_canvas_image_release(file);
    missing_fails = kui_canvas_image_load_file(c, "no/such/dir/kui_canvas_missing.png", 0, &missing) != KUI_OK;
    remote_fails = kui_canvas_image_load_file(c, "https://example.invalid/a.png", 0, &remote) != KUI_OK;
    check("canvas2d.image_file",
          file_ok && is(whole, 20, 184, 166, 255, 2) && is(cropped, 20, 184, 166, 255, 2) && missing_fails && remote_fails,
          "file %d whole %s cropped %s missing fails %d http fails %d", file_ok, text_of(whole, b[0]), text_of(cropped, b[1]),
          missing_fails, remote_fails);
    /* get / put image data round trip; outside the canvas reads as transparent black */
    read_block(c, 6, 6, 60, 60, g_block_a);
    read_block(c, 138, 6, 60, 60, g_block_b);
    kui_canvas2d_get_image_data(c, -6, -6, 4, 4, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, outside, sizeof outside, 0);
    for (i = 0; i < sizeof outside; ++i) all_clear = all_clear && outside[i] == 0;
    check("canvas2d.image_data", memcmp(g_block_a, g_block_b, 60 * 60 * 4) == 0 && all_clear,
          "copy equals source %d outside is transparent black %d", memcmp(g_block_a, g_block_b, 60 * 60 * 4) == 0, all_clear);
}

static void check_pixel_io(void) {
    KuiCanvas2D* shapes = g_ctx[SHAPES];
    KuiCanvas2D* comp = g_ctx[COMP];
    KuiCanvas2D* s = g_ctx[ANIM];
    static uint8_t rgba[200 * 100 * 4];
    static uint8_t bgra[200 * 100 * 4];
    uint32_t w = 0, h = 0;
    uint8_t translucent[4] = {0, 0, 0, 0}, translucent_rgba[4] = {0, 0, 0, 0};
    const uint8_t one_rgba[4] = {10, 200, 30, 255};
    const uint8_t one_bgra[4] = {30, 200, 10, 255};
    int whole, opaque_swap, premul;
    size_t red = (12 * 200 + 12) * 4;
    char b[2][32];
    /* the whole canvas as RGBA unpremultiplied and BGRA premultiplied, against get_image_data */
    int read_a = kui_canvas_read_pixels(g_el[SHAPES], KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, rgba, sizeof rgba, 0, &w, &h) == KUI_OK;
    int read_b = kui_canvas_read_pixels(g_el[SHAPES], KUI_CANVAS_PIXEL_BGRA8_PREMUL, bgra, sizeof bgra, 0, &w, &h) == KUI_OK;
    read_block(shapes, 0, 0, 200, 100, g_block_a);
    whole = read_a && read_b && w == 200 && h == 100 && memcmp(rgba, g_block_a, sizeof rgba) == 0;
    opaque_swap = bgra[red] == rgba[red + 2] && bgra[red + 1] == rgba[red + 1] && bgra[red + 2] == rgba[red] && bgra[red + 3] == 255;
    /* a translucent pixel: premultiplied G is about 255 * 128 / 255 */
    kui_canvas2d_get_image_data(comp, 96, 28, 1, 1, KUI_CANVAS_PIXEL_BGRA8_PREMUL, translucent, 4, 4);
    kui_canvas2d_get_image_data(comp, 96, 28, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, translucent_rgba, 4, 4);
    premul = translucent[0] == 0 && abs(translucent[1] - 128) <= 2 && translucent[2] == 0 && abs(translucent[3] - 128) <= 2 &&
             translucent_rgba[1] == 255 && abs(translucent_rgba[3] - 128) <= 2;
    check("canvas2d.read_pixels", whole && opaque_swap && premul, "whole canvas equals get_image_data %d BGRA swap %d premultiplied %d",
          whole, opaque_swap, premul);
    /* write back: RGBA and BGRA layouts of the same colour read back the same */
    OK(kui_canvas2d_reset(s));
    OK(kui_canvas2d_put_image_data(s, one_rgba, 1, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 2, 2, NULL));
    OK(kui_canvas2d_put_image_data(s, one_bgra, 1, 1, 0, KUI_CANVAS_PIXEL_BGRA8_PREMUL, 4, 2, NULL));
    check("canvas2d.write_pixels", is(px(s, 2, 2), 10, 200, 30, 255, 1) && is(px(s, 4, 2), 10, 200, 30, 255, 1), "rgba %s bgra %s",
          text_of(px(s, 2, 2), b[0]), text_of(px(s, 4, 2), b[1]));
    OK(kui_canvas2d_reset(s));
}

static void check_backing_size(void) {
    int sizes = 1, pane, resized, cleared, kept, final_ok;
    uint32_t w = 0, h = 0;
    KuiCanvas2D* c = g_ctx[SIZE];
    for (pane = 0; pane < PANES; ++pane) {
        kui_canvas_get_backing_size(g_el[pane], &w, &h);
        sizes = sizes && w == 200 && h == 100;
    }
    fill_style(c, "#ff0000");
    OK(kui_canvas2d_translate(c, 5, 6));
    OK(kui_canvas2d_fill_rect(c, 0, 0, 10, 10));
    OK(kui_canvas_set_backing_size(g_el[SIZE], 100, 50));
    kui_canvas_get_backing_size(g_el[SIZE], &w, &h);
    resized = w == 100 && h == 50;
    cleared = px(c, 6, 7).a == 0 && matrix_is(c, 1, 0, 0, 1, 0, 0);
    fill_style(c, "#00ff00");
    OK(kui_canvas2d_fill_rect(c, 0, 0, 4, 4));
    OK(kui_canvas_set_backing_size(g_el[SIZE], 100, 50)); /* the same size does nothing */
    kept = px(c, 1, 1).a == 255;
    OK(kui_canvas_set_backing_size(g_el[SIZE], 200, 100));
    kui_canvas_get_backing_size(g_el[SIZE], &w, &h);
    final_ok = w == 200 && h == 100;
    check("canvas2d.backing_size", sizes && resized && cleared && kept && final_ok,
          "all 200x100 %d resized %d cleared+reset %d same size keeps %d", sizes, resized, cleared, kept);
    draw_size();
}

/* The second part's checks: the ninth canvas read back, plus hit tests and the state read back on the scratch canvas (the
 * animation one, not running yet at this point). */
static int state_string_is(KuiCanvas2D* c, KuiCanvas2DStateString which, const char* want, char* got, size_t got_size) {
    size_t length = 0;
    got[0] = '\0';
    return kui_canvas2d_get_state_string(c, which, got, got_size, &length) == KUI_OK && strcmp(got, want) == 0;
}

static int inside_path(KuiCanvas2D* c, float x, float y, KuiCanvasFillRule rule) {
    int inside = 0;
    OK(kui_canvas2d_is_point_in_path(c, x, y, rule, &inside));
    return inside;
}

static int inside_object(KuiCanvas2D* c, KuiCanvasPath* path, float x, float y) {
    int inside = 0;
    OK(kui_canvas2d_is_point_in_path_object(c, path, x, y, KUI_CANVAS_FILL_NONZERO, &inside));
    return inside;
}

static void check_more(void) {
    KuiCanvas2D* c = g_ctx[MORE];
    KuiCanvas2D* s = g_ctx[ANIM];
    char b[8][32];
    char text[2][64];
    /* the pattern: the tile's sky top-left and amber bottom-right, laid out from the user-space origin; the thick line too */
    {
        Px amber = px(c, 5, 5), sky = px(c, 9, 9), gap = px(c, 13, 9), amber2 = px(c, 13, 13);
        Px line_sky = px(c, 9, 81), line_amber = px(c, 13, 85), line_gap = px(c, 13, 81);
        int stroke_is_pattern = state_string_is(c, KUI_CANVAS_STATE_STROKE_STYLE, "[CanvasPattern]", text[0], sizeof text[0]);
        check("canvas2d.pattern",
              is(amber, 245, 158, 11, 255, 3) && is(sky, 14, 165, 233, 255, 3) && gap.a == 0 && is(amber2, 245, 158, 11, 255, 3) &&
                  is(line_sky, 14, 165, 233, 255, 3) && is(line_amber, 245, 158, 11, 255, 3) && line_gap.a == 0 && stroke_is_pattern,
              "fill %s%s%s%s stroke %s%s%s strokeStyle %s", text_of(amber, b[0]), text_of(sky, b[1]), text_of(gap, b[2]),
              text_of(amber2, b[3]), text_of(line_sky, b[4]), text_of(line_amber, b[5]), text_of(line_gap, b[6]), text[0]);
    }
    /* the filter: the luminance of #e11d48 is 0.2126*225 + 0.7152*29 + 0.0722*72 = 74; the string reads back */
    {
        Px plain = px(c, 86, 18), gray = px(c, 118, 18);
        int set_back, none_back;
        OK(kui_canvas2d_reset(s));
        OK(kui_canvas2d_set_filter_css(s, "blur(2px)", 0));
        set_back = state_string_is(s, KUI_CANVAS_STATE_FILTER, "blur(2px)", text[0], sizeof text[0]);
        OK(kui_canvas2d_set_filter_css(s, "none", 0));
        none_back = state_string_is(s, KUI_CANVAS_STATE_FILTER, "none", text[1], sizeof text[1]);
        check("canvas2d.filter",
              is(plain, 225, 29, 72, 255, 3) && is(gray, 74, 74, 74, 255, 3) && strcmp(g_more_filter, "grayscale(1)") == 0 &&
                  set_back && none_back,
              "plain %s grayscale %s read back %s / %s / %s", text_of(plain, b[0]), text_of(gray, b[1]), g_more_filter, text[0],
              text[1]);
    }
    /* an offscreen canvas: a snapshot leaves it as it was */
    {
        KuiCanvas2D* off = NULL;
        KuiCanvasImage* shot = NULL;
        KuiCanvas2DState state;
        uint32_t w = 0, h = 0;
        Px kept = {0, 0, 0, 0}, drawn, beyond;
        memset(&state, 0, sizeof state);
        state.struct_size = sizeof state;
        OK(kui_canvas_offscreen_create(8, 4, &off));
        if (off) {
            OK(kui_canvas2d_set_fill_color(off, 0xff0000ffu));
            OK(kui_canvas2d_fill_rect(off, 0, 0, 8, 4));
            OK(kui_canvas_offscreen_to_image(off, &shot));
            kept = px(off, 3, 1);
            OK(kui_canvas2d_get_state(off, &state));
            OK(kui_canvas2d_release(off));
        }
        OK(kui_canvas2d_reset(s));
        if (shot) {
            KuiRect at = rect_of(10, 10, 8, 4);
            kui_canvas_image_get_size(shot, &w, &h);
            OK(kui_canvas2d_draw_image(s, shot, NULL, &at));
            kui_canvas_image_release(shot);
        }
        drawn = px(s, 17, 13);
        beyond = px(s, 18, 13);
        check("canvas2d.offscreen",
              w == 8 && h == 4 && state.width == 8 && is(kept, 255, 0, 0, 255, 3) && is(drawn, 255, 0, 0, 255, 3) && beyond.a == 0,
              "snapshot %ux%u state width %u kept %s drawn %s beyond %s", (unsigned)w, (unsigned)h, (unsigned)state.width,
              text_of(kept, b[0]), text_of(drawn, b[1]), text_of(beyond, b[2]));
    }
    /* hit tests: the current path (the star, both fill rules) and its stroke, then path objects */
    {
        float p[5][2];
        KuiCanvasPath* tri = NULL;
        KuiCanvasPath* pair = NULL;
        int centre_nonzero, centre_evenodd, arm_evenodd, on_line = 0, off_line = 1, inside, above, corner = 0, middle = 1;
        int both = 0, original = 0, k;
        Px left, right, between;
        star_points(100, 50, 40, p);
        OK(kui_canvas2d_reset(s));
        OK(kui_canvas2d_begin_path(s));
        OK(kui_canvas2d_move_to(s, p[0][0], p[0][1]));
        for (k = 1; k < 5; ++k) OK(kui_canvas2d_line_to(s, p[k][0], p[k][1]));
        OK(kui_canvas2d_close_path(s));
        centre_nonzero = inside_path(s, 100, 50, KUI_CANVAS_FILL_NONZERO);
        centre_evenodd = inside_path(s, 100, 50, KUI_CANVAS_FILL_EVENODD);
        arm_evenodd = inside_path(s, 100, 17, KUI_CANVAS_FILL_EVENODD);
        OK(kui_canvas2d_begin_path(s));
        OK(kui_canvas2d_move_to(s, 10, 90));
        OK(kui_canvas2d_line_to(s, 190, 90));
        OK(kui_canvas2d_set_line_width(s, 4));
        OK(kui_canvas2d_is_point_in_stroke(s, 100, 91.5f, &on_line));
        OK(kui_canvas2d_is_point_in_stroke(s, 100, 94, &off_line));
        OK(kui_canvas_path_create(&tri));
        OK(kui_canvas_path_append(tri, g_tri_verbs, 4, g_tri_points, 6));
        inside = inside_object(s, tri, 100, 80);
        above = inside_object(s, tri, 100, 45);
        OK(kui_canvas2d_is_point_in_stroke_object(s, tri, 80, 90, &corner));
        OK(kui_canvas2d_is_point_in_stroke_object(s, tri, 100, 70, &middle));
        check("canvas2d.hit_test",
              centre_nonzero && !centre_evenodd && arm_evenodd && on_line && !off_line && inside && !above && corner && !middle,
              "star centre %d/%d arm %d stroke %d/%d triangle %d/%d edge %d/%d", centre_nonzero, centre_evenodd, arm_evenodd,
              on_line, off_line, inside, above, corner, middle);
        /* the copy holds both triangles, the original only its own; on the visible canvas two triangles with a gap */
        OK(kui_canvas_path_clone(tri, &pair));
        if (pair) {
            OK(kui_canvas_path_add_path(pair, tri, &g_shift56));
            both = inside_object(s, pair, 100, 80) && inside_object(s, pair, 156, 80);
            kui_canvas_path_release(pair);
        }
        original = !inside_object(s, tri, 156, 80);
        kui_canvas_path_release(tri);
        left = px(c, 100, 80);
        right = px(c, 156, 80);
        between = px(c, 128, 80);
        check("canvas2d.path_copy",
              both && original && is(left, 99, 102, 241, 255, 3) && is(right, 99, 102, 241, 255, 3) && between.a == 0,
              "copy holds both %d original unchanged %d pixels %s%s%s", both, original, text_of(left, b[0]),
              text_of(right, b[1]), text_of(between, b[2]));
    }
    /* an encoded image: the 8x8 BMP from memory; junk does not decode */
    {
        KuiCanvasImage* decoded = NULL;
        KuiCanvasImage* rejected = NULL;
        static const char junk[] = "not an image";
        uint32_t w = 0, h = 0;
        KuiStatus junk_status;
        Px teal = px(c, 186, 14);
        OK(kui_canvas_image_create_encoded(g_bmp, sizeof g_bmp, &decoded));
        if (decoded) {
            kui_canvas_image_get_size(decoded, &w, &h);
            kui_canvas_image_release(decoded);
        }
        junk_status = kui_canvas_image_create_encoded(junk, sizeof junk - 1, &rejected);
        check("canvas2d.encoded_image", w == 8 && h == 8 && junk_status == KUI_ERR_PARSE && !rejected && is(teal, 20, 184, 166, 255, 2),
              "decoded %ux%u junk status %d drawn %s", (unsigned)w, (unsigned)h, (int)junk_status, text_of(teal, b[0]));
    }
    /* element sources: a snapshot of the Shapes canvas, an element that is not an image source, the zoomed corner */
    {
        KuiCanvasImage* shot = NULL;
        KuiCanvasImage* none = NULL;
        KuiElement* not_image = kuex_by_id(g_doc, "tour-result");
        KuiStatus not_image_status = KUI_ERR_INTERNAL;
        uint32_t w = 0, h = 0;
        Px red, zoom_amber, zoom_gap, zoom_sky;
        OK(kui_canvas_image_from_element(g_el[SHAPES], &shot));
        if (not_image) {
            not_image_status = kui_canvas_image_from_element(not_image, &none);
            kui_element_release(not_image);
        }
        OK(kui_canvas2d_reset(s));
        if (shot) {
            kui_canvas_image_get_size(shot, &w, &h);
            OK(kui_canvas2d_draw_image(s, shot, NULL, NULL));
            kui_canvas_image_release(shot);
        }
        red = px(s, 12, 12);
        zoom_amber = px(c, 141, 5);
        zoom_gap = px(c, 153, 5);
        zoom_sky = px(c, 151, 15);
        check("canvas2d.element_image",
              w == 200 && h == 100 && not_image_status == KUI_ERR_INVALID_ARG && !none && is(red, 239, 68, 68, 255, 3) &&
                  is(zoom_amber, 245, 158, 11, 255, 3) && zoom_gap.a == 0 && is(zoom_sky, 14, 165, 233, 255, 3),
              "snapshot %ux%u pixel %s <div> status %d zoomed %s%s%s", (unsigned)w, (unsigned)h, text_of(red, b[0]),
              (int)not_image_status, text_of(zoom_amber, b[1]), text_of(zoom_gap, b[2]), text_of(zoom_sky, b[3]));
    }
    /* the drawing state read back */
    {
        static const float dash_in[3] = {4, 2, 1};
        float dash[8];
        size_t count = 0;
        KuiCanvas2DState state;
        int font_ok, fill_ok;
        memset(&state, 0, sizeof state);
        state.struct_size = sizeof state;
        OK(kui_canvas2d_reset(s));
        OK(kui_canvas2d_set_line_width(s, 3));
        OK(kui_canvas2d_set_line_dash(s, dash_in, 3));
        OK(kui_canvas2d_set_font(s, "bold 12px serif", 0));
        OK(kui_canvas2d_set_fill_color(s, 0x336699ffu));
        OK(kui_canvas2d_set_global_alpha(s, 0.5f));
        OK(kui_canvas2d_set_text_align(s, KUI_CANVAS_TEXT_ALIGN_CENTER));
        OK(kui_canvas2d_get_state(s, &state));
        memset(dash, 0, sizeof dash);
        OK(kui_canvas2d_get_line_dash(s, dash, 8, &count));
        font_ok = state_string_is(s, KUI_CANVAS_STATE_FONT, "bold 12px serif", text[0], sizeof text[0]);
        fill_ok = state_string_is(s, KUI_CANVAS_STATE_FILL_STYLE, "#336699", text[1], sizeof text[1]);
        check("canvas2d.state_readback",
              state.line_width == 3 && count == 6 && dash[3] == 4 && font_ok && fill_ok && state.global_alpha == 0.5f &&
                  state.text_align == KUI_CANVAS_TEXT_ALIGN_CENTER && state.width == 200,
              "lineWidth %.0f dash %u font %s fill %s alpha*100 %.0f", state.line_width, (unsigned)count, text[0], text[1],
              state.global_alpha * 100);
        OK(kui_canvas2d_reset(s));
    }
}

/* ---- Animation ----------------------------------------------------------------------------- */

static void tick(void* user_data) {
    char text[64];
    (void)user_data;
    if (!g_running) return;
    g_frames++;
    draw_anim();
    snprintf(text, sizeof text, "state=running | frames=%d", g_frames);
    kuex_set_text(g_doc, "anim-out", text);
}

/* The timer really drives redraws: the counter advanced, the ball is where it should be (read back), the baseline is still there. */
static void phase_animated(void* user_data) {
    KuiCanvas2D* c = g_ctx[ANIM];
    int advanced = g_frames - g_frames_at_start;
    Px ball = px(c, (int)ball_x(g_frames), 50);
    Px baseline = px(c, 100, 79);
    char b[2][32];
    (void)user_data;
    check("canvas2d.animation", advanced >= 3 && is(ball, 239, 68, 68, 255, 3) && is(baseline, 148, 163, 184, 255, 3),
          "frames +%d ball %s baseline %s", advanced, text_of(ball, b[0]), text_of(baseline, b[1]));
    if (g_bad_calls) check("canvas2d.calls_ok", 0, "%d canvas calls did not return KUI_OK", g_bad_calls);
    finish();
}

/* ---- Opening: the image file, the contexts, drawing, checks -------------------------------- */

static void put_u32(unsigned char* at, uint32_t value) {
    at[0] = (unsigned char)value;
    at[1] = (unsigned char)(value >> 8);
    at[2] = (unsigned char)(value >> 16);
    at[3] = (unsigned char)(value >> 24);
}

/* An 8x8 24-bit BMP filled with #14b8a6 (teal): the bytes stay in g_bmp (decoded from memory) and are written to a file
 * (kui_canvas_image_load_file). */
static int write_image(void) {
    unsigned char* header = g_bmp;
    const char* dir = getenv("TEMP");
    FILE* file;
    int index;
    if (!dir || !*dir) dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = "/tmp";
    snprintf(g_image_path, sizeof g_image_path, "%s/kui_api_canvas2d_c.bmp", dir);
    memset(g_bmp, 0, sizeof g_bmp);
    header[0] = 'B';
    header[1] = 'M';
    put_u32(header + 2, 54 + 8 * 24);
    put_u32(header + 10, 54);
    put_u32(header + 14, 40);
    put_u32(header + 18, 8);
    put_u32(header + 22, 8);
    header[26] = 1;  /* planes */
    header[28] = 24; /* bits per pixel */
    put_u32(header + 34, 8 * 24);
    for (index = 0; index < 64; ++index) { /* blue, green, red */
        g_bmp[54 + index * 3] = 0xa6;
        g_bmp[54 + index * 3 + 1] = 0xb8;
        g_bmp[54 + index * 3 + 2] = 0x14;
    }
    file = fopen(g_image_path, "wb");
    if (!file) return 0;
    fwrite(g_bmp, 1, sizeof g_bmp, file);
    fclose(file);
    return 1;
}

static int acquire(void) {
    int pane;
    int all = 1;
    for (pane = 0; pane < PANES; ++pane) {
        g_el[pane] = kuex_by_id(g_doc, g_ids[pane]);
        g_ctx[pane] = NULL;
        if (g_el[pane]) kui_canvas2d_get(g_el[pane], &g_ctx[pane]);
        all = all && g_ctx[pane] != NULL;
    }
    return all;
}

/* The opening: a canvas has its bitmap and context as soon as the page is loaded (no need to wait for the first frame):
 * get the contexts, draw, read back and check, then start the timer. */
static void phase_draw(void* user_data) {
    KuiTimerId id;
    (void)user_data;
    if (!acquire()) {
        check("canvas2d.context", 0, "a <canvas> has no 2D context");
        finish();
        return;
    }
    draw_shapes();
    draw_gradients();
    draw_text();
    draw_images();
    draw_paths();
    draw_composite();
    draw_size();
    draw_more();
    set_more_text();
    check_context();
    check_shapes();
    check_gradients();
    check_arguments();
    check_text();
    check_paths();
    check_composite();
    check_transform();
    check_images();
    check_pixel_io();
    check_backing_size();
    check_more();
    OK(kui_canvas2d_reset(g_ctx[ANIM]));
    draw_anim();
    g_frames_at_start = g_frames;
    kui_platform_set_interval(tick, NULL, 33, &id);
    kui_platform_set_timeout(phase_animated, NULL, 450, &id);
}

/* ---- Panel buttons: change what a canvas draws, redraw it, update the readout ------------- */

static void on_shapes_color(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_fill_red = !g_fill_red;
    if (g_ctx[SHAPES]) draw_shapes();
    kuex_set_text(g_doc, "shapes-out", g_fill_red ? "fill=#ef4444" : "fill=#f97316");
}

static void on_grad_swap(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_swap = !g_swap;
    if (g_ctx[GRAD]) draw_gradients();
    kuex_set_text(g_doc, "grad-out", g_swap ? "linear=blue>red" : "linear=red>blue");
}

static void on_text_align(KuiEvent* event, void* user_data) {
    char text[32];
    (void)event;
    (void)user_data;
    g_align = (g_align + 1) % 3;
    if (g_ctx[TEXT]) draw_text();
    snprintf(text, sizeof text, "align=%s", g_aligns[g_align]);
    kuex_set_text(g_doc, "text-out", text);
}

static void on_image_rotate(KuiEvent* event, void* user_data) {
    char text[32];
    (void)event;
    (void)user_data;
    g_shift = (g_shift + 1) % 4;
    if (g_ctx[IMAGE]) draw_images();
    snprintf(text, sizeof text, "top-left=%s", g_corner_names[g_shift]);
    kuex_set_text(g_doc, "image-out", text);
}

static void on_path_rule(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_evenodd = !g_evenodd;
    if (g_ctx[PATH]) draw_paths();
    kuex_set_text(g_doc, "path-out", g_evenodd ? "rule=evenodd" : "rule=nonzero");
}

static void on_comp_next(KuiEvent* event, void* user_data) {
    char text[32];
    (void)event;
    (void)user_data;
    g_op = (g_op + 1) % 4;
    if (g_ctx[COMP]) draw_composite();
    snprintf(text, sizeof text, "op=%s", g_ops[g_op]);
    kuex_set_text(g_doc, "comp-out", text);
}

static void on_anim_toggle(KuiEvent* event, void* user_data) {
    char text[64];
    (void)event;
    (void)user_data;
    g_running = !g_running;
    snprintf(text, sizeof text, "%s | frames=%d", g_running ? "state=running" : "state=paused", g_frames);
    kuex_set_text(g_doc, "anim-out", text);
    kuex_set_text(g_doc, "btn-anim-toggle", g_running ? "Pause" : "Resume");
}

static void on_size_toggle(KuiEvent* event, void* user_data) {
    char text[32];
    (void)event;
    (void)user_data;
    g_size_w = g_size_w == 200 ? 100 : 200;
    if (g_el[SIZE] && g_ctx[SIZE]) {
        OK(kui_canvas_set_backing_size(g_el[SIZE], g_size_w, g_size_w / 2));
        draw_size();
    }
    snprintf(text, sizeof text, "backing=%ux%u", (unsigned)g_size_w, (unsigned)(g_size_w / 2));
    kuex_set_text(g_doc, "size-out", text);
}

static void on_more_pattern(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_rep = (g_rep + 1) % 4;
    if (g_ctx[MORE]) draw_more();
    set_more_text();
}

static void on_more_filter(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_filter = (g_filter + 1) % 3;
    if (g_ctx[MORE]) draw_more();
    set_more_text();
}

static void on_info(KuiEvent* event, void* user_data) {
    char text[96];
    uint32_t w = 0, h = 0;
    (void)event;
    (void)user_data;
    if (g_el[SIZE]) kui_canvas_get_backing_size(g_el[SIZE], &w, &h);
    snprintf(text, sizeof text, "canvases=%d | size=%ux%u | frames=%d", PANES, (unsigned)w, (unsigned)h, g_frames);
    kuex_set_text(g_doc, "canvas-info-out", text);
}

/* The two themes differ only in data-theme on the root element; every colour comes from the shared style's --kx-*. */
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

static int before_load(const KuiCExampleHost* host) {
    (void)host;
    if (!write_image()) fprintf(stderr, "kui_api_canvas2d: cannot write %s\n", g_image_path);
    return 0;
}

static int ready(const KuiCExampleHost* host) {
    int failed = 0;
    g_doc = host->document;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    failed |= kuex_on(g_doc, "btn-shapes-color", "click", on_shapes_color, NULL);
    failed |= kuex_on(g_doc, "btn-grad-swap", "click", on_grad_swap, NULL);
    failed |= kuex_on(g_doc, "btn-text-align", "click", on_text_align, NULL);
    failed |= kuex_on(g_doc, "btn-image-rotate", "click", on_image_rotate, NULL);
    failed |= kuex_on(g_doc, "btn-path-rule", "click", on_path_rule, NULL);
    failed |= kuex_on(g_doc, "btn-comp-next", "click", on_comp_next, NULL);
    failed |= kuex_on(g_doc, "btn-anim-toggle", "click", on_anim_toggle, NULL);
    failed |= kuex_on(g_doc, "btn-size-toggle", "click", on_size_toggle, NULL);
    failed |= kuex_on(g_doc, "btn-canvas-info", "click", on_info, NULL);
    failed |= kuex_on(g_doc, "btn-more-pattern", "click", on_more_pattern, NULL);
    failed |= kuex_on(g_doc, "btn-more-filter", "click", on_more_filter, NULL);
    phase_draw(NULL);
    return failed;
}

static const KuiCExampleSpec k_example = {
    "kui_api_canvas2d",
    "KUI API — Canvas 2D",
    1100, 780,
    0,
    "api_tours/canvas2d/page.html",
    ready,
    NULL,
    before_load
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
