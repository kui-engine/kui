/* native/canvas2d/04_animation (C version). Same page (examples/native/canvas2d/04_animation/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a requestAnimationFrame loop redraws two orbits around a gradient sun. The picture depends only on the frame number, so Pause, Step (by the speed),
 * Reset and a fading trail are exact; frame time and frame rate are measured from the rAF timestamps while playing.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_canvas2d_04_animation",
    "KUI \xe2\x80\x94 Canvas 2D Animation",
    800, 600,
    0,
    "native/canvas2d/04_animation/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
