/* native/extension/14_kui_editor_large_file_demo (C version). Same page (examples/native/extension/14_kui_editor_large_file_demo/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a large buffer generated at run time (no big file in the repository): setValue, a search (findSet) and many findNext calls are timed with performance.now(),
 * and the line count, byte count, match count and buffer content version are read back from the editor. The editor's find cache is rebuilt only when that version changes.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_14_kui_editor_large_file_demo",
    "KUI \xe2\x80\x94 Large Files",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/14_kui_editor_large_file_demo/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
