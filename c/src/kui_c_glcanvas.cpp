// =============================================================================
// kui_c_glcanvas.cpp — section 21 of kui_c.h: the native GL canvas (3.62.0).
//
// A thin layer over kui::NativeGLCanvas (include/kui/html/native_gl_canvas.h). All behaviour — when the
// frame callback runs, the GL state handed to the host and taken back, size and DPR handling, losing and
// rebuilding the context — lives in the core; this file validates arguments, converts the option / frame /
// event structures, holds callback user_data, and maps failures to KuiStatus.
//
// Handles: KuiGLCanvas is the NativeGLCanvas pointer (the <canvas> element owns the context; each handle
// holds one reference to the element, dropped by kui_glcanvas_release).
// Platforms: the core reports "not supported" everywhere but Windows with a real GPU renderer, so every
// function exists and links on all three platforms (the frozen export list is identical).
// =============================================================================
#include "kui_c_internal.h"

#include <kui/dom/document.h>
#include <kui/dom/element.h>
#include <kui/html/html_elements.h>
#include <kui/html/native_gl_canvas.h>
#include <kui/platform/window.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>

#ifndef NDEBUG
#include <cassert>
#include <mutex>
#include <thread>
#endif

using kui_c::ArmOnSuccess;
using kui_c::fromHandle;
using kui_c::toHandle;
using kui_c::UserData;

namespace {

using kui::HTMLCanvasElement;
using kui::NativeGLCanvas;

// Debug builds remember the thread that first used a GL canvas function and assert on any other thread
// (release builds do not check, like the rest of kui_c.h).
#ifndef NDEBUG
void assertGLCanvasThread() {
    static std::once_flag once;
    static std::thread::id owner;
    std::call_once(once, [] { owner = std::this_thread::get_id(); });
    assert(owner == std::this_thread::get_id() &&
           "kui_glcanvas* functions must be called on the main thread");
}
#else
inline void assertGLCanvasThread() {}
#endif

inline NativeGLCanvas* ctxOf(KuiGLCanvas* handle) {
    assertGLCanvasThread();
    return fromHandle<NativeGLCanvas>(handle);
}

// A <canvas> element behind a KuiElement, or nullptr for anything else.
HTMLCanvasElement* canvasElementOf(KuiElement* handle) {
    auto* element = fromHandle<kui::Element>(handle);
    if (!element || element->localName() != "canvas") return nullptr;
    return static_cast<HTMLCanvasElement*>(element);
}

void fillFrame(const kui::NativeGLFrame& in, KuiGLCanvasFrame* out) {
    std::memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->framebuffer = in.framebuffer;
    out->color_texture = in.colorTexture;
    out->width = in.width;
    out->height = in.height;
    out->device_pixel_ratio = in.devicePixelRatio;
    out->time_ms = in.timeMs;
    out->origin_bottom_left = in.originBottomLeft ? 1 : 0;
    out->context_generation = in.contextGeneration;
}

// Copies text into a fixed buffer, always NUL-terminated, cut when longer.
template <size_t N>
void copyText(const std::string& text, char (&dst)[N]) {
    const size_t n = std::min(text.size(), N - 1);
    std::memcpy(dst, text.data(), n);
    dst[n] = '\0';
}

KuiGLCanvasEvent toCEvent(kui::NativeGLEvent event) {
    switch (event) {
    case kui::NativeGLEvent::Lost:     return KUI_GLCANVAS_EVENT_LOST;
    case kui::NativeGLEvent::Restored: return KUI_GLCANVAS_EVENT_RESTORED;
    case kui::NativeGLEvent::Resized:  return KUI_GLCANVAS_EVENT_RESIZED;
    }
    return KUI_GLCANVAS_EVENT_LOST;
}

}  // namespace

