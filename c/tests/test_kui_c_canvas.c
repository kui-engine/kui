/* Sections 20 and 21 (3.62.0) regression tests: the Canvas 2D C ABI and the native GL canvas. C11. Creates
 * one real window (a canvas needs a renderer to have a bitmap). Pixel expectations are worked out by hand from the drawing
 * calls, not read back from a reference run; the one comparison against another implementation is
 * the two Lua scenes at the end, which must produce the very same bytes as the same calls made from C. */
#include <kui_c.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int passed = 0;
static int failed = 0;

#define CHECK(condition, message)                                             \
    do {                                                                       \
        if (condition) ++passed;                                               \
        else { ++failed; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, message); } \
    } while (0)

#define CHECK_OK(expression, message) CHECK((expression) == KUI_OK, message)
#define CHECK_STATUS(expression, status, message) CHECK((expression) == (status), message)

#define PI 3.14159265358979323846f

/* --- helpers --------------------------------------------------------------------------------- */

typedef struct Canvas {
    KuiElement*  element;
    KuiCanvas2D* ctx;
    uint32_t     width, height;
} Canvas;

static KuiDocument* g_doc = NULL;

/* A detached <canvas> with its own backing size and a context, drawing state fresh. */
static int make_canvas(Canvas* c, uint32_t width, uint32_t height) {
    memset(c, 0, sizeof *c);
    c->width = width;
    c->height = height;
    if (kui_document_create_element(g_doc, "canvas", 0, &c->element) != KUI_OK) return 0;
    if (kui_canvas_set_backing_size(c->element, width, height) != KUI_OK) return 0;
    if (kui_canvas2d_get(c->element, &c->ctx) != KUI_OK) return 0;
    return 1;
}

static void free_canvas(Canvas* c) {
    if (c->ctx) kui_canvas2d_release(c->ctx);
    if (c->element) kui_element_release(c->element);
    memset(c, 0, sizeof *c);
}

/* The whole bitmap, tightly packed. */
static unsigned char* read_all(const Canvas* c, KuiCanvasPixelFormat format) {
    size_t bytes = (size_t)c->width * c->height * 4;
    unsigned char* buffer = (unsigned char*)malloc(bytes ? bytes : 1);
    if (!buffer) return NULL;
    memset(buffer, 0xCD, bytes);
    uint32_t w = 0, h = 0;
    if (kui_canvas_read_pixels(c->element, format, buffer, bytes, 0, &w, &h) != KUI_OK ||
        w != c->width || h != c->height) {
        free(buffer);
        return NULL;
    }
    return buffer;
}

static const unsigned char* at(const unsigned char* pixels, uint32_t width, uint32_t x, uint32_t y) {
    return pixels + ((size_t)y * width + x) * 4;
}

/* RGBA unpremultiplied pixel check; tol is the allowed per-channel difference. */
static int is_rgba(const unsigned char* pixels, uint32_t width, uint32_t x, uint32_t y, int r, int g, int b,
                   int a, int tol) {
    const unsigned char* p = at(pixels, width, x, y);
    return abs(p[0] - r) <= tol && abs(p[1] - g) <= tol && abs(p[2] - b) <= tol && abs(p[3] - a) <= tol;
}

/* Reads the canvas and tests one pixel; reports the pixel it saw when it differs. */
static int pixel_is(const Canvas* c, uint32_t x, uint32_t y, int r, int g, int b, int a, int tol,
                    const char* what) {
    unsigned char* pixels = read_all(c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    int ok = 0;
    if (pixels) {
        ok = is_rgba(pixels, c->width, x, y, r, g, b, a, tol);
        if (!ok) {
            const unsigned char* p = at(pixels, c->width, x, y);
            printf("  %s: pixel (%u,%u) is %d,%d,%d,%d, expected %d,%d,%d,%d\n", what, x, y, p[0], p[1],
                   p[2], p[3], r, g, b, a);
        }
        free(pixels);
    }
    return ok;
}

#define PIXEL(c, x, y, r, g, b, a, message) CHECK(pixel_is(&(c), x, y, r, g, b, a, 0, message), message)
#define CLEAR_PIXEL(c, x, y, message) PIXEL(c, x, y, 0, 0, 0, 0, message)

static int count_opaque(const Canvas* c) {
    unsigned char* pixels = read_all(c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    int n = 0;
    if (pixels) {
        for (size_t i = 3; i < (size_t)c->width * c->height * 4; i += 4) n += pixels[i] != 0;
        free(pixels);
    }
    return n;
}

static void clear(const Canvas* c) { kui_canvas2d_reset(c->ctx); }

/* --- 1. handles, backing size, no renderer --------------------------------------------------------- */

static void test_handles(void) {
    KuiElement* canvas = NULL;
    KuiElement* div = NULL;
    KuiCanvas2D* a = NULL;
    KuiCanvas2D* b = NULL;
    CHECK_OK(kui_document_create_element(g_doc, "canvas", 0, &canvas), "create canvas");
    CHECK_OK(kui_document_create_element(g_doc, "div", 0, &div), "create div");

    CHECK_STATUS(kui_canvas2d_get(NULL, &a), KUI_ERR_INVALID_ARG, "get: NULL element");
    CHECK_STATUS(kui_canvas2d_get(canvas, NULL), KUI_ERR_INVALID_ARG, "get: NULL out");
    CHECK_STATUS(kui_canvas2d_get(div, &a), KUI_ERR_INVALID_ARG, "get: not a canvas");
    CHECK(a == NULL, "a failed get leaves the output NULL");
    CHECK_OK(kui_canvas2d_get(canvas, &a), "get context");
    CHECK_OK(kui_canvas2d_get(canvas, &b), "get context again");
    CHECK(a != NULL && a == b, "one context per canvas: the same handle every time");
    CHECK_OK(kui_canvas2d_release(a), "release first reference");
    CHECK_OK(kui_canvas2d_release(b), "release second reference");
    CHECK_STATUS(kui_canvas2d_release(NULL), KUI_ERR_INVALID_ARG, "release: NULL");

    /* the handle keeps the canvas alive: drop the element handle first, draw through the context */
    CHECK_OK(kui_canvas2d_get(canvas, &a), "get before the element handle goes");
    kui_element_release(canvas);
    CHECK_OK(kui_canvas2d_set_fill_color(a, 0xff0000ffu), "context still usable after kui_element_release");
    CHECK_OK(kui_canvas2d_fill_rect(a, 0, 0, 4, 4), "draw after kui_element_release");
    CHECK_OK(kui_canvas2d_release(a), "release the last reference");
    kui_element_release(div);

    /* a document without a renderer has no bitmap to draw into */
    KuiDocument* headless = NULL;
    KuiElement* orphan = NULL;
    CHECK_OK(kui_document_create(&headless), "document without a window");
    if (headless) {
        CHECK_OK(kui_document_create_element(headless, "canvas", 0, &orphan), "canvas in a headless document");
        a = (KuiCanvas2D*)(void*)1;
        CHECK_STATUS(kui_canvas2d_get(orphan, &a), KUI_ERR_NOT_SUPPORTED, "get: no renderer");
        CHECK(a == NULL, "no renderer: output NULL");
        /* nothing locked the canvas to 2D, so an undrawn canvas still reads as transparent black */
        unsigned char px[4 * 4];
        memset(px, 0xAB, sizeof px);
        CHECK_OK(kui_canvas_set_backing_size(orphan, 2, 2), "backing size without a renderer");
        CHECK_OK(kui_canvas_read_pixels(orphan, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0, NULL, NULL),
                 "read an undrawn canvas");
        CHECK(px[0] == 0 && px[7] == 0 && px[15] == 0, "undrawn canvas reads as transparent black");
        if (orphan) kui_element_release(orphan);
        kui_document_release(headless);
    }
}

static void test_backing_size(void) {
    KuiElement* canvas = NULL;
    KuiElement* div = NULL;
    uint32_t w = 0, h = 0;
    CHECK_OK(kui_document_create_element(g_doc, "canvas", 0, &canvas), "create canvas");
    CHECK_OK(kui_document_create_element(g_doc, "div", 0, &div), "create div");
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "default size");
    CHECK(w == 300 && h == 150, "default canvas is 300 x 150");
    CHECK_OK(kui_canvas_set_backing_size(canvas, 64, 48), "set size");
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "read size back");
    CHECK(w == 64 && h == 48, "size read back");
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, NULL), "width only");
    CHECK_OK(kui_canvas_get_backing_size(canvas, NULL, &h), "height only");
    CHECK_STATUS(kui_canvas_get_backing_size(canvas, NULL, NULL), KUI_ERR_INVALID_ARG, "no output at all");
    CHECK_STATUS(kui_canvas_set_backing_size(canvas, 32769, 10), KUI_ERR_INVALID_ARG, "too wide");
    CHECK_STATUS(kui_canvas_set_backing_size(canvas, 10, 32769), KUI_ERR_INVALID_ARG, "too high");
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "size after a rejected set");
    CHECK(w == 64 && h == 48, "a rejected set changes nothing");
    CHECK_STATUS(kui_canvas_set_backing_size(div, 10, 10), KUI_ERR_INVALID_ARG, "set: not a canvas");
    CHECK_STATUS(kui_canvas_get_backing_size(div, &w, &h), KUI_ERR_INVALID_ARG, "get: not a canvas");
    CHECK_STATUS(kui_canvas_set_backing_size(NULL, 10, 10), KUI_ERR_INVALID_ARG, "set: NULL");

    /* changing the size clears the bitmap and resets the context state */
    KuiCanvas2D* ctx = NULL;
    CHECK_OK(kui_canvas2d_get(canvas, &ctx), "context for the resize check");
    kui_canvas2d_set_fill_color(ctx, 0xff0000ffu);
    kui_canvas2d_translate(ctx, 5, 5);
    kui_canvas2d_fill_rect(ctx, 0, 0, 64, 48);
    CHECK_OK(kui_canvas_set_backing_size(canvas, 32, 24), "shrink");
    KuiCanvasMatrix m;
    CHECK_OK(kui_canvas2d_get_transform(ctx, &m), "transform after a resize");
    CHECK(m.e == 0 && m.f == 0, "the transform is reset with the bitmap");
    kui_canvas2d_fill_rect(ctx, 0, 0, 1, 1); /* default fill is black, so a surviving red would show */
    unsigned char px[32 * 24 * 4];
    CHECK_OK(kui_canvas_read_pixels(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0, &w, &h),
             "read after the resize");
    CHECK(w == 32 && h == 24, "read_pixels reports the new size");
    CHECK(is_rgba(px, 32, 0, 0, 0, 0, 0, 255, 0), "the fill color was reset to black");
    CHECK(is_rgba(px, 32, 20, 20, 0, 0, 0, 0, 0), "the old content is gone");
    kui_canvas2d_release(ctx);
    kui_element_release(canvas);
    kui_element_release(div);
}

/* --- 2. rectangles, pixel formats, colors ------------------------------------------------------------ */

static void test_rects_and_formats(void) {
    Canvas c;
    CHECK(make_canvas(&c, 8, 4), "canvas");
    CHECK_OK(kui_canvas2d_set_fill_style_css(c.ctx, "#ff0000", 0), "css red");
    CHECK_OK(kui_canvas2d_fill_rect(c.ctx, 0, 0, 4, 4), "fill_rect");
    PIXEL(c, 0, 0, 255, 0, 0, 255, "red at the origin");
    PIXEL(c, 3, 3, 255, 0, 0, 255, "red at the last pixel of the rect");
    CLEAR_PIXEL(c, 4, 0, "pixel next to the rect is untouched");

    /* the same bytes in the premultiplied BGRA layout */
    unsigned char* bgra = read_all(&c, KUI_CANVAS_PIXEL_BGRA8_PREMUL);
    CHECK(bgra != NULL, "read BGRA");
    if (bgra) {
        const unsigned char* red = at(bgra, 8, 1, 1);
        CHECK(red[0] == 0 && red[1] == 0 && red[2] == 255 && red[3] == 255, "BGRA bytes of opaque red are 0 0 255 255");
        const unsigned char* none = at(bgra, 8, 6, 1);
        CHECK(none[0] == 0 && none[1] == 0 && none[2] == 0 && none[3] == 0, "BGRA bytes of nothing are zero");
        free(bgra);
    }

    /* a half-transparent color: straight in RGBA, premultiplied in BGRA */
    clear(&c);
    CHECK_OK(kui_canvas2d_set_fill_color(&*c.ctx, 0x0000ff80u), "0xRRGGBBAA color");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 8, 4);
    CHECK(pixel_is(&c, 2, 2, 0, 0, 255, 128, 1, "straight alpha"), "half-transparent blue, straight alpha");
    bgra = read_all(&c, KUI_CANVAS_PIXEL_BGRA8_PREMUL);
    if (bgra) {
        const unsigned char* p = at(bgra, 8, 2, 2);
        CHECK(abs(p[0] - 128) <= 1 && p[1] == 0 && p[2] == 0 && abs(p[3] - 128) <= 1,
              "premultiplied blue: B = A = 128");
        free(bgra);
    }

    /* clear_rect punches a hole; stroke_rect draws the outline only */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 8, 4);
    CHECK_OK(kui_canvas2d_clear_rect(c.ctx, 2, 1, 2, 2), "clear_rect");
    CLEAR_PIXEL(c, 2, 1, "cleared");
    PIXEL(c, 4, 1, 0, 255, 0, 255, "outside the cleared rect");
    clear(&c);
    kui_canvas2d_set_stroke_color(c.ctx, 0x0000ffffu);
    kui_canvas2d_set_line_width(c.ctx, 2);
    CHECK_OK(kui_canvas2d_stroke_rect(c.ctx, 2, 1, 4, 2), "stroke_rect");
    PIXEL(c, 2, 1, 0, 0, 255, 255, "stroke covers the outline");
    CLEAR_PIXEL(c, 7, 3, "nothing far from the rect");

    CHECK_STATUS(kui_canvas2d_fill_rect(c.ctx, NAN, 0, 1, 1), KUI_ERR_INVALID_ARG, "NaN coordinate");
    CHECK_STATUS(kui_canvas2d_fill_rect(c.ctx, 0, 0, INFINITY, 1), KUI_ERR_INVALID_ARG, "infinite size");
    CHECK_STATUS(kui_canvas2d_set_fill_style_css(c.ctx, "not a color", 0), KUI_ERR_PARSE, "bad css color");
    CHECK_STATUS(kui_canvas2d_set_fill_style_css(c.ctx, NULL, 0), KUI_ERR_INVALID_ARG, "NULL css");
    free_canvas(&c);
}

/* --- 3. state stack, transform ----------------------------------------------------------------------- */

static void test_state_and_transform(void) {
    Canvas c;
    CHECK(make_canvas(&c, 16, 8), "canvas");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    CHECK_OK(kui_canvas2d_save(c.ctx), "save");
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 2, 2);
    CHECK_OK(kui_canvas2d_restore(c.ctx), "restore");
    kui_canvas2d_fill_rect(c.ctx, 4, 0, 2, 2);
    PIXEL(c, 0, 0, 0, 255, 0, 255, "drawn with the saved-over color");
    PIXEL(c, 4, 0, 255, 0, 0, 255, "restore brought the red fill back");
    CHECK_OK(kui_canvas2d_restore(c.ctx), "restore on an empty stack is a no-op");
    kui_canvas2d_fill_rect(c.ctx, 8, 0, 2, 2);
    PIXEL(c, 8, 0, 255, 0, 0, 255, "still red after the extra restore");

    /* translate / scale / set_transform / get_transform / reset_transform */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x0000ffffu);
    CHECK_OK(kui_canvas2d_translate(c.ctx, 3, 2), "translate");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 1, 1);
    PIXEL(c, 3, 2, 0, 0, 255, 255, "translated pixel");
    CLEAR_PIXEL(c, 0, 0, "nothing at the untranslated position");
    KuiCanvasMatrix m;
    CHECK_OK(kui_canvas2d_get_transform(c.ctx, &m), "get_transform");
    CHECK(m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && m.e == 3 && m.f == 2, "translation matrix");
    CHECK_OK(kui_canvas2d_reset_transform(c.ctx), "reset_transform");
    KuiCanvasMatrix scale2 = {2, 0, 0, 2, 0, 0};
    CHECK_OK(kui_canvas2d_set_transform(c.ctx, &scale2), "set_transform");
    kui_canvas2d_fill_rect(c.ctx, 5, 2, 1, 1); /* covers device pixels x 10..11, y 4..5 */
    PIXEL(c, 11, 5, 0, 0, 255, 255, "scaled rect covers 2 x 2 device pixels");
    CLEAR_PIXEL(c, 12, 5, "and not a third");
    KuiCanvasMatrix shift = {1, 0, 0, 1, 1, 0};
    CHECK_OK(kui_canvas2d_transform(c.ctx, &shift), "transform multiplies");
    CHECK_OK(kui_canvas2d_get_transform(c.ctx, &m), "get_transform after transform");
    CHECK(m.a == 2 && m.d == 2 && m.e == 2 && m.f == 0, "scale(2) then translate(1, 0) = e of 2");
    kui_canvas2d_reset_transform(c.ctx);
    CHECK_OK(kui_canvas2d_rotate(c.ctx, PI / 2), "rotate");
    CHECK_OK(kui_canvas2d_get_transform(c.ctx, &m), "get_transform after rotate");
    CHECK(fabsf(m.a) < 1e-5f && fabsf(m.b - 1) < 1e-5f && fabsf(m.c + 1) < 1e-5f && fabsf(m.d) < 1e-5f,
          "quarter turn matrix");
    kui_canvas2d_reset_transform(c.ctx);
    CHECK_OK(kui_canvas2d_scale(c.ctx, 3, 4), "scale");
    kui_canvas2d_get_transform(c.ctx, &m);
    CHECK(m.a == 3 && m.d == 4, "scale matrix");

    CHECK_STATUS(kui_canvas2d_translate(c.ctx, NAN, 0), KUI_ERR_INVALID_ARG, "translate NaN");
    CHECK_STATUS(kui_canvas2d_rotate(c.ctx, INFINITY), KUI_ERR_INVALID_ARG, "rotate infinity");
    KuiCanvasMatrix bad = {1, 0, 0, NAN, 0, 0};
    CHECK_STATUS(kui_canvas2d_set_transform(c.ctx, &bad), KUI_ERR_INVALID_ARG, "NaN matrix");
    CHECK_STATUS(kui_canvas2d_transform(c.ctx, NULL), KUI_ERR_INVALID_ARG, "NULL matrix");
    CHECK_STATUS(kui_canvas2d_get_transform(c.ctx, NULL), KUI_ERR_INVALID_ARG, "NULL out matrix");
    kui_canvas2d_get_transform(c.ctx, &m);
    CHECK(m.a == 3 && m.d == 4, "rejected calls leave the matrix alone");
    free_canvas(&c);
}

/* --- 4. line style, compositing, shadow --------------------------------------------------------------- */

static void test_line_style(void) {
    Canvas c;
    CHECK(make_canvas(&c, 16, 8), "canvas");
    kui_canvas2d_set_stroke_color(c.ctx, 0x000000ffu);
    CHECK_OK(kui_canvas2d_set_line_width(c.ctx, 1), "line width");
    float dash[2] = {4, 4};
    CHECK_OK(kui_canvas2d_set_line_dash(c.ctx, dash, 2), "line dash");
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, 0, 5.5f);
    kui_canvas2d_line_to(c.ctx, 16, 5.5f);
    kui_canvas2d_stroke(c.ctx);
    unsigned char* row = read_all(&c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    CHECK(row && at(row, 16, 1, 5)[3] == 255 && at(row, 16, 5, 5)[3] == 0 && at(row, 16, 9, 5)[3] == 255 &&
              at(row, 16, 13, 5)[3] == 0,
          "dash 4 on / 4 off along the row");
    free(row);

    /* the offset moves the pattern: starting 4 in means starting in the gap */
    clear(&c);
    kui_canvas2d_set_stroke_color(c.ctx, 0x000000ffu);
    kui_canvas2d_set_line_dash(c.ctx, dash, 2);
    CHECK_OK(kui_canvas2d_set_line_dash_offset(c.ctx, 4), "dash offset");
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, 0, 5.5f);
    kui_canvas2d_line_to(c.ctx, 16, 5.5f);
    kui_canvas2d_stroke(c.ctx);
    row = read_all(&c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    CHECK(row && at(row, 16, 1, 5)[3] == 0 && at(row, 16, 5, 5)[3] == 255 && at(row, 16, 9, 5)[3] == 0,
          "offset 4 swaps dash and gap");
    free(row);

    /* an empty list clears the dash; odd lists repeat; negative entries are rejected */
    clear(&c);
    CHECK_OK(kui_canvas2d_set_line_dash(c.ctx, NULL, 0), "clear the dash");
    float odd[3] = {2, 1, 1};
    CHECK_OK(kui_canvas2d_set_line_dash(c.ctx, odd, 3), "odd list");
    float negative[2] = {2, -1};
    CHECK_STATUS(kui_canvas2d_set_line_dash(c.ctx, negative, 2), KUI_ERR_INVALID_ARG, "negative dash entry");
    CHECK_STATUS(kui_canvas2d_set_line_dash(c.ctx, NULL, 2), KUI_ERR_INVALID_ARG, "count without a list");

    CHECK_OK(kui_canvas2d_set_line_cap(c.ctx, KUI_CANVAS_LINE_CAP_ROUND), "cap round");
    CHECK_OK(kui_canvas2d_set_line_cap(c.ctx, KUI_CANVAS_LINE_CAP_SQUARE), "cap square");
    CHECK_STATUS(kui_canvas2d_set_line_cap(c.ctx, (KuiCanvasLineCap)7), KUI_ERR_INVALID_ARG, "cap out of range");
    CHECK_OK(kui_canvas2d_set_line_join(c.ctx, KUI_CANVAS_LINE_JOIN_BEVEL), "join bevel");
    CHECK_STATUS(kui_canvas2d_set_line_join(c.ctx, (KuiCanvasLineJoin)-1), KUI_ERR_INVALID_ARG, "join out of range");
    CHECK_OK(kui_canvas2d_set_miter_limit(c.ctx, 5), "miter limit");
    CHECK_STATUS(kui_canvas2d_set_miter_limit(c.ctx, 0), KUI_ERR_INVALID_ARG, "miter limit 0");
    CHECK_STATUS(kui_canvas2d_set_line_width(c.ctx, 0), KUI_ERR_INVALID_ARG, "line width 0");
    CHECK_STATUS(kui_canvas2d_set_line_width(c.ctx, -2), KUI_ERR_INVALID_ARG, "negative line width");
    CHECK_STATUS(kui_canvas2d_set_line_dash_offset(c.ctx, NAN), KUI_ERR_INVALID_ARG, "NaN dash offset");

    /* a square cap extends the line by half its width; a butt cap does not */
    clear(&c);
    kui_canvas2d_set_stroke_color(c.ctx, 0x000000ffu);
    kui_canvas2d_set_line_width(c.ctx, 4);
    kui_canvas2d_set_line_cap(c.ctx, KUI_CANVAS_LINE_CAP_SQUARE);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, 6, 4);
    kui_canvas2d_line_to(c.ctx, 10, 4);
    kui_canvas2d_stroke(c.ctx);
    PIXEL(c, 4, 4, 0, 0, 0, 255, "square cap reaches 2 px before the start");
    PIXEL(c, 11, 3, 0, 0, 0, 255, "and 2 px past the end");
    CLEAR_PIXEL(c, 3, 4, "but no further");
    free_canvas(&c);
}

