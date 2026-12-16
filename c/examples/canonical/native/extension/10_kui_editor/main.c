/* native/extension/10_kui_editor (C version). Same page (examples/native/extension/10_kui_editor/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * <kui-editor> is the custom element kui_ext_editor provides: a complete code editor in one tag. Seven languages (setValue + setLanguage), three themes (setTheme),
 * the font size (setFontSize) and the syntax tree tree-sitter parsed (getAstSummary) are all methods the page's Lua calls; the status bar reads the line count,
 * version, caret and selection back from the editor.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_10_kui_editor",
    "KUI \xe2\x80\x94 KUI Editor",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/10_kui_editor/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
