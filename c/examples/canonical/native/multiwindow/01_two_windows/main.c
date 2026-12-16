/* native/multiwindow/01_two_windows (C version). Same page (examples/native/multiwindow/01_two_windows/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): two independent windows in one
 * process, each with its own document, styles and state. The page is one page.html, loaded into each window and told which
 * window it is by data-role (primary / secondary) on the root element. Each window has its own counter and its own theme;
 * the page reads this window's title / size / position / focus back (read again when the window's own resize / move / focus /
 * blur events arrive). "Windows open" is a fact about both windows: when either one closes (the close button calls
 * kui_window_request_close, the system's close request takes the same road) the other window's number changes at once, and
 * "Focus the other window" calls kui_window_focus on the other window. The process ends with the last window.
 * DevTools test switch: window N (creation order) listens on KUI_EXAMPLE_DEVTOOLS_PORT + N - 1.
 *
 * The runner creates the second window (MULTIWINDOW flag) with a placeholder page; this file gives it the same title, size,
 * position and page as the C++ master, and a script engine when the test switch is set. The windows, the first page and the
 * DevTools test switch come from the shared runtime (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_PANE_COUNT 2
#define KX_TEXT_CAP 64
#define KX_TIMES "\xC3\x97"   /* U+00D7 */
#define KX_EMDASH "\xE2\x80\x94" /* U+2014 */

/* One window and what the example keeps about it. */
typedef struct Pane {
    KuiWindow* window;
    KuiDocument* doc;
    const char* role;
    int count; /* this window's own counter */
    int open;  /* the window has not been closed yet */
} Pane;

static Pane g_panes[KX_PANE_COUNT];
static KuiScriptEngine* g_second_script; /* only with KUI_EXAMPLE_DEVTOOLS_PORT; lives until the process ends */

static Pane* pane_of(void* user_data) {
    return &g_panes[(int)(intptr_t)user_data];
}

static void set_text(Pane* pane, const char* id, const char* text) {
    kuex_set_text(pane->doc, id, text);
}

