/* native/platform/07_window_events (C version). Same page (examples/native/platform/07_window_events/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the window's own events do not go
 * through the DOM, they are listened to on the window - focus / blur (the application is activated / deactivated), focusin /
 * focusout (keyboard focus), resize, movestart / move / moveend (the window is dragged), dragregionpointerdown (pressed in a
 * drag region, no drag needed) and close (cancelable). The window is frameless (-kui-app-region only works in a frameless
 * window) and the title bar is drawn by the page: the whole bar is a drag region, the three buttons (minimize, maximize /
 * restore, close) are no-drag. The table on the left counts every event and highlights the latest one; "Window state" on the
 * right is computed from the events (is the application active, is the window being dragged, size, position, minimized /
 * maximized); below is a numbered log (newest first, at most 8 lines; move and resize come in bursts, so they are only counted,
 * not logged). With "Block close requests" checked, the close event vetoes the close with kui_event_prevent_default and logs
 * it. The page's own close button calls kui_window_request_close: it goes through the same decision as the system's close
 * request (Alt+F4, the task bar), so it dispatches the cancelable close event first - checked, the self-drawn button is vetoed
 * like any other close request, unchecked it really closes (kui_window_close is the forced close: no event, no veto).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_EVENT_COUNT 10
#define KX_LOG_MAX 8
#define KX_LINE_CAP 192
#define KX_TEXT_CAP 64
#define KX_ID_CAP 64
#define KX_TIMES "\xC3\x97" /* U+00D7 */

/* The window events the example listens for, in the order of the rows in the page's table. */
static const char* const k_event_names[KX_EVENT_COUNT] = {
    "focus", "blur", "focusin", "focusout", "resize", "movestart", "move", "moveend", "dragregionpointerdown", "close"
};

static KuiDocument* g_doc;
static KuiWindow* g_window;
static int g_counts[KX_EVENT_COUNT];
static int g_hot = -1; /* index of the latest event, -1 before the first one */
static int g_log_seq;
static int g_log_count;
static char g_log[KX_LOG_MAX][KX_LINE_CAP]; /* newest first */