static void test_compositing_and_shadow(void) {
    Canvas c;
    CHECK(make_canvas(&c, 12, 8), "canvas");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 6, 8);
    CHECK_OK(kui_canvas2d_set_composite_op(c.ctx, KUI_CANVAS_COMPOSITE_DESTINATION_OVER), "destination-over");
    kui_canvas2d_set_fill_color(c.ctx, 0x0000ffffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 12, 8);
    PIXEL(c, 2, 2, 255, 0, 0, 255, "destination-over keeps what was there");
    PIXEL(c, 9, 2, 0, 0, 255, 255, "and fills only the empty part");
    CHECK_STATUS(kui_canvas2d_set_composite_op(c.ctx, (KuiCanvasCompositeOp)26), KUI_ERR_INVALID_ARG,
                 "one past the last operation");
    CHECK_STATUS(kui_canvas2d_set_composite_op(c.ctx, (KuiCanvasCompositeOp)-1), KUI_ERR_INVALID_ARG,
                 "negative operation");
    CHECK_OK(kui_canvas2d_set_composite_op(c.ctx, KUI_CANVAS_COMPOSITE_LUMINOSITY), "last operation");

    clear(&c);
    CHECK_OK(kui_canvas2d_set_global_alpha(c.ctx, 0.5f), "global alpha");
    kui_canvas2d_set_fill_color(c.ctx, 0x0000ffffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 4, 4);
    CHECK(pixel_is(&c, 1, 1, 0, 0, 255, 128, 1, "alpha"), "global alpha 0.5 gives alpha 128");
    CHECK_STATUS(kui_canvas2d_set_global_alpha(c.ctx, 1.5f), KUI_ERR_INVALID_ARG, "alpha above 1");
    CHECK_STATUS(kui_canvas2d_set_global_alpha(c.ctx, -0.1f), KUI_ERR_INVALID_ARG, "alpha below 0");
    CHECK_STATUS(kui_canvas2d_set_global_alpha(c.ctx, NAN), KUI_ERR_INVALID_ARG, "alpha NaN");

    /* a hard shadow (no blur) offset 4 px to the right */
    clear(&c);
    CHECK_OK(kui_canvas2d_set_shadow(c.ctx, 0, 4, 0, 0x000000ffu), "shadow");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_fill_rect(c.ctx, 1, 2, 3, 3);
    PIXEL(c, 2, 3, 255, 0, 0, 255, "the shape itself");
    PIXEL(c, 6, 3, 0, 0, 0, 255, "its shadow, 4 px right");
    CLEAR_PIXEL(c, 10, 3, "nothing further right");
    CHECK_OK(kui_canvas2d_set_shadow(c.ctx, 0, 0, 0, 0), "shadow off");
    kui_canvas2d_fill_rect(c.ctx, 1, 6, 3, 1);
    CLEAR_PIXEL(c, 5, 6, "no shadow once it is off");
    CHECK_STATUS(kui_canvas2d_set_shadow(c.ctx, -1, 0, 0, 0), KUI_ERR_INVALID_ARG, "negative blur");
    CHECK_STATUS(kui_canvas2d_set_shadow(c.ctx, 0, NAN, 0, 0), KUI_ERR_INVALID_ARG, "NaN offset");
    CHECK_OK(kui_canvas2d_set_image_smoothing(c.ctx, 0), "smoothing off");
    CHECK_OK(kui_canvas2d_set_image_smoothing(c.ctx, 1), "smoothing on");
    free_canvas(&c);
}

/* --- 5. the current path ---------------------------------------------------------------------------- */

static void test_current_path(void) {
    Canvas c;
    CHECK(make_canvas(&c, 16, 16), "canvas");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);

    /* triangle */
    CHECK_OK(kui_canvas2d_begin_path(c.ctx), "begin_path");
    kui_canvas2d_move_to(c.ctx, 1, 1);
    kui_canvas2d_line_to(c.ctx, 15, 1);
    kui_canvas2d_line_to(c.ctx, 1, 15);
    CHECK_OK(kui_canvas2d_close_path(c.ctx), "close_path");
    CHECK_OK(kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO), "fill");
    PIXEL(c, 3, 3, 255, 0, 0, 255, "inside the triangle");
    CLEAR_PIXEL(c, 13, 13, "outside the triangle");

    /* nonzero keeps the inner square filled, evenodd cuts it out */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_rect(c.ctx, 0, 0, 16, 16);
    kui_canvas2d_rect(c.ctx, 4, 4, 8, 8);
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
    PIXEL(c, 8, 8, 0, 255, 0, 255, "nonzero: the nested square is filled");
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_rect(c.ctx, 0, 0, 16, 16);
    kui_canvas2d_rect(c.ctx, 4, 4, 8, 8);
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_EVENODD);
    CLEAR_PIXEL(c, 8, 8, "evenodd: the nested square is a hole");
    PIXEL(c, 1, 1, 0, 255, 0, 255, "evenodd: the ring is filled");

    /* arc: a filled circle */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x0000ffffu);
    kui_canvas2d_begin_path(c.ctx);
    CHECK_OK(kui_canvas2d_arc(c.ctx, 8, 8, 6, 0, 2 * PI, 0), "arc");
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
    PIXEL(c, 8, 8, 0, 0, 255, 255, "circle center");
    CLEAR_PIXEL(c, 0, 0, "circle corner stays clear");
    CHECK_STATUS(kui_canvas2d_arc(c.ctx, 8, 8, -1, 0, 1, 0), KUI_ERR_INVALID_ARG, "negative arc radius");
    CHECK_STATUS(kui_canvas2d_arc(c.ctx, 8, 8, 1, NAN, 1, 0), KUI_ERR_INVALID_ARG, "NaN arc angle");
    CHECK_OK(kui_canvas2d_arc(c.ctx, 8, 8, 6, 0, PI, 1), "counterclockwise arc");

    /* ellipse: wider than tall */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0xff00ffffu);
    kui_canvas2d_begin_path(c.ctx);
    CHECK_OK(kui_canvas2d_ellipse(c.ctx, 8, 8, 7, 3, 0, 0, 2 * PI, 0), "ellipse");
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
    PIXEL(c, 2, 8, 255, 0, 255, 255, "inside the long axis");
    CLEAR_PIXEL(c, 8, 2, "outside the short axis");
    CHECK_STATUS(kui_canvas2d_ellipse(c.ctx, 8, 8, -1, 3, 0, 0, 1, 0), KUI_ERR_INVALID_ARG, "negative rx");
    CHECK_STATUS(kui_canvas2d_ellipse(c.ctx, 8, 8, 1, -3, 0, 0, 1, 0), KUI_ERR_INVALID_ARG, "negative ry");

    /* round_rect: 1, 2, 3 and 4 radii follow the CSS corner order */
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    {
        const float one[1] = {6};
        clear(&c);
        kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
        kui_canvas2d_begin_path(c.ctx);
        CHECK_OK(kui_canvas2d_round_rect(c.ctx, 0, 0, 16, 16, one, 1), "round_rect, one radius");
        kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
        CLEAR_PIXEL(c, 0, 0, "1: top-left rounded");
        CLEAR_PIXEL(c, 15, 15, "1: bottom-right rounded");
        PIXEL(c, 8, 8, 255, 0, 0, 255, "1: center filled");
    }
    {
        const float two[2] = {8, 0};
        clear(&c);
        kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
        kui_canvas2d_begin_path(c.ctx);
        CHECK_OK(kui_canvas2d_round_rect(c.ctx, 0, 0, 16, 16, two, 2), "round_rect, two radii");
        kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
        CLEAR_PIXEL(c, 0, 0, "2: top-left rounded");
        CLEAR_PIXEL(c, 15, 15, "2: bottom-right rounded");
        PIXEL(c, 15, 0, 255, 0, 0, 255, "2: top-right square");
        PIXEL(c, 0, 15, 255, 0, 0, 255, "2: bottom-left square");
    }
    {
        const float three[3] = {8, 0, 0};
        clear(&c);
        kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
        kui_canvas2d_begin_path(c.ctx);
        CHECK_OK(kui_canvas2d_round_rect(c.ctx, 0, 0, 16, 16, three, 3), "round_rect, three radii");
        kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
        CLEAR_PIXEL(c, 0, 0, "3: top-left rounded");
        PIXEL(c, 15, 0, 255, 0, 0, 255, "3: top-right square");
        PIXEL(c, 15, 15, 255, 0, 0, 255, "3: bottom-right square");
        PIXEL(c, 0, 15, 255, 0, 0, 255, "3: bottom-left square");
    }
    {
        const float four[4] = {0, 0, 8, 0};
        clear(&c);
        kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
        kui_canvas2d_begin_path(c.ctx);
        CHECK_OK(kui_canvas2d_round_rect(c.ctx, 0, 0, 16, 16, four, 4), "round_rect, four radii");
        kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
        PIXEL(c, 0, 0, 255, 0, 0, 255, "4: top-left square");
        PIXEL(c, 15, 0, 255, 0, 0, 255, "4: top-right square");
        CLEAR_PIXEL(c, 15, 15, "4: only the bottom-right is rounded");
        PIXEL(c, 0, 15, 255, 0, 0, 255, "4: bottom-left square");
        const float five[5] = {1, 1, 1, 1, 1};
        const float neg[1] = {-1};
        CHECK_STATUS(kui_canvas2d_round_rect(c.ctx, 0, 0, 4, 4, five, 5), KUI_ERR_INVALID_ARG, "five radii");
        CHECK_STATUS(kui_canvas2d_round_rect(c.ctx, 0, 0, 4, 4, four, 0), KUI_ERR_INVALID_ARG, "no radii");
        CHECK_STATUS(kui_canvas2d_round_rect(c.ctx, 0, 0, 4, 4, NULL, 1), KUI_ERR_INVALID_ARG, "NULL radii");
        CHECK_STATUS(kui_canvas2d_round_rect(c.ctx, 0, 0, 4, 4, neg, 1), KUI_ERR_INVALID_ARG, "negative radius");
    }

    /* stroke a line, then clip */
    clear(&c);
    kui_canvas2d_set_stroke_color(c.ctx, 0x000000ffu);
    kui_canvas2d_set_line_width(c.ctx, 1);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, 0, 5.5f);
    kui_canvas2d_line_to(c.ctx, 16, 5.5f);
    CHECK_OK(kui_canvas2d_stroke(c.ctx), "stroke");
    PIXEL(c, 8, 5, 0, 0, 0, 255, "a one-pixel line on the half-pixel row");
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_rect(c.ctx, 0, 0, 4, 4);
    CHECK_OK(kui_canvas2d_clip(c.ctx, KUI_CANVAS_FILL_NONZERO), "clip");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 16, 16);
    PIXEL(c, 2, 2, 255, 0, 0, 255, "inside the clip");
    CLEAR_PIXEL(c, 8, 8, "outside the clip");

    /* the curve calls draw something and validate their numbers */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, 1, 8);
    CHECK_OK(kui_canvas2d_quadratic_curve_to(c.ctx, 8, 0, 15, 8), "quadratic_curve_to");
    CHECK_OK(kui_canvas2d_bezier_curve_to(c.ctx, 12, 14, 4, 14, 1, 8), "bezier_curve_to");
    CHECK_OK(kui_canvas2d_arc_to(c.ctx, 1, 1, 8, 1, 2), "arc_to");
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
    CHECK(count_opaque(&c) > 40, "the curve shape was filled");
    CHECK_STATUS(kui_canvas2d_arc_to(c.ctx, 1, 1, 8, 1, -2), KUI_ERR_INVALID_ARG, "negative arc_to radius");
    CHECK_STATUS(kui_canvas2d_quadratic_curve_to(c.ctx, NAN, 0, 1, 1), KUI_ERR_INVALID_ARG, "NaN control point");
    CHECK_STATUS(kui_canvas2d_bezier_curve_to(c.ctx, 0, 0, 0, 0, 0, INFINITY), KUI_ERR_INVALID_ARG,
                 "infinite end point");
    CHECK_STATUS(kui_canvas2d_fill(c.ctx, (KuiCanvasFillRule)5), KUI_ERR_INVALID_ARG, "fill rule out of range");
    CHECK_STATUS(kui_canvas2d_clip(c.ctx, (KuiCanvasFillRule)-1), KUI_ERR_INVALID_ARG, "clip rule out of range");
    free_canvas(&c);
}

/* --- 6. path objects and the batched verb stream ------------------------------------------------------ */

static void test_path_objects(void) {
    Canvas c;
    KuiCanvasPath* path = NULL;
    CHECK(make_canvas(&c, 16, 16), "canvas");
    CHECK_STATUS(kui_canvas_path_create(NULL), KUI_ERR_INVALID_ARG, "path_create: NULL out");
    CHECK_OK(kui_canvas_path_create(&path), "path_create");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);

    const uint8_t rect_verb[1] = {KUI_CANVAS_PATH_RECT};
    const float rect_points[4] = {2, 2, 6, 6};
    CHECK_OK(kui_canvas_path_append(path, rect_verb, 1, rect_points, 4), "append a rectangle");
    CHECK_OK(kui_canvas2d_fill_path(c.ctx, path, KUI_CANVAS_FILL_NONZERO), "fill_path");
    PIXEL(c, 4, 4, 255, 0, 0, 255, "inside the path rectangle");
    CLEAR_PIXEL(c, 10, 10, "outside it");

    /* a rejected stream adds nothing, not even the verbs before the bad one */
    const uint8_t two_verbs[2] = {KUI_CANVAS_PATH_RECT, 77};
    const float second_rect[4] = {9, 9, 4, 4};
    CHECK_STATUS(kui_canvas_path_append(path, two_verbs, 2, second_rect, 4), KUI_ERR_INVALID_ARG, "unknown verb");
    const float short_points[3] = {9, 9, 4};
    CHECK_STATUS(kui_canvas_path_append(path, rect_verb, 1, short_points, 3), KUI_ERR_INVALID_ARG,
                 "too few floats");
    const float long_points[5] = {9, 9, 4, 4, 0};
    CHECK_STATUS(kui_canvas_path_append(path, rect_verb, 1, long_points, 5), KUI_ERR_INVALID_ARG,
                 "trailing floats");
    const float nan_points[4] = {9, 9, NAN, 4};
    CHECK_STATUS(kui_canvas_path_append(path, rect_verb, 1, nan_points, 4), KUI_ERR_INVALID_ARG, "NaN float");
    const uint8_t arc_verb[1] = {KUI_CANVAS_PATH_ARC};
    const float negative_arc[6] = {5, 5, -1, 0, 1, 0};
    CHECK_STATUS(kui_canvas_path_append(path, arc_verb, 1, negative_arc, 6), KUI_ERR_INVALID_ARG,
                 "negative arc radius");
    CHECK_STATUS(kui_canvas_path_append(path, NULL, 1, rect_points, 4), KUI_ERR_INVALID_ARG, "verbs NULL");
    CHECK_STATUS(kui_canvas_path_append(path, rect_verb, 1, NULL, 4), KUI_ERR_INVALID_ARG, "points NULL");
    CHECK_OK(kui_canvas_path_append(path, NULL, 0, NULL, 0), "an empty stream is fine");
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_fill_path(c.ctx, path, KUI_CANVAS_FILL_NONZERO);
    CLEAR_PIXEL(c, 10, 10, "the rejected rectangle never reached the path");
    PIXEL(c, 4, 4, 255, 0, 0, 255, "the first rectangle is still there");

    /* SVG data */
    KuiCanvasPath* svg = NULL;
    kui_canvas_path_create(&svg);
    const char* square = "M 10 10 L 14 10 L 14 14 L 10 14 Z";
    CHECK_OK(kui_canvas_path_add_svg(svg, square, 0), "add_svg");
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_fill_path(c.ctx, svg, KUI_CANVAS_FILL_NONZERO);
    PIXEL(c, 12, 12, 0, 255, 0, 255, "svg square");
    CHECK_STATUS(kui_canvas_path_add_svg(svg, "M 0 0 L 5", 0), KUI_ERR_PARSE, "svg with a missing coordinate");
    CHECK_STATUS(kui_canvas_path_add_svg(svg, "M 0 0 Q 5 5 7 7 !", 0), KUI_ERR_PARSE, "svg with a stray character");
    CHECK_STATUS(kui_canvas_path_add_svg(svg, NULL, 0), KUI_ERR_INVALID_ARG, "svg NULL");
    CHECK_OK(kui_canvas_path_add_svg(svg, "m0 0 h2 v2 h-2 z", 0), "relative commands");
    CHECK_OK(kui_canvas_path_add_svg(svg, "M0 0 L1e1 0", 0), "exponent numbers");
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_fill_path(c.ctx, svg, KUI_CANVAS_FILL_NONZERO);
    CLEAR_PIXEL(c, 5, 12, "the failed svg strings left nothing behind");

    /* stroke_path and clip_path */
    KuiCanvasPath* line = NULL;
    kui_canvas_path_create(&line);
    const uint8_t line_verbs[2] = {KUI_CANVAS_PATH_MOVE_TO, KUI_CANVAS_PATH_LINE_TO};
    const float line_points[4] = {0, 3.5f, 16, 3.5f};
    kui_canvas_path_append(line, line_verbs, 2, line_points, 4);
    clear(&c);
    kui_canvas2d_set_stroke_color(c.ctx, 0x0000ffffu);
    kui_canvas2d_set_line_width(c.ctx, 1);
    CHECK_OK(kui_canvas2d_stroke_path(c.ctx, line), "stroke_path");
    PIXEL(c, 8, 3, 0, 0, 255, 255, "stroked path row");
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    CHECK_OK(kui_canvas2d_clip_path(c.ctx, path, KUI_CANVAS_FILL_NONZERO), "clip_path");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 16, 16);
    PIXEL(c, 4, 4, 255, 0, 0, 255, "inside the clip path");
    CLEAR_PIXEL(c, 12, 12, "outside the clip path");
    /* the current path was not touched by the path-object calls */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_fill_path(c.ctx, path, KUI_CANVAS_FILL_NONZERO);
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
    CHECK(count_opaque(&c) == 36, "only the 6 x 6 path rectangle was drawn");
    CHECK_STATUS(kui_canvas2d_fill_path(c.ctx, NULL, KUI_CANVAS_FILL_NONZERO), KUI_ERR_INVALID_ARG, "fill_path NULL");
    CHECK_STATUS(kui_canvas2d_fill_path(c.ctx, path, (KuiCanvasFillRule)9), KUI_ERR_INVALID_ARG, "fill_path rule");
    CHECK_STATUS(kui_canvas2d_stroke_path(c.ctx, NULL), KUI_ERR_INVALID_ARG, "stroke_path NULL");
    CHECK_STATUS(kui_canvas2d_clip_path(c.ctx, NULL, KUI_CANVAS_FILL_NONZERO), KUI_ERR_INVALID_ARG, "clip_path NULL");

    CHECK_OK(kui_canvas_path_release(line), "release line");
    CHECK_OK(kui_canvas_path_release(svg), "release svg");
    CHECK_OK(kui_canvas_path_release(path), "release path");
    CHECK_STATUS(kui_canvas_path_release(NULL), KUI_ERR_INVALID_ARG, "release NULL path");
    free_canvas(&c);
}

/* One batched stream must draw exactly what the same calls made one by one draw. */
static void test_batched_append_equals_single_calls(void) {
    Canvas batched, single;
    CHECK(make_canvas(&batched, 48, 32), "batched canvas");
    CHECK(make_canvas(&single, 48, 32), "single-call canvas");
    const uint8_t verbs[] = {KUI_CANVAS_PATH_MOVE_TO,  KUI_CANVAS_PATH_LINE_TO, KUI_CANVAS_PATH_QUAD_TO,
                             KUI_CANVAS_PATH_CUBIC_TO, KUI_CANVAS_PATH_ARC,     KUI_CANVAS_PATH_ARC_TO,
                             KUI_CANVAS_PATH_ELLIPSE,  KUI_CANVAS_PATH_RECT,    KUI_CANVAS_PATH_ROUND_RECT,
                             KUI_CANVAS_PATH_CLOSE};
    const float points[] = {2,  2,                          /* move */
                            20, 4,                          /* line */
                            30, 2,  40, 10,                 /* quad */
                            44, 20, 36, 28, 30, 20,         /* cubic */
                            16, 20, 5,  0,  PI, 1,          /* arc, counterclockwise */
                            4,  12, 12, 12, 3,              /* arc_to */
                            30, 16, 6,  3,  0.3f, 0, 2 * PI, 0, /* ellipse */
                            1,  24, 8,  6,                  /* rect */
                            10, 24, 12, 6,  1, 2, 3, 4};    /* round_rect */
    for (int pass = 0; pass < 2; ++pass) {
        Canvas* c = pass == 0 ? &batched : &single;
        kui_canvas2d_set_fill_color(c->ctx, 0x2060c0ffu);
        kui_canvas2d_set_stroke_color(c->ctx, 0xffcc00ffu);
        kui_canvas2d_set_line_width(c->ctx, 1.5f);
        kui_canvas2d_translate(c->ctx, 1, 1); /* the transform applies to appended points too */
        kui_canvas2d_begin_path(c->ctx);
    }
    CHECK_OK(kui_canvas2d_append_path(batched.ctx, verbs, sizeof verbs, points, sizeof points / sizeof points[0]),
             "append_path");
    KuiCanvas2D* s = single.ctx;
    kui_canvas2d_move_to(s, 2, 2);
    kui_canvas2d_line_to(s, 20, 4);
    kui_canvas2d_quadratic_curve_to(s, 30, 2, 40, 10);
    kui_canvas2d_bezier_curve_to(s, 44, 20, 36, 28, 30, 20);
    kui_canvas2d_arc(s, 16, 20, 5, 0, PI, 1);
    kui_canvas2d_arc_to(s, 4, 12, 12, 12, 3);
    kui_canvas2d_ellipse(s, 30, 16, 6, 3, 0.3f, 0, 2 * PI, 0);
    kui_canvas2d_rect(s, 1, 24, 8, 6);
    {
        const float radii[4] = {1, 2, 3, 4};
        kui_canvas2d_round_rect(s, 10, 24, 12, 6, radii, 4);
    }
    kui_canvas2d_close_path(s);
    for (int pass = 0; pass < 2; ++pass) {
        Canvas* c = pass == 0 ? &batched : &single;
        kui_canvas2d_fill(c->ctx, KUI_CANVAS_FILL_EVENODD);
        kui_canvas2d_stroke(c->ctx);
    }
    unsigned char* a = read_all(&batched, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    unsigned char* b = read_all(&single, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    CHECK(a && b && memcmp(a, b, 48 * 32 * 4) == 0, "one append_path draws the same bytes as the single calls");
    CHECK(count_opaque(&batched) > 150, "and the scene is not blank");
    free(a);
    free(b);
    CHECK_STATUS(kui_canvas2d_append_path(batched.ctx, verbs, 3, points, 4), KUI_ERR_INVALID_ARG,
                 "append_path checks the float count too");
    free_canvas(&batched);
    free_canvas(&single);
}

/* --- 7. gradients ------------------------------------------------------------------------------------ */

static void test_gradients(void) {
    Canvas c;
    KuiCanvasGradient* g = NULL;
    CHECK(make_canvas(&c, 16, 16), "canvas");
    CHECK_STATUS(kui_canvas_gradient_create_linear(0, 0, 16, 0, NULL), KUI_ERR_INVALID_ARG, "create: NULL out");
    CHECK_STATUS(kui_canvas_gradient_create_linear(NAN, 0, 16, 0, &g), KUI_ERR_INVALID_ARG, "create: NaN");
    CHECK_OK(kui_canvas_gradient_create_linear(0, 0, 16, 0, &g), "linear gradient");
    CHECK_OK(kui_canvas_gradient_add_color_stop(g, 0, 0xff0000ffu), "stop 0");
    CHECK_OK(kui_canvas_gradient_add_color_stop(g, 1, 0x0000ffffu), "stop 1");
    CHECK_STATUS(kui_canvas_gradient_add_color_stop(g, 1.5f, 0), KUI_ERR_INVALID_ARG, "offset above 1");
    CHECK_STATUS(kui_canvas_gradient_add_color_stop(g, -0.5f, 0), KUI_ERR_INVALID_ARG, "offset below 0");
    CHECK_STATUS(kui_canvas_gradient_add_color_stop(g, NAN, 0), KUI_ERR_INVALID_ARG, "offset NaN");
    CHECK_OK(kui_canvas2d_set_fill_gradient(c.ctx, g), "set_fill_gradient");
    /* the context owns its own reference: dropping ours changes nothing */
    CHECK_OK(kui_canvas_gradient_release(g), "release the gradient right after setting it");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 16, 16);
    /* worked out by hand: pixel x samples t = (x + 0.5) / 16, color = red * (1 - t) + blue * t */
    CHECK(pixel_is(&c, 0, 8, 247, 0, 8, 255, 6, "left"), "left edge is almost red");
    CHECK(pixel_is(&c, 8, 8, 119, 0, 136, 255, 6, "middle"), "the middle is the average (t = 0.53)");
    CHECK(pixel_is(&c, 15, 8, 8, 0, 247, 255, 6, "right"), "right edge is almost blue");

    /* radial: red in the middle, blue at the rim */
    clear(&c);
    CHECK_STATUS(kui_canvas_gradient_create_radial(8, 8, -1, 8, 8, 8, &g), KUI_ERR_INVALID_ARG, "negative radius");
    CHECK_OK(kui_canvas_gradient_create_radial(8, 8, 0, 8, 8, 8, &g), "radial gradient");
    kui_canvas_gradient_add_color_stop(g, 0, 0xff0000ffu);
    kui_canvas_gradient_add_color_stop(g, 1, 0x0000ffffu);
    kui_canvas2d_set_fill_gradient(c.ctx, g);
    kui_canvas_gradient_release(g);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 16, 16);
    /* pixel (8,8) has its centre 0.707 from the gradient centre: t = 0.707 / 8 = 0.088, red 232, blue 23 */
    CHECK(pixel_is(&c, 8, 8, 232, 0, 23, 255, 3, "center"), "radial center is almost red");
    /* pixel (15,8): distance 7.516, t = 0.94, red 15, blue 240 */
    CHECK(pixel_is(&c, 15, 8, 15, 0, 240, 255, 4, "rim"), "radial rim is almost blue");

    /* conic and the stroke slot */
    clear(&c);
    CHECK_OK(kui_canvas_gradient_create_conic(0, 8, 8, &g), "conic gradient");
    kui_canvas_gradient_add_color_stop(g, 0, 0x00ff00ffu);
    kui_canvas_gradient_add_color_stop(g, 1, 0xff00ffffu);
    CHECK_OK(kui_canvas2d_set_stroke_gradient(c.ctx, g), "set_stroke_gradient");
    kui_canvas_gradient_release(g);
    kui_canvas2d_set_line_width(c.ctx, 3);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_arc(c.ctx, 8, 8, 6, 0, 2 * PI, 0);
    kui_canvas2d_stroke(c.ctx);
    CHECK(count_opaque(&c) > 80, "the conic stroke drew a ring");
    CLEAR_PIXEL(c, 8, 8, "and not the middle");

    CHECK_STATUS(kui_canvas2d_set_fill_gradient(c.ctx, NULL), KUI_ERR_INVALID_ARG, "set gradient NULL");
    CHECK_STATUS(kui_canvas_gradient_release(NULL), KUI_ERR_INVALID_ARG, "release NULL gradient");
    free_canvas(&c);
}

