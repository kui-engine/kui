/* native/multiwindow/04_window_positions (C version). Same page (examples/native/multiwindow/04_window_positions/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): one controller window plus
 * three satellite windows, and the example places them from code: kui_window_set_position / kui_window_resize take screen
 * coordinates, and the positions and sizes are read back from each window's own move / resize events.
 *   - the controller's "desktop map" scales the primary monitor's work area down, every window draws a rectangle on it, and the
 *     rectangle follows the window as soon as it moves (dragging it with the mouse included); the table below lists the creation
 *     option, position and size of every window;
 *   - the satellites' creation options (kui_window_create): Satellite 2 has a fixed size (no_resize = 1: the user cannot drag
 *     the edges, there is no maximize button, but the code can still resize it) and size limits (min 240 x 160, max 360 x 260,
 *     client size: they take effect at creation and kui_window_resize is clamped into them), the other two are free;
 *   - every layout button works from the controller's current position: Cascade (the satellites stagger to the right), Column
 *     (stacked to the right), Row (side by side below); Center puts the controller in the middle of the work area (by its client
 *     size); Resize all makes the three satellites 600 x 400 - the free ones become 600 x 400, the fixed-size one (no_resize
 *     only stops the user, not the code) is clamped to 360 x 260 by its size limits; the table shows the real sizes; Reset goes back to the start-up placement and sizes;
 *   - a satellite's own page shows its creation option, position and size; closing a satellite (its Close button or the system's
 *     close request) strikes its table row through and hides its rectangle, and the layout buttons skip it; "Close all" (the
 *     controller's kui_window_request_close) force-closes the satellites that are still open before the controller goes.
 * One page.html is loaded into all four windows, the host sets data-role on the root (controller / satellite). DevTools test
 * switch: window N (creation order) listens on KUI_EXAMPLE_DEVTOOLS_PORT + N - 1; the three satellites are created here, so each
 * one gets a script engine and its own DevTools server when the switch is set.
 *
 * The controller window, its page and its DevTools test switch come from the shared runtime (examples/c/runtime); this file is
 * the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_ASSET "native/multiwindow/04_window_positions/page.html"
#define KX_WINDOW_COUNT 4 /* 0 = controller, 1..3 = satellites */
#define KX_SATELLITE_WIDTH 280
#define KX_SATELLITE_HEIGHT 200
#define KX_MAP_MAX_WIDTH 320
#define KX_MAP_MAX_HEIGHT 180
#define KX_ID_CAP 32
#define KX_TEXT_CAP 192
#define KX_TIMES "\xC3\x97"  /* U+00D7 */
#define KX_DOT "\xC2\xB7"    /* U+00B7 */
#define KX_EMDASH "\xE2\x80\x94" /* U+2014 */
#define KX_ENDASH "\xE2\x80\x93" /* U+2013 */

/* One window and its page. */
typedef struct Pane {
    KuiWindow* window;
    KuiDocument* doc;
    KuiScriptEngine* script; /* satellites only, with KUI_EXAMPLE_DEVTOOLS_PORT; lives until the process ends */
    int open;
} Pane;

static Pane g_panes[KX_WINDOW_COUNT];
static int g_work_x = 0;
static int g_work_y = 0;
static int g_work_w = 1; /* primary monitor's work area */
static int g_work_h = 1;
static int g_map_w = KX_MAP_MAX_WIDTH; /* the desktop map's size in pixels (same proportions as the work area) */
static int g_map_h = KX_MAP_MAX_HEIGHT;

static const char* const k_config_text[KX_WINDOW_COUNT] = {
    "Free size", "Free size",
    "Fixed size, limits 240 " KX_TIMES " 160 " KX_ENDASH " 360 " KX_TIMES " 260",
    "Free size"
};

static void point_text(char* buffer, size_t capacity, int x, int y) {
    snprintf(buffer, capacity, "%d, %d", x, y);
}

static void size_text(char* buffer, size_t capacity, int w, int h) {
    snprintf(buffer, capacity, "%d " KX_TIMES " %d", w, h);
}

