/* native/webgl/06_shader_uniform (C version). Same page (examples/native/webgl/06_shader_uniform/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the page's own Lua script does everything:
 * a 40 x 40 wave surface displaced and coloured in the vertex shader. Time, amplitude and frequency are float uniforms, the two colours are vec3
 * uniforms and the camera is a mat4 uniform (tilt, perspective or orthographic); a second index buffer draws the grid as lines.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the page's
 * scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "native_webgl_06_shader_uniform",
    "KUI \xe2\x80\x94 WebGL Shader Uniforms",
    800, 600,
    0,
    "native/webgl/06_shader_uniform/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
