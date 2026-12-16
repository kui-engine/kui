/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/11_devtools/main.c; edit that file, not this copy. */
/* KUI Quick Start - DevTools (C version of examples/quickstart/11_devtools/main.cpp).
 *
 * Open a window with the page that ships beside the program (assets/quickstart/11_devtools/page.html), start the
 * built-in DevTools server, print the port and the debugging address and write them into the page, then run the
 * event loop until the window is closed. Give a number of seconds on the command line (for example 1) to quit on its
 * own after that long, so it can run unattended.
 *   DevTools port: KUI_EXAMPLE_DEVTOOLS_PORT when it is set (scripts/verify_example_ports.py connects there to read
 *                  the page), otherwise 0 and the engine picks one (the first free port from 9229). The address carries
 *                  an access token; opening it in a browser debugs this window.
 *   "Ping":        a connected tool (or you) clicks it and the counter goes up: the page is alive, the loop runs.
 *   Theme button:  only flips data-theme on the root element; every colour comes from the shared style.
 * Standard output: "window opened: 800x600", "devtools started on port <port>", "devtools url: <address>",
 * "auto quit after N s" (with a number of seconds), and "event loop returned <code>" before exiting. Exit code 1 when
 * DevTools does not start, 2 when the page is missing. Behaviour and output are the same in the C++, C, Go and Rust
 * versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; the source is pure ASCII so it compiles under any code page. */
#include <kui_c.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The page ships beside the program: <exe dir>/assets/quickstart/11_devtools/page.html. */
static const char* kPage = "assets/quickstart/11_devtools/page.html";

static KuiDocument* g_doc;
static int g_pings;

static void set_text(const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
}

/* Listeners and timers are plain functions; the KuiEvent* is only valid during the call. */
static void on_ping(KuiEvent* event, void* user_data) {
    char text[32];
    (void)event;
    (void)user_data;
    ++g_pings;
    snprintf(text, sizeof text, "%d", g_pings);
    set_text("pings", text);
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

/* Start DevTools on KUI_EXAMPLE_DEVTOOLS_PORT (for tests) or 0 (the engine picks the first free port from 9229),
 * print the port and the address and write them into the page. Returns 0 when it did not start. */
static int start_devtools(KuiWindow* window) {
    const char* port_text;
    int started = 0; /* out_started is required: kui_window_start_devtools does not accept NULL here */
    uint16_t port = 0;
    char url[512];
    char text[64];
    size_t len = 0;
    KuiElement* status = NULL;
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* getenv: reading one variable */
#endif
    port_text = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (kui_window_start_devtools(window, (uint16_t)(port_text && *port_text ? atoi(port_text) : 0), &started) != KUI_OK ||
        !started || kui_window_get_devtools_port(window, &port) != KUI_OK ||
        kui_window_get_devtools_url(window, url, sizeof url, &len) != KUI_OK) {
        return 0;
    }
    printf("devtools started on port %u\n", (unsigned)port);
    printf("devtools url: %s\n", url); /* http://localhost:<port>?token=<access token> */
    snprintf(text, sizeof text, "Running on port %u", (unsigned)port);
    set_text("status", text);
    if (kui_document_get_element_by_id(g_doc, "status", 0, &status) == KUI_OK) {
        kui_element_set_attribute(status, "class", 0, "kx-tag kx-tag-success", 0);
        kui_element_release(status);
    }
    set_text("url", url);
    return 1;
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
    char dir[4096];
    int seconds = argc > 1 ? atoi(argv[1]) : 0;
    int exit_code = 0;

    program_dir(argv[0], dir, sizeof dir);
    if (kui_platform_init() != KUI_OK) return 1;

    memset(&props, 0, sizeof props); /* 0 = library default for every field */
    props.title = "KUI Quick Start \xE2\x80\x94 DevTools"; /* UTF-8; the escape keeps this file ASCII */
    props.width = 800;
    props.height = 600;
    if (kui_window_create(&props, &window) != KUI_OK) return 1;

    kui_window_get_document(window, &g_doc); /* the window owns it; this is a counted reference */
    if (load_page(g_doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        exit_code = 2;
    } else {
        printf("window opened: 800x600\n");
        if (!start_devtools(window)) {
            fprintf(stderr, "FAILED: DevTools did not start\n");
            exit_code = 1;
        } else if (!listen_click("ping", on_ping) || !listen_click("themeBtn", on_theme)) {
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
    }

    kui_document_release(g_doc);
    kui_window_release(window); /* destroys the window; its DevTools server stops with it */
    kui_platform_shutdown();
    return exit_code;
}
