/* native/canvas2d/02_image_painting (C version). Same page (examples/native/canvas2d/02_image_painting/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * badge.png (next to the page, shipped with it) is painted into a canvas four ways: three drawImage forms (natural size, scaled with smoothing and
 * globalAlpha, one cropped quadrant), pattern brushes (repeat, repeat-x, repeat-y, no-repeat) and per-pixel filters through getImageData / putImageData.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_canvas2d_02_image_painting",
    "KUI \xe2\x80\x94 Canvas 2D Image Painting",
    800, 600,
    0,
    "native/canvas2d/02_image_painting/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