static void set_attr(Pane* pane, const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(pane->doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(Pane* pane, const char* id, const char* name) {
    KuiElement* element = kuex_by_id(pane->doc, id);
    if (!element) return;
    (void)kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

/* The window's title as a malloc'd string (free() it); NULL only when memory runs out. */
static char* window_title(KuiWindow* window) {
    size_t length = 0;
    char* text;
    (void)kui_window_get_title(window, NULL, 0, &length);
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    text[0] = '\0';
    if (kui_window_get_title(window, text, length + 1, &length) != KUI_OK) text[0] = '\0';
    return text;
}

/* This window's own title / size / position / focus (read again on resize, move, focus and blur). */
static void read_window(Pane* pane) {
    char text[KX_TEXT_CAP];
    char* title;
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    int focused = 0;
    if (!pane->open) return;
    title = window_title(pane->window);
    set_text(pane, "titleText", title ? title : "");
    free(title);
    (void)kui_window_get_size(pane->window, &width, &height);
    snprintf(text, sizeof text, "%d " KX_TIMES " %d", width, height);
    set_text(pane, "sizeText", text);
    (void)kui_window_get_position(pane->window, &x, &y);
    snprintf(text, sizeof text, "%d, %d", x, y);
    set_text(pane, "posText", text);
    (void)kui_window_has_focus(pane->window, &focused);
    set_text(pane, "focusText", focused ? "Active" : "Inactive");
}

/* A fact about both windows: how many are still open; once the other window has closed, "Focus the other window" is greyed out. */
static void refresh_open(void) {
    char text[KX_TEXT_CAP];
    int open = 0;
    int i;
    for (i = 0; i < KX_PANE_COUNT; ++i) open += g_panes[i].open ? 1 : 0;
    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        const Pane* other = &g_panes[1 - i];
        if (!pane->open) continue;
        snprintf(text, sizeof text, "%d", open);
        set_text(pane, "openCount", text);
        if (other->open) remove_attr(pane, "focusOther", "disabled");
        else set_attr(pane, "focusOther", "disabled", "");
        if (!other->open) set_text(pane, "hint", "The other window was closed. This one keeps running on its own.");
    }
}

static void on_window_changed(KuiEvent* event, void* user_data) {
    (void)event;
    read_window(pane_of(user_data));
}

/* The window closes (the close button, the system's close request: both come through the close event; nobody vetoes it
 * here): remember it, and the other window's number follows. */
static void on_close_event(KuiEvent* event, void* user_data) {
    (void)event;
    pane_of(user_data)->open = 0;
    refresh_open();
}

static void on_inc(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    char text[KX_TEXT_CAP];
    (void)event;
    pane->count += 1;
    snprintf(text, sizeof text, "%d", pane->count);
    set_text(pane, "count", text);
}

static void on_zero(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    (void)event;
    pane->count = 0;
    set_text(pane, "count", "0");
}

static void on_focus_other(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    Pane* other = &g_panes[1 - (int)(intptr_t)user_data];
    (void)event;
    if (!other->open) return;
    (void)kui_window_focus(other->window);
    set_text(pane, "hint", "Asked the other window to take the focus.");
}

/* The close request: the "close" event listener runs, nobody vetoes it, the window closes. */
static void on_close_button(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)kui_window_request_close(pane_of(user_data)->window, &closed);
}

/* Each window's theme only changes data-theme on its own document's root; the other window is not touched. */
static void on_theme(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    if (kui_document_root(pane->doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        set_text(pane, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

/* data-role on the root tells the shared page which window it is in. */
static int set_role(Pane* pane) {
    KuiElement* root = NULL;
    if (kui_document_root(pane->doc, &root) != KUI_OK || !root) return 1;
    (void)kui_element_set_attribute(root, "data-role", 0, pane->role, 0);
    kui_element_release(root);
    return 0;
}

static int ready(const KuiCExampleHost* host) {
    static const char* const k_roles[KX_PANE_COUNT] = {"primary", "secondary"};
    static const char* const k_who[KX_PANE_COUNT] = {"Primary Window", "Secondary Window"};
    static const char* const k_slot[KX_PANE_COUNT] = {"Window 1 of 2", "Window 2 of 2"};
    static const char* const k_changed_events[] = {"resize", "move", "focus", "blur"};
    KuiCMonitorInfo monitor;
    char page[4096];
    const char* env_port;
    int top;
    int left;
    int i;
    size_t k;
    if (!host->second_window || !host->second_document) return 1;

    /* The first window sits 60 px inside the work area's top left corner, the second one 24 px to the right of it. */
    memset(&monitor, 0, sizeof monitor);
    if (kui_platform_get_primary_monitor(&monitor) != KUI_OK) return 1;
    top = (int)monitor.work_y + 60;
    left = (int)monitor.work_x + 60;
    (void)kui_window_set_position(host->window, left, top);

    /* The runner's second window: title, size, position, then the same page as the first window. */
    (void)kui_window_set_title(host->second_window, "KUI " KX_EMDASH " Secondary", 0);
    (void)kui_window_resize(host->second_window, 480, 480);
    (void)kui_window_set_position(host->second_window, left + 560 + 24, top);
    if (!kui_c_example_find_asset("native/multiwindow/01_two_windows/page.html", page, sizeof page)) return 1;
    if (kui_document_load_html_file(host->second_document, page, 0) != KUI_OK) return 1;

    g_panes[0].window = host->window;
    g_panes[0].doc = host->document;
    g_panes[1].window = host->second_window;
    g_panes[1].doc = host->second_document;
    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        pane->role = k_roles[i];
        pane->count = 0;
        pane->open = 1;
        if (set_role(pane)) return 1;
        set_text(pane, "who", k_who[i]);
        set_text(pane, "slot", k_slot[i]);
    }

    /* Test switch: the runner already started DevTools on the second window; the verifier reads it with Lua. */
    env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
    if (env_port && *env_port) {
        if (kui_script_engine_create(&g_second_script) != KUI_OK) return 1;
        if (kui_script_engine_bind_document(g_second_script, host->second_document) != KUI_OK) return 1;
        if (kui_window_set_script_engine(host->second_window, g_second_script) != KUI_OK) return 1;
    }

    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        void* tag = (void*)(intptr_t)i;
        read_window(pane);
        for (k = 0; k < sizeof k_changed_events / sizeof k_changed_events[0]; ++k) {
            if (kui_window_add_event_listener(pane->window, k_changed_events[k], 0, on_window_changed, tag, 0, NULL) !=
                KUI_OK) {
                return 1;
            }
        }
        if (kui_window_add_event_listener(pane->window, "close", 0, on_close_event, tag, 0, NULL) != KUI_OK) return 1;

        if (kuex_on(pane->doc, "incBtn", "click", on_inc, tag)) return 1;
        if (kuex_on(pane->doc, "zeroBtn", "click", on_zero, tag)) return 1;
        if (kuex_on(pane->doc, "focusOther", "click", on_focus_other, tag)) return 1;
        if (kuex_on(pane->doc, "closeBtn", "click", on_close_button, tag)) return 1;
        if (kuex_on(pane->doc, "themeBtn", "click", on_theme, tag)) return 1;
    }
    refresh_open();
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_multiwindow_01_two_windows",
    "KUI — Primary",
    560, 480,
    KUI_C_EXAMPLE_MULTIWINDOW,
    "native/multiwindow/01_two_windows/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