static void set_attr(KuiDocument* doc, const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* data-role / data-theme on the root of a page. */
static int set_root_attr(KuiDocument* doc, const char* name, const char* value) {
    KuiElement* root = NULL;
    if (kui_document_root(doc, &root) != KUI_OK || !root) return 1;
    (void)kui_element_set_attribute(root, name, 0, value, 0);
    kui_element_release(root);
    return 0;
}

/* "<prefix>-<i>", the id of one table row / cell / map rectangle in the controller's page. */
static void indexed_id(char* buffer, size_t capacity, const char* prefix, int i) {
    snprintf(buffer, capacity, "%s-%d", prefix, i);
}

static void window_position(int i, int* x, int* y) {
    *x = 0;
    *y = 0;
    (void)kui_window_get_position(g_panes[i].window, x, y);
}

/* The client size (what window.width() / height() are in the C++ master). */
static void window_size(int i, int* w, int* h) {
    *w = 0;
    *h = 0;
    (void)kui_window_get_size(g_panes[i].window, w, h);
}

/* Writes window i's position and size into the controller (one table row + its rectangle on the map) and, for a satellite, into
 * its own page. A closed window strikes the row through and hides the rectangle. */
static void refresh(int i) {
    Pane* pane = &g_panes[i];
    KuiDocument* controller = g_panes[0].doc;
    char id[KX_ID_CAP];
    char text[KX_TEXT_CAP];
    int x;
    int y;
    int w;
    int h;
    if (!pane->open) {
        if (g_panes[0].open) {
            indexed_id(id, sizeof id, "row", i);
            kuex_set_class(controller, id, "gone");
            indexed_id(id, sizeof id, "pos", i);
            kuex_set_text(controller, id, "closed");
            indexed_id(id, sizeof id, "size", i);
            kuex_set_text(controller, id, "-");
            indexed_id(id, sizeof id, "rect", i);
            snprintf(text, sizeof text, "rect r%d gone", i);
            kuex_set_class(controller, id, text);
        }
        return;
    }
    window_position(i, &x, &y);
    window_size(i, &w, &h);
    indexed_id(id, sizeof id, "row", i);
    kuex_set_class(controller, id, "");
    indexed_id(id, sizeof id, "pos", i);
    point_text(text, sizeof text, x, y);
    kuex_set_text(controller, id, text);
    indexed_id(id, sizeof id, "size", i);
    size_text(text, sizeof text, w, h);
    kuex_set_text(controller, id, text);
    /* The map: the work area scaled to g_map_w x g_map_h, the window drawn with the same proportions (integer arithmetic). */
    indexed_id(id, sizeof id, "rect", i);
    snprintf(text, sizeof text, "rect r%d", i);
    kuex_set_class(controller, id, text);
    snprintf(text, sizeof text, "left: %dpx; top: %dpx; width: %dpx; height: %dpx",
             (x - g_work_x) * g_map_w / g_work_w, (y - g_work_y) * g_map_h / g_work_h, w * g_map_w / g_work_w,
             h * g_map_h / g_work_h);
    set_attr(controller, id, "style", text);
    if (i > 0) {
        point_text(text, sizeof text, x, y);
        kuex_set_text(pane->doc, "satPos", text);
        size_text(text, sizeof text, w, h);
        kuex_set_text(pane->doc, "satSize", text);
    }
}

static void refresh_all(void) {
    int i;
    for (i = 0; i < KX_WINDOW_COUNT; ++i) refresh(i);
}

static void last_action(const char* name) {
    kuex_set_text(g_panes[0].doc, "layoutName", name);
}

/* Layouts: all start from the controller's current position and client size; closed satellites are skipped. */
static void cascade(void) {
    int cx;
    int cy;
    int cw;
    int ch;
    int k;
    window_position(0, &cx, &cy);
    window_size(0, &cw, &ch);
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        if (g_panes[k].open) (void)kui_window_set_position(g_panes[k].window, cx + cw + 24 + 36 * (k - 1), cy + 36 * (k - 1));
    }
}

static void column(void) {
    int cx;
    int cy;
    int cw;
    int ch;
    int k;
    window_position(0, &cx, &cy);
    window_size(0, &cw, &ch);
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        int w;
        int h;
        if (!g_panes[k].open) continue;
        window_size(k, &w, &h);
        (void)kui_window_set_position(g_panes[k].window, cx + cw + 24, cy + (h + 16) * (k - 1));
    }
}

static void row(void) {
    int cx;
    int cy;
    int cw;
    int ch;
    int k;
    window_position(0, &cx, &cy);
    window_size(0, &cw, &ch);
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        int w;
        int h;
        if (!g_panes[k].open) continue;
        window_size(k, &w, &h);
        (void)kui_window_set_position(g_panes[k].window, cx + (w + 16) * (k - 1), cy + ch + 24);
    }
}

