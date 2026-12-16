/* native/script/04_lua_animation (C version). Same page (examples/native/script/04_lua_animation/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a requestAnimationFrame loop in Lua moves one box by an animation time t (x, y and rotation are formulas of t). Pause stops requesting frames,
 * Step advances t by 100 ms x speed, Reset goes back to t = 0; the rAF timestamp is shown separately.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_script_04_lua_animation",
    "KUI \xe2\x80\x94 Lua Animation",
    800, 600,
    0,
    "native/script/04_lua_animation/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
