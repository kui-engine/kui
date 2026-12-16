/* native/script/05_lua_data (C version). Same page (examples/native/script/05_lua_data/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a Lua table drives a live view: Refresh values uses a seeded generator, Add record grows the table up to eight rows, three sort orders only change the
 * display, and Live runs setInterval every second (clearInterval when unchecked).
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_script_05_lua_data",
    "KUI \xe2\x80\x94 Lua Data",
    800, 600,
    0,
    "native/script/05_lua_data/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