/* --- 8. text ----------------------------------------------------------------------------------------- */

static void test_text(void) {
    Canvas c;
    CHECK(make_canvas(&c, 120, 30), "canvas");
    CHECK_OK(kui_canvas2d_set_font(c.ctx, "bold 16px sans-serif", 0), "set_font");
    CHECK_STATUS(kui_canvas2d_set_font(c.ctx, "this is not a font", 0), KUI_ERR_PARSE, "bad font");
    CHECK_STATUS(kui_canvas2d_set_font(c.ctx, "", 0), KUI_ERR_PARSE, "empty font");
    CHECK_STATUS(kui_canvas2d_set_font(c.ctx, NULL, 0), KUI_ERR_INVALID_ARG, "NULL font");

    KuiCanvasTextMetrics m;
    memset(&m, 0, sizeof m);
    CHECK_STATUS(kui_canvas2d_measure_text(c.ctx, "MMMM", 0, &m), KUI_ERR_INVALID_ARG, "struct_size not set");
    m.struct_size = sizeof m;
    CHECK_OK(kui_canvas2d_measure_text(c.ctx, "MMMM", 0, &m), "measure_text");
    CHECK(m.width > 20 && m.width < 100, "four wide capitals are 20..100 px wide");
    CHECK(m.actual_ascent > 5 && m.actual_descent >= 0, "glyph box has an ascent");
    CHECK(m.font_ascent > 8 && m.font_descent > 0, "font box has an ascent and a descent");
    CHECK(m.actual_right > 0 && m.actual_left >= -1, "left alignment: the box starts at the anchor");
    KuiCanvasTextMetrics blank;
    blank.struct_size = sizeof blank;
    CHECK_OK(kui_canvas2d_measure_text(c.ctx, " ", 0, &blank), "measure blank");
    CHECK(blank.actual_ascent == 0 && blank.actual_descent == 0, "blank text has no glyph box");

    kui_canvas2d_set_fill_color(c.ctx, 0x000000ffu);
    CHECK_OK(kui_canvas2d_fill_text(c.ctx, "MMMM", 0, 4, 22, 0), "fill_text");
    CHECK(count_opaque(&c) > 40, "text drew pixels");

    /* right alignment moves the text to the left of the anchor */
    clear(&c);
    kui_canvas2d_set_font(c.ctx, "bold 16px sans-serif", 0);
    kui_canvas2d_set_fill_color(c.ctx, 0x000000ffu);
    CHECK_OK(kui_canvas2d_set_text_align(c.ctx, KUI_CANVAS_TEXT_ALIGN_RIGHT), "textAlign right");
    kui_canvas2d_fill_text(c.ctx, "MMMM", 0, 119, 22, 0);
    unsigned char* pixels = read_all(&c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    int left_half = 0, right_edge = 0;
    for (uint32_t y = 0; pixels && y < 30; ++y)
        for (uint32_t x = 0; x < 120; ++x)
            if (at(pixels, 120, x, y)[3]) {
                if (x < 20) ++left_half;
                if (x >= 117) ++right_edge;
            }
    CHECK(left_half == 0, "right-aligned text does not reach the left edge");
    free(pixels);
    (void)right_edge;

    /* max_width squeezes wide text around the anchor */
    clear(&c);
    kui_canvas2d_set_font(c.ctx, "bold 16px sans-serif", 0);
    kui_canvas2d_set_fill_color(c.ctx, 0x000000ffu);
    m.struct_size = sizeof m;
    kui_canvas2d_measure_text(c.ctx, "MMMMMMMM", 0, &m);
    const float natural = m.width;
    CHECK(natural > 60, "eight capitals are wide enough for the squeeze check");
    kui_canvas2d_fill_text(c.ctx, "MMMMMMMM", 0, 2, 22, natural / 2);
    pixels = read_all(&c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
    int rightmost = -1;
    for (uint32_t y = 0; pixels && y < 30; ++y)
        for (uint32_t x = 0; x < 120; ++x)
            if (at(pixels, 120, x, y)[3] && (int)x > rightmost) rightmost = (int)x;
    free(pixels);
    CHECK(rightmost > 2 && rightmost <= (int)(2 + natural / 2) + 2, "squeezed text stays inside max_width");
    CHECK_OK(kui_canvas2d_stroke_text(c.ctx, "Hi", 0, 2, 22, 0), "stroke_text");
    CHECK_STATUS(kui_canvas2d_fill_text(c.ctx, NULL, 0, 0, 0, 0), KUI_ERR_INVALID_ARG, "text NULL");
    CHECK_STATUS(kui_canvas2d_fill_text(c.ctx, "x", 0, NAN, 0, 0), KUI_ERR_INVALID_ARG, "text x NaN");
    CHECK_STATUS(kui_canvas2d_fill_text(c.ctx, "x", 0, 0, 0, NAN), KUI_ERR_INVALID_ARG, "max_width NaN");
    CHECK_STATUS(kui_canvas2d_set_text_align(c.ctx, (KuiCanvasTextAlign)5), KUI_ERR_INVALID_ARG, "align out of range");
    CHECK_STATUS(kui_canvas2d_set_text_baseline(c.ctx, (KuiCanvasTextBaseline)6), KUI_ERR_INVALID_ARG,
                 "baseline out of range");
    CHECK_OK(kui_canvas2d_set_text_baseline(c.ctx, KUI_CANVAS_TEXT_BASELINE_MIDDLE), "baseline middle");
    free_canvas(&c);
}

/* --- 9. images -------------------------------------------------------------------------------------- */

/* 2 x 2, 24-bit: top row red, green; bottom row blue, white. */
static const unsigned char kTestBmp[70] = {
    'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,                /* file header, pixel data at 54 */
    40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0,              /* 40-byte header, 2 x 2, 24 bpp */
    0, 0, 0, 0, 16, 0, 0, 0, 0x13, 0x0B, 0, 0, 0x13, 0x0B, 0, 0,   /* uncompressed, 16 bytes of pixels */
    0, 0, 0, 0, 0, 0, 0, 0,
    255, 0, 0,  255, 255, 255, 0, 0,                               /* bottom row (stored first): blue, white */
    0, 0, 255,  0, 255, 0,     0, 0};                              /* top row: red, green */

static int write_test_bmp(const char* path) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    const size_t n = fwrite(kTestBmp, 1, sizeof kTestBmp, f);
    fclose(f);
    return n == sizeof kTestBmp;
}

static void test_images(void) {
    Canvas c;
    KuiCanvasImage* image = NULL;
    CHECK(make_canvas(&c, 16, 8), "canvas");

    /* RGBA straight: one red, one blue pixel */
    const unsigned char rgba[8] = {255, 0, 0, 255, 0, 0, 255, 255};
    CHECK_OK(kui_canvas_image_create_rgba(rgba, 2, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image), "create image");
    uint32_t w = 0, h = 0;
    CHECK_OK(kui_canvas_image_get_size(image, &w, &h), "get_size");
    CHECK(w == 2 && h == 1, "image size");
    kui_canvas2d_set_image_smoothing(c.ctx, 0);
    CHECK_OK(kui_canvas2d_draw_image(c.ctx, image, NULL, NULL), "draw at the origin");
    PIXEL(c, 0, 0, 255, 0, 0, 255, "first image pixel");
    PIXEL(c, 1, 0, 0, 0, 255, 255, "second image pixel");
    CLEAR_PIXEL(c, 2, 0, "nothing beyond the image");

    KuiRect dst = {4, 0, 4, 2}; /* scaled x2 */
    CHECK_OK(kui_canvas2d_draw_image(c.ctx, image, NULL, &dst), "draw into a rectangle");
    PIXEL(c, 4, 0, 255, 0, 0, 255, "scaled: red left half");
    PIXEL(c, 5, 1, 255, 0, 0, 255, "scaled: red left half, second row");
    PIXEL(c, 6, 0, 0, 0, 255, 255, "scaled: blue right half");
    PIXEL(c, 7, 1, 0, 0, 255, 255, "scaled: blue right half, second row");

    KuiRect src = {1, 0, 1, 1}; /* only the blue pixel */
    KuiRect dst2 = {0, 4, 2, 2};
    CHECK_OK(kui_canvas2d_draw_image(c.ctx, image, &src, &dst2), "draw a source rectangle");
    PIXEL(c, 0, 4, 0, 0, 255, 255, "source rectangle, top-left");
    PIXEL(c, 1, 5, 0, 0, 255, 255, "source rectangle, bottom-right");
    CHECK_OK(kui_canvas2d_draw_image(c.ctx, image, &src, NULL), "source rectangle, no destination");
    PIXEL(c, 0, 0, 0, 0, 255, 255, "drawn at the origin at the source size");
    KuiRect empty = {0, 0, 0, 4};
    CHECK_OK(kui_canvas2d_draw_image(c.ctx, image, NULL, &empty), "an empty destination draws nothing");
    KuiRect bad = {NAN, 0, 1, 1};
    CHECK_STATUS(kui_canvas2d_draw_image(c.ctx, image, &bad, NULL), KUI_ERR_INVALID_ARG, "NaN source");
    CHECK_STATUS(kui_canvas2d_draw_image(c.ctx, NULL, NULL, NULL), KUI_ERR_INVALID_ARG, "no image");
    CHECK_OK(kui_canvas_image_release(image), "release image");
    CHECK_STATUS(kui_canvas_image_release(NULL), KUI_ERR_INVALID_ARG, "release NULL image");

    /* BGRA premultiplied: B G R A = 0 0 255 255 is opaque red; the pixels are copied */
    unsigned char bgra[4] = {0, 0, 255, 255};
    clear(&c);
    kui_canvas2d_set_image_smoothing(c.ctx, 0);
    CHECK_OK(kui_canvas_image_create_rgba(bgra, 1, 1, 0, KUI_CANVAS_PIXEL_BGRA8_PREMUL, &image), "BGRA image");
    memset(bgra, 0, sizeof bgra);
    kui_canvas2d_draw_image(c.ctx, image, NULL, NULL);
    PIXEL(c, 0, 0, 255, 0, 0, 255, "BGRA premultiplied red, even after the caller's buffer changed");
    kui_canvas_image_release(image);

    /* a row stride wider than the pixels */
    const unsigned char padded[16] = {0, 255, 0, 255, 9, 9, 9, 9, 255, 255, 0, 255, 9, 9, 9, 9};
    CHECK_OK(kui_canvas_image_create_rgba(padded, 1, 2, 8, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image), "strided image");
    clear(&c);
    kui_canvas2d_draw_image(c.ctx, image, NULL, NULL);
    PIXEL(c, 0, 0, 0, 255, 0, 255, "strided: first row");
    PIXEL(c, 0, 1, 255, 255, 0, 255, "strided: second row is read at the stride");
    kui_canvas_image_release(image);

    CHECK_STATUS(kui_canvas_image_create_rgba(NULL, 1, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image),
                 KUI_ERR_INVALID_ARG, "NULL pixels");
    CHECK_STATUS(kui_canvas_image_create_rgba(rgba, 0, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image),
                 KUI_ERR_INVALID_ARG, "zero width");
    CHECK_STATUS(kui_canvas_image_create_rgba(rgba, 2, 1, 7, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image),
                 KUI_ERR_INVALID_ARG, "stride smaller than a row");
    CHECK_STATUS(kui_canvas_image_create_rgba(rgba, 2, 1, 0, (KuiCanvasPixelFormat)5, &image), KUI_ERR_INVALID_ARG,
                 "pixel format out of range");
    CHECK_STATUS(kui_canvas_image_create_rgba(rgba, 2, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, NULL),
                 KUI_ERR_INVALID_ARG, "NULL out");

    /* from a file: a local BMP through the <img> loader */
    const char* path = "kui_c_canvas_test_2x2.bmp";
    if (write_test_bmp(path)) {
        clear(&c);
        kui_canvas2d_set_image_smoothing(c.ctx, 0);
        CHECK_OK(kui_canvas_image_load_file(c.ctx, path, 0, &image), "load_file");
        if (image) {
            CHECK_OK(kui_canvas_image_get_size(image, &w, &h), "file image size");
            CHECK(w == 2 && h == 2, "the file is 2 x 2");
            kui_canvas2d_draw_image(c.ctx, image, NULL, NULL);
            PIXEL(c, 0, 0, 255, 0, 0, 255, "file: top-left red");
            PIXEL(c, 1, 0, 0, 255, 0, 255, "file: top-right green");
            PIXEL(c, 0, 1, 0, 0, 255, 255, "file: bottom-left blue");
            PIXEL(c, 1, 1, 255, 255, 255, 255, "file: bottom-right white");
            kui_canvas_image_release(image);
        }
        remove(path);
    } else {
        CHECK(0, "could not write the test BMP");
    }
    image = (KuiCanvasImage*)(void*)1;
    CHECK_STATUS(kui_canvas_image_load_file(c.ctx, "no/such/file/kui_canvas_missing.png", 0, &image), KUI_ERR_IO,
                 "missing file");
    CHECK(image == NULL, "failed load leaves the output NULL");
    CHECK_STATUS(kui_canvas_image_load_file(c.ctx, "https://example.invalid/a.png", 0, &image),
                 KUI_ERR_NOT_SUPPORTED, "remote URL");
    CHECK_STATUS(kui_canvas_image_load_file(c.ctx, "HTTP://example.invalid/a.png", 0, &image),
                 KUI_ERR_NOT_SUPPORTED, "remote URL, upper case scheme");
    CHECK_STATUS(kui_canvas_image_load_file(c.ctx, NULL, 0, &image), KUI_ERR_INVALID_ARG, "NULL path");
    CHECK_STATUS(kui_canvas_image_load_file(NULL, "a.png", 0, &image), KUI_ERR_INVALID_ARG, "NULL context");
    free_canvas(&c);
}

/* --- 10. image data ----------------------------------------------------------------------------------- */

static void test_image_data(void) {
    Canvas c;
    CHECK(make_canvas(&c, 8, 6), "canvas");

    /* put then get a 3 x 2 block, straight RGBA */
    const unsigned char block[24] = {10, 20, 30, 255, 40, 50, 60, 255, 70, 80, 90, 255,
                                     11, 21, 31, 255, 41, 51, 61, 255, 71, 81, 91, 255};
    CHECK_OK(kui_canvas2d_put_image_data(c.ctx, block, 3, 2, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 4, 3, NULL),
             "put_image_data");
    unsigned char back[24];
    memset(back, 0, sizeof back);
    CHECK_OK(kui_canvas2d_get_image_data(c.ctx, 4, 3, 3, 2, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, back, sizeof back, 0),
             "get_image_data");
    CHECK(memcmp(back, block, sizeof block) == 0, "the block reads back unchanged");
    PIXEL(c, 4, 3, 10, 20, 30, 255, "put landed at (4, 3)");

    /* padded rows: the padding bytes are neither read nor written */
    unsigned char padded[2 * 16];
    memset(padded, 0xAB, sizeof padded);
    CHECK_OK(kui_canvas2d_get_image_data(c.ctx, 4, 3, 3, 2, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, padded, sizeof padded, 16),
             "get with a stride");
    CHECK(memcmp(padded, block, 12) == 0 && memcmp(padded + 16, block + 12, 12) == 0, "rows at the stride");
    CHECK(padded[12] == 0xAB && padded[15] == 0xAB && padded[28] == 0xAB && padded[31] == 0xAB, "padding untouched");
    /* a buffer exactly stride * (rows - 1) + row bytes long is enough */
    CHECK_OK(kui_canvas2d_get_image_data(c.ctx, 4, 3, 3, 2, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, padded, 16 + 12, 16),
             "capacity without the last row's padding");
    /* one byte short: nothing is written */
    memset(padded, 0xAB, sizeof padded);
    CHECK_STATUS(kui_canvas2d_get_image_data(c.ctx, 4, 3, 3, 2, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, padded, 16 + 11, 16),
                 KUI_ERR_BUFFER_TOO_SMALL, "one byte short");
    CHECK(padded[0] == 0xAB && padded[16] == 0xAB, "a rejected get writes nothing");
    CHECK_STATUS(kui_canvas2d_get_image_data(c.ctx, 0, 0, 3, 2, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, padded, 100, 11),
                 KUI_ERR_INVALID_ARG, "stride smaller than a row");

    /* outside the canvas reads as transparent black */
    unsigned char edge[16];
    memset(edge, 0xAB, sizeof edge);
    CHECK_OK(kui_canvas2d_get_image_data(c.ctx, -2, -2, 2, 2, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, edge, sizeof edge, 0),
             "get outside the canvas");
    CHECK(edge[3] == 0 && edge[7] == 0 && edge[11] == 0 && edge[15] == 0 && edge[0] == 0, "transparent black");

    /* BGRA premultiplied in and out */
    clear(&c);
    const unsigned char bgra_block[4] = {0, 0, 255, 255}; /* opaque red */
    CHECK_OK(kui_canvas2d_put_image_data(c.ctx, bgra_block, 1, 1, 0, KUI_CANVAS_PIXEL_BGRA8_PREMUL, 2, 2, NULL),
             "put BGRA");
    PIXEL(c, 2, 2, 255, 0, 0, 255, "BGRA premultiplied red landed as red");
    unsigned char bgra_back[4] = {1, 2, 3, 4};
    CHECK_OK(kui_canvas2d_get_image_data(c.ctx, 2, 2, 1, 1, KUI_CANVAS_PIXEL_BGRA8_PREMUL, bgra_back, 4, 0),
             "get BGRA");
    CHECK(bgra_back[0] == 0 && bgra_back[1] == 0 && bgra_back[2] == 255 && bgra_back[3] == 255, "BGRA bytes back");

    /* put ignores the transform, alpha and composite operation */
    clear(&c);
    kui_canvas2d_translate(c.ctx, 3, 3);
    kui_canvas2d_set_global_alpha(c.ctx, 0.2f);
    kui_canvas2d_set_composite_op(c.ctx, KUI_CANVAS_COMPOSITE_MULTIPLY);
    kui_canvas2d_put_image_data(c.ctx, bgra_block, 1, 1, 0, KUI_CANVAS_PIXEL_BGRA8_PREMUL, 1, 1, NULL);
    PIXEL(c, 1, 1, 255, 0, 0, 255, "put_image_data ignores transform, alpha and composite operation");

    /* the dirty rectangle writes part of the block only, still positioned relative to the block */
    clear(&c);
    unsigned char red4x4[4 * 4 * 4];
    for (size_t i = 0; i < sizeof red4x4; i += 4) {
        red4x4[i] = 255; red4x4[i + 1] = 0; red4x4[i + 2] = 0; red4x4[i + 3] = 255;
    }
    KuiRect dirty = {1, 1, 2, 2};
    CHECK_OK(kui_canvas2d_put_image_data(c.ctx, red4x4, 4, 4, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 2, 1, &dirty),
             "put with a dirty rect");
    PIXEL(c, 3, 2, 255, 0, 0, 255, "dirty: first selected pixel lands at (dx + 1, dy + 1)");
    PIXEL(c, 4, 3, 255, 0, 0, 255, "dirty: last selected pixel");
    CLEAR_PIXEL(c, 2, 1, "dirty: the block origin is not written");
    CLEAR_PIXEL(c, 5, 4, "dirty: pixels past the rectangle are not written");
    clear(&c);
    KuiRect flipped = {3, 3, -2, -2}; /* the same rectangle written backwards */
    kui_canvas2d_put_image_data(c.ctx, red4x4, 4, 4, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 2, 1, &flipped);
    PIXEL(c, 3, 2, 255, 0, 0, 255, "a negative dirty size flips the rectangle");
    CLEAR_PIXEL(c, 5, 4, "and keeps it the same size");
    clear(&c);
    KuiRect outside = {10, 10, 5, 5};
    CHECK_OK(kui_canvas2d_put_image_data(c.ctx, red4x4, 4, 4, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 0, 0, &outside),
             "a dirty rectangle outside the block selects nothing");
    CHECK(count_opaque(&c) == 0, "and writes nothing");
    KuiRect nan_rect = {0, 0, NAN, 1};
    CHECK_STATUS(kui_canvas2d_put_image_data(c.ctx, red4x4, 4, 4, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 0, 0, &nan_rect),
                 KUI_ERR_INVALID_ARG, "NaN dirty rectangle");

    /* partly outside the canvas: only the visible part lands */
    clear(&c);
    kui_canvas2d_put_image_data(c.ctx, red4x4, 4, 4, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, -3, -3, NULL);
    PIXEL(c, 0, 0, 255, 0, 0, 255, "block corner shows at the canvas corner");
    CLEAR_PIXEL(c, 1, 0, "and nothing else");

    CHECK_STATUS(kui_canvas2d_put_image_data(c.ctx, NULL, 1, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 0, 0, NULL),
                 KUI_ERR_INVALID_ARG, "put: NULL pixels");
    CHECK_STATUS(kui_canvas2d_put_image_data(c.ctx, red4x4, 0, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 0, 0, NULL),
                 KUI_ERR_INVALID_ARG, "put: zero width");
    CHECK_STATUS(kui_canvas2d_get_image_data(c.ctx, 0, 0, 0, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, back, sizeof back, 0),
                 KUI_ERR_INVALID_ARG, "get: zero width");
    CHECK_STATUS(kui_canvas2d_get_image_data(c.ctx, 0, 0, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, NULL, 4, 0),
                 KUI_ERR_INVALID_ARG, "get: NULL buffer");
    CHECK_STATUS(kui_canvas2d_get_image_data(c.ctx, 0, 0, 1, 1, (KuiCanvasPixelFormat)3, back, sizeof back, 0),
                 KUI_ERR_INVALID_ARG, "get: format out of range");

    /* kui_canvas_read_pixels: size query, short buffer, exact buffer */
    clear(&c);
    kui_canvas2d_set_fill_color(c.ctx, 0x112233ffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 8, 6);
    uint32_t w = 0, h = 0;
    CHECK_OK(kui_canvas_read_pixels(c.element, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, NULL, 0, 0, &w, &h), "size query");
    CHECK(w == 8 && h == 6, "size query reports the bitmap size");
    CHECK_STATUS(kui_canvas_read_pixels(c.element, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, NULL, 0, 0, NULL, NULL),
                 KUI_ERR_INVALID_ARG, "size query without any output");
    unsigned char full[8 * 6 * 4];
    memset(full, 0xAB, sizeof full);
    w = h = 0;
    CHECK_STATUS(kui_canvas_read_pixels(c.element, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, full, sizeof full - 1, 0, &w, &h),
                 KUI_ERR_BUFFER_TOO_SMALL, "read_pixels: one byte short");
    CHECK(full[0] == 0xAB && w == 8 && h == 6, "short buffer: nothing written, size still reported");
    CHECK_OK(kui_canvas_read_pixels(c.element, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, full, sizeof full, 0, &w, &h),
             "read_pixels: exact buffer");
    CHECK(is_rgba(full, 8, 7, 5, 0x11, 0x22, 0x33, 255, 0), "last pixel");
    CHECK_STATUS(kui_canvas_read_pixels(NULL, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, full, sizeof full, 0, &w, &h),
                 KUI_ERR_INVALID_ARG, "read_pixels: NULL canvas");
    CHECK_STATUS(kui_canvas_read_pixels(c.element, (KuiCanvasPixelFormat)2, full, sizeof full, 0, &w, &h),
                 KUI_ERR_INVALID_ARG, "read_pixels: format out of range");
    free_canvas(&c);
}

/* --- 11. reset --------------------------------------------------------------------------------------- */

static void test_reset(void) {
    Canvas c;
    CHECK(make_canvas(&c, 16, 8), "canvas");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_set_global_alpha(c.ctx, 0.5f);
    kui_canvas2d_set_line_width(c.ctx, 7);
    kui_canvas2d_save(c.ctx);
    kui_canvas2d_save(c.ctx);
    kui_canvas2d_translate(c.ctx, 4, 4);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_rect(c.ctx, 0, 0, 4, 4);
    kui_canvas2d_clip(c.ctx, KUI_CANVAS_FILL_NONZERO);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 16, 8);
    CHECK(count_opaque(&c) > 0, "something was drawn");

    CHECK_OK(kui_canvas2d_reset(c.ctx), "reset");
    CHECK(count_opaque(&c) == 0, "the bitmap is transparent black again");
    KuiCanvasMatrix m;
    kui_canvas2d_get_transform(c.ctx, &m);
    CHECK(m.a == 1 && m.d == 1 && m.e == 0 && m.f == 0, "identity transform");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 16, 8); /* default state: opaque black, no clip, line width 1 */
    PIXEL(c, 15, 7, 0, 0, 0, 255, "defaults: black, alpha 1, no clip");
    kui_canvas2d_set_fill_color(c.ctx, 0x00ff00ffu);
    kui_canvas2d_restore(c.ctx);
    kui_canvas2d_restore(c.ctx);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 1, 1);
    PIXEL(c, 0, 0, 0, 255, 0, 255, "the saved states are gone: restore changes nothing");
    kui_canvas2d_clear_rect(c.ctx, 0, 0, 16, 8);
    kui_canvas2d_fill(c.ctx, KUI_CANVAS_FILL_NONZERO);
    CHECK(count_opaque(&c) == 0, "the old current path is gone too");
    CHECK_STATUS(kui_canvas2d_reset(NULL), KUI_ERR_INVALID_ARG, "reset: NULL");
    free_canvas(&c);
}

