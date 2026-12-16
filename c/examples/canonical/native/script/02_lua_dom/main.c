/* native/script/02_lua_dom (C version). Same page (examples/native/script/02_lua_dom/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * Lua builds a list with createElement + appendChild, and eight buttons are one DOM call each: appendChild, insertBefore, cloneNode(true), moving a node
 * that is already in the document, classList, style:setProperty, removeChild and textContent = "". The readouts query the DOM.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_script_02_lua_dom",
    "KUI \xe2\x80\x94 Lua DOM",
    800, 600,
    0,
    "native/script/02_lua_dom/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
