/* native/canvas2d/01_basic_drawing (C version). Same page (examples/native/canvas2d/01_basic_drawing/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a 448 x 336 sketch pad: six pens (fillRect, strokeRect, arc + fill, moveTo + lineTo + stroke, fillText, clearRect), five colors, a size slider,
 * solid or linear-gradient fills and a drop shadow. Every stroke is recorded as an operation and the pad is repainted from the list, so Undo just
 * replays one operation less. Mouse offsetX / offsetY are canvas coordinates.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_canvas2d_01_basic_drawing",
    "KUI \xe2\x80\x94 Canvas 2D Basic Drawing",
    800, 600,
    0,
    "native/canvas2d/01_basic_drawing/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
