/* native/webgl/05_framebuffer (C version). Same page (examples/native/webgl/05_framebuffer/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * render to texture: pass 1 draws a colour field into a texture attached to an offscreen framebuffer (4 / 16 / 64 / 256 pixels square), pass 2 samples that
 * texture onto a sheared quad with an optional vignette, and a small window shows the texture itself. checkFramebufferStatus is reported on the page; the
 * target texture sits on texture unit 5 because the filter parameters of unit 0 are ignored by the engine today.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_05_framebuffer",
    "KUI \xe2\x80\x94 WebGL Framebuffer",
    800, 600,
    0,
    "native/webgl/05_framebuffer/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