/* --- 12. NULL handles --------------------------------------------------------------------------------- */

static void test_null_handles(void) {
    KuiCanvas2D* n = NULL;
    KuiCanvasMatrix m = {1, 0, 0, 1, 0, 0};
    KuiCanvasTextMetrics tm;
    tm.struct_size = sizeof tm;
    float f[1] = {1};
    unsigned char b[8];
    uint32_t image_width = 0;
    CHECK_STATUS(kui_canvas2d_save(n), KUI_ERR_INVALID_ARG, "save");
    CHECK_STATUS(kui_canvas2d_restore(n), KUI_ERR_INVALID_ARG, "restore");
    CHECK_STATUS(kui_canvas2d_translate(n, 0, 0), KUI_ERR_INVALID_ARG, "translate");
    CHECK_STATUS(kui_canvas2d_rotate(n, 0), KUI_ERR_INVALID_ARG, "rotate");
    CHECK_STATUS(kui_canvas2d_scale(n, 1, 1), KUI_ERR_INVALID_ARG, "scale");
    CHECK_STATUS(kui_canvas2d_transform(n, &m), KUI_ERR_INVALID_ARG, "transform");
    CHECK_STATUS(kui_canvas2d_set_transform(n, &m), KUI_ERR_INVALID_ARG, "set_transform");
    CHECK_STATUS(kui_canvas2d_reset_transform(n), KUI_ERR_INVALID_ARG, "reset_transform");
    CHECK_STATUS(kui_canvas2d_get_transform(n, &m), KUI_ERR_INVALID_ARG, "get_transform");
    CHECK_STATUS(kui_canvas2d_set_fill_color(n, 0), KUI_ERR_INVALID_ARG, "set_fill_color");
    CHECK_STATUS(kui_canvas2d_set_stroke_color(n, 0), KUI_ERR_INVALID_ARG, "set_stroke_color");
    CHECK_STATUS(kui_canvas2d_set_fill_style_css(n, "red", 0), KUI_ERR_INVALID_ARG, "set_fill_style_css");
    CHECK_STATUS(kui_canvas2d_set_stroke_style_css(n, "red", 0), KUI_ERR_INVALID_ARG, "set_stroke_style_css");
    CHECK_STATUS(kui_canvas2d_set_line_width(n, 1), KUI_ERR_INVALID_ARG, "set_line_width");
    CHECK_STATUS(kui_canvas2d_set_line_cap(n, KUI_CANVAS_LINE_CAP_BUTT), KUI_ERR_INVALID_ARG, "set_line_cap");
    CHECK_STATUS(kui_canvas2d_set_line_join(n, KUI_CANVAS_LINE_JOIN_MITER), KUI_ERR_INVALID_ARG, "set_line_join");
    CHECK_STATUS(kui_canvas2d_set_miter_limit(n, 1), KUI_ERR_INVALID_ARG, "set_miter_limit");
    CHECK_STATUS(kui_canvas2d_set_line_dash(n, f, 1), KUI_ERR_INVALID_ARG, "set_line_dash");
    CHECK_STATUS(kui_canvas2d_set_line_dash_offset(n, 0), KUI_ERR_INVALID_ARG, "set_line_dash_offset");
    CHECK_STATUS(kui_canvas2d_set_global_alpha(n, 1), KUI_ERR_INVALID_ARG, "set_global_alpha");
    CHECK_STATUS(kui_canvas2d_set_composite_op(n, KUI_CANVAS_COMPOSITE_COPY), KUI_ERR_INVALID_ARG, "set_composite_op");
    CHECK_STATUS(kui_canvas2d_set_shadow(n, 0, 0, 0, 0), KUI_ERR_INVALID_ARG, "set_shadow");
    CHECK_STATUS(kui_canvas2d_set_image_smoothing(n, 1), KUI_ERR_INVALID_ARG, "set_image_smoothing");
    CHECK_STATUS(kui_canvas2d_fill_rect(n, 0, 0, 1, 1), KUI_ERR_INVALID_ARG, "fill_rect");
    CHECK_STATUS(kui_canvas2d_stroke_rect(n, 0, 0, 1, 1), KUI_ERR_INVALID_ARG, "stroke_rect");
    CHECK_STATUS(kui_canvas2d_clear_rect(n, 0, 0, 1, 1), KUI_ERR_INVALID_ARG, "clear_rect");
    CHECK_STATUS(kui_canvas2d_begin_path(n), KUI_ERR_INVALID_ARG, "begin_path");
    CHECK_STATUS(kui_canvas2d_close_path(n), KUI_ERR_INVALID_ARG, "close_path");
    CHECK_STATUS(kui_canvas2d_move_to(n, 0, 0), KUI_ERR_INVALID_ARG, "move_to");
    CHECK_STATUS(kui_canvas2d_line_to(n, 0, 0), KUI_ERR_INVALID_ARG, "line_to");
    CHECK_STATUS(kui_canvas2d_quadratic_curve_to(n, 0, 0, 0, 0), KUI_ERR_INVALID_ARG, "quadratic_curve_to");
    CHECK_STATUS(kui_canvas2d_bezier_curve_to(n, 0, 0, 0, 0, 0, 0), KUI_ERR_INVALID_ARG, "bezier_curve_to");
    CHECK_STATUS(kui_canvas2d_arc(n, 0, 0, 1, 0, 1, 0), KUI_ERR_INVALID_ARG, "arc");
    CHECK_STATUS(kui_canvas2d_arc_to(n, 0, 0, 1, 1, 1), KUI_ERR_INVALID_ARG, "arc_to");
    CHECK_STATUS(kui_canvas2d_rect(n, 0, 0, 1, 1), KUI_ERR_INVALID_ARG, "rect");
    CHECK_STATUS(kui_canvas2d_ellipse(n, 0, 0, 1, 1, 0, 0, 1, 0), KUI_ERR_INVALID_ARG, "ellipse");
    CHECK_STATUS(kui_canvas2d_round_rect(n, 0, 0, 1, 1, f, 1), KUI_ERR_INVALID_ARG, "round_rect");
    CHECK_STATUS(kui_canvas2d_fill(n, KUI_CANVAS_FILL_NONZERO), KUI_ERR_INVALID_ARG, "fill");
    CHECK_STATUS(kui_canvas2d_stroke(n), KUI_ERR_INVALID_ARG, "stroke");
    CHECK_STATUS(kui_canvas2d_clip(n, KUI_CANVAS_FILL_NONZERO), KUI_ERR_INVALID_ARG, "clip");
    CHECK_STATUS(kui_canvas2d_append_path(n, NULL, 0, NULL, 0), KUI_ERR_INVALID_ARG, "append_path");
    CHECK_STATUS(kui_canvas2d_set_font(n, "10px serif", 0), KUI_ERR_INVALID_ARG, "set_font");
    CHECK_STATUS(kui_canvas2d_set_text_align(n, KUI_CANVAS_TEXT_ALIGN_LEFT), KUI_ERR_INVALID_ARG, "set_text_align");
    CHECK_STATUS(kui_canvas2d_set_text_baseline(n, KUI_CANVAS_TEXT_BASELINE_TOP), KUI_ERR_INVALID_ARG,
                 "set_text_baseline");
    CHECK_STATUS(kui_canvas2d_fill_text(n, "x", 0, 0, 0, 0), KUI_ERR_INVALID_ARG, "fill_text");
    CHECK_STATUS(kui_canvas2d_stroke_text(n, "x", 0, 0, 0, 0), KUI_ERR_INVALID_ARG, "stroke_text");
    CHECK_STATUS(kui_canvas2d_measure_text(n, "x", 0, &tm), KUI_ERR_INVALID_ARG, "measure_text");
    CHECK_STATUS(kui_canvas2d_draw_image(n, NULL, NULL, NULL), KUI_ERR_INVALID_ARG, "draw_image");
    CHECK_STATUS(kui_canvas2d_get_image_data(n, 0, 0, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, b, sizeof b, 0),
                 KUI_ERR_INVALID_ARG, "get_image_data");
    CHECK_STATUS(kui_canvas2d_put_image_data(n, b, 1, 1, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 0, 0, NULL),
                 KUI_ERR_INVALID_ARG, "put_image_data");
    CHECK_STATUS(kui_canvas_path_append(NULL, NULL, 0, NULL, 0), KUI_ERR_INVALID_ARG, "path_append");
    CHECK_STATUS(kui_canvas_path_add_svg(NULL, "M0 0", 0), KUI_ERR_INVALID_ARG, "path_add_svg");
    CHECK_STATUS(kui_canvas_gradient_add_color_stop(NULL, 0, 0), KUI_ERR_INVALID_ARG, "add_color_stop");
    /* A valid out pointer: the NULL image alone is what gets rejected. */
    CHECK_STATUS(kui_canvas_image_get_size(NULL, &image_width, NULL), KUI_ERR_INVALID_ARG, "image_get_size");
}

/* --- 13. the same scene through Lua and through C ------------------------------------------------------ */

/* The Lua side of the scene. getContext("2d") gives the same context as kui_canvas2d_get. */
static const char* kSceneLua =
    "local ctx = document:getElementById('lua'):getContext('2d')\n"
    "ctx.fillStyle = '#102030'\n"
    "ctx:fillRect(0, 0, 96, 64)\n"
    "local g = ctx:createLinearGradient(0, 0, 96, 0)\n"
    "g:addColorStop(0, '#ff0000')\n"
    "g:addColorStop(1, '#0000ff')\n"
    "ctx.fillStyle = g\n"
    "ctx:fillRect(8, 8, 40, 20)\n"
    "ctx:save()\n"
    "ctx:translate(60, 10)\n"
    "ctx:rotate(0.5)\n"
    "ctx.fillStyle = '#ffc800c0'\n"
    "ctx:fillRect(0, 0, 20, 12)\n"
    "ctx:restore()\n"
    "ctx.strokeStyle = '#33ff99'\n"
    "ctx.lineWidth = 3\n"
    "ctx.lineCap = 'round'\n"
    "ctx.lineJoin = 'round'\n"
    "ctx:beginPath()\n"
    "ctx:moveTo(10, 40)\n"
    "ctx:bezierCurveTo(20, 30, 40, 60, 60, 45)\n"
    "ctx:quadraticCurveTo(70, 35, 80, 50)\n"
    "ctx:stroke()\n"
    "ctx:setLineDash({5, 3})\n"
    "ctx.lineDashOffset = 2\n"
    "ctx.lineWidth = 1\n"
    "ctx:beginPath()\n"
    "ctx:rect(4, 54, 88, 6)\n"
    "ctx:stroke()\n"
    "ctx:setLineDash({})\n"
    "ctx.shadowColor = '#00000080'\n"
    "ctx.shadowBlur = 4\n"
    "ctx.shadowOffsetX = 3\n"
    "ctx.shadowOffsetY = 3\n"
    "ctx.fillStyle = '#ffffff'\n"
    "ctx:beginPath()\n"
    "ctx:arc(70, 30, 10, 0, 6.2831853, false)\n"
    "ctx:fill()\n"
    "ctx.shadowColor = '#00000000'\n"
    "ctx.shadowBlur = 0\n"
    "ctx.shadowOffsetX = 0\n"
    "ctx.shadowOffsetY = 0\n"
    "ctx.globalAlpha = 0.5\n"
    "ctx.globalCompositeOperation = 'lighter'\n"
    "ctx.fillStyle = '#00ffff'\n"
    "ctx:fillRect(30, 20, 30, 30)\n"
    "ctx.globalAlpha = 1\n"
    "ctx.globalCompositeOperation = 'source-over'\n"
    "ctx.font = 'bold 14px sans-serif'\n"
    "ctx.fillStyle = '#ffffff'\n"
    "ctx:fillText('Hi', 5, 20)\n"
    "ctx:beginPath()\n"
    "ctx:roundRect(2, 2, 20, 14, 5)\n"
    "ctx:stroke()\n"
    "ctx:save()\n"
    "ctx:beginPath()\n"
    "ctx:rect(76, 0, 20, 20)\n"
    "ctx:clip()\n"
    "ctx.fillStyle = '#ff00ff'\n"
    "ctx:fillRect(0, 0, 96, 64)\n"
    "ctx:restore()\n";

static void draw_scene_with_c(KuiCanvas2D* ctx) {
    KuiCanvasGradient* g = NULL;
    kui_canvas2d_set_fill_style_css(ctx, "#102030", 0);
    kui_canvas2d_fill_rect(ctx, 0, 0, 96, 64);
    kui_canvas_gradient_create_linear(0, 0, 96, 0, &g);
    kui_canvas_gradient_add_color_stop(g, 0, 0xff0000ffu);
    kui_canvas_gradient_add_color_stop(g, 1, 0x0000ffffu);
    kui_canvas2d_set_fill_gradient(ctx, g);
    kui_canvas_gradient_release(g);
    kui_canvas2d_fill_rect(ctx, 8, 8, 40, 20);
    kui_canvas2d_save(ctx);
    kui_canvas2d_translate(ctx, 60, 10);
    kui_canvas2d_rotate(ctx, 0.5f);
    kui_canvas2d_set_fill_color(ctx, 0xffc800c0u);
    kui_canvas2d_fill_rect(ctx, 0, 0, 20, 12);
    kui_canvas2d_restore(ctx);
    kui_canvas2d_set_stroke_color(ctx, 0x33ff99ffu);
    kui_canvas2d_set_line_width(ctx, 3);
    kui_canvas2d_set_line_cap(ctx, KUI_CANVAS_LINE_CAP_ROUND);
    kui_canvas2d_set_line_join(ctx, KUI_CANVAS_LINE_JOIN_ROUND);
    kui_canvas2d_begin_path(ctx);
    kui_canvas2d_move_to(ctx, 10, 40);
    kui_canvas2d_bezier_curve_to(ctx, 20, 30, 40, 60, 60, 45);
    kui_canvas2d_quadratic_curve_to(ctx, 70, 35, 80, 50);
    kui_canvas2d_stroke(ctx);
    {
        const float dash[2] = {5, 3};
        kui_canvas2d_set_line_dash(ctx, dash, 2);
    }
    kui_canvas2d_set_line_dash_offset(ctx, 2);
    kui_canvas2d_set_line_width(ctx, 1);
    kui_canvas2d_begin_path(ctx);
    kui_canvas2d_rect(ctx, 4, 54, 88, 6);
    kui_canvas2d_stroke(ctx);
    kui_canvas2d_set_line_dash(ctx, NULL, 0);
    kui_canvas2d_set_shadow(ctx, 4, 3, 3, 0x00000080u);
    kui_canvas2d_set_fill_color(ctx, 0xffffffffu);
    kui_canvas2d_begin_path(ctx);
    kui_canvas2d_arc(ctx, 70, 30, 10, 0, 6.2831853f, 0);
    kui_canvas2d_fill(ctx, KUI_CANVAS_FILL_NONZERO);
    kui_canvas2d_set_shadow(ctx, 0, 0, 0, 0x00000000u);
    kui_canvas2d_set_global_alpha(ctx, 0.5f);
    kui_canvas2d_set_composite_op(ctx, KUI_CANVAS_COMPOSITE_LIGHTER);
    kui_canvas2d_set_fill_color(ctx, 0x00ffffffu);
    kui_canvas2d_fill_rect(ctx, 30, 20, 30, 30);
    kui_canvas2d_set_global_alpha(ctx, 1);
    kui_canvas2d_set_composite_op(ctx, KUI_CANVAS_COMPOSITE_SOURCE_OVER);
    kui_canvas2d_set_font(ctx, "bold 14px sans-serif", 0);
    kui_canvas2d_set_fill_color(ctx, 0xffffffffu);
    kui_canvas2d_fill_text(ctx, "Hi", 0, 5, 20, 0);
    kui_canvas2d_begin_path(ctx);
    {
        const float r = 5;
        kui_canvas2d_round_rect(ctx, 2, 2, 20, 14, &r, 1);
    }
    kui_canvas2d_stroke(ctx);
    kui_canvas2d_save(ctx);
    kui_canvas2d_begin_path(ctx);
    kui_canvas2d_rect(ctx, 76, 0, 20, 20);
    kui_canvas2d_clip(ctx, KUI_CANVAS_FILL_NONZERO);
    kui_canvas2d_set_fill_color(ctx, 0xff00ffffu);
    kui_canvas2d_fill_rect(ctx, 0, 0, 96, 64);
    kui_canvas2d_restore(ctx);
}

static void test_lua_and_c_draw_the_same_pixels(KuiDocument* doc) {
    KuiScriptEngine* engine = NULL;
    KuiStatus created = kui_script_engine_create(&engine);
    if (created != KUI_OK || !engine) {
        printf("skip: no Lua engine in this build (status %d); the C-versus-Lua comparison did not run\n",
               (int)created);
        return;
    }
    CHECK_OK(kui_script_engine_bind_document(engine, doc), "bind the Lua document");
    int success = 0;
    char error[512] = "";
    size_t error_len = 0;
    CHECK_OK(kui_script_engine_eval(engine, kSceneLua, 0, "canvas-scene", 0, &success, error, sizeof error, &error_len),
             "run the Lua scene");
    if (!success) printf("  Lua error: %s\n", error);
    CHECK(success == 1, "the Lua scene ran without errors");

    KuiElement* lua_canvas = NULL;
    KuiElement* c_canvas = NULL;
    KuiCanvas2D* c_ctx = NULL;
    CHECK_OK(kui_document_get_element_by_id(doc, "lua", 0, &lua_canvas), "find the Lua canvas");
    CHECK_OK(kui_document_get_element_by_id(doc, "cside", 0, &c_canvas), "find the C canvas");
    if (lua_canvas && c_canvas) {
        CHECK_OK(kui_canvas2d_get(c_canvas, &c_ctx), "context of the C canvas");
        if (c_ctx) draw_scene_with_c(c_ctx);
        enum { W = 96, H = 64 };
        static unsigned char from_lua[W * H * 4], from_c[W * H * 4];
        uint32_t w = 0, h = 0;
        CHECK_OK(kui_canvas_read_pixels(lua_canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, from_lua, sizeof from_lua, 0, &w, &h),
                 "read the Lua canvas");
        CHECK(w == W && h == H, "the Lua canvas is 96 x 64");
        CHECK_OK(kui_canvas_read_pixels(c_canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, from_c, sizeof from_c, 0, &w, &h),
                 "read the C canvas");
        size_t different = 0, drawn = 0;
        for (size_t i = 0; i < sizeof from_lua; i += 4) {
            if (memcmp(from_lua + i, from_c + i, 4) != 0) ++different;
            if (from_lua[i + 3]) ++drawn;
        }
        if (different) printf("  %zu of %d pixels differ between the Lua and the C scene\n", different, W * H);
        CHECK(different == 0, "Lua and C draw the same scene byte for byte");
        CHECK(drawn == (size_t)W * H, "the scene covers the whole canvas (background fill)");
        /* the scene must really exercise things: a few spots with known content */
        CHECK(is_rgba(from_c, W, 90, 5, 255, 0, 255, 255, 0), "the clipped magenta corner is there");
        CHECK(is_rgba(from_c, W, 90, 40, 0x10, 0x20, 0x30, 255, 0), "background shows outside the shapes");
        /* the same canvas through the BGRA layout carries the same colors */
        static unsigned char bgra[W * H * 4];
        CHECK_OK(kui_canvas_read_pixels(c_canvas, KUI_CANVAS_PIXEL_BGRA8_PREMUL, bgra, sizeof bgra, 0, NULL, NULL),
                 "read the C canvas as BGRA");
        const unsigned char* m = at(bgra, W, 90, 5);
        CHECK(m[0] == 255 && m[1] == 0 && m[2] == 255 && m[3] == 255, "BGRA of magenta");
    }
    if (c_ctx) kui_canvas2d_release(c_ctx);
    if (lua_canvas) kui_element_release(lua_canvas);
    if (c_canvas) kui_element_release(c_canvas);
    CHECK_OK(kui_script_engine_unbind_document(engine), "unbind the Lua document");
    kui_script_engine_release(engine);
}

