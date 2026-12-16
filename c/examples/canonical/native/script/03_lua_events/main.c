/* native/script/03_lua_events (C version). Same page (examples/native/script/03_lua_events/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * Lua listeners for real input: mousemove / mousedown / dblclick / wheel on a pad, a click listener that can be removed with removeEventListener and added
 * back, keydown on a text field, and a three-level bubbling demo with a capture listener and stopPropagation.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_script_03_lua_events",
    "KUI \xe2\x80\x94 Lua Events",
    800, 600,
    0,
    "native/script/03_lua_events/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
