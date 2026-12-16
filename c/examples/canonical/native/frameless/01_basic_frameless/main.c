/* native/frameless/01_basic_frameless (C version). Same page (examples/native/frameless/01_basic_frameless/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the system draws no title bar and no
 * border, the page draws its own - the whole bar is a drag region (-kui-app-region: drag, drag it to move the window), the
 * minimize / maximize-restore / close buttons are no-drag, and the window edges can be dragged to resize it (frameless +
 * shadow + sizeable). "Window" on the right of the page reads the window's real state back (frame mode, shadow, edges, size,
 * position, minimized / maximized); the window's own resize / move / focus events read it again.
 * Confirming before close is the point of this example: the self-drawn close button calls kui_window_request_close, which
 * goes through the same decision as the system's own close request (Alt+F4, the task bar): the cancelable "close" window event
 * is dispatched first. With unsaved changes in the note, the listener of that event vetoes the close with
 * kui_event_prevent_default and the page shows "Discard unsaved changes?"; only "Discard and close" calls kui_window_close
 * (the forced close: the decision is made, nobody is asked again). Without unsaved changes the request is let through.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_TEXT_CAP 64
#define KX_TIMES "\xC3\x97" /* U+00D7 */

static KuiDocument* g_doc;
static KuiWindow* g_window;
static char* g_saved; /* the text of the last save; NULL is the empty text */
static int g_dirty;   /* the note differs from the saved text */

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(const char* id, const char* name) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

/* What the user has typed in the note, as a malloc'd string (free() it); NULL only when memory runs out. */
static char* note_value(void) {
    KuiElement* element = kuex_by_id(g_doc, "note");
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    if (!text) {
        text = (char*)malloc(1);
        if (text) text[0] = '\0';
    }
    return text;
}

/* What the window is right now: frame mode, size, position and state (read again on resize, move and focus changes -
 * maximizing and restoring only bring resize events). */
static void read_window(void) {
    char text[KX_TEXT_CAP];
    int frameless = 0;
    int shadow = 0;
    int sizeable = 0;
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    int minimized = 0;
    int maximized = 0;
    const char* max_title;
    (void)kui_window_get_frame_state(g_window, &frameless, &shadow, &sizeable);
    kuex_set_text(g_doc, "frameText", frameless ? "Frameless" : "Framed");
    kuex_set_text(g_doc, "shadowText", shadow ? "On" : "Off");
    kuex_set_text(g_doc, "edgeText", sizeable ? "Resizable" : "Fixed");
    (void)kui_window_get_size(g_window, &width, &height);
    snprintf(text, sizeof text, "%d " KX_TIMES " %d", width, height);
    kuex_set_text(g_doc, "sizeText", text);
    (void)kui_window_get_position(g_window, &x, &y);
    snprintf(text, sizeof text, "%d, %d", x, y);
    kuex_set_text(g_doc, "posText", text);
    (void)kui_window_is_minimized(g_window, &minimized);
    (void)kui_window_is_maximized(g_window, &maximized);
    kuex_set_text(g_doc, "stateText", minimized ? "Minimized" : (maximized ? "Maximized" : "Normal"));
    /* When maximized the button turns into "restore": icon and tooltip. */
    kuex_set_class(g_doc, "maxIcon", maximized ? "ico ico-restore" : "ico ico-max");
    max_title = maximized ? "Restore" : "Maximize";
    set_attr("btn-max", "title", max_title);
    set_attr("btn-max", "aria-label", max_title);
}

static void show_confirm(int show) {
    kuex_set_class(g_doc, "confirm", show ? "scrim" : "scrim kx-hidden");
}

/* Is the note the same as the last save: decides the tag and whether Save can be pressed. */
static void refresh_save(void) {
    char* value = note_value();
    g_dirty = strcmp(value ? value : "", g_saved ? g_saved : "") != 0;
    free(value);
    kuex_set_class(g_doc, "saveState", g_dirty ? "kx-tag kx-tag-warning" : "kx-tag kx-tag-success");
    kuex_set_text(g_doc, "saveState", g_dirty ? "Unsaved changes" : "All changes saved");
    if (g_dirty) remove_attr("saveBtn", "disabled");
    else set_attr("saveBtn", "disabled", "");
}

static void on_window_changed(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    read_window();
}

/* The close request (the self-drawn close button, Alt+F4 and the task bar all end up here): unsaved changes veto it and the
 * page shows the confirmation. */
static void on_close_event(KuiEvent* event, void* user_data) {
    (void)user_data;
    if (!g_dirty) return;
    (void)kui_event_prevent_default(event);
    show_confirm(1);
    kuex_set_text(g_doc, "closeNote", "Close blocked: the note has unsaved changes.");
}

static void on_note_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh_save();
}

static void on_save(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    free(g_saved);
    g_saved = note_value();
    refresh_save();
    show_confirm(0);
    kuex_set_text(g_doc, "closeNote", "");
}

static void on_keep(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_confirm(0);
    kuex_set_text(g_doc, "closeNote", "");
}

/* The forced close: the decision is made, no close event is dispatched. */
static void on_discard(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    (void)kui_window_close(g_window);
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

/* The close request: the "close" event listener decides whether the window really closes. */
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
    static const char* const k_changed_events[] = {"resize", "move", "focus"};
    size_t i;
    g_doc = host->document;
    g_window = host->window;

    read_window();
    refresh_save();

    for (i = 0; i < sizeof k_changed_events / sizeof k_changed_events[0]; ++i) {
        if (kui_window_add_event_listener(g_window, k_changed_events[i], 0, on_window_changed, NULL, 0, NULL) != KUI_OK) {
            return 1;
        }
    }
    if (kui_window_add_event_listener(g_window, "close", 0, on_close_event, NULL, 0, NULL) != KUI_OK) return 1;

    if (kuex_on(g_doc, "note", "input", on_note_input, NULL)) return 1;
    if (kuex_on(g_doc, "saveBtn", "click", on_save, NULL)) return 1;
    if (kuex_on(g_doc, "keepBtn", "click", on_keep, NULL)) return 1;
    if (kuex_on(g_doc, "discardBtn", "click", on_discard, NULL)) return 1;

    if (kuex_on(g_doc, "btn-min", "click", on_minimize, NULL)) return 1;
    if (kuex_on(g_doc, "btn-max", "click", on_maximize, NULL)) return 1;
    if (kuex_on(g_doc, "btn-close", "click", on_close_button, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_frameless_01_basic_frameless",
    "KUI — Frameless Window",
    800, 600,
    KUI_C_EXAMPLE_FRAMELESS | KUI_C_EXAMPLE_FRAMELESS_SHADOW | KUI_C_EXAMPLE_FRAMELESS_SIZEABLE,
    "native/frameless/01_basic_frameless/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