/* Whether the "Block close requests" check box is checked right now. */
static int block_close(void) {
    KuiElement* element = kuex_by_id(g_doc, "blockClose");
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* Puts a numbered line at the top of the log (newest first, at most KX_LOG_MAX lines) and redraws the whole log. */
static void log_line(const char* message) {
    size_t total = 0;
    size_t used = 0;
    char* joined;
    int i;
    ++g_log_seq;
    if (g_log_count < KX_LOG_MAX) ++g_log_count;
    memmove(g_log[1], g_log[0], (size_t)(g_log_count - 1) * KX_LINE_CAP);
    snprintf(g_log[0], KX_LINE_CAP, "[%d] %s", g_log_seq, message);
    for (i = 0; i < g_log_count; ++i) total += strlen(g_log[i]) + 1; /* the line and its "\n" (or the final NUL) */
    joined = (char*)malloc(total + 1);
    if (!joined) return;
    joined[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        const int written = snprintf(joined + used, total + 1 - used, "%s%s", i ? "\n" : "", g_log[i]);
        if (written < 0 || (size_t)written >= total + 1 - used) break;
        used += (size_t)written;
    }
    kuex_set_text(g_doc, "log", joined);
    free(joined);
}

/* What the window is right now: size, position and state (read again on resize, move and focus changes - maximizing and
 * minimizing only bring resize and focus events). */
static void read_window(void) {
    char text[KX_TEXT_CAP];
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    int minimized = 0;
    int maximized = 0;
    (void)kui_window_get_size(g_window, &width, &height);
    snprintf(text, sizeof text, "%d " KX_TIMES " %d", width, height);
    kuex_set_text(g_doc, "sizeText", text);
    (void)kui_window_get_position(g_window, &x, &y);
    snprintf(text, sizeof text, "%d, %d", x, y);
    kuex_set_text(g_doc, "posText", text);
    (void)kui_window_is_minimized(g_window, &minimized);
    (void)kui_window_is_maximized(g_window, &maximized);
    kuex_set_text(g_doc, "stateText", minimized ? "Minimized" : (maximized ? "Maximized" : "Normal"));
}

/* The row of the latest event gets the class hot, the row of the one before loses it. */
static void mark_hot(int index) {
    char id[KX_ID_CAP];
    if (g_hot >= 0 && g_hot != index) {
        snprintf(id, sizeof id, "row-%s", k_event_names[g_hot]);
        kuex_set_class(g_doc, id, "");
    }
    g_hot = index;
    snprintf(id, sizeof id, "row-%s", k_event_names[index]);
    kuex_set_class(g_doc, id, "hot");
}

/* One handler for all ten window events: user_data carries the index into k_event_names. */
static void on_window_event(KuiEvent* event, void* user_data) {
    const int index = (int)(intptr_t)user_data;
    const char* name = k_event_names[index];
    char id[KX_ID_CAP];
    char text[KX_TEXT_CAP];
    ++g_counts[index];
    snprintf(id, sizeof id, "n-%s", name);
    snprintf(text, sizeof text, "%d", g_counts[index]);
    kuex_set_text(g_doc, id, text);
    mark_hot(index);
    if (strcmp(name, "focus") == 0) {
        kuex_set_text(g_doc, "focusState", "Active");
        log_line("focus - application activated");
        read_window();
    } else if (strcmp(name, "blur") == 0) {
        kuex_set_text(g_doc, "focusState", "Inactive");
        log_line("blur - application deactivated");
    } else if (strcmp(name, "focusin") == 0) {
        log_line("focusin - keyboard focus gained");
    } else if (strcmp(name, "focusout") == 0) {
        log_line("focusout - keyboard focus lost");
        read_window();
    } else if (strcmp(name, "resize") == 0 || strcmp(name, "move") == 0) {
        read_window();
    } else if (strcmp(name, "movestart") == 0) {
        kuex_set_text(g_doc, "moveState", "dragging");
        log_line("movestart - window drag begins");
    } else if (strcmp(name, "moveend") == 0) {
        kuex_set_text(g_doc, "moveState", "idle");
        log_line("moveend - window drag ends");
        read_window();
    } else if (strcmp(name, "dragregionpointerdown") == 0) {
        log_line("dragregionpointerdown - title bar pressed");
    } else if (strcmp(name, "close") == 0) {
        if (block_close()) {
            (void)kui_event_prevent_default(event);
            log_line("close - close requested (blocked)");
        } else {
            log_line("close - close requested (allowed)");
        }
    }
}

static void on_minimize(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    (void)kui_window_minimize(g_window);
}

static void on_maximize(KuiEvent* event, void* user_data) {
    int maximized = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_is_maximized(g_window, &maximized);
    if (maximized) (void)kui_window_restore(g_window);
    else (void)kui_window_maximize(g_window);
}

static void on_close_button(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_request_close(g_window, &closed);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

static int ready(const KuiCExampleHost* host) {
    int focused = 0;
    int i;
    g_doc = host->document;
    g_window = host->window;

    if (kui_window_has_focus(g_window, &focused) != KUI_OK) focused = 0;
    kuex_set_text(g_doc, "focusState", focused ? "Active" : "Inactive");
    read_window();
    log_line("ready - try dragging the title bar or switching windows");

    /* One handler for all ten events; user_data carries which one it was registered for. */
    for (i = 0; i < KX_EVENT_COUNT; ++i) {
        const KuiStatus status =
            kui_window_add_event_listener(g_window, k_event_names[i], 0, on_window_event, (void*)(intptr_t)i, 0, NULL);
        if (status != KUI_OK) return 1;
    }

    if (kuex_on(g_doc, "btn-min", "click", on_minimize, NULL)) return 1;
    if (kuex_on(g_doc, "btn-max", "click", on_maximize, NULL)) return 1;
    if (kuex_on(g_doc, "btn-close", "click", on_close_button, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_07_window_events",
    "KUI — Window Events",
    800, 600,
    KUI_C_EXAMPLE_FRAMELESS | KUI_C_EXAMPLE_FRAMELESS_SHADOW | KUI_C_EXAMPLE_FRAMELESS_SIZEABLE,
    "native/platform/07_window_events/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
