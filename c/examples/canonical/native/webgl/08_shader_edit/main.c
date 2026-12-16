/* native/webgl/08_shader_edit (C version). Same page (examples/native/webgl/08_shader_edit/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * edit a fragment shader and compile it: success swaps the program in (revision + 1), a compile or link error shows the driver's log and the last good
 * program keeps drawing. Presets (rings, plasma, checker, gradient, solid colour); uTime is the frame number / 60.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_08_shader_edit",
    "KUI \xe2\x80\x94 WebGL Shader Editor",
    800, 600,
    0,
    "native/webgl/08_shader_edit/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
