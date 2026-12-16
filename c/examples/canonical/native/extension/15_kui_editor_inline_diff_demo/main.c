/* native/extension/15_kui_editor_inline_diff_demo (C version). Same page (examples/native/extension/15_kui_editor_inline_diff_demo/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * reviewing proposed edits inside the editor: old lines get a red line decoration, the new lines are a green view zone, and an Accept / Reject line widget is
 * pinned to each hunk (consumeLineWidgetClick). Accepting really replaces the lines and moves the later hunks; rejecting only removes the preview.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_15_kui_editor_inline_diff_demo",
    "KUI \xe2\x80\x94 Inline Diff Review",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/15_kui_editor_inline_diff_demo/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