static void center(void) {
    int cw;
    int ch;
    window_size(0, &cw, &ch);
    (void)kui_window_set_position(g_panes[0].window, g_work_x + (g_work_w - cw) / 2, g_work_y + (g_work_h - ch) / 2);
}

static void resize_all(void) {
    int k;
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        if (g_panes[k].open) (void)kui_window_resize(g_panes[k].window, 600, 400);
    }
}

static void reset(void) {
    int k;
    (void)kui_window_set_position(g_panes[0].window, g_work_x + 40, g_work_y + 40);
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        if (g_panes[k].open) (void)kui_window_resize(g_panes[k].window, KX_SATELLITE_WIDTH, KX_SATELLITE_HEIGHT);
    }
    cascade();
}

/* A window moved or was resized (the user dragged it, or the code placed it): the controller shows it. */
static void on_pane_changed(KuiEvent* event, void* user_data) {
    const int i = (int)(intptr_t)user_data;
    (void)event;
    if (g_panes[i].open) refresh(i);
}

/* A satellite closes (its Close button, the system's close request): the table row is struck through, the rectangle goes. */
static void on_satellite_closed(KuiEvent* event, void* user_data) {
    const int i = (int)(intptr_t)user_data;
    (void)event;
    g_panes[i].open = 0;
    refresh(i);
}

static void on_satellite_close_click(KuiEvent* event, void* user_data) {
    const int i = (int)(intptr_t)user_data;
    int closed = 0;
    (void)event;
    if (g_panes[i].open) (void)kui_window_request_close(g_panes[i].window, &closed);
}

/* The controller closes (nobody vetoes it): the satellites that are still open are force-closed first. */
static void on_controller_closed(KuiEvent* event, void* user_data) {
    int k;
    (void)event;
    (void)user_data;
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        if (!g_panes[k].open) continue;
        g_panes[k].open = 0;
        (void)kui_window_close(g_panes[k].window);
    }
    g_panes[0].open = 0;
}

static void on_cascade(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    cascade();
    last_action("Cascade");
}

static void on_column(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    column();
    last_action("Column");
}

static void on_row(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    row();
    last_action("Row");
}

static void on_center(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    center();
    last_action("Center");
}

static void on_resize_all(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    resize_all();
    last_action("Resize all");
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
    last_action("Reset");
}

static void on_close_all(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_request_close(g_panes[0].window, &closed);
}

/* The controller switches the theme, the satellites that are still open follow. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int k;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_panes[0].doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        const char* next = dark ? "light" : "dark";
        (void)kui_element_set_attribute(root, "data-theme", 0, next, 0);
        kuex_set_text(g_panes[0].doc, "themeBtn", dark ? "Dark theme" : "Light theme");
        for (k = 1; k < KX_WINDOW_COUNT; ++k) {
            if (g_panes[k].open) (void)set_root_attr(g_panes[k].doc, "data-theme", next);
        }
    }
    kui_element_release(root);
}

/* Creates satellite k (the window is number k + 1 in the creation order): its own creation options, a script engine and
 * DevTools server when the test switch is set, the shared page with data-role "satellite". Returns 0 on success. */