extern "C" {

KuiStatus kui_glcanvas_is_supported(KuiWindow* window, int* out_supported) {
    if (!window || !out_supported) return KUI_ERR_INVALID_ARG;
    *out_supported = 0;
    KUI_C_BEGIN
        assertGLCanvasThread();
        kui::Document* doc = fromHandle<kui::Window>(window)->document();
        *out_supported = (doc && NativeGLCanvas::isSupported(doc)) ? 1 : 0;
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_get(KuiElement* canvas, const KuiGLCanvasOptions* options, KuiGLCanvas** out_ctx) {
    if (!canvas || !out_ctx) return KUI_ERR_INVALID_ARG;
    *out_ctx = nullptr;
    KUI_C_BEGIN
        auto* element = canvasElementOf(canvas);
        if (!element) return KUI_ERR_INVALID_ARG;
        kui::NativeGLCanvasOptions coreOptions;
        if (options) {
            if (options->struct_size < sizeof(KuiGLCanvasOptions)) return KUI_ERR_INVALID_ARG;
            coreOptions.depthStencil = options->depth_stencil != 0;
            coreOptions.autoSize = options->auto_size != 0;
            coreOptions.msaaSamples = options->msaa_samples;
        }
        assertGLCanvasThread();
        NativeGLCanvas* ctx = element->nativeGL();  // the second call returns the same context, options ignored
        if (!ctx) {
            auto* owner = element->ownerDocument();
            // No renderer means no GL context to share; checked before the canvas is locked to a type, so a
            // later call (after the window exists, or on a canvas still free of a type) still works.
            if (!owner || !owner->renderBackend() || !NativeGLCanvas::isSupported(owner))
                return KUI_ERR_NOT_SUPPORTED;
            ctx = element->createNativeGL(coreOptions);
            if (!ctx) return KUI_ERR_NOT_SUPPORTED;  // already 2D / WebGL, or the framebuffer could not be built
        }
        element->ref();  // one reference per handle, dropped by kui_glcanvas_release
        *out_ctx = toHandle<KuiGLCanvas>(ctx);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_release(KuiGLCanvas* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        auto* element = ctxOf(handle)->canvasElement();
        if (!element) return KUI_ERR_INVALID_ARG;
        element->deref();
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_set_draw_callback(KuiGLCanvas* handle, KuiGLCanvasDrawFn fn, void* user_data,
                                         KuiTaskFn release_fn) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        NativeGLCanvas* ctx = ctxOf(handle);
        if (!fn) {  // clearing: the previous callback's user_data is released by dropping it
            ctx->setDrawCallback(nullptr);
            return KUI_OK;
        }
        auto holder = std::make_shared<UserData>(user_data, release_fn);
        ArmOnSuccess guard(holder);
        ctx->setDrawCallback([fn, holder](NativeGLCanvas& self, const kui::NativeGLFrame& frame) {
            KuiGLCanvasFrame cframe;
            fillFrame(frame, &cframe);
            fn(toHandle<KuiGLCanvas>(&self), &cframe, holder->data);
        });
        guard.commit();
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_set_event_callback(KuiGLCanvas* handle, KuiGLCanvasEventFn fn, void* user_data,
                                          KuiTaskFn release_fn) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        NativeGLCanvas* ctx = ctxOf(handle);
        if (!fn) {
            ctx->setEventCallback(nullptr);
            return KUI_OK;
        }
        auto holder = std::make_shared<UserData>(user_data, release_fn);
        ArmOnSuccess guard(holder);
        ctx->setEventCallback([fn, holder](NativeGLCanvas& self, kui::NativeGLEvent event, kui::u32 width,
                                           kui::u32 height) {
            fn(toHandle<KuiGLCanvas>(&self), toCEvent(event), width, height, holder->data);
        });
        guard.commit();
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_request_frame(KuiGLCanvas* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->requestFrame();
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_set_continuous(KuiGLCanvas* handle, int enabled) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        ctxOf(handle)->setContinuous(enabled != 0);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_begin(KuiGLCanvas* handle, KuiGLCanvasFrame* out) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    if (out && out->struct_size != sizeof(KuiGLCanvasFrame)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        kui::NativeGLFrame frame;
        // Nested, inside the draw callback, while KUI paints, or the context is lost.
        if (!ctxOf(handle)->beginFrame(&frame)) return KUI_ERR_NOT_SUPPORTED;
        if (out) fillFrame(frame, out);
        return KUI_OK;
    KUI_C_END
}

KuiStatus kui_glcanvas_end(KuiGLCanvas* handle) {
    if (!handle) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        return ctxOf(handle)->endFrame() ? KUI_OK : KUI_ERR_NOT_FOUND;  // NOT_FOUND: no begin to end
    KUI_C_END
}

KuiStatus kui_glcanvas_get_proc_address(KuiGLCanvas* handle, const char* name, void** out) {
    if (!handle || !name || !name[0] || !out) return KUI_ERR_INVALID_ARG;
    *out = nullptr;
    KUI_C_BEGIN
        NativeGLCanvas* ctx = ctxOf(handle);
        if (!ctx->hasContext()) return KUI_ERR_NOT_SUPPORTED;
        *out = ctx->getProcAddress(name);
        return *out ? KUI_OK : KUI_ERR_NOT_FOUND;
    KUI_C_END
}

KuiStatus kui_glcanvas_get_info(KuiGLCanvas* handle, KuiGLCanvasInfo* out) {
    if (!handle || !out || out->struct_size != sizeof(KuiGLCanvasInfo)) return KUI_ERR_INVALID_ARG;
    KUI_C_BEGIN
        kui::NativeGLInfo info;
        if (!ctxOf(handle)->info(&info)) return KUI_ERR_NOT_SUPPORTED;
        std::memset(out, 0, sizeof *out);
        out->struct_size = sizeof *out;
        copyText(info.glVersion, out->gl_version);
        copyText(info.glRenderer, out->gl_renderer);
        copyText(info.glVendor, out->gl_vendor);
        out->max_texture_size = info.maxTextureSize;
        out->max_samples = info.maxSamples;
        out->samples = info.samples;
        return KUI_OK;
    KUI_C_END
}

}  // extern "C"
