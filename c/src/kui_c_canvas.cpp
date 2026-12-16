// =============================================================================
// kui_c_canvas.cpp — section 20 of kui_c.h: the Canvas 2D drawing API (3.62.0).
//
// A thin layer over kui::CanvasRenderingContext2D (include/kui/html/canvas_rendering_context_2d.h):
// it validates arguments, converts enums and structures, and maps failures to KuiStatus. All drawing
// semantics live in the core, which is also what a Lua script's getContext("2d") uses, so the C and
// Lua paths draw the same pixels.
//
// Handles: KuiCanvas2D is the context pointer (the <canvas> element owns the context and each handle
// holds one reference to the element; an offscreen canvas is owned by its one handle instead);
// KuiCanvasPath / KuiCanvasGradient / KuiCanvasPattern / KuiCanvasImage are the reference-counted
// CanvasPath2D / CanvasGradient / CanvasPattern / CanvasImageBitmap.
// =============================================================================
#include "kui_c_internal.h"

#include <kui/core/color.h>
#include <kui/dom/document.h>
#include <kui/dom/element.h>
#include <kui/dom/html_image_element.h>
#include <kui/html/canvas_rendering_context_2d.h>
#include <kui/html/html_elements.h>
#include <kui/html/native_gl_canvas.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#ifndef NDEBUG
#include <cassert>
#include <mutex>
#include <thread>
#endif

using kui_c::fromHandle;
using kui_c::toHandle;
using kui_c::view;

namespace {

using kui::CanvasCornerRadii;
using kui::CanvasGradient;
using kui::CanvasImageBitmap;
using kui::CanvasPath2D;
using kui::CanvasPattern;
using kui::CanvasPixelFormat;
using kui::CanvasRenderingContext2D;
using kui::HTMLCanvasElement;
using kui::OffscreenCanvas;

// Largest backing-store side kui_canvas_set_backing_size accepts. Skia's raster surfaces stop working
// well before 2^16 and an app asking for more is a bug, not a request.
constexpr uint32_t kMaxBackingSide = 32768;

// --- debug-only main-thread guard ---------------------------------------------------------------
// Canvas functions are main-thread only and release builds do not check (like the rest of kui_c.h).
// Debug builds remember the thread that obtained the first context and assert on any other thread.
#ifndef NDEBUG
void assertCanvasThread() {
    static std::once_flag once;
    static std::thread::id owner;
    std::call_once(once, [] { owner = std::this_thread::get_id(); });
    assert(owner == std::this_thread::get_id() &&
           "kui_canvas* functions must be called on the main thread");
}
#else
inline void assertCanvasThread() {}
#endif

// --- handle conversions ---------------------------------------------------------------------------
inline CanvasRenderingContext2D* ctxOf(KuiCanvas2D* handle) {
    assertCanvasThread();
    return fromHandle<CanvasRenderingContext2D>(handle);
}
inline CanvasPath2D* pathOf(KuiCanvasPath* handle) { return fromHandle<CanvasPath2D>(handle); }
inline CanvasGradient* gradientOf(KuiCanvasGradient* handle) { return fromHandle<CanvasGradient>(handle); }
inline CanvasImageBitmap* imageOf(KuiCanvasImage* handle) { return fromHandle<CanvasImageBitmap>(handle); }
inline CanvasPattern* patternOf(KuiCanvasPattern* handle) { return fromHandle<CanvasPattern>(handle); }

// A <canvas> element behind a KuiElement, or nullptr for anything else.
HTMLCanvasElement* canvasElementOf(KuiElement* handle) {
    auto* element = fromHandle<kui::Element>(handle);
    if (!element || element->localName() != "canvas") return nullptr;
    return static_cast<HTMLCanvasElement*>(element);
}

// --- argument checks -------------------------------------------------------------------------------
template <class... F>
bool finite(F... values) {
    return (std::isfinite(values) && ...);
}

kui::Color unpack(uint32_t rgba) {
    return kui::Color(static_cast<kui::u8>(rgba >> 24), static_cast<kui::u8>(rgba >> 16),
                      static_cast<kui::u8>(rgba >> 8), static_cast<kui::u8>(rgba));
}

// Row layout of a caller-provided pixel buffer. stride 0 = tight; a buffer needs
// stride * (height - 1) + width * 4 bytes.
bool pixelSpan(uint32_t width, uint32_t height, size_t stride, size_t* out_stride, size_t* out_needed) {
    const size_t row = static_cast<size_t>(width) * 4;
    const size_t use = stride ? stride : row;
    if (use < row) return false;
    const size_t rows = height ? static_cast<size_t>(height) - 1 : 0;
    if (rows && use > (std::numeric_limits<size_t>::max() - row) / rows) return false;  // overflow
    *out_stride = use;
    *out_needed = use * rows + row;
    return true;
}

bool toPixelFormat(KuiCanvasPixelFormat format, CanvasPixelFormat* out) {
    switch (format) {
    case KUI_CANVAS_PIXEL_RGBA8_UNPREMUL: *out = CanvasPixelFormat::Rgba8Unpremul; return true;
    case KUI_CANVAS_PIXEL_BGRA8_PREMUL:   *out = CanvasPixelFormat::Bgra8Premul;   return true;
    }
    return false;
}

bool toFillRule(KuiCanvasFillRule rule, kui::CanvasFillRule* out) {
    switch (rule) {
    case KUI_CANVAS_FILL_NONZERO: *out = kui::CanvasFillRule::NonZero; return true;
    case KUI_CANVAS_FILL_EVENODD: *out = kui::CanvasFillRule::EvenOdd; return true;
    }
    return false;
}

// A native GL canvas (section 21) as a pixel source: reads the GL framebuffer (RGBA8, premultiplied,
// bottom row first), flips it and converts into the caller's layout. KUI_ERR_NOT_SUPPORTED while the
// context is lost.
KuiStatus readNativeGLPixels(kui::NativeGLCanvas* gl, CanvasPixelFormat format, uint8_t* dst, size_t stride,
                             uint32_t width, uint32_t height) {
    std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
    if (!gl->readPixels(rgba.data())) return KUI_ERR_NOT_SUPPORTED;
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* src = rgba.data() + static_cast<size_t>(height - 1 - y) * width * 4;
        uint8_t* out = dst + static_cast<size_t>(y) * stride;
        for (uint32_t x = 0; x < width; ++x, src += 4, out += 4) {
            const uint8_t a = src[3];
            if (format == CanvasPixelFormat::Bgra8Premul) {
                out[0] = src[2]; out[1] = src[1]; out[2] = src[0]; out[3] = a;
            } else {  // straight alpha, rounded like the 2D readback
                auto straight = [a](uint8_t c) -> uint8_t {
                    if (a == 255) return c;
                    if (a == 0) return 0;
                    return static_cast<uint8_t>(std::min(255u, (static_cast<unsigned>(c) * 255u + a / 2u) / a));
                };
                out[0] = straight(src[0]); out[1] = straight(src[1]); out[2] = straight(src[2]); out[3] = a;
            }
        }
    }
    return KUI_OK;
}

