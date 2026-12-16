/* native/extension/17_kui_editor_minimap_scroll (C version). Same page (examples/native/extension/17_kui_editor_minimap_scroll/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * the four scrollbar forms (minimap / classic / both / none), the minimap and bar widths and scrolling by line number (scrollToLine with top / center / bottom).
 * The readouts are the editor's real first visible line and scroll offset; wheel, bar and minimap scrolling change them too.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_17_kui_editor_minimap_scroll",
    "KUI \xe2\x80\x94 Minimap and Scrolling",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/17_kui_editor_minimap_scroll/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