/* --- 16. native GL canvas (section 21) ---------------------------------------------------------------
 * Windows and Linux (X11) with a real GPU renderer can create a native GL canvas; everywhere else (macOS,
 * a CPU renderer, a software OpenGL such as Mesa llvmpipe unless KUI_GL_CANVAS_ALLOW_SOFTWARE_GL=1) the
 * same calls must say "not supported" and leave the canvas free for another context type. Run this file
 * under Xvfb with and without that switch to cover both halves on Linux.
 * The GL calls below come from kui_glcanvas_get_proc_address, so this file needs no GL header. */

#ifdef _WIN32
#define GLCALL __stdcall
#else
#define GLCALL
#endif
typedef void (GLCALL* PFN_ClearColor)(float, float, float, float);
typedef void (GLCALL* PFN_Clear)(unsigned);
typedef void (GLCALL* PFN_GetIntegerv)(unsigned, int*);
#define GL_COLOR_BUFFER_BIT_ 0x4000u
#define GL_FRAMEBUFFER_BINDING_ 0x8CA6u
#define GL_VIEWPORT_ 0x0BA2u

typedef struct GLTest {
    PFN_ClearColor clear_color;
    PFN_Clear clear;
    PFN_GetIntegerv get_integerv;
    float color[4];            /* what the draw callback clears to */
    int draws;
    KuiGLCanvasFrame last;
    int bound_fbo;
    int viewport[4];
    KuiStatus nested_begin;    /* result of kui_glcanvas_begin called from inside the draw callback */
    int events;
    KuiGLCanvasEvent last_event;
    uint32_t event_w, event_h;
    int event_log[16];
    int released;              /* how many times release_fn ran */
} GLTest;

static KuiWindow* g_window = NULL;

/* A GLTest is the user_data of the callbacks below and lives on the stack of the test that installs them. The
 * callbacks live as long as the canvas element, not as long as that test (kui_c.h section 21), and
 * kui_window_release at the end of main still sends KUI_GLCANVAS_EVENT_LOST to every native GL canvas of the
 * window -- so each test clears its callbacks before it returns. The tests list their GLTest here while it is
 * alive; a callback for one that is not listed arrived after its test returned and is counted (main checks the
 * count is 0) instead of writing into a stack frame that is gone. */
#define GL_LIVE_MAX 4
static GLTest* g_gl_live[GL_LIVE_MAX];
static int g_gl_stale_callbacks = 0;

static void gl_live_add(GLTest* t) {
    for (int i = 0; i < GL_LIVE_MAX; ++i) {
        if (!g_gl_live[i]) {
            g_gl_live[i] = t;
            return;
        }
    }
}

static void gl_live_remove(GLTest* t) {
    for (int i = 0; i < GL_LIVE_MAX; ++i) {
        if (g_gl_live[i] == t) g_gl_live[i] = NULL;
    }
}

/* user_data as a live GLTest, or NULL (and counted) when its test has already returned. */
static GLTest* gl_live(void* user_data) {
    for (int i = 0; i < GL_LIVE_MAX; ++i) {
        if (g_gl_live[i] && (void*)g_gl_live[i] == user_data) return g_gl_live[i];
    }
    g_gl_stale_callbacks++;
    return NULL;
}

static void gl_pump(int frames) {
    for (int i = 0; i < frames; ++i) {
        kui_window_process_frame(g_window);
        kui_platform_wait_events(0.004);
    }
}

static void gl_draw(KuiGLCanvas* canvas, const KuiGLCanvasFrame* frame, void* user_data) {
    GLTest* t = gl_live(user_data);
    if (!t) return;
    t->draws++;
    t->last = *frame;
    t->nested_begin = kui_glcanvas_begin(canvas, NULL);
    t->get_integerv(GL_FRAMEBUFFER_BINDING_, &t->bound_fbo);
    t->get_integerv(GL_VIEWPORT_, t->viewport);
    t->clear_color(t->color[0], t->color[1], t->color[2], t->color[3]);
    t->clear(GL_COLOR_BUFFER_BIT_);
}

static void gl_event(KuiGLCanvas* canvas, KuiGLCanvasEvent event, uint32_t width, uint32_t height,
                     void* user_data) {
    GLTest* t = gl_live(user_data);
    (void)canvas;
    if (!t) return;
    if (t->events < 16) t->event_log[t->events] = (int)event;
    t->events++;
    t->last_event = event;
    t->event_w = width;
    t->event_h = height;
}

static void gl_released(void* user_data) {
    GLTest* t = gl_live(user_data);
    if (t) t->released++;
}

static int gl_load(GLTest* t, KuiGLCanvas* gl) {
    void* p = NULL;
    memset(t, 0, sizeof *t);
    if (kui_glcanvas_get_proc_address(gl, "glClearColor", &p) != KUI_OK || !p) return 0;
    t->clear_color = (PFN_ClearColor)p;
    if (kui_glcanvas_get_proc_address(gl, "glClear", &p) != KUI_OK || !p) return 0;
    t->clear = (PFN_Clear)p;
    if (kui_glcanvas_get_proc_address(gl, "glGetIntegerv", &p) != KUI_OK || !p) return 0;
    t->get_integerv = (PFN_GetIntegerv)p;
    return 1;
}

/* One pixel of the whole canvas read through section 20's kui_canvas_read_pixels. */
static int gl_pixel_is(KuiElement* canvas, KuiCanvasPixelFormat format, uint32_t x, uint32_t y, int r, int g,
                       int b, int a, int tol, const char* what) {
    uint32_t w = 0, h = 0;
    if (kui_canvas_read_pixels(canvas, format, NULL, 0, 0, &w, &h) != KUI_OK || w == 0 || h == 0) return 0;
    unsigned char* buffer = (unsigned char*)malloc((size_t)w * h * 4);
    int ok = 0;
    if (buffer && kui_canvas_read_pixels(canvas, format, buffer, (size_t)w * h * 4, 0, &w, &h) == KUI_OK) {
        ok = is_rgba(buffer, w, x, y, r, g, b, a, tol);
        if (!ok) {
            const unsigned char* p = at(buffer, w, x, y);
            printf("  %s: pixel (%u,%u) is %d,%d,%d,%d, expected %d,%d,%d,%d\n", what, x, y, p[0], p[1], p[2],
                   p[3], r, g, b, a);
        }
    }
    free(buffer);
    return ok;
}

static void test_glcanvas_unsupported_contract(void) {
    KuiGLCanvas* gl = NULL;
    KuiElement* canvas = NULL;
    KuiElement* div = NULL;
    int supported = -1;
    CHECK_STATUS(kui_glcanvas_is_supported(NULL, &supported), KUI_ERR_INVALID_ARG, "is_supported: NULL window");
    CHECK_STATUS(kui_glcanvas_is_supported(g_window, NULL), KUI_ERR_INVALID_ARG, "is_supported: NULL out");
    CHECK_OK(kui_document_create_element(g_doc, "canvas", 0, &canvas), "create canvas");
    CHECK_OK(kui_document_create_element(g_doc, "div", 0, &div), "create div");
    CHECK_STATUS(kui_glcanvas_get(NULL, NULL, &gl), KUI_ERR_INVALID_ARG, "get: NULL element");
    CHECK_STATUS(kui_glcanvas_get(canvas, NULL, NULL), KUI_ERR_INVALID_ARG, "get: NULL out");
    CHECK_STATUS(kui_glcanvas_get(div, NULL, &gl), KUI_ERR_INVALID_ARG, "get: not a canvas");
    CHECK(gl == NULL, "a failed get leaves the output NULL");
    {
        KuiGLCanvasOptions bad;
        memset(&bad, 0, sizeof bad);
        bad.struct_size = sizeof bad - 1;
        CHECK_STATUS(kui_glcanvas_get(canvas, &bad, &gl), KUI_ERR_INVALID_ARG, "get: struct_size too small");
    }
    /* every function rejects a NULL handle */
    {
        KuiGLCanvas* n = NULL;
        KuiGLCanvasFrame frame;
        KuiGLCanvasInfo info;
        void* p = NULL;
        frame.struct_size = sizeof frame;
        info.struct_size = sizeof info;
        CHECK_STATUS(kui_glcanvas_release(n), KUI_ERR_INVALID_ARG, "release: NULL");
        CHECK_STATUS(kui_glcanvas_set_draw_callback(n, gl_draw, NULL, NULL), KUI_ERR_INVALID_ARG, "set_draw: NULL");
        CHECK_STATUS(kui_glcanvas_set_event_callback(n, gl_event, NULL, NULL), KUI_ERR_INVALID_ARG, "set_event: NULL");
        CHECK_STATUS(kui_glcanvas_request_frame(n), KUI_ERR_INVALID_ARG, "request_frame: NULL");
        CHECK_STATUS(kui_glcanvas_set_continuous(n, 1), KUI_ERR_INVALID_ARG, "set_continuous: NULL");
        CHECK_STATUS(kui_glcanvas_begin(n, &frame), KUI_ERR_INVALID_ARG, "begin: NULL");
        CHECK_STATUS(kui_glcanvas_end(n), KUI_ERR_INVALID_ARG, "end: NULL");
        CHECK_STATUS(kui_glcanvas_get_proc_address(n, "glClear", &p), KUI_ERR_INVALID_ARG, "get_proc_address: NULL");
        CHECK_STATUS(kui_glcanvas_get_info(n, &info), KUI_ERR_INVALID_ARG, "get_info: NULL");
    }
    kui_element_release(div);
    kui_element_release(canvas);
}

/* KUI_FORCE_CPU=1 (read when a window creates its renderer) must make the native GL canvas unavailable
 * and leave the canvas usable for 2D, in a second window. */
static void set_force_cpu(int on) {
#ifdef _WIN32
    _putenv_s("KUI_FORCE_CPU", on ? "1" : "");
#else
    if (on) setenv("KUI_FORCE_CPU", "1", 1);
    else unsetenv("KUI_FORCE_CPU");
#endif
}

static void test_glcanvas_force_cpu(void) {
    KuiWindowProps props;
    KuiWindow* cpu_window = NULL;
    KuiDocument* cpu_doc = NULL;
    KuiElement* canvas = NULL;
    KuiGLCanvas* gl = NULL;
    KuiCanvas2D* ctx = NULL;
    int supported = -1;
    memset(&props, 0, sizeof props);
    props.title = "kui-c-canvas-cpu";
    props.width = 200;
    props.height = 120;
    set_force_cpu(1);
    CHECK_OK(kui_window_create(&props, &cpu_window), "create the KUI_FORCE_CPU window");
    set_force_cpu(0);
    if (!cpu_window) return;
    CHECK_OK(kui_window_get_document(cpu_window, &cpu_doc), "document of the CPU window");
    kui_document_load_html(cpu_doc, "<html><body><canvas id=\"c\" width=\"32\" height=\"32\"></canvas></body></html>", 0);
    CHECK_OK(kui_glcanvas_is_supported(cpu_window, &supported), "is_supported on the CPU window");
    CHECK(supported == 0, "KUI_FORCE_CPU=1: not supported");
    CHECK_OK(kui_document_get_element_by_id(cpu_doc, "c", 1, &canvas), "find the canvas");
    CHECK_STATUS(kui_glcanvas_get(canvas, NULL, &gl), KUI_ERR_NOT_SUPPORTED, "KUI_FORCE_CPU=1: get is NOT_SUPPORTED");
    CHECK(gl == NULL, "no handle on failure");
    CHECK_OK(kui_canvas2d_get(canvas, &ctx), "the canvas is still free for 2D");
    if (ctx) kui_canvas2d_release(ctx);
    if (canvas) kui_element_release(canvas);
    kui_document_release(cpu_doc);
    CHECK_OK(kui_window_release(cpu_window), "release the CPU window");
}

static void test_glcanvas_native(void) {
    int supported = 0;
    KuiElement* canvas = NULL;
    KuiElement* other = NULL;
    KuiGLCanvas* gl = NULL;
    KuiGLCanvas* again = NULL;
    GLTest t;
    CHECK_OK(kui_glcanvas_is_supported(g_window, &supported), "is_supported");
    printf("  native GL canvas supported: %d\n", supported);
    CHECK_OK(kui_document_get_element_by_id(g_doc, "gl", 2, &canvas), "find #gl");
    CHECK_OK(kui_document_get_element_by_id(g_doc, "gl2", 3, &other), "find #gl2");
    if (!supported) {
        /* the contract everywhere else: NOT_SUPPORTED, nothing locked */
        CHECK_STATUS(kui_glcanvas_get(canvas, NULL, &gl), KUI_ERR_NOT_SUPPORTED, "unsupported: get");
        CHECK(gl == NULL, "unsupported: no handle");
        KuiCanvas2D* ctx = NULL;
        CHECK_OK(kui_canvas2d_get(canvas, &ctx), "unsupported: the canvas still takes a 2D context");
        if (ctx) kui_canvas2d_release(ctx);
        if (canvas) kui_element_release(canvas);
        if (other) kui_element_release(other);
        return;
    }
    kui_document_set_render_device_pixel_ratio(g_doc, 1.0f);  /* sizes below assume DPR 1 */

    /* --- get / locking --- */
    CHECK_OK(kui_glcanvas_get(canvas, NULL, &gl), "get");
    CHECK(gl != NULL, "get yields a handle");
    CHECK_OK(kui_glcanvas_get(canvas, NULL, &again), "get again");
    CHECK(again == gl, "one context per canvas: the same handle every time");
    {
        KuiCanvas2D* ctx = NULL;
        CHECK_STATUS(kui_canvas2d_get(canvas, &ctx), KUI_ERR_NOT_SUPPORTED, "a native GL canvas takes no 2D context");
        KuiGLCanvas* g2 = NULL;
        CHECK_STATUS(kui_glcanvas_get(other, NULL, &g2), KUI_OK, "another canvas gets its own context");
        if (g2) {
            CHECK(g2 != gl, "different canvas, different context");
            kui_glcanvas_release(g2);
        }
    }
    CHECK_OK(kui_glcanvas_release(again), "release the second reference");
    CHECK(gl_load(&t, gl), "load glClearColor / glClear / glGetIntegerv through get_proc_address");

    /* --- info and proc addresses --- */
    {
        KuiGLCanvasInfo info;
        void* p = (void*)1;
        memset(&info, 0xCD, sizeof info);
        info.struct_size = sizeof info;
        CHECK_OK(kui_glcanvas_get_info(gl, &info), "get_info");
        CHECK(info.gl_version[0] != 0 && info.gl_renderer[0] != 0 && info.gl_vendor[0] != 0, "info strings");
        CHECK(memchr(info.gl_version, 0, sizeof info.gl_version) != NULL, "info strings are NUL-terminated");
        CHECK(info.max_texture_size >= 1024, "info: max texture size");
        CHECK(info.samples == 0, "info: single sampled by default");
        info.struct_size = 1;
        CHECK_STATUS(kui_glcanvas_get_info(gl, &info), KUI_ERR_INVALID_ARG, "get_info: wrong struct_size");
#ifdef _WIN32
        CHECK_STATUS(kui_glcanvas_get_proc_address(gl, "glThisDoesNotExist", &p), KUI_ERR_NOT_FOUND,
                     "unknown GL function");
        CHECK(p == NULL, "unknown GL function: *out is NULL");
#else
        /* GLX: glXGetProcAddress may hand back a dispatch stub for any name (glvnd / Mesa do), so only the
         * pairing holds -- KUI_OK with a pointer, or KUI_ERR_NOT_FOUND with NULL (kui_c.h section 21). */
        {
            const KuiStatus st = kui_glcanvas_get_proc_address(gl, "glThisDoesNotExist", &p);
            CHECK((st == KUI_OK && p != NULL) || (st == KUI_ERR_NOT_FOUND && p == NULL),
                  "unknown GL function: the status and *out agree");
        }
#endif
        CHECK_STATUS(kui_glcanvas_get_proc_address(gl, NULL, &p), KUI_ERR_INVALID_ARG, "get_proc_address: NULL name");
        CHECK_STATUS(kui_glcanvas_get_proc_address(gl, "glClear", NULL), KUI_ERR_INVALID_ARG, "get_proc_address: NULL out");
    }

    /* --- size and pixels before any drawing: a fresh canvas is transparent black --- */
    {
        uint32_t w = 0, h = 0;
        CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "backing size");
        CHECK(w == 96 && h == 64, "the backing size is the width / height attribute");
        CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 10, 10, 0, 0, 0, 0, 0, "fresh canvas"),
              "a fresh native GL canvas reads as transparent black");
    }

    /* --- request_frame: one callback per request, state as documented, pixels readable --- */
    gl_live_add(&t);
    t.color[0] = 0; t.color[1] = 1; t.color[2] = 0; t.color[3] = 1;
    CHECK_OK(kui_glcanvas_set_draw_callback(gl, gl_draw, &t, gl_released), "set_draw_callback");
    gl_pump(4);
    CHECK(t.draws == 0, "no request_frame, no continuous mode: no callback");
    CHECK_OK(kui_glcanvas_request_frame(gl), "request_frame");
    gl_pump(6);
    CHECK(t.draws == 1, "request_frame: exactly one callback");
    CHECK(t.last.struct_size == sizeof(KuiGLCanvasFrame), "frame struct_size");
    CHECK(t.last.width == 96 && t.last.height == 64, "frame size");
    CHECK(t.last.framebuffer != 0 && t.last.color_texture != 0, "frame framebuffer / texture");
    CHECK(t.last.origin_bottom_left == 1, "origin is bottom-left");
    CHECK(t.last.context_generation == 1, "first context generation");
    CHECK(t.last.device_pixel_ratio > 0.99f && t.last.device_pixel_ratio < 1.01f, "frame DPR (pinned to 1)");
    CHECK((uint32_t)t.bound_fbo == t.last.framebuffer, "the canvas framebuffer is bound in the callback");
    CHECK(t.viewport[2] == 96 && t.viewport[3] == 64, "the viewport is the whole canvas");
    CHECK(t.nested_begin == KUI_ERR_NOT_SUPPORTED, "begin inside the draw callback is refused");
    CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 10, 10, 0, 255, 0, 255, 0, "green"),
          "kui_canvas_read_pixels sees what the callback drew (RGBA)");
    CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 95, 63, 0, 255, 0, 255, 0, "green corner"),
          "the last pixel row / column too");
    gl_pump(6);
    CHECK(t.draws == 1, "a one-shot request does not repeat");

    /* --- continuous mode --- */
    t.color[0] = 1; t.color[1] = 0; t.color[2] = 0; t.color[3] = 1;
    CHECK_OK(kui_glcanvas_set_continuous(gl, 1), "set_continuous on");
    gl_pump(8);
    CHECK(t.draws >= 4, "continuous mode: a callback every frame");
    CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 40, 30, 255, 0, 0, 255, 0, "red"), "red RGBA");
    CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_BGRA8_PREMUL, 40, 30, 0, 0, 255, 255, 0, "red BGRA"),
          "BGRA premultiplied bytes are B G R A");
    CHECK_OK(kui_glcanvas_set_continuous(gl, 0), "set_continuous off");
    gl_pump(2);
    {
        const int after_off = t.draws;
        gl_pump(6);
        CHECK(t.draws == after_off, "continuous mode off: callbacks stop");
    }

    /* --- half transparent content: straight and premultiplied readback --- */
    t.color[0] = 0.5f; t.color[1] = 0; t.color[2] = 0; t.color[3] = 0.5f;  /* premultiplied: 50% red */
    CHECK_OK(kui_glcanvas_request_frame(gl), "request_frame (50% red)");
    gl_pump(6);
    CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 5, 5, 255, 0, 0, 128, 1, "50% red straight"),
          "straight alpha divides the premultiplied color back out");
    CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_BGRA8_PREMUL, 5, 5, 0, 0, 128, 128, 1, "50% red premul"),
          "premultiplied bytes come out as drawn");

    /* --- begin / end: draw right now, outside the frame --- */
    {
        KuiGLCanvasFrame f;
        memset(&f, 0, sizeof f);
        f.struct_size = sizeof f;
        CHECK_STATUS(kui_glcanvas_end(gl), KUI_ERR_NOT_FOUND, "end without begin");
        CHECK_OK(kui_glcanvas_begin(gl, &f), "begin");
        CHECK(f.width == 96 && f.height == 64 && f.framebuffer != 0, "begin fills the frame");
        {
            int bound = 0;
            t.get_integerv(GL_FRAMEBUFFER_BINDING_, &bound);
            CHECK((uint32_t)bound == f.framebuffer, "begin binds the canvas framebuffer");
        }
        CHECK_STATUS(kui_glcanvas_begin(gl, NULL), KUI_ERR_NOT_SUPPORTED, "no nesting");
        t.clear_color(0.0f, 0.0f, 1.0f, 1.0f);
        t.clear(GL_COLOR_BUFFER_BIT_);
        CHECK_OK(kui_glcanvas_end(gl), "end");
        CHECK_STATUS(kui_glcanvas_end(gl), KUI_ERR_NOT_FOUND, "end twice");
        CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 20, 20, 0, 0, 255, 255, 0, "blue"),
              "what was drawn between begin and end is in the canvas");
        f.struct_size = 3;
        CHECK_STATUS(kui_glcanvas_begin(gl, &f), KUI_ERR_INVALID_ARG, "begin: wrong struct_size");
    }

    /* --- size: set_backing_size resizes the bitmap, discards content, fires RESIZED --- */
    CHECK_OK(kui_glcanvas_set_event_callback(gl, gl_event, &t, NULL), "set_event_callback");
    CHECK_OK(kui_canvas_set_backing_size(canvas, 128, 80), "set_backing_size");
    {
        uint32_t w = 0, h = 0;
        CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "backing size after resize");
        CHECK(w == 128 && h == 80, "the bitmap follows set_backing_size");
        CHECK(t.events == 1 && t.last_event == KUI_GLCANVAS_EVENT_RESIZED && t.event_w == 128 && t.event_h == 80,
              "RESIZED with the new size");
        CHECK(gl_pixel_is(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, 20, 20, 0, 0, 0, 0, 0, "after resize"),
              "resizing discards the old content");
        CHECK_OK(kui_canvas_set_backing_size(canvas, 128, 80), "same size again");
        CHECK(t.events == 1, "the same size fires nothing");
    }
    {
        /* a buffer one byte too small is refused and nothing is written */
        unsigned char tiny[16];
        CHECK_STATUS(kui_canvas_read_pixels(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, tiny, sizeof tiny, 0, NULL, NULL),
                     KUI_ERR_BUFFER_TOO_SMALL, "read_pixels: buffer too small");
    }

    /* --- callback ownership (release_fn runs once, when KUI lets go of user_data) --- */
    CHECK(t.released == 0, "release_fn has not run while the callback is installed");
    {
        GLTest replacement;
        memset(&replacement, 0, sizeof replacement);
        gl_live_add(&replacement);
        CHECK_OK(kui_glcanvas_set_draw_callback(gl, gl_draw, &replacement, gl_released), "replace the draw callback");
        CHECK(t.released == 1, "replacing the callback releases the old user_data exactly once");
        CHECK_OK(kui_glcanvas_set_draw_callback(gl, NULL, NULL, NULL), "clear the draw callback");
        CHECK(replacement.released == 1, "clearing releases it too");
        CHECK_OK(kui_glcanvas_request_frame(gl), "request_frame with no callback");
        gl_pump(4);
        CHECK(replacement.draws == 0, "no callback, no draw");
        gl_live_remove(&replacement);
    }

    /* --- end of the section: the callbacks outlive the handle (they live as long as the element), and t is on
     * this stack frame: clear them before returning, then release the handle; the element stays valid --- */
    CHECK_OK(kui_glcanvas_set_event_callback(gl, NULL, NULL, NULL), "clear the event callback before t goes away");
    gl_live_remove(&t);
    CHECK_OK(kui_glcanvas_release(gl), "release the handle");
    kui_element_release(canvas);
    kui_element_release(other);
}