// --- path verb streams -----------------------------------------------------------------------------
// Floats each verb consumes, or -1 for an unknown verb.
int verbFloats(uint8_t verb) {
    switch (verb) {
    case KUI_CANVAS_PATH_MOVE_TO:    return 2;
    case KUI_CANVAS_PATH_LINE_TO:    return 2;
    case KUI_CANVAS_PATH_QUAD_TO:    return 4;
    case KUI_CANVAS_PATH_CUBIC_TO:   return 6;
    case KUI_CANVAS_PATH_ARC:        return 6;
    case KUI_CANVAS_PATH_ARC_TO:     return 5;
    case KUI_CANVAS_PATH_ELLIPSE:    return 8;
    case KUI_CANVAS_PATH_RECT:       return 4;
    case KUI_CANVAS_PATH_ROUND_RECT: return 8;
    case KUI_CANVAS_PATH_CLOSE:      return 0;
    default:                         return -1;
    }
}

// Checks the whole stream before anything is applied, so a rejected stream changes nothing.
KuiStatus validateStream(const uint8_t* verbs, size_t verb_count, const float* points, size_t float_count) {
    if (verb_count && !verbs) return KUI_ERR_INVALID_ARG;
    if (float_count && !points) return KUI_ERR_INVALID_ARG;
    size_t used = 0;
    for (size_t i = 0; i < verb_count; ++i) {
        const int need = verbFloats(verbs[i]);
        if (need < 0) return KUI_ERR_INVALID_ARG;
        if (static_cast<size_t>(need) > float_count - used) return KUI_ERR_INVALID_ARG;
        const float* p = points + used;
        for (int k = 0; k < need; ++k)
            if (!std::isfinite(p[k])) return KUI_ERR_INVALID_ARG;
        switch (verbs[i]) {
        case KUI_CANVAS_PATH_ARC:        if (p[2] < 0) return KUI_ERR_INVALID_ARG; break;
        case KUI_CANVAS_PATH_ARC_TO:     if (p[4] < 0) return KUI_ERR_INVALID_ARG; break;
        case KUI_CANVAS_PATH_ELLIPSE:    if (p[2] < 0 || p[3] < 0) return KUI_ERR_INVALID_ARG; break;
        case KUI_CANVAS_PATH_ROUND_RECT:
            for (int k = 4; k < 8; ++k)
                if (p[k] < 0) return KUI_ERR_INVALID_ARG;
            break;
        default: break;
        }
        used += static_cast<size_t>(need);
    }
    return used == float_count ? KUI_OK : KUI_ERR_INVALID_ARG;  // trailing floats are a mistake
}

// CanvasRenderingContext2D and CanvasPath2D have the same path-building methods.
template <class Target>
void applyStream(Target& target, const uint8_t* verbs, size_t verb_count, const float* points) {
    for (size_t i = 0; i < verb_count; ++i) {
        const float* p = points;
        switch (verbs[i]) {
        case KUI_CANVAS_PATH_MOVE_TO:  target.moveTo(p[0], p[1]); break;
        case KUI_CANVAS_PATH_LINE_TO:  target.lineTo(p[0], p[1]); break;
        case KUI_CANVAS_PATH_QUAD_TO:  target.quadraticCurveTo(p[0], p[1], p[2], p[3]); break;
        case KUI_CANVAS_PATH_CUBIC_TO: target.bezierCurveTo(p[0], p[1], p[2], p[3], p[4], p[5]); break;
        case KUI_CANVAS_PATH_ARC:      target.arc(p[0], p[1], p[2], p[3], p[4], p[5] != 0.0f); break;
        case KUI_CANVAS_PATH_ARC_TO:   target.arcTo(p[0], p[1], p[2], p[3], p[4]); break;
        case KUI_CANVAS_PATH_ELLIPSE:
            target.ellipse(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7] != 0.0f);
            break;
        case KUI_CANVAS_PATH_RECT: target.rect(p[0], p[1], p[2], p[3]); break;
        case KUI_CANVAS_PATH_ROUND_RECT: {
            CanvasCornerRadii radii;
            radii.topLeft = p[4];
            radii.topRight = p[5];
            radii.bottomRight = p[6];
            radii.bottomLeft = p[7];
            target.roundRect(p[0], p[1], p[2], p[3], radii);
            break;
        }
        case KUI_CANVAS_PATH_CLOSE: target.closePath(); break;
        default: break;
        }
        points += verbFloats(verbs[i]);
    }
}

// Rectangle -> the numbers drawImage wants; false when the rectangle is not made of finite numbers.
bool finiteRect(const KuiRect* r) { return finite(r->x, r->y, r->width, r->height); }

// The rules kui_canvas_image_from_element and kui_canvas2d_draw_element share for an element image
// source. KUI_OK means the core will find a picture in it.
KuiStatus checkElementSource(kui::Element* source) {
    if (!source) return KUI_ERR_INVALID_ARG;
    if (source->localName() == "img") {
        return static_cast<kui::HTMLImageElement*>(source)->cachedImage() ? KUI_OK : KUI_ERR_NOT_FOUND;
    }
    if (source->localName() != "canvas") return KUI_ERR_INVALID_ARG;
    auto* canvas = static_cast<HTMLCanvasElement*>(source);
    // A GL canvas keeps its pixels in a framebuffer, not in the 2D bitmap the snapshot reads.
    const auto type = canvas->contextType();
    if (type == HTMLCanvasElement::ContextType::WebGL || type == HTMLCanvasElement::ContextType::NativeGL)
        return KUI_ERR_NOT_SUPPORTED;
    auto* owner = canvas->ownerDocument();
    if (!owner || !owner->renderBackend()) return KUI_ERR_NOT_SUPPORTED;  // no bitmap without a renderer
    return KUI_OK;
}

}  // namespace

