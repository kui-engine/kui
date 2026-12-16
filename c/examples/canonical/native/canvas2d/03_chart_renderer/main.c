/* native/canvas2d/03_chart_renderer (C version). Same page (examples/native/canvas2d/03_chart_renderer/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a five-category data table drawn as a bar, line or pie chart with plain 2D calls. The three charts share one hit-test: hovering lights a mark up and
 * reads it out, clicking selects it. The DOM legend, total / average / peak, a seeded Shuffle and the two toggles (value labels, grid) follow the data.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_canvas2d_03_chart_renderer",
    "KUI \xe2\x80\x94 Canvas 2D Chart Renderer",
    800, 600,
    0,
    "native/canvas2d/03_chart_renderer/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