static void test_glcanvas_auto_size_and_dpr(void) {
    int supported = 0;
    KuiElement* canvas = NULL;
    KuiGLCanvas* gl = NULL;
    GLTest t;
    uint32_t w = 0, h = 0;
    CHECK_OK(kui_glcanvas_is_supported(g_window, &supported), "is_supported");
    if (!supported) return;
    CHECK_OK(kui_document_get_element_by_id(g_doc, "glauto", 6, &canvas), "find #glauto");
    kui_document_set_render_device_pixel_ratio(g_doc, 1.0f);
    gl_pump(3);
    {
        KuiGLCanvasOptions options;
        memset(&options, 0, sizeof options);
        options.struct_size = sizeof options;
        options.auto_size = 1;
        options.depth_stencil = 1;
        CHECK_OK(kui_glcanvas_get(canvas, &options, &gl), "get with auto_size");
    }
    if (!gl) {
        kui_element_release(canvas);
        return;
    }
    CHECK(gl_load(&t, gl), "load GL functions");
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "auto_size backing size");
    CHECK(w == 120 && h == 60, "auto_size: the content box (120 x 60 CSS px) times DPR 1");
    gl_live_add(&t);
    CHECK_OK(kui_glcanvas_set_event_callback(gl, gl_event, &t, NULL), "set_event_callback");
    CHECK_OK(kui_glcanvas_set_draw_callback(gl, gl_draw, &t, NULL), "set_draw_callback");
    t.color[0] = 1; t.color[1] = 1; t.color[2] = 0; t.color[3] = 1;
    CHECK_OK(kui_glcanvas_request_frame(gl), "request_frame");
    gl_pump(4);
    CHECK(t.draws == 1 && t.last.width == 120 && t.last.height == 60, "the callback sees the auto size");

    /* the device pixel ratio doubles: the bitmap follows by itself, one RESIZED, content discarded */
    t.events = 0;
    CHECK_OK(kui_document_set_render_device_pixel_ratio(g_doc, 2.0f), "DPR 2");
    kui_element_request_repaint(canvas);  /* a real DPI change repaints the window; this stand-in does it by hand */
    gl_pump(6);
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "auto_size backing size at DPR 2");
    CHECK(w == 240 && h == 120, "auto_size follows the device pixel ratio");
    CHECK(t.events >= 1 && t.last_event == KUI_GLCANVAS_EVENT_RESIZED && t.event_w == 240 && t.event_h == 120,
          "RESIZED with the DPR-scaled size");
    /* set_backing_size does not apply to an auto_size canvas */
    CHECK_OK(kui_canvas_set_backing_size(canvas, 10, 10), "set_backing_size on an auto_size canvas");
    CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "size after set_backing_size");
    CHECK(w == 240 && h == 120, "layout decides the size of an auto_size canvas");
    kui_document_set_render_device_pixel_ratio(g_doc, 1.0f);
    kui_element_request_repaint(canvas);
    gl_pump(4);
    /* t is on this stack frame and the callbacks live as long as the element: clear them before returning */
    CHECK_OK(kui_glcanvas_set_draw_callback(gl, NULL, NULL, NULL), "clear the draw callback before t goes away");
    CHECK_OK(kui_glcanvas_set_event_callback(gl, NULL, NULL, NULL), "clear the event callback before t goes away");
    gl_live_remove(&t);
    kui_glcanvas_release(gl);
    kui_element_release(canvas);
}

static void test_glcanvas_context_lost(void) {
    /* A second window whose destruction loses the context: LOST with a 0 x 0 size, then every call on the
     * handle is harmless. The document and canvas outlive the window through their own handles. */
    KuiWindowProps props;
    KuiWindow* window2 = NULL;
    KuiDocument* doc2 = NULL;
    KuiElement* canvas = NULL;
    KuiGLCanvas* gl = NULL;
    GLTest t;
    int supported = 0;
    memset(&props, 0, sizeof props);
    props.title = "kui-c-canvas-gl-lost";
    props.width = 200;
    props.height = 120;
    CHECK_OK(kui_glcanvas_is_supported(g_window, &supported), "is_supported");
    if (!supported) return;
    CHECK_OK(kui_window_create(&props, &window2), "create the second window");
    if (!window2) return;
    kui_window_get_document(window2, &doc2);
    kui_document_load_html(doc2, "<html><body><canvas id=\"c\" width=\"32\" height=\"32\"></canvas></body></html>", 0);
    CHECK_OK(kui_window_process_frame(window2), "first frame of the second window");
    CHECK_OK(kui_document_get_element_by_id(doc2, "c", 1, &canvas), "find the canvas");
    CHECK_OK(kui_glcanvas_get(canvas, NULL, &gl), "get on the second window");
    if (gl && gl_load(&t, gl)) {
        void* p = NULL;
        KuiGLCanvasInfo info;
        KuiGLCanvasFrame frame;
        uint32_t w = 7, h = 7;
        info.struct_size = sizeof info;
        frame.struct_size = sizeof frame;
        gl_live_add(&t);
        CHECK_OK(kui_glcanvas_set_event_callback(gl, gl_event, &t, gl_released), "event callback");
        CHECK_OK(kui_window_release(window2), "destroy the window");
        CHECK(t.events == 1 && t.last_event == KUI_GLCANVAS_EVENT_LOST && t.event_w == 0 && t.event_h == 0,
              "LOST with a 0 x 0 size");
        CHECK_OK(kui_glcanvas_request_frame(gl), "request_frame on a lost context is harmless");
        CHECK_OK(kui_glcanvas_set_continuous(gl, 1), "set_continuous on a lost context is harmless");
        CHECK_STATUS(kui_glcanvas_begin(gl, &frame), KUI_ERR_NOT_SUPPORTED, "begin: context lost");
        CHECK_STATUS(kui_glcanvas_get_info(gl, &info), KUI_ERR_NOT_SUPPORTED, "get_info: context lost");
        CHECK_STATUS(kui_glcanvas_get_proc_address(gl, "glClear", &p), KUI_ERR_NOT_SUPPORTED,
                     "get_proc_address: context lost");
        CHECK_OK(kui_canvas_get_backing_size(canvas, &w, &h), "backing size of a lost canvas");
        CHECK(w == 0 && h == 0, "a lost context has no bitmap");
        {
            unsigned char px[4];
            CHECK_STATUS(kui_canvas_read_pixels(canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0, NULL, NULL),
                         KUI_OK, "read_pixels of a 0 x 0 bitmap reads nothing");
        }
        CHECK_OK(kui_glcanvas_release(gl), "release the handle after the window is gone");
        CHECK(t.released == 0, "the context (and its callbacks) lives as long as the element");
        kui_element_release(canvas);
        canvas = NULL;
        kui_document_release(doc2);
        doc2 = NULL;
        CHECK(t.released == 1, "the event callback's user_data is released when the document goes");
        gl_live_remove(&t);  /* the document (and with it the callback) is gone: nothing can reach t any more */
    } else {
        kui_window_release(window2);
    }
    if (canvas) kui_element_release(canvas);
    if (doc2) kui_document_release(doc2);
}

/* --- 17. second part of section 20 (3.62.0): patterns, filters, hit testing, path copies, encoded and
 *     element images, offscreen canvases, reading the state back ------------------------------------- */

/* A solid w x h image of one RGBA color. */
static KuiCanvasImage* solid_image(uint32_t w, uint32_t h, unsigned char r, unsigned char g, unsigned char b,
                                   unsigned char a) {
    unsigned char* px = (unsigned char*)malloc((size_t)w * h * 4);
    KuiCanvasImage* image = NULL;
    if (!px) return NULL;
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        px[i * 4] = r;
        px[i * 4 + 1] = g;
        px[i * 4 + 2] = b;
        px[i * 4 + 3] = a;
    }
    kui_canvas_image_create_rgba(px, w, h, 0, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, &image);
    free(px);
    return image;
}

static int state_string_is(KuiCanvas2D* ctx, KuiCanvas2DStateString which, const char* expected) {
    char buf[128];
    size_t len = 0;
    if (kui_canvas2d_get_state_string(ctx, which, buf, sizeof buf, &len) != KUI_OK) return 0;
    if (strcmp(buf, expected) != 0 || len != strlen(expected)) {
        printf("  state string %d is \"%s\", expected \"%s\"\n", (int)which, buf, expected);
        return 0;
    }
    return 1;
}

static void test_patterns(void) {
    Canvas c;
    KuiCanvasPattern* pattern = NULL;
    KuiCanvasImage* red = solid_image(2, 2, 255, 0, 0, 255);
    KuiCanvasImage* blue = solid_image(4, 4, 0, 0, 255, 255);
    CHECK(make_canvas(&c, 20, 20), "canvas");
    CHECK(red && blue, "pattern source images");

    CHECK_STATUS(kui_canvas_pattern_create(red, KUI_CANVAS_REPEAT, NULL), KUI_ERR_INVALID_ARG, "pattern: NULL out");
    pattern = (KuiCanvasPattern*)(void*)1;
    CHECK_STATUS(kui_canvas_pattern_create(NULL, KUI_CANVAS_REPEAT, &pattern), KUI_ERR_INVALID_ARG,
                 "pattern: NULL image");
    CHECK(pattern == NULL, "a failed create leaves the output NULL");
    CHECK_STATUS(kui_canvas_pattern_create(red, (KuiCanvasRepetition)4, &pattern), KUI_ERR_INVALID_ARG,
                 "pattern: repetition out of range");

    /* repeat: the 2 x 2 red tile covers the whole rectangle; releasing both references right after setting it
     * as the style does not change the style */
    CHECK_OK(kui_canvas_pattern_create(red, KUI_CANVAS_REPEAT, &pattern), "create a repeat pattern");
    CHECK_OK(kui_canvas2d_set_fill_pattern(c.ctx, pattern), "set_fill_pattern");
    CHECK_OK(kui_canvas_pattern_release(pattern), "release the pattern");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILL_STYLE, "[CanvasPattern]"), "fill style reads [CanvasPattern]");
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 20, 20);
    PIXEL(c, 0, 0, 255, 0, 0, 255, "repeat: first tile");
    PIXEL(c, 17, 19, 255, 0, 0, 255, "repeat: far tile");

    /* no-repeat: one 4 x 4 blue tile at the user-space origin, the rest stays transparent; translate moves the
     * tile origin with the shape */
    clear(&c);
    CHECK_OK(kui_canvas_pattern_create(blue, KUI_CANVAS_NO_REPEAT, &pattern), "create a no-repeat pattern");
    kui_canvas2d_set_fill_pattern(c.ctx, pattern);
    kui_canvas2d_translate(c.ctx, 5, 5);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 10, 10);
    PIXEL(c, 6, 6, 0, 0, 255, 255, "no-repeat: the tile starts at the translated origin");
    CLEAR_PIXEL(c, 4, 4, "no-repeat: nothing before the origin");
    CLEAR_PIXEL(c, 12, 12, "no-repeat: nothing after the single tile");
    kui_canvas_pattern_release(pattern);

    /* repeat-x / repeat-y with the 2 x 2 tile */
    clear(&c);
    CHECK_OK(kui_canvas_pattern_create(red, KUI_CANVAS_REPEAT_X, &pattern), "create a repeat-x pattern");
    kui_canvas2d_set_fill_pattern(c.ctx, pattern);
    kui_canvas_pattern_release(pattern);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 20, 20);
    PIXEL(c, 15, 1, 255, 0, 0, 255, "repeat-x: along the first row of tiles");
    CLEAR_PIXEL(c, 1, 15, "repeat-x: not downwards");
    clear(&c);
    CHECK_OK(kui_canvas_pattern_create(red, KUI_CANVAS_REPEAT_Y, &pattern), "create a repeat-y pattern");
    kui_canvas2d_set_fill_pattern(c.ctx, pattern);
    kui_canvas_pattern_release(pattern);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 20, 20);
    PIXEL(c, 1, 15, 255, 0, 0, 255, "repeat-y: down the first column of tiles");
    CLEAR_PIXEL(c, 15, 1, "repeat-y: not sideways");

    /* stroke pattern */
    clear(&c);
    CHECK_OK(kui_canvas_pattern_create(blue, KUI_CANVAS_REPEAT, &pattern), "create a stroke pattern");
    CHECK_OK(kui_canvas2d_set_stroke_pattern(c.ctx, pattern), "set_stroke_pattern");
    kui_canvas_pattern_release(pattern);
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_STROKE_STYLE, "[CanvasPattern]"), "stroke style reads [CanvasPattern]");
    kui_canvas2d_set_line_width(c.ctx, 4);
    kui_canvas2d_stroke_rect(c.ctx, 4, 4, 12, 12);
    PIXEL(c, 4, 10, 0, 0, 255, 255, "stroke pattern on the left edge");
    CLEAR_PIXEL(c, 10, 10, "stroke pattern: the inside is not painted");

    CHECK_STATUS(kui_canvas2d_set_fill_pattern(c.ctx, NULL), KUI_ERR_INVALID_ARG, "set_fill_pattern: NULL pattern");
    CHECK_STATUS(kui_canvas2d_set_stroke_pattern(c.ctx, NULL), KUI_ERR_INVALID_ARG, "set_stroke_pattern: NULL pattern");
    CHECK_STATUS(kui_canvas_pattern_release(NULL), KUI_ERR_INVALID_ARG, "pattern_release: NULL");
    kui_canvas_image_release(red);
    kui_canvas_image_release(blue);
    free_canvas(&c);
}

static void test_filters(void) {
    Canvas c;
    CHECK(make_canvas(&c, 24, 12), "canvas");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILTER, "none"), "filter starts as none");
    /* grayscale(1): R' = G' = B' = 0.2126 R + 0.7152 G + 0.0722 B; pure red gives 54 */
    CHECK_OK(kui_canvas2d_set_filter_css(c.ctx, "grayscale(1)", 0), "set grayscale(1)");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILTER, "grayscale(1)"), "filter reads back as set");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_fill_rect(c.ctx, 0, 0, 8, 8);
    CHECK(pixel_is(&c, 4, 4, 54, 54, 54, 255, 2, "grayscale red"), "grayscale(1) turns red into its luminance");
    /* the filter is part of the saved state */
    kui_canvas2d_save(c.ctx);
    CHECK_OK(kui_canvas2d_set_filter_css(c.ctx, "none", 0), "set none");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILTER, "none"), "none reads back as none");
    kui_canvas2d_fill_rect(c.ctx, 8, 0, 8, 8);
    PIXEL(c, 12, 4, 255, 0, 0, 255, "no filter: plain red");
    kui_canvas2d_restore(c.ctx);
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILTER, "grayscale(1)"), "restore brings the filter back");
    /* this version keeps a string it does not understand and draws without that function */
    CHECK_OK(kui_canvas2d_set_filter_css(c.ctx, "frobnicate(3)", 0), "an unknown function is accepted");
    kui_canvas2d_fill_rect(c.ctx, 16, 0, 8, 8);
    PIXEL(c, 20, 4, 255, 0, 0, 255, "an unknown function filters nothing");
    /* blur spreads the edge: the pixel just outside a blurred square is partly covered */
    clear(&c);
    kui_canvas2d_set_filter_css(c.ctx, "blur(2px)", 0);
    kui_canvas2d_set_fill_color(c.ctx, 0x000000ffu);
    kui_canvas2d_fill_rect(c.ctx, 4, 2, 8, 8);
    {
        unsigned char* px = read_all(&c, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL);
        CHECK(px && px[(5 * 24 + 13) * 4 + 3] > 0 && px[(5 * 24 + 13) * 4 + 3] < 255,
              "blur(2px): a pixel next to the square is partly covered");
        CHECK(px && px[(5 * 24 + 22) * 4 + 3] == 0, "blur(2px): far away stays clear");
        free(px);
    }
    CHECK_STATUS(kui_canvas2d_set_filter_css(c.ctx, NULL, 0), KUI_ERR_INVALID_ARG, "set_filter_css: NULL string");
    free_canvas(&c);
}

static void test_hit_testing(void) {
    Canvas c;
    int inside = -1;
    CHECK(make_canvas(&c, 160, 40), "canvas");
    /* a five-pointed star drawn in one stroke: the middle has winding number 2 */
    const float star[10] = {20, 2, 30, 36, 2, 14, 38, 14, 10, 36};
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, star[0], star[1]);
    for (int i = 1; i < 5; ++i) kui_canvas2d_line_to(c.ctx, star[i * 2], star[i * 2 + 1]);
    kui_canvas2d_close_path(c.ctx);
    CHECK_OK(kui_canvas2d_is_point_in_path(c.ctx, 20, 20, KUI_CANVAS_FILL_NONZERO, &inside), "is_point_in_path");
    CHECK(inside == 1, "non-zero: the middle of the star is inside");
    kui_canvas2d_is_point_in_path(c.ctx, 20, 20, KUI_CANVAS_FILL_EVENODD, &inside);
    CHECK(inside == 0, "even-odd: the middle of the star is a hole");
    kui_canvas2d_is_point_in_path(c.ctx, 20, 6, KUI_CANVAS_FILL_EVENODD, &inside);
    CHECK(inside == 1, "even-odd: a tip of the star is inside");
    kui_canvas2d_is_point_in_path(c.ctx, 1, 38, KUI_CANVAS_FILL_NONZERO, &inside);
    CHECK(inside == 0, "a corner outside the star");
    /* the point is in canvas pixels: a path built under a translation is asked where it is on the canvas */
    kui_canvas2d_translate(c.ctx, 100, 0);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_rect(c.ctx, 0, 0, 10, 10);
    kui_canvas2d_reset_transform(c.ctx);
    kui_canvas2d_is_point_in_path(c.ctx, 105, 5, KUI_CANVAS_FILL_NONZERO, &inside);
    CHECK(inside == 1, "is_point_in_path takes canvas coordinates");
    kui_canvas2d_is_point_in_path(c.ctx, 5, 5, KUI_CANVAS_FILL_NONZERO, &inside);
    CHECK(inside == 0, "the untranslated place is empty");

    /* stroke: a horizontal line 4 wide covers y 8..12 */
    kui_canvas2d_set_line_width(c.ctx, 4);
    kui_canvas2d_begin_path(c.ctx);
    kui_canvas2d_move_to(c.ctx, 0, 10);
    kui_canvas2d_line_to(c.ctx, 20, 10);
    CHECK_OK(kui_canvas2d_is_point_in_stroke(c.ctx, 10, 11.5f, &inside), "is_point_in_stroke");
    CHECK(inside == 1, "inside the stroke width");
    kui_canvas2d_is_point_in_stroke(c.ctx, 10, 13, &inside);
    CHECK(inside == 0, "outside the stroke width");

    /* path objects: a square with a square hole (same direction twice) */
    KuiCanvasPath* ring = NULL;
    const uint8_t verbs[2] = {KUI_CANVAS_PATH_RECT, KUI_CANVAS_PATH_RECT};
    const float pts[8] = {0, 0, 30, 30, 10, 10, 10, 10};
    kui_canvas_path_create(&ring);
    kui_canvas_path_append(ring, verbs, 2, pts, 8);
    CHECK_OK(kui_canvas2d_is_point_in_path_object(c.ctx, ring, 15, 15, KUI_CANVAS_FILL_NONZERO, &inside),
             "is_point_in_path_object");
    CHECK(inside == 1, "object, non-zero: the hole is covered twice");
    kui_canvas2d_is_point_in_path_object(c.ctx, ring, 15, 15, KUI_CANVAS_FILL_EVENODD, &inside);
    CHECK(inside == 0, "object, even-odd: the hole");
    kui_canvas2d_is_point_in_path_object(c.ctx, ring, 5, 5, KUI_CANVAS_FILL_EVENODD, &inside);
    CHECK(inside == 1, "object, even-odd: the frame");
    /* a path object is in user space: under translate(50, 0) the frame is at x 50..80 on the canvas */
    kui_canvas2d_translate(c.ctx, 50, 0);
    kui_canvas2d_is_point_in_path_object(c.ctx, ring, 55, 5, KUI_CANVAS_FILL_EVENODD, &inside);
    CHECK(inside == 1, "object: the point goes through the inverse transform");
    kui_canvas2d_is_point_in_path_object(c.ctx, ring, 5, 5, KUI_CANVAS_FILL_EVENODD, &inside);
    CHECK(inside == 0, "object: the untranslated place is empty");
    kui_canvas2d_set_line_width(c.ctx, 2);
    CHECK_OK(kui_canvas2d_is_point_in_stroke_object(c.ctx, ring, 50.5f, 15, &inside), "is_point_in_stroke_object");
    CHECK(inside == 1, "object stroke: on the left edge");
    kui_canvas2d_is_point_in_stroke_object(c.ctx, ring, 55, 5, &inside);
    CHECK(inside == 0, "object stroke: inside the frame, off the edges");
    kui_canvas2d_scale(c.ctx, 0, 0);
    inside = -1;
    CHECK_OK(kui_canvas2d_is_point_in_path_object(c.ctx, ring, 55, 5, KUI_CANVAS_FILL_NONZERO, &inside),
             "a transform that cannot be inverted");
    CHECK(inside == 0, "nothing is inside under a transform that cannot be inverted");
    kui_canvas2d_reset_transform(c.ctx);

    inside = -1;
    CHECK_STATUS(kui_canvas2d_is_point_in_path(c.ctx, NAN, 0, KUI_CANVAS_FILL_NONZERO, &inside), KUI_ERR_INVALID_ARG,
                 "is_point_in_path: NaN");
    CHECK(inside == 0, "a rejected call answers 0");
    CHECK_STATUS(kui_canvas2d_is_point_in_path(c.ctx, 0, 0, (KuiCanvasFillRule)2, &inside), KUI_ERR_INVALID_ARG,
                 "is_point_in_path: fill rule out of range");
    CHECK_STATUS(kui_canvas2d_is_point_in_path(c.ctx, 0, 0, KUI_CANVAS_FILL_NONZERO, NULL), KUI_ERR_INVALID_ARG,
                 "is_point_in_path: NULL out");
    CHECK_STATUS(kui_canvas2d_is_point_in_stroke(c.ctx, 0, INFINITY, &inside), KUI_ERR_INVALID_ARG,
                 "is_point_in_stroke: infinite");
    CHECK_STATUS(kui_canvas2d_is_point_in_path_object(c.ctx, NULL, 0, 0, KUI_CANVAS_FILL_NONZERO, &inside),
                 KUI_ERR_INVALID_ARG, "is_point_in_path_object: NULL path");
    CHECK_STATUS(kui_canvas2d_is_point_in_stroke_object(c.ctx, ring, 0, 0, NULL), KUI_ERR_INVALID_ARG,
                 "is_point_in_stroke_object: NULL out");
    kui_canvas_path_release(ring);
    free_canvas(&c);
}

