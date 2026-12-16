/* native/html/24_web_fonts (C version). Same page (examples/native/html/24_web_fonts/page.html, shared by every language)
 * and the same behaviour as the C++ master (main.cpp next to that page): the page's own Lua script does everything. It
 * hooks the document's "loadingdone" event first, reads document.fonts.check / load / ready, and its two buttons add and
 * remove a <style> with a new @font-face (LiveFace) at run time: the font set changes, the engine registers the fonts
 * again, "loadingdone" fires once more and the check results and the specimen widths follow.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the
 * document and runs the page's scripts for every example, and starts the DevTools test switch
 * (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_html_24_web_fonts",
    "KUI \xe2\x80\x94 Web Fonts",
    800, 600,
    0,
    "native/html/24_web_fonts/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