extern "C" {

// ============================================================================
// Canvas element and context handle
// ============================================================================

KuiStatus kui_canvas2d_get(KuiElement* canvas, KuiCanvas2D** out_ctx) {
    if (!canvas || !out_ctx) return KUI_ERR_INVALID_ARG;
    *out_ctx = nullptr;
    KUI_C_BEGIN
        auto* element = canvasElementOf(canvas);
        if (!element) return KUI_ERR_INVALID_ARG;
        // Without a renderer there is no bitmap to draw into. Checked before the canvas is locked to
        // the 2D type, so a later call (after the window exists) still works.
        auto* owner = element->ownerDocument();
        if (!owner || !owner->renderBackend()) return KUI_ERR_NOT_SUPPORTED;
        auto* ctx = element->context2D();
        if (!ctx) return KUI_ERR_NOT_SUPPORTED;  // locked to WebGL
        assertCanvasThread();
        element->ref();  // one reference per handle, dropped by kui_canvas2d_release
        *out_ctx = toHandle<KuiCanvas2D>(ctx);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_release(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* ctx = ctxOf(handle);
        if (auto* element = ctx->canvasElement()) {
            element->deref();
            return KUI_OK;
        }
        // An offscreen canvas (kui_canvas_offscreen_create): the handle is its only owner. Deleting it
        // destroys the context too, so nothing may touch ctx afterwards.
        if (auto* offscreen = ctx->offscreenCanvas()) {
            delete offscreen;
            return KUI_OK;
        }
        return KUI_ERR_INVALID_ARG;
    KUI_C_END
}

KuiStatus kui_canvas_set_backing_size(KuiElement* canvas, uint32_t width, uint32_t height) {
    if (!canvas || width > kMaxBackingSide || height > kMaxBackingSide) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* element = canvasElementOf(canvas);
        if (!element) return KUI_ERR_INVALID_ARG;
        element->setCanvasSize(width, height);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_get_backing_size(KuiElement* canvas, uint32_t* out_width, uint32_t* out_height) {
    if (!canvas || (!out_width && !out_height)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* element = canvasElementOf(canvas);
        if (!element) return KUI_ERR_INVALID_ARG;
        // A native GL canvas has its own bitmap size (auto_size follows layout and DPI); the width / height
        // attributes only say what it was last asked to be. A lost context has no bitmap: 0 x 0.
        if (auto* gl = element->nativeGL()) {
            if (out_width) *out_width = gl->width();
            if (out_height) *out_height = gl->height();
            return KUI_OK;
        }
        if (out_width) *out_width = element->canvasWidth();
        if (out_height) *out_height = element->canvasHeight();
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_read_pixels(KuiElement* canvas, KuiCanvasPixelFormat format, void* dst,
                                 size_t dst_capacity, size_t dst_stride, uint32_t* out_width,
                                 uint32_t* out_height) {
    if (!canvas) return KUI_ERR_INVALID_ARG;
    CanvasPixelFormat pixelFormat;
    if (!toPixelFormat(format, &pixelFormat)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* element = canvasElementOf(canvas);
        if (!element) return KUI_ERR_INVALID_ARG;
        if (element->contextType() == HTMLCanvasElement::ContextType::WebGL) return KUI_ERR_NOT_SUPPORTED;
        auto* gl = element->nativeGL();
        const uint32_t width = gl ? gl->width() : element->canvasWidth();
        const uint32_t height = gl ? gl->height() : element->canvasHeight();
        if (out_width) *out_width = width;
        if (out_height) *out_height = height;
        if (!dst || dst_capacity == 0) return (out_width || out_height) ? KUI_OK : KUI_ERR_INVALID_ARG;
        if (width == 0 || height == 0) return KUI_OK;
        size_t stride = 0, needed = 0;
        if (!pixelSpan(width, height, dst_stride, &stride, &needed)) return KUI_ERR_INVALID_ARG;
        if (dst_capacity < needed) return KUI_ERR_BUFFER_TOO_SMALL;
        auto* bytes = static_cast<uint8_t*>(dst);
        if (gl) return readNativeGLPixels(gl, pixelFormat, bytes, stride, width, height);
        if (element->contextType() == HTMLCanvasElement::ContextType::None) {
            // Nobody has drawn on this canvas, and asking for the context here would lock it to 2D.
            for (uint32_t row = 0; row < height; ++row)
                std::memset(bytes + static_cast<size_t>(row) * stride, 0, static_cast<size_t>(width) * 4);
            return KUI_OK;
        }
        auto* ctx = element->context2D();
        if (!ctx) return KUI_ERR_NOT_SUPPORTED;
        return ctx->readPixels(0, 0, width, height, pixelFormat, bytes, stride) ? KUI_OK
                                                                                : KUI_ERR_NOT_SUPPORTED;
    KUI_C_END
}

// ============================================================================
// State stack and transform
// ============================================================================

KuiStatus kui_canvas2d_save(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->save(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_restore(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->restore(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_reset(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->reset(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_translate(KuiCanvas2D* handle, float x, float y) {
    if (!handle || !finite(x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->translate(x, y); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_rotate(KuiCanvas2D* handle, float radians) {
    if (!handle || !finite(radians)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->rotate(radians); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_scale(KuiCanvas2D* handle, float sx, float sy) {
    if (!handle || !finite(sx, sy)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->scale(sx, sy); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_transform(KuiCanvas2D* handle, const KuiCanvasMatrix* m) {
    if (!handle || !m || !finite(m->a, m->b, m->c, m->d, m->e, m->f)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->transform(m->a, m->b, m->c, m->d, m->e, m->f); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_transform(KuiCanvas2D* handle, const KuiCanvasMatrix* m) {
    if (!handle || !m || !finite(m->a, m->b, m->c, m->d, m->e, m->f)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setTransform(m->a, m->b, m->c, m->d, m->e, m->f); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_reset_transform(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->resetTransform(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_get_transform(KuiCanvas2D* handle, KuiCanvasMatrix* out_matrix) {
    if (!handle || !out_matrix) return KUI_ERR_INVALID_ARG;
    *out_matrix = KuiCanvasMatrix{1, 0, 0, 1, 0, 0};
    KUI_C_BEGIN
        const auto matrix = ctxOf(handle)->getTransform();
        if (!matrix) return KUI_ERR_NOT_SUPPORTED;  // the context has no bitmap (no renderer)
        *out_matrix = KuiCanvasMatrix{matrix->a, matrix->b, matrix->c, matrix->d, matrix->e, matrix->f};
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Fill and stroke styles
// ============================================================================

KuiStatus kui_canvas2d_set_fill_color(KuiCanvas2D* handle, uint32_t rgba) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setFillColor(unpack(rgba)); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_stroke_color(KuiCanvas2D* handle, uint32_t rgba) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setStrokeColor(unpack(rgba)); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_fill_style_css(KuiCanvas2D* handle, const char* css, size_t len) {
    if (!handle || !css) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN return ctxOf(handle)->setFillStyle(view(css, len)) ? KUI_OK : KUI_ERR_PARSE; KUI_C_END
}

KuiStatus kui_canvas2d_set_stroke_style_css(KuiCanvas2D* handle, const char* css, size_t len) {
    if (!handle || !css) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN return ctxOf(handle)->setStrokeStyle(view(css, len)) ? KUI_OK : KUI_ERR_PARSE; KUI_C_END
}

KuiStatus kui_canvas2d_set_fill_gradient(KuiCanvas2D* handle, KuiCanvasGradient* gradient) {
    if (!handle || !gradient) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->setFillGradient(kui::RefPtr<CanvasGradient>(gradientOf(gradient)));
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_set_stroke_gradient(KuiCanvas2D* handle, KuiCanvasGradient* gradient) {
    if (!handle || !gradient) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->setStrokeGradient(kui::RefPtr<CanvasGradient>(gradientOf(gradient)));
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Line style
// ============================================================================

KuiStatus kui_canvas2d_set_line_width(KuiCanvas2D* handle, float width) {
    if (!handle || !finite(width) || width <= 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setLineWidth(width); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_line_cap(KuiCanvas2D* handle, KuiCanvasLineCap cap) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    kui::CanvasLineCap value;
    switch (cap) {
    case KUI_CANVAS_LINE_CAP_BUTT:   value = kui::CanvasLineCap::Butt;   break;
    case KUI_CANVAS_LINE_CAP_ROUND:  value = kui::CanvasLineCap::Round;  break;
    case KUI_CANVAS_LINE_CAP_SQUARE: value = kui::CanvasLineCap::Square; break;
    default: return KUI_ERR_INVALID_ARG;
    }
    KUI_C_BEGIN ctxOf(handle)->setLineCap(value); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_line_join(KuiCanvas2D* handle, KuiCanvasLineJoin join) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    kui::CanvasLineJoin value;
    switch (join) {
    case KUI_CANVAS_LINE_JOIN_MITER: value = kui::CanvasLineJoin::Miter; break;
    case KUI_CANVAS_LINE_JOIN_ROUND: value = kui::CanvasLineJoin::Round; break;
    case KUI_CANVAS_LINE_JOIN_BEVEL: value = kui::CanvasLineJoin::Bevel; break;
    default: return KUI_ERR_INVALID_ARG;
    }
    KUI_C_BEGIN ctxOf(handle)->setLineJoin(value); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_miter_limit(KuiCanvas2D* handle, float limit) {
    if (!handle || !finite(limit) || limit <= 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setMiterLimit(limit); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_line_dash(KuiCanvas2D* handle, const float* segments, size_t count) {
    if (!handle || (count && !segments)) return KUI_ERR_INVALID_ARG;
    for (size_t i = 0; i < count; ++i)
        if (!finite(segments[i]) || segments[i] < 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->setLineDash(count ? std::vector<float>(segments, segments + count)
                                         : std::vector<float>());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_set_line_dash_offset(KuiCanvas2D* handle, float offset) {
    if (!handle || !finite(offset)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setLineDashOffset(offset); return KUI_OK; KUI_C_END
}

// ============================================================================
// Compositing, shadow, smoothing
// ============================================================================

KuiStatus kui_canvas2d_set_global_alpha(KuiCanvas2D* handle, float alpha) {
    if (!handle || !finite(alpha) || alpha < 0.0f || alpha > 1.0f) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setGlobalAlpha(alpha); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_composite_op(KuiCanvas2D* handle, KuiCanvasCompositeOp op) {
    if (!handle || static_cast<int>(op) < KUI_CANVAS_COMPOSITE_SOURCE_OVER ||
        static_cast<int>(op) > KUI_CANVAS_COMPOSITE_LUMINOSITY)
        return KUI_ERR_INVALID_ARG;
    // Same order as the core enum (and the specification's table); the range check above is the guard.
    KUI_C_BEGIN
        ctxOf(handle)->setGlobalCompositeOperation(static_cast<kui::CanvasCompositeOp>(op));
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_set_shadow(KuiCanvas2D* handle, float blur, float offset_x, float offset_y,
                                  uint32_t rgba) {
    if (!handle || !finite(blur, offset_x, offset_y) || blur < 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* ctx = ctxOf(handle);
        ctx->setShadowBlur(blur);
        ctx->setShadowOffsetX(offset_x);
        ctx->setShadowOffsetY(offset_y);
        ctx->setShadowColor(unpack(rgba));
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_set_image_smoothing(KuiCanvas2D* handle, int enabled) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->setImageSmoothingEnabled(enabled != 0); return KUI_OK; KUI_C_END
}

// ============================================================================
// Rectangles
// ============================================================================

KuiStatus kui_canvas2d_fill_rect(KuiCanvas2D* handle, float x, float y, float width, float height) {
    if (!handle || !finite(x, y, width, height)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->fillRect(x, y, width, height); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_stroke_rect(KuiCanvas2D* handle, float x, float y, float width, float height) {
    if (!handle || !finite(x, y, width, height)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->strokeRect(x, y, width, height); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_clear_rect(KuiCanvas2D* handle, float x, float y, float width, float height) {
    if (!handle || !finite(x, y, width, height)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->clearRect(x, y, width, height); return KUI_OK; KUI_C_END
}

// ============================================================================
// The current path
// ============================================================================

KuiStatus kui_canvas2d_begin_path(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->beginPath(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_close_path(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->closePath(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_move_to(KuiCanvas2D* handle, float x, float y) {
    if (!handle || !finite(x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->moveTo(x, y); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_line_to(KuiCanvas2D* handle, float x, float y) {
    if (!handle || !finite(x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->lineTo(x, y); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_quadratic_curve_to(KuiCanvas2D* handle, float cpx, float cpy, float x, float y) {
    if (!handle || !finite(cpx, cpy, x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->quadraticCurveTo(cpx, cpy, x, y); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_bezier_curve_to(KuiCanvas2D* handle, float cp1x, float cp1y, float cp2x,
                                       float cp2y, float x, float y) {
    if (!handle || !finite(cp1x, cp1y, cp2x, cp2y, x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->bezierCurveTo(cp1x, cp1y, cp2x, cp2y, x, y); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_arc(KuiCanvas2D* handle, float x, float y, float radius, float start_angle,
                           float end_angle, int counterclockwise) {
    if (!handle || !finite(x, y, radius, start_angle, end_angle) || radius < 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->arc(x, y, radius, start_angle, end_angle, counterclockwise != 0);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_arc_to(KuiCanvas2D* handle, float x1, float y1, float x2, float y2, float radius) {
    if (!handle || !finite(x1, y1, x2, y2, radius) || radius < 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->arcTo(x1, y1, x2, y2, radius); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_rect(KuiCanvas2D* handle, float x, float y, float width, float height) {
    if (!handle || !finite(x, y, width, height)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->rect(x, y, width, height); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_ellipse(KuiCanvas2D* handle, float x, float y, float rx, float ry, float rotation,
                               float start_angle, float end_angle, int counterclockwise) {
    if (!handle || !finite(x, y, rx, ry, rotation, start_angle, end_angle) || rx < 0 || ry < 0)
        return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->ellipse(x, y, rx, ry, rotation, start_angle, end_angle, counterclockwise != 0);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_round_rect(KuiCanvas2D* handle, float x, float y, float width, float height,
                                  const float* radii, size_t radii_count) {
    if (!handle || !finite(x, y, width, height) || !radii || radii_count < 1 || radii_count > 4)
        return KUI_ERR_INVALID_ARG;
    for (size_t i = 0; i < radii_count; ++i)
        if (!finite(radii[i]) || radii[i] < 0) return KUI_ERR_INVALID_ARG;
    // CSS corner order: 1 value = all, 2 = {tl+br, tr+bl}, 3 = {tl, tr+bl, br}, 4 = {tl, tr, br, bl}.
    CanvasCornerRadii corners;
    switch (radii_count) {
    case 1:
        corners.topLeft = corners.topRight = corners.bottomRight = corners.bottomLeft = radii[0];
        break;
    case 2:
        corners.topLeft = corners.bottomRight = radii[0];
        corners.topRight = corners.bottomLeft = radii[1];
        break;
    case 3:
        corners.topLeft = radii[0];
        corners.topRight = corners.bottomLeft = radii[1];
        corners.bottomRight = radii[2];
        break;
    default:
        corners.topLeft = radii[0];
        corners.topRight = radii[1];
        corners.bottomRight = radii[2];
        corners.bottomLeft = radii[3];
        break;
    }
    KUI_C_BEGIN ctxOf(handle)->roundRect(x, y, width, height, corners); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_fill(KuiCanvas2D* handle, KuiCanvasFillRule rule) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    kui::CanvasFillRule value;
    if (!toFillRule(rule, &value)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->fill(value); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_stroke(KuiCanvas2D* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->stroke(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_clip(KuiCanvas2D* handle, KuiCanvasFillRule rule) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    kui::CanvasFillRule value;
    if (!toFillRule(rule, &value)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->clip(value); return KUI_OK; KUI_C_END
}

// ============================================================================
// Path objects and batched path building
// ============================================================================

KuiStatus kui_canvas_path_create(KuiCanvasPath** out_path) {
    if (!out_path) return KUI_ERR_INVALID_ARG;
    *out_path = nullptr;
    KUI_C_BEGIN
        auto path = CanvasPath2D::create();
        if (!path) return KUI_ERR_OUT_OF_MEMORY;
        *out_path = toHandle<KuiCanvasPath>(path.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_path_release(KuiCanvasPath* path) {
    if (!path) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN pathOf(path)->deref(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas_path_append(KuiCanvasPath* path, const uint8_t* verbs, size_t verb_count,
                                 const float* points, size_t point_float_count) {
    if (!path) return KUI_ERR_INVALID_ARG;
    const KuiStatus checked = validateStream(verbs, verb_count, points, point_float_count);
    if (checked != KUI_OK) return checked;
    KUI_C_BEGIN applyStream(*pathOf(path), verbs, verb_count, points); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas_path_add_svg(KuiCanvasPath* path, const char* svg, size_t len) {
    if (!path || !svg) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN return pathOf(path)->addSVG(view(svg, len)) ? KUI_OK : KUI_ERR_PARSE; KUI_C_END
}

KuiStatus kui_canvas2d_append_path(KuiCanvas2D* handle, const uint8_t* verbs, size_t verb_count,
                                   const float* points, size_t point_float_count) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    const KuiStatus checked = validateStream(verbs, verb_count, points, point_float_count);
    if (checked != KUI_OK) return checked;
    KUI_C_BEGIN applyStream(*ctxOf(handle), verbs, verb_count, points); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_fill_path(KuiCanvas2D* handle, const KuiCanvasPath* path, KuiCanvasFillRule rule) {
    if (!handle || !path) return KUI_ERR_INVALID_ARG;
    kui::CanvasFillRule value;
    if (!toFillRule(rule, &value)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->fill(*fromHandle<const CanvasPath2D>(path), value);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_stroke_path(KuiCanvas2D* handle, const KuiCanvasPath* path) {
    if (!handle || !path) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->stroke(*fromHandle<const CanvasPath2D>(path)); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_clip_path(KuiCanvas2D* handle, const KuiCanvasPath* path, KuiCanvasFillRule rule) {
    if (!handle || !path) return KUI_ERR_INVALID_ARG;
    kui::CanvasFillRule value;
    if (!toFillRule(rule, &value)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->clip(*fromHandle<const CanvasPath2D>(path), value);
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Gradients
// ============================================================================

KuiStatus kui_canvas_gradient_create_linear(float x0, float y0, float x1, float y1,
                                            KuiCanvasGradient** out_gradient) {
    if (!out_gradient) return KUI_ERR_INVALID_ARG;
    *out_gradient = nullptr;
    if (!finite(x0, y0, x1, y1)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto gradient = CanvasGradient::createLinear(x0, y0, x1, y1);
        if (!gradient) return KUI_ERR_OUT_OF_MEMORY;
        *out_gradient = toHandle<KuiCanvasGradient>(gradient.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_gradient_create_radial(float x0, float y0, float r0, float x1, float y1, float r1,
                                            KuiCanvasGradient** out_gradient) {
    if (!out_gradient) return KUI_ERR_INVALID_ARG;
    *out_gradient = nullptr;
    if (!finite(x0, y0, r0, x1, y1, r1) || r0 < 0 || r1 < 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto gradient = CanvasGradient::createRadial(x0, y0, r0, x1, y1, r1);
        if (!gradient) return KUI_ERR_OUT_OF_MEMORY;
        *out_gradient = toHandle<KuiCanvasGradient>(gradient.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_gradient_create_conic(float start_angle, float x, float y,
                                           KuiCanvasGradient** out_gradient) {
    if (!out_gradient) return KUI_ERR_INVALID_ARG;
    *out_gradient = nullptr;
    if (!finite(start_angle, x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto gradient = CanvasGradient::createConic(start_angle, x, y);
        if (!gradient) return KUI_ERR_OUT_OF_MEMORY;
        *out_gradient = toHandle<KuiCanvasGradient>(gradient.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_gradient_add_color_stop(KuiCanvasGradient* gradient, float offset, uint32_t rgba) {
    if (!gradient || !finite(offset) || offset < 0.0f || offset > 1.0f) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN gradientOf(gradient)->addColorStop(offset, unpack(rgba)); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas_gradient_release(KuiCanvasGradient* gradient) {
    if (!gradient) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN gradientOf(gradient)->deref(); return KUI_OK; KUI_C_END
}

// ============================================================================
// Text
// ============================================================================

KuiStatus kui_canvas2d_set_font(KuiCanvas2D* handle, const char* css, size_t len) {
    if (!handle || !css) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN return ctxOf(handle)->setFont(view(css, len)) ? KUI_OK : KUI_ERR_PARSE; KUI_C_END
}

KuiStatus kui_canvas2d_set_text_align(KuiCanvas2D* handle, KuiCanvasTextAlign align) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    kui::CanvasTextAlign value;
    switch (align) {
    case KUI_CANVAS_TEXT_ALIGN_START:  value = kui::CanvasTextAlign::Start;  break;
    case KUI_CANVAS_TEXT_ALIGN_END:    value = kui::CanvasTextAlign::End;    break;
    case KUI_CANVAS_TEXT_ALIGN_LEFT:   value = kui::CanvasTextAlign::Left;   break;
    case KUI_CANVAS_TEXT_ALIGN_RIGHT:  value = kui::CanvasTextAlign::Right;  break;
    case KUI_CANVAS_TEXT_ALIGN_CENTER: value = kui::CanvasTextAlign::Center; break;
    default: return KUI_ERR_INVALID_ARG;
    }
    KUI_C_BEGIN ctxOf(handle)->setTextAlign(value); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_text_baseline(KuiCanvas2D* handle, KuiCanvasTextBaseline baseline) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    kui::CanvasTextBaseline value;
    switch (baseline) {
    case KUI_CANVAS_TEXT_BASELINE_TOP:         value = kui::CanvasTextBaseline::Top;         break;
    case KUI_CANVAS_TEXT_BASELINE_HANGING:     value = kui::CanvasTextBaseline::Hanging;     break;
    case KUI_CANVAS_TEXT_BASELINE_MIDDLE:      value = kui::CanvasTextBaseline::Middle;      break;
    case KUI_CANVAS_TEXT_BASELINE_ALPHABETIC:  value = kui::CanvasTextBaseline::Alphabetic;  break;
    case KUI_CANVAS_TEXT_BASELINE_IDEOGRAPHIC: value = kui::CanvasTextBaseline::Ideographic; break;
    case KUI_CANVAS_TEXT_BASELINE_BOTTOM:      value = kui::CanvasTextBaseline::Bottom;      break;
    default: return KUI_ERR_INVALID_ARG;
    }
    KUI_C_BEGIN ctxOf(handle)->setTextBaseline(value); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_fill_text(KuiCanvas2D* handle, const char* text, size_t len, float x, float y,
                                 float max_width) {
    if (!handle || !text || !finite(x, y, max_width)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->fillText(view(text, len), x, y, max_width); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_stroke_text(KuiCanvas2D* handle, const char* text, size_t len, float x, float y,
                                   float max_width) {
    if (!handle || !text || !finite(x, y, max_width)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN ctxOf(handle)->strokeText(view(text, len), x, y, max_width); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_measure_text(KuiCanvas2D* handle, const char* text, size_t len,
                                    KuiCanvasTextMetrics* out_metrics) {
    if (!handle || !text || !out_metrics || out_metrics->struct_size != sizeof(KuiCanvasTextMetrics))
        return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        const auto measured = ctxOf(handle)->measureText(view(text, len));
        out_metrics->width = measured.width;
        out_metrics->actual_left = measured.actualBoundingBoxLeft;
        out_metrics->actual_right = measured.actualBoundingBoxRight;
        out_metrics->actual_ascent = measured.actualBoundingBoxAscent;
        out_metrics->actual_descent = measured.actualBoundingBoxDescent;
        out_metrics->font_ascent = measured.fontBoundingBoxAscent;
        out_metrics->font_descent = measured.fontBoundingBoxDescent;
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Images and pixels
// ============================================================================

KuiStatus kui_canvas_image_create_rgba(const void* pixels, uint32_t width, uint32_t height, size_t stride,
                                       KuiCanvasPixelFormat format, KuiCanvasImage** out_image) {
    if (!out_image) return KUI_ERR_INVALID_ARG;
    *out_image = nullptr;
    CanvasPixelFormat pixelFormat;
    size_t rowBytes = 0, needed = 0;
    if (!pixels || width == 0 || height == 0 || !toPixelFormat(format, &pixelFormat) ||
        !pixelSpan(width, height, stride, &rowBytes, &needed))
        return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto image = CanvasImageBitmap::fromPixels(width, height, static_cast<const uint8_t*>(pixels),
                                                   rowBytes, pixelFormat);
        if (!image) return KUI_ERR_NOT_SUPPORTED;  // the Skia-less placeholder core makes no bitmaps
        *out_image = toHandle<KuiCanvasImage>(image.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_image_load_file(KuiCanvas2D* handle, const char* path, size_t len,
                                     KuiCanvasImage** out_image) {
    if (!handle || !path || !out_image) return KUI_ERR_INVALID_ARG;
    *out_image = nullptr;
    KUI_C_BEGIN
        const std::string_view where = view(path, len);
        if (where.empty()) return KUI_ERR_INVALID_ARG;
        auto lower = [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); };
        auto startsWith = [&](std::string_view prefix) {
            if (where.size() < prefix.size()) return false;
            for (size_t i = 0; i < prefix.size(); ++i)
                if (lower(where[i]) != prefix[i]) return false;
            return true;
        };
        if (startsWith("http://") || startsWith("https://")) return KUI_ERR_NOT_SUPPORTED;
        auto* element = ctxOf(handle)->canvasElement();
        auto* owner = element ? element->ownerDocument() : nullptr;
        if (!owner || !owner->renderBackend()) return KUI_ERR_NOT_SUPPORTED;
        auto image = CanvasImageBitmap::fromFile(*owner, where);
        if (!image) return KUI_ERR_IO;
        *out_image = toHandle<KuiCanvasImage>(image.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_image_get_size(KuiCanvasImage* image, uint32_t* out_width, uint32_t* out_height) {
    if (!image || (!out_width && !out_height)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        if (out_width) *out_width = imageOf(image)->width();
        if (out_height) *out_height = imageOf(image)->height();
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_image_release(KuiCanvasImage* image) {
    if (!image) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN imageOf(image)->deref(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_draw_image(KuiCanvas2D* handle, KuiCanvasImage* image, const KuiRect* src,
                                  const KuiRect* dst) {
    if (!handle || !image) return KUI_ERR_INVALID_ARG;
    if ((src && !finiteRect(src)) || (dst && !finiteRect(dst))) return KUI_ERR_INVALID_ARG;
    // A zero-sized source or destination draws nothing, as in the browser.
    if ((src && (src->width == 0 || src->height == 0)) || (dst && (dst->width == 0 || dst->height == 0)))
        return KUI_OK;
    KUI_C_BEGIN
        auto* ctx = ctxOf(handle);
        auto& bitmap = *imageOf(image);
        if (!src && !dst) {
            ctx->drawImage(bitmap, 0.0f, 0.0f);
        } else if (!src) {
            ctx->drawImage(bitmap, dst->x, dst->y, dst->width, dst->height);
        } else {
            const float dx = dst ? dst->x : 0.0f, dy = dst ? dst->y : 0.0f;
            const float dw = dst ? dst->width : src->width, dh = dst ? dst->height : src->height;
            ctx->drawImage(bitmap, src->x, src->y, src->width, src->height, dx, dy, dw, dh);
        }
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_get_image_data(KuiCanvas2D* handle, int32_t x, int32_t y, uint32_t width,
                                      uint32_t height, KuiCanvasPixelFormat format, void* dst,
                                      size_t dst_capacity, size_t dst_stride) {
    CanvasPixelFormat pixelFormat;
    size_t stride = 0, needed = 0;
    if (!handle || !dst || width == 0 || height == 0 || !toPixelFormat(format, &pixelFormat) ||
        !pixelSpan(width, height, dst_stride, &stride, &needed))
        return KUI_ERR_INVALID_ARG;
    if (dst_capacity < needed) return KUI_ERR_BUFFER_TOO_SMALL;
    KUI_C_BEGIN
        return ctxOf(handle)->readPixels(x, y, width, height, pixelFormat, static_cast<uint8_t*>(dst), stride)
                   ? KUI_OK
                   : KUI_ERR_NOT_SUPPORTED;  // the context has no bitmap (no renderer)
    KUI_C_END
}

KuiStatus kui_canvas2d_put_image_data(KuiCanvas2D* handle, const void* src, uint32_t width, uint32_t height,
                                      size_t src_stride, KuiCanvasPixelFormat format, int32_t dx, int32_t dy,
                                      const KuiRect* dirty) {
    CanvasPixelFormat pixelFormat;
    size_t stride = 0, needed = 0;
    if (!handle || !src || width == 0 || height == 0 || !toPixelFormat(format, &pixelFormat) ||
        !pixelSpan(width, height, src_stride, &stride, &needed) || (dirty && !finiteRect(dirty)))
        return KUI_ERR_INVALID_ARG;
    // The part of the block to write (block pixels). Whole block unless dirty narrows it.
    int64_t x0 = 0, y0 = 0, x1 = width, y1 = height;
    if (dirty) {
        double rx = std::trunc(dirty->x), ry = std::trunc(dirty->y);
        double rw = std::trunc(dirty->width), rh = std::trunc(dirty->height);
        if (rw < 0) { rx += rw; rw = -rw; }
        if (rh < 0) { ry += rh; rh = -rh; }
        x0 = static_cast<int64_t>(std::max(0.0, std::min(rx, static_cast<double>(width))));
        y0 = static_cast<int64_t>(std::max(0.0, std::min(ry, static_cast<double>(height))));
        x1 = static_cast<int64_t>(std::max(0.0, std::min(rx + rw, static_cast<double>(width))));
        y1 = static_cast<int64_t>(std::max(0.0, std::min(ry + rh, static_cast<double>(height))));
        if (x1 <= x0 || y1 <= y0) return KUI_OK;  // nothing of the block is selected
    }
    const int64_t destX = static_cast<int64_t>(dx) + x0, destY = static_cast<int64_t>(dy) + y0;
    if (destX > std::numeric_limits<int32_t>::max() || destX < std::numeric_limits<int32_t>::min() ||
        destY > std::numeric_limits<int32_t>::max() || destY < std::numeric_limits<int32_t>::min())
        return KUI_OK;  // far outside any canvas
    KUI_C_BEGIN
        const auto* first = static_cast<const uint8_t*>(src) + static_cast<size_t>(y0) * stride +
                            static_cast<size_t>(x0) * 4;
        ctxOf(handle)->writePixels(static_cast<int32_t>(destX), static_cast<int32_t>(destY),
                                   static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0),
                                   pixelFormat, first, stride);
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Patterns and filters (appended in 3.62.0)
// ============================================================================

KuiStatus kui_canvas_pattern_create(KuiCanvasImage* image, KuiCanvasRepetition repetition,
                                    KuiCanvasPattern** out_pattern) {
    if (!out_pattern) return KUI_ERR_INVALID_ARG;
    *out_pattern = nullptr;
    if (!image) return KUI_ERR_INVALID_ARG;
    kui::CanvasRepetition value;
    switch (repetition) {
    case KUI_CANVAS_REPEAT:    value = kui::CanvasRepetition::Repeat;   break;
    case KUI_CANVAS_REPEAT_X:  value = kui::CanvasRepetition::RepeatX;  break;
    case KUI_CANVAS_REPEAT_Y:  value = kui::CanvasRepetition::RepeatY;  break;
    case KUI_CANVAS_NO_REPEAT: value = kui::CanvasRepetition::NoRepeat; break;
    default: return KUI_ERR_INVALID_ARG;
    }
    KUI_C_BEGIN
        auto pattern = CanvasPattern::fromBitmap(kui::RefPtr<CanvasImageBitmap>(imageOf(image)), value);
        if (!pattern) return KUI_ERR_NOT_SUPPORTED;  // the Skia-less placeholder core makes no patterns
        *out_pattern = toHandle<KuiCanvasPattern>(pattern.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_pattern_release(KuiCanvasPattern* pattern) {
    if (!pattern) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN patternOf(pattern)->deref(); return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_set_fill_pattern(KuiCanvas2D* handle, KuiCanvasPattern* pattern) {
    if (!handle || !pattern) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->setFillPattern(kui::RefPtr<CanvasPattern>(patternOf(pattern)));
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_set_stroke_pattern(KuiCanvas2D* handle, KuiCanvasPattern* pattern) {
    if (!handle || !pattern) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->setStrokePattern(kui::RefPtr<CanvasPattern>(patternOf(pattern)));
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_set_filter_css(KuiCanvas2D* handle, const char* css, size_t len) {
    if (!handle || !css) return KUI_ERR_INVALID_ARG;
    // The core keeps the string as given and skips what it does not understand when drawing (the Lua
    // ctx.filter setter is the same call); see the header for the known gaps.
    KUI_C_BEGIN ctxOf(handle)->setFilter(view(css, len)); return KUI_OK; KUI_C_END
}

// ============================================================================
// Hit testing (appended in 3.62.0)
// ============================================================================

KuiStatus kui_canvas2d_is_point_in_path(KuiCanvas2D* handle, float x, float y, KuiCanvasFillRule rule,
                                        int* out_inside) {
    if (!out_inside) return KUI_ERR_INVALID_ARG;
    *out_inside = 0;
    kui::CanvasFillRule value;
    if (!handle || !finite(x, y) || !toFillRule(rule, &value)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN *out_inside = ctxOf(handle)->isPointInPath(x, y, value) ? 1 : 0; return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_is_point_in_stroke(KuiCanvas2D* handle, float x, float y, int* out_inside) {
    if (!out_inside) return KUI_ERR_INVALID_ARG;
    *out_inside = 0;
    if (!handle || !finite(x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN *out_inside = ctxOf(handle)->isPointInStroke(x, y) ? 1 : 0; return KUI_OK; KUI_C_END
}

KuiStatus kui_canvas2d_is_point_in_path_object(KuiCanvas2D* handle, const KuiCanvasPath* path, float x, float y,
                                               KuiCanvasFillRule rule, int* out_inside) {
    if (!out_inside) return KUI_ERR_INVALID_ARG;
    *out_inside = 0;
    kui::CanvasFillRule value;
    if (!handle || !path || !finite(x, y) || !toFillRule(rule, &value)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        *out_inside = ctxOf(handle)->isPointInPath(*fromHandle<const CanvasPath2D>(path), x, y, value) ? 1 : 0;
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_is_point_in_stroke_object(KuiCanvas2D* handle, const KuiCanvasPath* path, float x,
                                                 float y, int* out_inside) {
    if (!out_inside) return KUI_ERR_INVALID_ARG;
    *out_inside = 0;
    if (!handle || !path || !finite(x, y)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        *out_inside = ctxOf(handle)->isPointInStroke(*fromHandle<const CanvasPath2D>(path), x, y) ? 1 : 0;
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Copying and combining path objects (appended in 3.62.0)
// ============================================================================

KuiStatus kui_canvas_path_clone(const KuiCanvasPath* path, KuiCanvasPath** out_path) {
    if (!out_path) return KUI_ERR_INVALID_ARG;
    *out_path = nullptr;
    if (!path) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto copy = CanvasPath2D::clone(*fromHandle<const CanvasPath2D>(path));
        if (!copy) return KUI_ERR_OUT_OF_MEMORY;
        *out_path = toHandle<KuiCanvasPath>(copy.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_path_add_path(KuiCanvasPath* path, const KuiCanvasPath* other,
                                   const KuiCanvasMatrix* transform) {
    if (!path || !other) return KUI_ERR_INVALID_ARG;
    if (transform && !finite(transform->a, transform->b, transform->c, transform->d, transform->e, transform->f))
        return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        const auto& source = *fromHandle<const CanvasPath2D>(other);
        if (transform) {
            pathOf(path)->addPath(source, kui::CanvasMatrix{transform->a, transform->b, transform->c, transform->d,
                                                            transform->e, transform->f});
        } else {
            pathOf(path)->addPath(source);
        }
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Images from encoded bytes and from elements (appended in 3.62.0)
// ============================================================================


KuiStatus kui_canvas_image_create_encoded(const void* data, size_t size, KuiCanvasImage** out_image) {
    if (!out_image) return KUI_ERR_INVALID_ARG;
    *out_image = nullptr;
    if (!data || size == 0) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto image = CanvasImageBitmap::fromEncoded(static_cast<const uint8_t*>(data), size);
        if (!image) return KUI_ERR_PARSE;
        *out_image = toHandle<KuiCanvasImage>(image.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_image_from_element(KuiElement* source, KuiCanvasImage** out_image) {
    if (!out_image) return KUI_ERR_INVALID_ARG;
    *out_image = nullptr;
    if (!source) return KUI_ERR_INVALID_ARG;
    assertCanvasThread();
    KUI_C_BEGIN
        auto* element = fromHandle<kui::Element>(source);
        const KuiStatus usable = checkElementSource(element);
        if (usable != KUI_OK) return usable;
        auto image = CanvasImageBitmap::fromElement(*element);
        if (!image) return KUI_ERR_NOT_SUPPORTED;  // the canvas has no bitmap (or the Skia-less placeholder core)
        *out_image = toHandle<KuiCanvasImage>(image.release());
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_draw_element(KuiCanvas2D* handle, KuiElement* source, const KuiRect* src,
                                    const KuiRect* dst) {
    if (!handle || !source) return KUI_ERR_INVALID_ARG;
    if ((src && !finiteRect(src)) || (dst && !finiteRect(dst))) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* ctx = ctxOf(handle);
        auto* element = fromHandle<kui::Element>(source);
        const KuiStatus usable = checkElementSource(element);
        if (usable != KUI_OK) return usable;
        // A zero-sized source or destination draws nothing, as in the browser (and kui_canvas2d_draw_image).
        if ((src && (src->width == 0 || src->height == 0)) || (dst && (dst->width == 0 || dst->height == 0)))
            return KUI_OK;
        if (!src && !dst) {
            ctx->drawElement(*element, 0.0f, 0.0f);
        } else if (!src) {
            ctx->drawElement(*element, dst->x, dst->y, dst->width, dst->height);
        } else {
            const float dx = dst ? dst->x : 0.0f, dy = dst ? dst->y : 0.0f;
            const float dw = dst ? dst->width : src->width, dh = dst ? dst->height : src->height;
            ctx->drawElement(*element, src->x, src->y, src->width, src->height, dx, dy, dw, dh);
        }
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Offscreen canvases (appended in 3.62.0)
// ============================================================================

KuiStatus kui_canvas_offscreen_create(uint32_t width, uint32_t height, KuiCanvas2D** out_ctx) {
    if (!out_ctx) return KUI_ERR_INVALID_ARG;
    *out_ctx = nullptr;
    if (width == 0 || height == 0 || width > kMaxBackingSide || height > kMaxBackingSide) return KUI_ERR_INVALID_ARG;
    assertCanvasThread();
    KUI_C_BEGIN
        auto canvas = std::make_unique<OffscreenCanvas>(width, height);
        auto* ctx = canvas->context2D();
        // kui_canvas2d_release finds the canvas through its context; the Skia-less placeholder core does not
        // link the two (and draws nothing anyway).
        if (!ctx || ctx->offscreenCanvas() != canvas.get()) return KUI_ERR_NOT_SUPPORTED;
        canvas.release();  // owned by the handle from here on; kui_canvas2d_release deletes it
        *out_ctx = toHandle<KuiCanvas2D>(ctx);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas_offscreen_to_image(KuiCanvas2D* handle, KuiCanvasImage** out_image) {
    if (!out_image) return KUI_ERR_INVALID_ARG;
    *out_image = nullptr;
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* canvas = ctxOf(handle)->offscreenCanvas();
        if (!canvas) return KUI_ERR_INVALID_ARG;  // the context of a <canvas> element
        auto image = CanvasImageBitmap::fromOffscreen(*canvas);
        if (!image) return KUI_ERR_NOT_SUPPORTED;
        *out_image = toHandle<KuiCanvasImage>(image.release());
        return KUI_OK;
    KUI_C_END
}

// ============================================================================
// Reading the state back (appended in 3.62.0)
// ============================================================================

KuiStatus kui_canvas2d_get_state(KuiCanvas2D* handle, KuiCanvas2DState* out_state) {
    if (!handle || !out_state || out_state->struct_size != sizeof(KuiCanvas2DState)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        const auto* ctx = ctxOf(handle);
        KuiCanvas2DState state;
        std::memset(&state, 0, sizeof state);
        state.struct_size = sizeof state;
        state.width = ctx->width();
        state.height = ctx->height();
        state.line_width = ctx->lineWidth();
        state.line_cap = static_cast<KuiCanvasLineCap>(ctx->lineCap());          // same order as the core enums
        state.line_join = static_cast<KuiCanvasLineJoin>(ctx->lineJoin());
        state.miter_limit = ctx->miterLimit();
        state.line_dash_offset = ctx->lineDashOffset();
        state.line_dash_count = static_cast<uint32_t>(ctx->lineDash().size());
        state.global_alpha = ctx->globalAlpha();
        state.composite_op = static_cast<KuiCanvasCompositeOp>(ctx->globalCompositeOperation());
        state.shadow_blur = ctx->shadowBlur();
        state.shadow_offset_x = ctx->shadowOffsetX();
        state.shadow_offset_y = ctx->shadowOffsetY();
        const kui::Color shadow = ctx->shadowColor();
        state.shadow_color = (static_cast<uint32_t>(shadow.r) << 24) | (static_cast<uint32_t>(shadow.g) << 16) |
                             (static_cast<uint32_t>(shadow.b) << 8) | static_cast<uint32_t>(shadow.a);
        state.image_smoothing = ctx->imageSmoothingEnabled() ? 1 : 0;
        state.text_align = static_cast<KuiCanvasTextAlign>(ctx->textAlign());
        state.text_baseline = static_cast<KuiCanvasTextBaseline>(ctx->textBaseline());
        *out_state = state;
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_canvas2d_get_state_string(KuiCanvas2D* handle, KuiCanvas2DStateString which, char* buf,
                                        size_t buf_capacity, size_t* out_len) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        const auto* ctx = ctxOf(handle);
        kui::String value;
        switch (which) {
        case KUI_CANVAS_STATE_FONT:         value = ctx->font();        break;
        case KUI_CANVAS_STATE_FILTER:       value = ctx->filter();      break;
        case KUI_CANVAS_STATE_FILL_STYLE:   value = ctx->fillStyle();   break;
        case KUI_CANVAS_STATE_STROKE_STYLE: value = ctx->strokeStyle(); break;
        default: return KUI_ERR_INVALID_ARG;
        }
        return kui_c::writeString(std::string_view(value.data(), value.size()), buf, buf_capacity, out_len);
    KUI_C_END
}

KuiStatus kui_canvas2d_get_line_dash(KuiCanvas2D* handle, float* buf, size_t buf_capacity, size_t* out_count) {
    if (!handle || !out_count) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        const auto& dash = ctxOf(handle)->lineDash();
        *out_count = dash.size();
        if (!buf) return KUI_OK;
        std::copy_n(dash.begin(), (std::min)(buf_capacity, dash.size()), buf);
        return buf_capacity < dash.size() ? KUI_ERR_BUFFER_TOO_SMALL : KUI_OK;
    KUI_C_END
}

}  // extern "C"
