/* native/webgl/01_triangle (C version). Same page (examples/native/webgl/01_triangle/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * one coloured triangle drawn with a vertex and a fragment shader. The rotation angle and the canvas aspect ratio are uniforms, the colours are vertex
 * attributes (position + colour interleaved in one buffer) that the GPU interpolates. Three colour sets re-upload the buffer, and the primitive can be
 * TRIANGLES, LINE_LOOP or POINTS. The angle depends only on the page state (degrees), so Pause, Step, Reset and the angle slider are exact.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_01_triangle",
    "KUI \xe2\x80\x94 WebGL Triangle",
    800, 600,
    0,
    "native/webgl/01_triangle/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
