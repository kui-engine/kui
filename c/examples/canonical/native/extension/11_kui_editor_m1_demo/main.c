/* native/extension/11_kui_editor_m1_demo (C version). Same page (examples/native/extension/11_kui_editor_m1_demo/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * multi-cursor editing (select the next / every match, add a cursor above / below), the editor's find / replace widget, folding, the minimap and line operations.
 * The toolbar buttons call the editor's Lua methods and the keyboard shortcuts in the side card are handled by the editor itself; the status bar reads the real
 * cursor, match and folded counts.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_11_kui_editor_m1_demo",
    "KUI \xe2\x80\x94 Multi-Cursor and Find",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/11_kui_editor_m1_demo/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
