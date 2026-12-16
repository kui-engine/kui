/* native/script/01_lua_hello (C version). Same page (examples/native/script/01_lua_hello/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * five small recipes (primes, Fibonacci, strings, closures, pcall) are Lua functions; the Count slider is their argument and Run executes the chosen one.
 * The Sandbox list asks type(_G[name]) which standard libraries this embedded Lua has (load, dofile, io, os and debug are removed).
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_script_01_lua_hello",
    "KUI \xe2\x80\x94 Lua Hello",
    800, 600,
    0,
    "native/script/01_lua_hello/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
