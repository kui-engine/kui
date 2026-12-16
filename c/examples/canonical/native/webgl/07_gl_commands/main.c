/* native/webgl/07_gl_commands (C version). Same page (examples/native/webgl/07_gl_commands/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * three translucent squares over a two-tone backdrop; the controls are GL commands: blendFunc (alpha, additive, multiply, off), scissor with the scissor
 * test (box, left half, strip) and colorMask. The list of commands issued this frame is shown, and clicking the canvas reads the pixel back with readPixels.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_07_gl_commands",
    "KUI \xe2\x80\x94 WebGL Command Lab",
    800, 600,
    0,
    "native/webgl/07_gl_commands/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
