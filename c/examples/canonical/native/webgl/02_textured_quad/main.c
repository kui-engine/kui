/* native/webgl/02_textured_quad (C version). Same page (examples/native/webgl/02_textured_quad/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * an 8 x 8 RGBA texture (a Lua table) uploaded with texImage2DPixels and sampled on a rotating quad. Pattern (checker, gradient, stripes), filter
 * (NEAREST / LINEAR), wrap mode (CLAMP_TO_EDGE / REPEAT / MIRRORED_REPEAT) and tiling are controls; the texture sits on texture unit 5 because the filter and
 * wrap parameters of unit 0 are ignored by the engine today.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_02_textured_quad",
    "KUI \xe2\x80\x94 WebGL Textured Quad",
    800, 600,
    0,
    "native/webgl/02_textured_quad/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
