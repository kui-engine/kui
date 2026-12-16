/* native/extension/13_kui_editor_m3_demo (C version). Same page (examples/native/extension/13_kui_editor_m3_demo/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * git markers, inline blame, sticky scroll, bracket colors, indent guides, the breadcrumb and snippets. The git diff and blame records come from the host (here
 * hand-written sample data), everything else is computed by the editor; while a snippet is active the page reserves Tab with captureKeys to walk its tab stops.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_13_kui_editor_m3_demo",
    "KUI \xe2\x80\x94 Git, Blame and Snippets",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/13_kui_editor_m3_demo/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
