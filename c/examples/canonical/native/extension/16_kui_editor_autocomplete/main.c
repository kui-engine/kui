/* native/extension/16_kui_editor_autocomplete (C version). Same page (examples/native/extension/16_kui_editor_autocomplete/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * host-driven autocomplete with ghost text: after every input event the host takes the word before the caret, looks it up in its own word list and hands the
 * rest of the first candidate to the editor (setGhostText). Tab accepts, Esc dismisses, Accept word takes one word (acceptGhostWord); the editor's input /
 * ghostaccept / ghostdismiss events are logged.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_16_kui_editor_autocomplete",
    "KUI \xe2\x80\x94 Autocomplete",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/16_kui_editor_autocomplete/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