static void test_path_copies(void) {
    Canvas c;
    KuiCanvasPath* square = NULL;
    KuiCanvasPath* copy = NULL;
    KuiCanvasPath* sum = NULL;
    int inside = -1;
    const uint8_t rect = KUI_CANVAS_PATH_RECT;
    const float unit[4] = {0, 0, 10, 10};
    const float other[4] = {20, 0, 5, 5};
    CHECK(make_canvas(&c, 60, 40), "canvas");
    kui_canvas_path_create(&square);
    kui_canvas_path_append(square, &rect, 1, unit, 4);

    CHECK_OK(kui_canvas_path_clone(square, &copy), "clone");
    CHECK(copy != NULL && copy != square, "the clone is a new path");
    kui_canvas_path_append(copy, &rect, 1, other, 4);
    kui_canvas2d_is_point_in_path_object(c.ctx, copy, 22, 2, KUI_CANVAS_FILL_NONZERO, &inside);
    CHECK(inside == 1, "the clone has its new rectangle");
    kui_canvas2d_is_point_in_path_object(c.ctx, square, 22, 2, KUI_CANVAS_FILL_NONZERO, &inside);
    CHECK(inside == 0, "the original does not");
    kui_canvas2d_is_point_in_path_object(c.ctx, copy, 5, 5, KUI_CANVAS_FILL_NONZERO, &inside);
    CHECK(inside == 1, "the clone kept the original rectangle");

    kui_canvas_path_create(&sum);
    const KuiCanvasMatrix move = {1, 0, 0, 1, 20, 5};
    const KuiCanvasMatrix stretch = {2, 0, 0, 3, 40, 0};
    CHECK_OK(kui_canvas_path_add_path(sum, square, &move), "add_path with a translation");
    CHECK_OK(kui_canvas_path_add_path(sum, square, &stretch), "add_path with a scale");
    kui_canvas2d_set_fill_color(c.ctx, 0xff0000ffu);
    kui_canvas2d_fill_path(c.ctx, sum, KUI_CANVAS_FILL_NONZERO);
    PIXEL(c, 25, 10, 255, 0, 0, 255, "add_path: the translated square");
    CLEAR_PIXEL(c, 5, 5, "add_path: nothing at the original place");
    CLEAR_PIXEL(c, 25, 2, "add_path: nothing above the translated square");
    PIXEL(c, 58, 28, 255, 0, 0, 255, "add_path: the stretched square reaches (60, 30)");
    CLEAR_PIXEL(c, 58, 32, "add_path: and stops there");
    /* a..f in DOMMatrix order: b is y depending on x (a shear) */
    {
        KuiCanvasPath* sheared = NULL;
        const KuiCanvasMatrix shear = {1, 1, 0, 1, 0, 0};
        kui_canvas_path_create(&sheared);
        kui_canvas_path_add_path(sheared, square, &shear);
        kui_canvas2d_is_point_in_path_object(c.ctx, sheared, 9, 15, KUI_CANVAS_FILL_NONZERO, &inside);
        CHECK(inside == 1, "shear: (9, 15) comes from (9, 6)");
        kui_canvas2d_is_point_in_path_object(c.ctx, sheared, 1, 15, KUI_CANVAS_FILL_NONZERO, &inside);
        CHECK(inside == 0, "shear: (1, 15) comes from (1, 14), outside");
        kui_canvas_path_release(sheared);
    }
    /* NULL transform = identity; a path added to itself doubles */
    CHECK_OK(kui_canvas_path_add_path(copy, square, NULL), "add_path without a transform");
    {
        const KuiCanvasMatrix right = {1, 0, 0, 1, 30, 0};
        CHECK_OK(kui_canvas_path_add_path(square, square, &right), "add a path to itself");
        kui_canvas2d_is_point_in_path_object(c.ctx, square, 5, 5, KUI_CANVAS_FILL_NONZERO, &inside);
        CHECK(inside == 1, "self add: the first square");
        kui_canvas2d_is_point_in_path_object(c.ctx, square, 35, 5, KUI_CANVAS_FILL_NONZERO, &inside);
        CHECK(inside == 1, "self add: the copy at x + 30");
        kui_canvas2d_is_point_in_path_object(c.ctx, square, 20, 5, KUI_CANVAS_FILL_NONZERO, &inside);
        CHECK(inside == 0, "self add: nothing in between");
    }
    {
        const KuiCanvasMatrix bad = {1, 0, 0, NAN, 0, 0};
        CHECK_STATUS(kui_canvas_path_add_path(sum, square, &bad), KUI_ERR_INVALID_ARG, "add_path: NaN matrix");
    }
    CHECK_STATUS(kui_canvas_path_add_path(sum, NULL, NULL), KUI_ERR_INVALID_ARG, "add_path: NULL other");
    CHECK_STATUS(kui_canvas_path_add_path(NULL, square, NULL), KUI_ERR_INVALID_ARG, "add_path: NULL path");
    CHECK_STATUS(kui_canvas_path_clone(NULL, &copy), KUI_ERR_INVALID_ARG, "clone: NULL path");
    CHECK(copy == NULL, "a failed clone leaves the output NULL");
    CHECK_STATUS(kui_canvas_path_clone(square, NULL), KUI_ERR_INVALID_ARG, "clone: NULL out");
    kui_canvas_path_release(sum);
    kui_canvas_path_release(square);
    free_canvas(&c);
}

static void test_encoded_and_element_images(void) {
    Canvas c, src;
    KuiCanvasImage* image = NULL;
    uint32_t w = 0, h = 0;
    CHECK(make_canvas(&c, 16, 12), "canvas");
    CHECK(make_canvas(&src, 4, 4), "source canvas");

    /* encoded bytes: the same 2 x 2 BMP as the file test, decoded from memory */
    unsigned char bytes[sizeof kTestBmp];
    memcpy(bytes, kTestBmp, sizeof bytes);
    CHECK_OK(kui_canvas_image_create_encoded(bytes, sizeof bytes, &image), "create_encoded");
    memset(bytes, 0, sizeof bytes); /* the bytes were copied */
    if (image) {
        kui_canvas_image_get_size(image, &w, &h);
        CHECK(w == 2 && h == 2, "encoded image is 2 x 2");
        kui_canvas2d_set_image_smoothing(c.ctx, 0);
        kui_canvas2d_draw_image(c.ctx, image, NULL, NULL);
        PIXEL(c, 0, 0, 255, 0, 0, 255, "encoded: top-left red");
        PIXEL(c, 1, 0, 0, 255, 0, 255, "encoded: top-right green");
        PIXEL(c, 0, 1, 0, 0, 255, 255, "encoded: bottom-left blue");
        PIXEL(c, 1, 1, 255, 255, 255, 255, "encoded: bottom-right white");
        kui_canvas_image_release(image);
    }
    {
        const char junk[] = "not an image at all";
        const unsigned char png_signature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        image = (KuiCanvasImage*)(void*)1;
        CHECK_STATUS(kui_canvas_image_create_encoded(junk, sizeof junk, &image), KUI_ERR_PARSE, "encoded: junk");
        CHECK(image == NULL, "a failed decode leaves the output NULL");
        CHECK_STATUS(kui_canvas_image_create_encoded(png_signature, sizeof png_signature, &image), KUI_ERR_PARSE,
                     "encoded: a PNG signature and nothing else");
        CHECK_STATUS(kui_canvas_image_create_encoded(junk, 0, &image), KUI_ERR_INVALID_ARG, "encoded: size 0");
        CHECK_STATUS(kui_canvas_image_create_encoded(NULL, 4, &image), KUI_ERR_INVALID_ARG, "encoded: NULL data");
        CHECK_STATUS(kui_canvas_image_create_encoded(junk, 4, NULL), KUI_ERR_INVALID_ARG, "encoded: NULL out");
    }

    /* a <canvas> source: the image is a snapshot, later drawing does not change it */
    kui_canvas2d_set_fill_color(src.ctx, 0x00ff00ffu);
    kui_canvas2d_fill_rect(src.ctx, 0, 0, 4, 4);
    CHECK_OK(kui_canvas_image_from_element(src.element, &image), "image_from_element(<canvas>)");
    kui_canvas2d_set_fill_color(src.ctx, 0xff00ffffu);
    kui_canvas2d_fill_rect(src.ctx, 0, 0, 4, 4);
    if (image) {
        kui_canvas_image_get_size(image, &w, &h);
        CHECK(w == 4 && h == 4, "canvas snapshot is the bitmap size");
        clear(&c);
        kui_canvas2d_draw_image(c.ctx, image, NULL, NULL);
        PIXEL(c, 2, 2, 0, 255, 0, 255, "the snapshot keeps the green it was taken with");
        kui_canvas_image_release(image);
    }
    /* draw_element in its three forms; src is now magenta */
    clear(&c);
    kui_canvas2d_set_image_smoothing(c.ctx, 0);
    CHECK_OK(kui_canvas2d_draw_element(c.ctx, src.element, NULL, NULL), "draw_element at the origin");
    PIXEL(c, 3, 3, 255, 0, 255, 255, "draw_element: at the origin, natural size");
    CLEAR_PIXEL(c, 4, 4, "draw_element: natural size ends at 4");
    {
        KuiRect dst = {8, 0, 8, 8};
        CHECK_OK(kui_canvas2d_draw_element(c.ctx, src.element, NULL, &dst), "draw_element into a rectangle");
        PIXEL(c, 15, 7, 255, 0, 255, 255, "draw_element: scaled to 8 x 8");
        KuiRect part = {0, 0, 2, 2}, to = {0, 8, 4, 4};
        kui_canvas2d_set_fill_color(src.ctx, 0x0000ffffu);
        kui_canvas2d_fill_rect(src.ctx, 0, 0, 2, 2); /* top-left quarter of the source becomes blue */
        CHECK_OK(kui_canvas2d_draw_element(c.ctx, src.element, &part, &to), "draw_element with a source rectangle");
        PIXEL(c, 3, 11, 0, 0, 255, 255, "draw_element: the blue quarter, scaled x2");
        KuiRect empty = {0, 0, 0, 3};
        CHECK_OK(kui_canvas2d_draw_element(c.ctx, src.element, NULL, &empty), "an empty destination draws nothing");
        KuiRect nan_rect = {NAN, 0, 1, 1};
        CHECK_STATUS(kui_canvas2d_draw_element(c.ctx, src.element, &nan_rect, NULL), KUI_ERR_INVALID_ARG,
                     "draw_element: NaN rectangle");
    }
    /* the source may be the context's own canvas: copy the left half onto the right half */
    {
        KuiRect left = {0, 0, 8, 12}, right = {8, 0, 8, 12};
        clear(&c);
        kui_canvas2d_set_fill_color(c.ctx, 0xff8000ffu);
        kui_canvas2d_fill_rect(c.ctx, 0, 0, 8, 12);
        CHECK_OK(kui_canvas2d_draw_element(c.ctx, c.element, &left, &right), "draw a canvas onto itself");
        PIXEL(c, 12, 6, 255, 128, 0, 255, "self copy: the right half");
    }

    /* an <img> whose picture is already decoded (the file was loaded once through the same cache) is usable
     * right away; one without a src, or still loading, is not */
    {
        const char* path = "kui_c_canvas_test_img_2x2.bmp";
        KuiElement* img = NULL;
        KuiCanvasImage* file = NULL;
        CHECK_OK(kui_document_create_element(g_doc, "img", 0, &img), "create <img>");
        CHECK_STATUS(kui_canvas_image_from_element(img, &image), KUI_ERR_NOT_FOUND, "<img> without src");
        CHECK_STATUS(kui_canvas2d_draw_element(c.ctx, img, NULL, NULL), KUI_ERR_NOT_FOUND,
                     "draw_element: <img> without src");
        if (write_test_bmp(path)) {
            CHECK_OK(kui_canvas_image_load_file(c.ctx, path, 0, &file), "load the file into the image cache");
            CHECK_OK(kui_element_set_attribute(img, "src", 0, path, 0), "set the <img> src");
            CHECK_OK(kui_canvas_image_from_element(img, &image), "image_from_element(<img>)");
            if (image) {
                kui_canvas_image_get_size(image, &w, &h);
                CHECK(w == 2 && h == 2, "the <img> picture is 2 x 2");
                kui_canvas_image_release(image);
            }
            clear(&c);
            kui_canvas2d_set_image_smoothing(c.ctx, 0);
            CHECK_OK(kui_canvas2d_draw_element(c.ctx, img, NULL, NULL), "draw_element(<img>)");
            PIXEL(c, 0, 0, 255, 0, 0, 255, "<img>: top-left red");
            PIXEL(c, 1, 1, 255, 255, 255, 255, "<img>: bottom-right white");
            if (file) kui_canvas_image_release(file);
            remove(path);
        } else {
            CHECK(0, "could not write the <img> test BMP");
        }
        kui_element_set_attribute(img, "src", 0, "no/such/dir/kui_c_missing_image.png", 0);
        CHECK_STATUS(kui_canvas_image_from_element(img, &image), KUI_ERR_NOT_FOUND, "<img> still loading or failed");
        kui_element_release(img);
    }

    /* not an image source */
    {
        KuiElement* div = NULL;
        kui_document_create_element(g_doc, "div", 0, &div);
        image = (KuiCanvasImage*)(void*)1;
        CHECK_STATUS(kui_canvas_image_from_element(div, &image), KUI_ERR_INVALID_ARG, "image_from_element(<div>)");
        CHECK(image == NULL, "a failed image_from_element leaves the output NULL");
        CHECK_STATUS(kui_canvas2d_draw_element(c.ctx, div, NULL, NULL), KUI_ERR_INVALID_ARG, "draw_element(<div>)");
        kui_element_release(div);
    }
    /* a native GL canvas keeps its pixels in a framebuffer: not an image source in this version */
    {
        int supported = 0;
        kui_glcanvas_is_supported(g_window, &supported);
        if (supported) {
            KuiElement* glc = NULL;
            KuiGLCanvas* gl = NULL;
            kui_document_create_element(g_doc, "canvas", 0, &glc);
            kui_canvas_set_backing_size(glc, 8, 8);
            CHECK_OK(kui_glcanvas_get(glc, NULL, &gl), "lock a canvas to the native GL type");
            CHECK_STATUS(kui_canvas_image_from_element(glc, &image), KUI_ERR_NOT_SUPPORTED,
                         "image_from_element(native GL canvas)");
            CHECK_STATUS(kui_canvas2d_draw_element(c.ctx, glc, NULL, NULL), KUI_ERR_NOT_SUPPORTED,
                         "draw_element(native GL canvas)");
            if (gl) kui_glcanvas_release(gl);
            kui_element_release(glc);
        } else {
            printf("  skip: no native GL canvas here; the GL source case did not run\n");
        }
    }
    CHECK_STATUS(kui_canvas_image_from_element(NULL, &image), KUI_ERR_INVALID_ARG, "image_from_element: NULL");
    CHECK_STATUS(kui_canvas_image_from_element(src.element, NULL), KUI_ERR_INVALID_ARG,
                 "image_from_element: NULL out");
    CHECK_STATUS(kui_canvas2d_draw_element(c.ctx, NULL, NULL, NULL), KUI_ERR_INVALID_ARG, "draw_element: NULL source");
    free_canvas(&src);
    free_canvas(&c);
}

static void test_offscreen(void) {
    KuiCanvas2D* off = NULL;
    KuiCanvas2D* other = NULL;
    KuiCanvasImage* image = NULL;
    KuiCanvas2DState state;
    Canvas c;
    unsigned char px[4];
    CHECK(make_canvas(&c, 20, 12), "canvas");

    CHECK_STATUS(kui_canvas_offscreen_create(0, 4, &off), KUI_ERR_INVALID_ARG, "offscreen: zero width");
    CHECK_STATUS(kui_canvas_offscreen_create(4, 32769, &off), KUI_ERR_INVALID_ARG, "offscreen: too tall");
    CHECK_STATUS(kui_canvas_offscreen_create(4, 4, NULL), KUI_ERR_INVALID_ARG, "offscreen: NULL out");
    CHECK(off == NULL, "a failed create leaves the output NULL");

    CHECK_OK(kui_canvas_offscreen_create(16, 8, &off), "offscreen_create");
    CHECK_OK(kui_canvas_offscreen_create(3, 3, &other), "a second offscreen canvas");
    if (!off || !other) {
        free_canvas(&c);
        return;
    }
    memset(&state, 0, sizeof state);
    state.struct_size = sizeof state;
    CHECK_OK(kui_canvas2d_get_state(off, &state), "get_state on an offscreen canvas");
    CHECK(state.width == 16 && state.height == 8, "the offscreen canvas has the size it was created with");
    CHECK_OK(kui_canvas2d_get_image_data(off, 0, 0, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0),
             "read an untouched offscreen canvas");
    CHECK(px[0] == 0 && px[1] == 0 && px[2] == 0 && px[3] == 0, "it starts transparent black");

    kui_canvas2d_set_fill_color(off, 0xff0000ffu);
    kui_canvas2d_fill_rect(off, 0, 0, 8, 8);
    kui_canvas2d_set_fill_color(off, 0x0000ffffu);
    kui_canvas2d_fill_rect(off, 8, 0, 8, 8);
    kui_canvas2d_set_fill_color(other, 0x00ff00ffu);
    kui_canvas2d_fill_rect(other, 0, 0, 3, 3);
    kui_canvas2d_get_image_data(off, 2, 2, 1, 1, KUI_CANVAS_PIXEL_BGRA8_PREMUL, px, sizeof px, 0);
    CHECK(px[0] == 0 && px[1] == 0 && px[2] == 255 && px[3] == 255, "offscreen red, read as BGRA");

    CHECK_OK(kui_canvas_offscreen_to_image(off, &image), "offscreen_to_image");
    if (image) {
        uint32_t w = 0, h = 0;
        kui_canvas_image_get_size(image, &w, &h);
        CHECK(w == 16 && h == 8, "the image has the canvas size");
        /* unlike transferToImageBitmap the canvas keeps its content and state */
        kui_canvas2d_get_image_data(off, 2, 2, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0);
        CHECK(px[0] == 255 && px[3] == 255, "the offscreen canvas was not cleared");
        CHECK(state_string_is(off, KUI_CANVAS_STATE_FILL_STYLE, "#0000ff"), "and keeps its fill style");
        kui_canvas2d_clear_rect(off, 0, 0, 16, 8); /* later drawing does not change the image */
        kui_canvas2d_set_image_smoothing(c.ctx, 0);
        kui_canvas2d_draw_image(c.ctx, image, NULL, NULL);
        PIXEL(c, 4, 4, 255, 0, 0, 255, "the image: red left half");
        PIXEL(c, 12, 4, 0, 0, 255, 255, "the image: blue right half");
        /* an offscreen image makes a pattern */
        {
            KuiCanvasPattern* pattern = NULL;
            CHECK_OK(kui_canvas_pattern_create(image, KUI_CANVAS_REPEAT_X, &pattern), "pattern from an offscreen image");
            kui_canvas2d_clear_rect(c.ctx, 0, 0, 20, 12);
            kui_canvas2d_set_fill_pattern(c.ctx, pattern);
            kui_canvas2d_fill_rect(c.ctx, 0, 0, 20, 12);
            PIXEL(c, 17, 3, 255, 0, 0, 255, "the second tile starts red at x 16");
            CLEAR_PIXEL(c, 3, 10, "repeat-x: nothing below the first row of tiles");
            kui_canvas_pattern_release(pattern);
        }
        kui_canvas_image_release(image);
    }
    /* other drawing calls work on it: an element as the source */
    kui_canvas2d_draw_element(off, c.element, NULL, NULL);
    kui_canvas2d_get_image_data(off, 17 - 16, 3, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0);
    CHECK(px[3] == 255, "draw_element onto an offscreen canvas");
    /* the second offscreen canvas is independent */
    kui_canvas2d_get_image_data(other, 1, 1, 1, 1, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, px, sizeof px, 0);
    CHECK(px[0] == 0 && px[1] == 255 && px[3] == 255, "the second offscreen canvas has its own bitmap");

    image = (KuiCanvasImage*)(void*)1;
    CHECK_STATUS(kui_canvas_image_load_file(off, "kui_c_canvas_test_2x2.bmp", 0, &image), KUI_ERR_NOT_SUPPORTED,
                 "load_file on an offscreen canvas: no document");
    CHECK_STATUS(kui_canvas_offscreen_to_image(c.ctx, &image), KUI_ERR_INVALID_ARG, "to_image on a <canvas> context");
    CHECK(image == NULL, "a failed to_image leaves the output NULL");
    CHECK_STATUS(kui_canvas_offscreen_to_image(off, NULL), KUI_ERR_INVALID_ARG, "to_image: NULL out");
    CHECK_STATUS(kui_canvas_offscreen_to_image(NULL, &image), KUI_ERR_INVALID_ARG, "to_image: NULL handle");
    CHECK_OK(kui_canvas2d_release(off), "release (destroy) the offscreen canvas");
    CHECK_OK(kui_canvas2d_release(other), "release the second one");
    free_canvas(&c);
}

