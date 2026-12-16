/* native/webgl/04_instanced_draw (C version). Same page (examples/native/webgl/04_instanced_draw/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * one triangle drawn as a columns x rows grid with a single drawArraysInstanced call: the offset and colour attributes advance once per instance
 * (vertexAttribDivisor). "One call per instance" draws the same picture with one drawArrays per instance (constants through vertexAttrib2f / 3f), and the
 * draw-call counter from gl:perfCounters() goes from 1 to the instance count. The wave animation depends only on the frame number.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_04_instanced_draw",
    "KUI \xe2\x80\x94 WebGL Instanced Drawing",
    800, 600,
    0,
    "native/webgl/04_instanced_draw/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
