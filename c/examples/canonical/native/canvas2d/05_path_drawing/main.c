/* native/canvas2d/05_path_drawing (C version). Same page (examples/native/canvas2d/05_path_drawing/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * six shapes built from open paths (moveTo / lineTo, arc, arcTo, quadraticCurveTo, bezierCurveTo), then filled and stroked: the Close switch decides
 * whether closePath() runs, the fill rule (nonzero / evenodd) shows on the self-intersecting star, plus line width, dash and lineJoin. Clicking the board
 * hit-tests the point with isPointInPath / isPointInStroke.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_canvas2d_05_path_drawing",
    "KUI \xe2\x80\x94 Canvas 2D Path Drawing",
    800, 600,
    0,
    "native/canvas2d/05_path_drawing/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
