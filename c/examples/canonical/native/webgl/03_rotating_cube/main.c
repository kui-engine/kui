/* native/webgl/03_rotating_cube (C version). Same page (examples/native/webgl/03_rotating_cube/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a flat-coloured cube from one index buffer (24 vertices, 36 indices) and a perspective x view x model matrix uniform, drawn by one drawElements call.
 * Yaw and pitch sliders, Pause / Step / Reset, and switches for DEPTH_TEST and CULL_FACE: with both off the later face wins at every pixel and the back
 * faces show through.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_03_rotating_cube",
    "KUI \xe2\x80\x94 WebGL Rotating Cube",
    800, 600,
    0,
    "native/webgl/03_rotating_cube/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