static void test_state_readback(void) {
    Canvas c;
    KuiCanvas2DState s;
    char buf[64];
    size_t len = 0, count = 0;
    float dash[8];
    CHECK(make_canvas(&c, 30, 20), "canvas");
    memset(&s, 0xCD, sizeof s);
    s.struct_size = sizeof s;
    CHECK_OK(kui_canvas2d_get_state(c.ctx, &s), "get_state");
    CHECK(s.struct_size == sizeof s && s.width == 30 && s.height == 20, "size fields");
    CHECK(s.line_width == 1 && s.line_cap == KUI_CANVAS_LINE_CAP_BUTT && s.line_join == KUI_CANVAS_LINE_JOIN_MITER &&
              s.miter_limit == 10 && s.line_dash_offset == 0 && s.line_dash_count == 0,
          "default line state");
    CHECK(s.global_alpha == 1 && s.composite_op == KUI_CANVAS_COMPOSITE_SOURCE_OVER && s.shadow_blur == 0 &&
              s.shadow_offset_x == 0 && s.shadow_offset_y == 0 && s.shadow_color == 0 && s.image_smoothing == 1,
          "default compositing state");
    CHECK(s.text_align == KUI_CANVAS_TEXT_ALIGN_START && s.text_baseline == KUI_CANVAS_TEXT_BASELINE_ALPHABETIC,
          "default text state");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FONT, "10px sans-serif"), "default font");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILL_STYLE, "#000000"), "default fill style");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_STROKE_STYLE, "#000000"), "default stroke style");

    {
        const float segments[3] = {1, 2, 3};
        kui_canvas2d_set_line_width(c.ctx, 2.5f);
        kui_canvas2d_set_line_cap(c.ctx, KUI_CANVAS_LINE_CAP_SQUARE);
        kui_canvas2d_set_line_join(c.ctx, KUI_CANVAS_LINE_JOIN_BEVEL);
        kui_canvas2d_set_miter_limit(c.ctx, 4);
        kui_canvas2d_set_line_dash(c.ctx, segments, 3);
        kui_canvas2d_set_line_dash_offset(c.ctx, 1.5f);
        kui_canvas2d_set_global_alpha(c.ctx, 0.25f);
        kui_canvas2d_set_composite_op(c.ctx, KUI_CANVAS_COMPOSITE_MULTIPLY);
        kui_canvas2d_set_shadow(c.ctx, 3, -2, 5, 0x11223344u);
        kui_canvas2d_set_image_smoothing(c.ctx, 0);
        kui_canvas2d_set_text_align(c.ctx, KUI_CANVAS_TEXT_ALIGN_CENTER);
        kui_canvas2d_set_text_baseline(c.ctx, KUI_CANVAS_TEXT_BASELINE_BOTTOM);
        kui_canvas2d_set_font(c.ctx, "italic bold 18px serif", 0);
        kui_canvas2d_set_fill_color(c.ctx, 0x336699ffu);
    }
    kui_canvas2d_save(c.ctx);
    kui_canvas2d_reset_transform(c.ctx);
    CHECK_OK(kui_canvas2d_get_state(c.ctx, &s), "get_state after setting everything");
    CHECK(s.line_width == 2.5f && s.line_cap == KUI_CANVAS_LINE_CAP_SQUARE && s.line_join == KUI_CANVAS_LINE_JOIN_BEVEL &&
              s.miter_limit == 4 && s.line_dash_offset == 1.5f && s.line_dash_count == 6,
          "line state reads back (an odd dash list doubles)");
    CHECK(s.global_alpha == 0.25f && s.composite_op == KUI_CANVAS_COMPOSITE_MULTIPLY && s.shadow_blur == 3 &&
              s.shadow_offset_x == -2 && s.shadow_offset_y == 5 && s.shadow_color == 0x11223344u && s.image_smoothing == 0,
          "compositing state reads back");
    CHECK(s.text_align == KUI_CANVAS_TEXT_ALIGN_CENTER && s.text_baseline == KUI_CANVAS_TEXT_BASELINE_BOTTOM,
          "text state reads back");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FONT, "italic bold 18px serif"), "font reads back");
    CHECK(state_string_is(c.ctx, KUI_CANVAS_STATE_FILL_STYLE, "#336699"), "an opaque fill color reads as #rrggbb");
    kui_canvas2d_set_stroke_color(c.ctx, 0xff000080u);
    CHECK_OK(kui_canvas2d_get_state_string(c.ctx, KUI_CANVAS_STATE_STROKE_STYLE, buf, sizeof buf, &len),
             "stroke style string");
    CHECK(strncmp(buf, "rgba(255,0,0,0.50", 17) == 0, "a translucent color reads as rgba()");

    /* the line dash, two-call */
    CHECK_OK(kui_canvas2d_get_line_dash(c.ctx, NULL, 0, &count), "get_line_dash: count only");
    CHECK(count == 6, "six entries");
    memset(dash, 0, sizeof dash);
    CHECK_OK(kui_canvas2d_get_line_dash(c.ctx, dash, 8, &count), "get_line_dash");
    CHECK(dash[0] == 1 && dash[1] == 2 && dash[2] == 3 && dash[3] == 1 && dash[4] == 2 && dash[5] == 3 && dash[6] == 0,
          "the dash list, doubled, and nothing written past it");
    memset(dash, 0, sizeof dash);
    CHECK_STATUS(kui_canvas2d_get_line_dash(c.ctx, dash, 2, &count), KUI_ERR_BUFFER_TOO_SMALL, "a short dash buffer");
    CHECK(count == 6 && dash[0] == 1 && dash[1] == 2 && dash[2] == 0, "a short buffer gets the first entries");

    /* the string getters follow the two-call convention */
    CHECK_OK(kui_canvas2d_get_state_string(c.ctx, KUI_CANVAS_STATE_FONT, NULL, 0, &len), "font length only");
    CHECK(len == strlen("italic bold 18px serif"), "font length");
    memset(buf, 'x', sizeof buf);
    CHECK_STATUS(kui_canvas2d_get_state_string(c.ctx, KUI_CANVAS_STATE_FONT, buf, 7, &len), KUI_ERR_BUFFER_TOO_SMALL,
                 "a short string buffer");
    CHECK(strcmp(buf, "italic") == 0 && len == strlen("italic bold 18px serif"), "truncated, NUL-terminated, full length");

    /* restore brings the saved values back */
    kui_canvas2d_restore(c.ctx);
    kui_canvas2d_set_line_width(c.ctx, 7);
    kui_canvas2d_restore(c.ctx); /* nothing more saved: no change */
    CHECK_OK(kui_canvas2d_get_state(c.ctx, &s), "get_state after restore");
    CHECK(s.line_width == 7 && s.line_cap == KUI_CANVAS_LINE_CAP_SQUARE, "restore with an empty stack changes nothing");
    kui_canvas2d_reset(c.ctx);
    CHECK_OK(kui_canvas2d_get_state(c.ctx, &s), "get_state after reset");
    CHECK(s.line_width == 1 && s.line_dash_count == 0 && s.global_alpha == 1 && s.shadow_color == 0, "reset: defaults again");

    s.struct_size = sizeof s - 1;
    CHECK_STATUS(kui_canvas2d_get_state(c.ctx, &s), KUI_ERR_INVALID_ARG, "get_state: wrong struct_size");
    CHECK_STATUS(kui_canvas2d_get_state(c.ctx, NULL), KUI_ERR_INVALID_ARG, "get_state: NULL");
    CHECK_STATUS(kui_canvas2d_get_state_string(c.ctx, (KuiCanvas2DStateString)9, buf, sizeof buf, &len),
                 KUI_ERR_INVALID_ARG, "get_state_string: unknown string");
    CHECK_STATUS(kui_canvas2d_get_state_string(c.ctx, KUI_CANVAS_STATE_FONT, NULL, 0, NULL), KUI_ERR_INVALID_ARG,
                 "get_state_string: no buffer and no length");
    CHECK_STATUS(kui_canvas2d_get_line_dash(c.ctx, dash, 8, NULL), KUI_ERR_INVALID_ARG, "get_line_dash: NULL count");
    free_canvas(&c);
}

static void test_null_handles_part_two(void) {
    KuiCanvas2D* n = NULL;
    KuiCanvas2DState s;
    KuiCanvasPattern* pattern = NULL;
    int inside = 0;
    size_t count = 0;
    float f[2];
    char text[8];
    s.struct_size = sizeof s;
    CHECK_STATUS(kui_canvas2d_set_fill_pattern(n, NULL), KUI_ERR_INVALID_ARG, "set_fill_pattern");
    CHECK_STATUS(kui_canvas2d_set_stroke_pattern(n, NULL), KUI_ERR_INVALID_ARG, "set_stroke_pattern");
    CHECK_STATUS(kui_canvas2d_set_filter_css(n, "none", 0), KUI_ERR_INVALID_ARG, "set_filter_css");
    CHECK_STATUS(kui_canvas2d_is_point_in_path(n, 0, 0, KUI_CANVAS_FILL_NONZERO, &inside), KUI_ERR_INVALID_ARG,
                 "is_point_in_path");
    CHECK_STATUS(kui_canvas2d_is_point_in_stroke(n, 0, 0, &inside), KUI_ERR_INVALID_ARG, "is_point_in_stroke");
    CHECK_STATUS(kui_canvas2d_is_point_in_path_object(n, NULL, 0, 0, KUI_CANVAS_FILL_NONZERO, &inside),
                 KUI_ERR_INVALID_ARG, "is_point_in_path_object");
    CHECK_STATUS(kui_canvas2d_is_point_in_stroke_object(n, NULL, 0, 0, &inside), KUI_ERR_INVALID_ARG,
                 "is_point_in_stroke_object");
    CHECK_STATUS(kui_canvas2d_draw_element(n, NULL, NULL, NULL), KUI_ERR_INVALID_ARG, "draw_element");
    CHECK_STATUS(kui_canvas2d_get_state(n, &s), KUI_ERR_INVALID_ARG, "get_state");
    CHECK_STATUS(kui_canvas2d_get_state_string(n, KUI_CANVAS_STATE_FONT, text, sizeof text, &count),
                 KUI_ERR_INVALID_ARG, "get_state_string");
    CHECK_STATUS(kui_canvas2d_get_line_dash(n, f, 2, &count), KUI_ERR_INVALID_ARG, "get_line_dash");
    CHECK_STATUS(kui_canvas_pattern_create(NULL, KUI_CANVAS_REPEAT, &pattern), KUI_ERR_INVALID_ARG, "pattern_create");
    CHECK_STATUS(kui_canvas_pattern_release(NULL), KUI_ERR_INVALID_ARG, "pattern_release");
    CHECK_STATUS(kui_canvas_path_clone(NULL, NULL), KUI_ERR_INVALID_ARG, "path_clone");
    CHECK_STATUS(kui_canvas_path_add_path(NULL, NULL, NULL), KUI_ERR_INVALID_ARG, "path_add_path");
    CHECK_STATUS(kui_canvas_image_create_encoded(NULL, 0, NULL), KUI_ERR_INVALID_ARG, "image_create_encoded");
    CHECK_STATUS(kui_canvas_image_from_element(NULL, NULL), KUI_ERR_INVALID_ARG, "image_from_element");
    CHECK_STATUS(kui_canvas_offscreen_create(1, 1, NULL), KUI_ERR_INVALID_ARG, "offscreen_create");
    CHECK_STATUS(kui_canvas_offscreen_to_image(n, NULL), KUI_ERR_INVALID_ARG, "offscreen_to_image");
}

/* The second scene covers what section 20 gained in its second part: a pattern from an offscreen tile and one
 * from a canvas snapshot (as a stroke), a filter, a <canvas> drawn as an image source in two forms, an image of
 * an element, and a copied and combined path. Both sides read the same source canvas, #src2, which C paints
 * first. Lua's transferToImageBitmap clears the offscreen tile while kui_canvas_offscreen_to_image does not; the
 * tile is not drawn on again, so the scenes stay the same. */
static const char* kScene2Lua =
    "local ctx = document:getElementById('lua2'):getContext('2d')\n"
    "local src = document:getElementById('src2')\n"
    "ctx.fillStyle = '#203040'\n"
    "ctx:fillRect(0, 0, 96, 64)\n"
    "local oc = OffscreenCanvas.new(6, 6)\n"
    "local octx = oc:getContext('2d')\n"
    "octx.fillStyle = '#ffcc00'\n"
    "octx:fillRect(0, 0, 3, 3)\n"
    "octx.fillStyle = '#00ccff'\n"
    "octx:fillRect(3, 3, 3, 3)\n"
    "ctx.fillStyle = ctx:createPatternBitmap(oc:transferToImageBitmap(), 'repeat')\n"
    "ctx:fillRect(4, 4, 30, 20)\n"
    "ctx.strokeStyle = ctx:createPatternBitmap(createImageBitmap(src), 'repeat-x')\n"
    "ctx.lineWidth = 4\n"
    "ctx:strokeRect(40, 6, 50, 14)\n"
    "ctx.filter = 'blur(1.5px) grayscale(0.5)'\n"
    "ctx.fillStyle = '#ff3366'\n"
    "ctx:fillRect(8, 30, 20, 12)\n"
    "ctx.filter = 'none'\n"
    "ctx:drawImage(src, 36, 28, 24, 16)\n"
    "ctx:drawImage(src, 8, 0, 8, 16, 64, 28, 16, 32)\n"
    "ctx:drawImageBitmap(createImageBitmap(src), 2, 46, 24, 16)\n"
    "local p = Path2D.new()\n"
    "p:rect(0, 0, 6, 6)\n"
    "local q = Path2D.new(p)\n"
    "q:rect(8, 0, 6, 6)\n"
    "local r = Path2D.new()\n"
    "r:addPath(q)\n"
    "ctx:translate(30, 50)\n"
    "ctx.fillStyle = '#ffffff'\n"
    "ctx:fillPath2D(r)\n";

/* #src2 (24 x 16): three vertical stripes, red / green / blue, 8 pixels each. */
static void paint_scene2_source(KuiCanvas2D* ctx) {
    kui_canvas2d_set_fill_color(ctx, 0xff0000ffu);
    kui_canvas2d_fill_rect(ctx, 0, 0, 8, 16);
    kui_canvas2d_set_fill_color(ctx, 0x00ff00ffu);
    kui_canvas2d_fill_rect(ctx, 8, 0, 8, 16);
    kui_canvas2d_set_fill_color(ctx, 0x0000ffffu);
    kui_canvas2d_fill_rect(ctx, 16, 0, 8, 16);
}

static void draw_scene2_with_c(KuiCanvas2D* ctx, KuiElement* src) {
    KuiCanvas2D* oc = NULL;
    KuiCanvasImage* tile = NULL;
    KuiCanvasImage* snapshot = NULL;
    KuiCanvasPattern* pattern = NULL;
    KuiCanvasPath* p = NULL;
    KuiCanvasPath* q = NULL;
    KuiCanvasPath* r = NULL;
    const uint8_t rect = KUI_CANVAS_PATH_RECT;
    const float first[4] = {0, 0, 6, 6}, second[4] = {8, 0, 6, 6};
    kui_canvas2d_set_fill_style_css(ctx, "#203040", 0);
    kui_canvas2d_fill_rect(ctx, 0, 0, 96, 64);
    kui_canvas_offscreen_create(6, 6, &oc);
    kui_canvas2d_set_fill_style_css(oc, "#ffcc00", 0);
    kui_canvas2d_fill_rect(oc, 0, 0, 3, 3);
    kui_canvas2d_set_fill_style_css(oc, "#00ccff", 0);
    kui_canvas2d_fill_rect(oc, 3, 3, 3, 3);
    kui_canvas_offscreen_to_image(oc, &tile);
    kui_canvas2d_release(oc);
    kui_canvas_pattern_create(tile, KUI_CANVAS_REPEAT, &pattern);
    kui_canvas_image_release(tile);
    kui_canvas2d_set_fill_pattern(ctx, pattern);
    kui_canvas_pattern_release(pattern);
    kui_canvas2d_fill_rect(ctx, 4, 4, 30, 20);
    kui_canvas_image_from_element(src, &snapshot);
    kui_canvas_pattern_create(snapshot, KUI_CANVAS_REPEAT_X, &pattern);
    kui_canvas2d_set_stroke_pattern(ctx, pattern);
    kui_canvas_pattern_release(pattern);
    kui_canvas2d_set_line_width(ctx, 4);
    kui_canvas2d_stroke_rect(ctx, 40, 6, 50, 14);
    kui_canvas2d_set_filter_css(ctx, "blur(1.5px) grayscale(0.5)", 0);
    kui_canvas2d_set_fill_style_css(ctx, "#ff3366", 0);
    kui_canvas2d_fill_rect(ctx, 8, 30, 20, 12);
    kui_canvas2d_set_filter_css(ctx, "none", 0);
    {
        const KuiRect whole = {36, 28, 24, 16};
        const KuiRect part = {8, 0, 8, 16}, there = {64, 28, 16, 32};
        const KuiRect bitmap_at = {2, 46, 24, 16};
        kui_canvas2d_draw_element(ctx, src, NULL, &whole);
        kui_canvas2d_draw_element(ctx, src, &part, &there);
        kui_canvas2d_draw_image(ctx, snapshot, NULL, &bitmap_at);
    }
    kui_canvas_image_release(snapshot);
    kui_canvas_path_create(&p);
    kui_canvas_path_append(p, &rect, 1, first, 4);
    kui_canvas_path_clone(p, &q);
    kui_canvas_path_append(q, &rect, 1, second, 4);
    kui_canvas_path_create(&r);
    kui_canvas_path_add_path(r, q, NULL);
    kui_canvas2d_translate(ctx, 30, 50);
    kui_canvas2d_set_fill_style_css(ctx, "#ffffff", 0);
    kui_canvas2d_fill_path(ctx, r, KUI_CANVAS_FILL_NONZERO);
    kui_canvas_path_release(p);
    kui_canvas_path_release(q);
    kui_canvas_path_release(r);
}

static void test_lua_and_c_second_scene(KuiDocument* doc) {
    KuiScriptEngine* engine = NULL;
    KuiElement* src = NULL;
    KuiElement* lua_canvas = NULL;
    KuiElement* c_canvas = NULL;
    KuiCanvas2D* src_ctx = NULL;
    KuiCanvas2D* c_ctx = NULL;
    KuiStatus created = kui_script_engine_create(&engine);
    if (created != KUI_OK || !engine) {
        printf("skip: no Lua engine in this build (status %d); the second C-versus-Lua scene did not run\n",
               (int)created);
        return;
    }
    CHECK_OK(kui_document_get_element_by_id(doc, "src2", 0, &src), "find the shared source canvas");
    if (src && kui_canvas2d_get(src, &src_ctx) == KUI_OK) paint_scene2_source(src_ctx);
    CHECK_OK(kui_script_engine_bind_document(engine, doc), "bind the Lua document");
    int success = 0;
    char error[512] = "";
    size_t error_len = 0;
    CHECK_OK(kui_script_engine_eval(engine, kScene2Lua, 0, "canvas-scene-2", 0, &success, error, sizeof error,
                                    &error_len),
             "run the second Lua scene");
    if (!success) printf("  Lua error: %s\n", error);
    CHECK(success == 1, "the second Lua scene ran without errors");
    CHECK_OK(kui_document_get_element_by_id(doc, "lua2", 0, &lua_canvas), "find the second Lua canvas");
    CHECK_OK(kui_document_get_element_by_id(doc, "cside2", 0, &c_canvas), "find the second C canvas");
    if (src && lua_canvas && c_canvas) {
        CHECK_OK(kui_canvas2d_get(c_canvas, &c_ctx), "context of the second C canvas");
        if (c_ctx) draw_scene2_with_c(c_ctx, src);
        enum { W = 96, H = 64 };
        static unsigned char from_lua[W * H * 4], from_c[W * H * 4];
        CHECK_OK(kui_canvas_read_pixels(lua_canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, from_lua, sizeof from_lua, 0, NULL,
                                        NULL),
                 "read the second Lua canvas");
        CHECK_OK(kui_canvas_read_pixels(c_canvas, KUI_CANVAS_PIXEL_RGBA8_UNPREMUL, from_c, sizeof from_c, 0, NULL, NULL),
                 "read the second C canvas");
        size_t different = 0;
        for (size_t i = 0; i < sizeof from_lua; i += 4)
            if (memcmp(from_lua + i, from_c + i, 4) != 0) ++different;
        if (different) printf("  %zu of %d pixels differ between the second Lua and C scenes\n", different, W * H);
        CHECK(different == 0, "Lua and C draw the second scene byte for byte");
        /* the scene really contains what it is meant to: spots worked out from the calls */
        CHECK(is_rgba(from_c, W, 6, 6, 0xff, 0xcc, 0x00, 255, 0), "pattern tile: yellow at tile (0, 0)");
        CHECK(is_rgba(from_c, W, 4, 4, 0x00, 0xcc, 0xff, 255, 0), "pattern tile: cyan at tile (4, 4)");
        CHECK(is_rgba(from_c, W, 4, 7, 0x20, 0x30, 0x40, 255, 0), "pattern tile: background through the empty quarter");
        /* the stroke tiles repeat every 24 pixels from x = 0: x 48..56 is red again, x 40..48 blue */
        CHECK(is_rgba(from_c, W, 51, 6, 255, 0, 0, 255, 0), "stroke pattern: red on the top edge at x 51");
        CHECK(is_rgba(from_c, W, 40, 12, 0, 0, 255, 255, 0), "stroke pattern: blue on the left edge at x 40");
        CHECK(is_rgba(from_c, W, 40, 19, 0x20, 0x30, 0x40, 255, 0), "repeat-x stroke: nothing below the tile row");
        CHECK(is_rgba(from_c, W, 38, 30, 255, 0, 0, 255, 0), "draw_element: red third of the scaled source");
        CHECK(is_rgba(from_c, W, 70, 50, 0, 255, 0, 255, 0), "draw_element: the green middle stripe, stretched");
        CHECK(is_rgba(from_c, W, 20, 52, 0, 0, 255, 255, 0), "element image: the blue stripe");
        CHECK(is_rgba(from_c, W, 33, 53, 255, 255, 255, 255, 0), "combined path: first square");
        CHECK(is_rgba(from_c, W, 41, 53, 255, 255, 255, 255, 0), "combined path: second square");
        CHECK(is_rgba(from_c, W, 37, 53, 0x20, 0x30, 0x40, 255, 0), "combined path: the gap between them");
        {
            /* filtered rectangle: grayscale(0.5) leaves R = G = B impossible, but its middle is a muted pink, and
             * blur makes the edge soft */
            const unsigned char* mid = at(from_c, W, 18, 36);
            const unsigned char* edge = at(from_c, W, 8, 36);
            CHECK(mid[0] > mid[1] && mid[0] < 255 && mid[1] > 0x33, "filter: muted pink in the middle");
            CHECK(edge[0] < mid[0], "filter: blurred edge");
        }
    }
    if (c_ctx) kui_canvas2d_release(c_ctx);
    if (src_ctx) kui_canvas2d_release(src_ctx);
    if (src) kui_element_release(src);
    if (lua_canvas) kui_element_release(lua_canvas);
    if (c_canvas) kui_element_release(c_canvas);
    CHECK_OK(kui_script_engine_unbind_document(engine), "unbind the Lua document");
    kui_script_engine_release(engine);
}

#define RUN(fn)                   \
    do {                          \
        printf("run %s\n", #fn);  \
        fn();                     \
    } while (0)

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0); /* a hang then still shows how far the run got */
    CHECK_OK(kui_platform_init(), "platform init");
    KuiWindowProps props;
    memset(&props, 0, sizeof props);
    props.title = "kui-c-canvas";
    props.width = 400;
    props.height = 300;
    KuiWindow* window = NULL;
    CHECK_OK(kui_window_create(&props, &window), "create window");
    if (window) {
        g_window = window;
        kui_window_get_document(window, &g_doc);
        kui_document_load_html(g_doc,
                               "<html><body><canvas id=\"lua\" width=\"96\" height=\"64\"></canvas>"
                               "<canvas id=\"cside\" width=\"96\" height=\"64\"></canvas>"
                               "<canvas id=\"lua2\" width=\"96\" height=\"64\"></canvas>"
                               "<canvas id=\"cside2\" width=\"96\" height=\"64\"></canvas>"
                               "<canvas id=\"src2\" width=\"24\" height=\"16\"></canvas>"
                               "<canvas id=\"gl\" width=\"96\" height=\"64\"></canvas>"
                               "<canvas id=\"gl2\" width=\"64\" height=\"48\"></canvas>"
                               "<canvas id=\"glauto\" style=\"width:120px;height:60px\"></canvas></body></html>",
                               0);
        for (int i = 0; i < 5; ++i) kui_platform_wait_events(0.01);
        RUN(test_handles);
        RUN(test_backing_size);
        RUN(test_rects_and_formats);
        RUN(test_state_and_transform);
        RUN(test_line_style);
        RUN(test_compositing_and_shadow);
        RUN(test_current_path);
        RUN(test_path_objects);
        RUN(test_batched_append_equals_single_calls);
        RUN(test_gradients);
        RUN(test_text);
        RUN(test_images);
        RUN(test_image_data);
        RUN(test_reset);
        RUN(test_null_handles);
        RUN(test_glcanvas_unsupported_contract);
        RUN(test_glcanvas_native);
        RUN(test_glcanvas_auto_size_and_dpr);
        RUN(test_glcanvas_context_lost);
        RUN(test_glcanvas_force_cpu);
        RUN(test_patterns);
        RUN(test_filters);
        RUN(test_hit_testing);
        RUN(test_path_copies);
        RUN(test_encoded_and_element_images);
        RUN(test_offscreen);
        RUN(test_state_readback);
        RUN(test_null_handles_part_two);
        printf("run test_lua_and_c_draw_the_same_pixels\n");
        test_lua_and_c_draw_the_same_pixels(g_doc);
        printf("run test_lua_and_c_second_scene\n");
        test_lua_and_c_second_scene(g_doc);
        kui_document_release(g_doc);
        CHECK_OK(kui_window_release(window), "release window");
        /* the release just sent LOST to every native GL canvas of the window: none may reach a GLTest whose test
         * has returned (see gl_live) */
        if (g_gl_stale_callbacks) printf("  %d GL canvas callback(s) for a GLTest that is gone\n", g_gl_stale_callbacks);
        CHECK(g_gl_stale_callbacks == 0, "no GL canvas callback arrived after the test that installed it returned");
    }
    kui_platform_shutdown();
    printf("kui_c canvas: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