static int create_satellite(int k, const char* page, const char* env_port) {
    Pane* pane = &g_panes[k];
    KuiWindowProps props;
    char title[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    memset(&props, 0, sizeof props);
    snprintf(title, sizeof title, "KUI " KX_EMDASH " Satellite %d", k);
    props.title = title;
    props.width = KX_SATELLITE_WIDTH;
    props.height = KX_SATELLITE_HEIGHT;
    props.no_resize = (k == 2) ? 1 : 0; /* Satellite 2 has a fixed size: the user cannot drag it, the code still can */
    if (k == 2) { /* ... and size limits (client size): in force from creation, kui_window_resize is clamped into them */
        props.min_width = 240;
        props.min_height = 160;
        props.max_width = 360;
        props.max_height = 260;
    }
    if (kui_window_create(&props, &pane->window) != KUI_OK || !pane->window) return 1;
    if (kui_window_get_document(pane->window, &pane->doc) != KUI_OK || !pane->doc) return 1;
    pane->open = 1;

    /* Test switch: the window gets a script engine (the verifier reads its page with Lua) and, once its page is loaded, its own
     * DevTools server on port + N - 1. */
    if (env_port && *env_port) {
        if (kui_script_engine_create(&pane->script) == KUI_OK && pane->script) {
            (void)kui_script_engine_bind_document(pane->script, pane->doc);
            (void)kui_window_set_script_engine(pane->window, pane->script);
        }
    }

    if (kui_document_load_html_file(pane->doc, page, 0) != KUI_OK) return 1;
    if (set_root_attr(pane->doc, "data-role", "satellite")) return 1;
    snprintf(text, sizeof text, "Satellite %d", k);
    kuex_set_text(pane->doc, "satTitle", text);
    kuex_set_text(pane->doc, "satConfig", k_config_text[k]);
    if (env_port && *env_port) {
        int started = 0;
        (void)kui_window_start_devtools(pane->window, (unsigned short)(atoi(env_port) + (k + 1) - 1), &started);
    }
    return 0;
}

static int ready(const KuiCExampleHost* host) {
    KuiCMonitorInfo monitor;
    char page[4096];
    char text[KX_TEXT_CAP];
    char part[KX_TEXT_CAP];
    const char* env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
    int k;
    int i;

    g_panes[0].window = host->window;
    g_panes[0].doc = host->document;
    g_panes[0].open = 1;

    /* The primary monitor's work area (whole numbers); the map keeps its proportions: at most 320 wide, and when that is too
     * high, at most 180 high (integer arithmetic). */
    memset(&monitor, 0, sizeof monitor);
    (void)kui_platform_get_primary_monitor(&monitor);
    g_work_x = (int)monitor.work_x;
    g_work_y = (int)monitor.work_y;
    g_work_w = (int)monitor.work_width > 0 ? (int)monitor.work_width : 1;
    g_work_h = (int)monitor.work_height > 0 ? (int)monitor.work_height : 1;
    g_map_w = KX_MAP_MAX_WIDTH;
    g_map_h = g_map_w * g_work_h / g_work_w;
    if (g_map_h > KX_MAP_MAX_HEIGHT) {
        g_map_h = KX_MAP_MAX_HEIGHT;
        g_map_w = g_map_h * g_work_w / g_work_h;
    }

    if (!kui_c_example_find_asset(KX_ASSET, page, sizeof page)) return 1;
    for (k = 1; k < KX_WINDOW_COUNT; ++k) {
        if (create_satellite(k, page, env_port)) return 1;
    }
    if (set_root_attr(g_panes[0].doc, "data-role", "controller")) return 1;

    /* The controller's page: the work area, the map's size and the initial placement. */
    point_text(text, sizeof text, g_work_x, g_work_y);
    size_text(part, sizeof part, g_work_w, g_work_h);
    snprintf(text + strlen(text), sizeof text - strlen(text), " " KX_DOT " %s", part);
    kuex_set_text(g_panes[0].doc, "workArea", text);
    snprintf(text, sizeof text, "width: %dpx; height: %dpx", g_map_w, g_map_h);
    set_attr(g_panes[0].doc, "map", "style", text);
    (void)kui_window_set_position(g_panes[0].window, g_work_x + 40, g_work_y + 40);
    cascade();
    last_action("Cascade");
    refresh_all();

    /* Every window reports its own moves and resizes. */
    for (i = 0; i < KX_WINDOW_COUNT; ++i) {
        if (kui_window_add_event_listener(g_panes[i].window, "move", 0, on_pane_changed, (void*)(intptr_t)i, 0, NULL) != KUI_OK) return 1;
        if (kui_window_add_event_listener(g_panes[i].window, "resize", 0, on_pane_changed, (void*)(intptr_t)i, 0, NULL) != KUI_OK) return 1;
    }
    for (i = 1; i < KX_WINDOW_COUNT; ++i) {
        if (kui_window_add_event_listener(g_panes[i].window, "close", 0, on_satellite_closed, (void*)(intptr_t)i, 0, NULL) != KUI_OK) return 1;
        if (kuex_on(g_panes[i].doc, "satClose", "click", on_satellite_close_click, (void*)(intptr_t)i)) return 1;
    }
    if (kui_window_add_event_listener(g_panes[0].window, "close", 0, on_controller_closed, NULL, 0, NULL) != KUI_OK) return 1;

    if (kuex_on(g_panes[0].doc, "cascadeBtn", "click", on_cascade, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "columnBtn", "click", on_column, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "rowBtn", "click", on_row, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "centerBtn", "click", on_center, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "resizeBtn", "click", on_resize_all, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "resetBtn", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "closeBtn", "click", on_close_all, NULL)) return 1;
    return kuex_on(g_panes[0].doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_multiwindow_04_window_positions",
    "KUI — Window Positions",
    560, 480,
    0,
    "native/multiwindow/04_window_positions/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
