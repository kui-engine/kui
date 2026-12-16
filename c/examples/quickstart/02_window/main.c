/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/02_window/main.c; edit that file, not this copy. */
/* KUI Quick Start - Window (C version of examples/quickstart/02_window/main.cpp).
 *
 * Open a window with the page that ships beside the program (assets/quickstart/02_window/page.html), change the
 * DOM from click handlers, drive the UI from a timer, switch the light / dark theme, and run the event loop until
 * the window is closed. Give a number of seconds on the command line (for example 1) to quit on its own after that
 * long, so it can run unattended.
 *   "Click me":    adds one to the counter; the status line says how many clicks so far.
 *   "Start timer": an interval timer steps every 250 ms and stops itself after 3 steps (click again to restart).
 *   Theme button:  only flips data-theme on the root element; every colour comes from the shared style.
 * Standard output: "window opened: 800x600", "auto quit after N s" (with a number of seconds), and
 * "event loop returned <code>" before exiting. A missing page exits with 2. Behaviour and output are the same in the
 * C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; the source is pure ASCII so it compiles under any code page. */
#include <kui_c.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TIMER_STEPS 3
#define TIMER_INTERVAL_MS 250

/* The page ships beside the program: <exe dir>/assets/quickstart/02_window/page.html. */
static const char* kPage = "assets/quickstart/02_window/page.html";

static KuiDocument* g_doc;
static int g_clicks;
static int g_ticks;
static KuiTimerId g_timer;

static void set_text(const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
}

/* Listeners and timers are plain functions; the KuiEvent* is only valid during the call. */
static void on_click(KuiEvent* event, void* user_data) {
    char text[64];
    (void)event;
    (void)user_data;
    ++g_clicks;
    snprintf(text, sizeof text, "%d", g_clicks);
    set_text("count", text);
    snprintf(text, sizeof text, g_clicks == 1 ? "Clicked %d time" : "Clicked %d times", g_clicks);
    set_text("status", text);
}

static void on_tick(void* user_data) {
    char text[64];
    (void)user_data;
    ++g_ticks;
    if (g_ticks < TIMER_STEPS) {
        snprintf(text, sizeof text, "Timer ticks: %d", g_ticks);
        set_text("ticks", text);
        return;
    }
    kui_platform_clear_timer(g_timer); /* stopping an interval from its own callback is fine */
    g_timer = 0;
    snprintf(text, sizeof text, "Timer ticks: %d (stopped)", g_ticks);
    set_text("ticks", text);
}

static void on_timer_button(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_timer != 0) kui_platform_clear_timer(g_timer);
    g_ticks = 0;
    set_text("ticks", "Timer ticks: 0");
    kui_platform_set_interval(on_tick, NULL, TIMER_INTERVAL_MS, &g_timer);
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
    props.title = "KUI Quick Start \xE2\x80\x94 Window"; /* UTF-8; the escape keeps this file ASCII */
    props.width = 800;
    props.height = 600;
    if (kui_window_create(&props, &window) != KUI_OK) return 1;
    /* Test switch: with KUI_EXAMPLE_DEVTOOLS_PORT=<port> set (scripts/verify_example_ports.py sets it), serve DevTools
     * on that port so an automated case can click buttons and read the DOM back. Unset: nothing happens. */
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
    } else if (!listen_click("clickBtn", on_click) || !listen_click("timerBtn", on_timer_button) || !listen_click("themeBtn", on_theme)) {
        exit_code = 1;
    } else {
        printf("window opened: 800x600\n");
        if (seconds > 0) {
            printf("auto quit after %d s\n", seconds);
            kui_platform_set_timeout(on_quit, NULL, (uint32_t)seconds * 1000u, NULL);
        }
        fflush(stdout);
        kui_platform_run(&exit_code); /* blocks until quit or the window is closed */
        printf("event loop returned %d\n", exit_code);
    }

    kui_document_release(g_doc);
    kui_window_release(window); /* destroys the window */
    kui_platform_shutdown();
    return exit_code;
}
