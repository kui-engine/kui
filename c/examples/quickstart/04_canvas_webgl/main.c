/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/04_canvas_webgl/main.c; edit that file, not this copy. */
/* KUI Quick Start - Canvas & WebGL (C version of examples/quickstart/04_canvas_webgl/main.cpp).
 *
 * Open a window with the page that ships beside the program (assets/quickstart/04_canvas_webgl/page.html), bind a
 * Lua script engine to its document and let Lua take a 2d and a webgl context from the page's two canvases and draw
 * once on each: the 2d one fills a rectangle, the webgl one clears the whole canvas to one colour.
 *   "Change colors": the host calls the script's paint function again with the next set of colours.
 *   Theme button:    only flips data-theme on the root element.
 * Canvases need a render backend (the WebGL context lives on the window's GL device): a document created on its own
 * has none and getContext('webgl') returns nil there, so this example opens a window.
 * Standard output: "Canvas 2D context: yes", "WebGL context: yes", "auto quit after N s" (with a number of seconds)
 * and "event loop returned <code>" before exiting. Exit code 1 when a context is missing, 2 when the page is missing.
 * Behaviour and output are the same in the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; the source is pure ASCII so it compiles under any code page. */
#include <kui_c.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The page ships beside the program: <exe dir>/assets/quickstart/04_canvas_webgl/page.html. */
static const char* kPage = "assets/quickstart/04_canvas_webgl/page.html";

/* The script defines paint(fill, r, g, b): the 2d context is cleared and gets a filled rectangle, the webgl one is
 * cleared to (r, g, b) between beginFrame / endFrame (endFrame hands the frame to the canvas). It writes whether each
 * context exists into the page and paints once with the first set of colours; later the host just calls paint. */
static const char* kScript =
    "local canvas2d = document:getElementById('canvas2d')\n"
    "local ctx = canvas2d:getContext('2d')\n"
    "local gl = document:getElementById('webgl'):getContext('webgl')\n"
    "function paint(fill, r, g, b)\n"
    "  if ctx then\n"
    "    ctx:clearRect(0, 0, 240, 140)\n"
    "    ctx.fillStyle = fill\n"
    "    ctx:fillRect(20, 20, 200, 100)\n"
    "  end\n"
    "  if gl then\n"
    "    gl:beginFrame()\n"
    "    gl:clearColor(r, g, b, 1.0)\n"
    "    gl:clear(gl.COLOR_BUFFER_BIT)\n"
    "    gl:endFrame()\n"
    "  end\n"
    "end\n"
    "document:getElementById('ctx2d').textContent = ctx and 'yes' or 'no'\n"
    "document:getElementById('ctxgl').textContent = gl and 'yes' or 'no'\n"
    "paint('#2563eb', 0.0625, 0.75, 0.5)";

/* The two sets of colours "Change colors" alternates between: the 2d fill and the webgl clear colour (0..1). */
static const char* kSecondColors = "paint('#f59e0b', 0.5, 0.25, 0.875)";
static const char* kFirstColors = "paint('#2563eb', 0.0625, 0.75, 0.5)";

static KuiDocument* g_doc;
static KuiScriptEngine* g_engine;
static int g_round;

static void set_text(const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
}

static void get_text(const char* id, char* out, size_t capacity) {
    KuiElement* element = NULL;
    size_t len = 0;
    out[0] = '\0';
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        if (kui_element_get_text_content(element, out, capacity, &len) != KUI_OK) out[0] = '\0';
        kui_element_release(element);
    }
}

/* Listeners and timers are plain functions; the KuiEvent* is only valid during the call. */
static void on_colors(KuiEvent* event, void* user_data) {
    char error[256];
    size_t error_len = 0;
    int success = 0;
    (void)event;
    (void)user_data;
    g_round = 1 - g_round;
    kui_script_engine_eval(g_engine, g_round == 1 ? kSecondColors : kFirstColors, 0, "04_canvas_webgl", 0, &success,
                           error, sizeof error, &error_len);
    set_text("round", g_round == 1 ? "Colors: second set" : "Colors: first set");
}

/* Light / dark themes differ only in data-theme on the root element. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char theme[16] = "";
    size_t len = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK) return;
    if (kui_element_get_attribute(root, "data-theme", 0, theme, sizeof theme, &len) != KUI_OK) theme[0] = '\0';
    dark = strcmp(theme, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    set_text("themeBtn", dark ? "Dark theme" : "Light theme");
}

static void on_quit(void* user_data) {
    (void)user_data;
    kui_platform_quit(0);
}

/* Load the page: beside the program first (dir comes from argv[0]); when argv[0] was a relative path and the working
 * directory is no longer the one the program was started from, try the current directory too. KUI_ERR_IO: the file
 * cannot be opened (the document is left as it was). */
