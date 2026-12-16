/* apps/evergreen_ui (C version). Same page (examples/apps/evergreen_ui/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the Evergreen design system rebuilt with HTML + CSS + Lua on KUI. The design tokens and
 * component styles are the page sidecars framework/css/ (deployed next to the page); every component behaviour is the page's own Lua:
 * switches, tabs, dialogs, tag input, segmented control, side sheet, real pagination over 120 rows, tooltips on hover / focus.
 * Evergreen has a light theme only, so the page stays on data-theme="light" and the shell does not switch themes.
 *
 * There is no host code to write: the shared runner creates the script engine, binds it to the document and runs the page's scripts
 * for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "kui_evergreen_ui",
    "KUI \xe2\x80\x94 Evergreen UI Showcase",
    800, 600,
    0,
    "apps/evergreen_ui/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
