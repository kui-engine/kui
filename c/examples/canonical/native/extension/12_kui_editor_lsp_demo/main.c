/* native/extension/12_kui_editor_lsp_demo (C version). Same page (examples/native/extension/12_kui_editor_lsp_demo/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * the editor's language-server client. Diagnostics reach the editor as a publishDiagnostics notification and become squiggles, gutter marks and a Problems list
 * (lspDiagnosticsJson / lspDiagnosticCountsJson). No server process is needed: a small checker in the page stands in for the server and publishes the same
 * notification (lspInjectPublishDiagnosticsJson), and editing re-publishes. A real server path can be started (lspStart); a bad path is reported, not hidden.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example; the extension flag (KUI_C_EXAMPLE_EXTENSIONS) makes it install the extensions from the executable's directory
 * (kui_ext_editor) before the page loads, so <kui-editor> is already the editor; it also starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT).
 * This file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_extension_12_kui_editor_lsp_demo",
    "KUI \xe2\x80\x94 Language Server",
    1100, 720,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/12_kui_editor_lsp_demo/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