static KuiStatus load_page(KuiDocument* doc, const char* dir) {
    char page[4096 + 64];
    KuiStatus status;
    snprintf(page, sizeof page, "%s%s", dir, kPage);
    status = kui_document_load_html_file(doc, page, 0);
    if (status == KUI_ERR_IO && dir[0] != '\0') status = kui_document_load_html_file(doc, kPage, 0);
    return status;
}

static int listen_click(const char* id, KuiEventListenerFn fn) {
    KuiElement* element = NULL;
    KuiStatus status = kui_document_get_element_by_id(g_doc, id, 0, &element);
    if (status == KUI_OK) {
        status = kui_element_add_event_listener(element, "click", 0, fn, NULL, NULL);
        kui_element_release(element);
    }
    if (status != KUI_OK) fprintf(stderr, "FAILED: listen #%s -> %s\n", id, kui_status_message(status));
    return status == KUI_OK;
}

/* Create the engine, bind it to the document and run the script; prints whether both contexts exist.
 * Returns 0 when both do, 1 otherwise. */
static int draw(void) {
    char error[512];
    size_t error_len = 0;
    char has2d[16];
    char has_gl[16];
    int success = 0;
    KuiStatus status = kui_script_engine_create(&g_engine); /* KUI_ERR_NOT_SUPPORTED: built without Lua */
    if (status == KUI_OK) status = kui_script_engine_bind_document(g_engine, g_doc); /* `document` in the script */
    if (status == KUI_OK) {
        status = kui_script_engine_eval(g_engine, kScript, 0, "04_canvas_webgl", 0, &success, error, sizeof error, &error_len);
    }
    if (status != KUI_OK) {
        fprintf(stderr, "FAILED: script engine -> %s\n", kui_status_message(status));
        return 1;
    }
    if (!success) {
        fprintf(stderr, "FAILED: Lua error: %s\n", error);
        return 1;
    }
    get_text("ctx2d", has2d, sizeof has2d);
    get_text("ctxgl", has_gl, sizeof has_gl);
    printf("Canvas 2D context: %s\n", has2d);
    printf("WebGL context: %s\n", has_gl);
    return strcmp(has2d, "yes") == 0 && strcmp(has_gl, "yes") == 0 ? 0 : 1;
}

/* Directory of the running program, taken from argv[0] (the path it was started with). */
static void program_dir(const char* argv0, char* out, size_t capacity) {
    const char* slash = strrchr(argv0, '/');
    const char* backslash = strrchr(argv0, '\\');
    size_t n;
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    n = slash ? (size_t)(slash - argv0 + 1) : 0;
    if (n >= capacity) n = 0;
    memcpy(out, argv0, n);
    out[n] = '\0';
}

int main(int argc, char** argv) {
    KuiWindowProps props;
    KuiWindow* window = NULL;
    const char* port;
    char dir[4096];
    int seconds = argc > 1 ? atoi(argv[1]) : 0;
    int exit_code = 0;

    program_dir(argv[0], dir, sizeof dir);
    if (kui_platform_init() != KUI_OK) return 1;

    memset(&props, 0, sizeof props); /* 0 = library default for every field */
    props.title = "KUI Quick Start \xE2\x80\x94 Canvas & WebGL"; /* UTF-8; the escape keeps this file ASCII */
    props.width = 800;
    props.height = 600;
    if (kui_window_create(&props, &window) != KUI_OK) return 1;
    /* Test switch: with KUI_EXAMPLE_DEVTOOLS_PORT=<port> set (scripts/verify_example_ports.py sets it), serve DevTools
     * on that port so an automated case can click buttons and read the DOM and pixels back. Unset: nothing happens. */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* getenv: reading one variable */
#endif
    port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (port && *port) {
        int started = 0; /* out_started is required */
        kui_window_start_devtools(window, (uint16_t)atoi(port), &started);
    }

    kui_window_get_document(window, &g_doc); /* the window owns it; this is a counted reference */
    if (load_page(g_doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        exit_code = 2;
    } else if (draw() != 0 || !listen_click("colorBtn", on_colors) || !listen_click("themeBtn", on_theme)) {
        exit_code = 1;
    } else {
        if (seconds > 0) {
            printf("auto quit after %d s\n", seconds);
            kui_platform_set_timeout(on_quit, NULL, (uint32_t)seconds * 1000u, NULL);
        }
        fflush(stdout);
        kui_platform_run(&exit_code); /* blocks until quit or the window is closed */
        printf("event loop returned %d\n", exit_code);
    }

    if (g_engine) kui_script_engine_release(g_engine); /* the engine first, then the window, then the platform */
    kui_document_release(g_doc);
    kui_window_release(window); /* destroys the window */
    kui_platform_shutdown();
    return exit_code;
}
