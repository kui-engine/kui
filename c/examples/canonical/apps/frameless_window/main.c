/* apps/frameless_window (C version). Same page (examples/apps/frameless_window/page.html, shared by every language) and the
 * same host logic as the C++ master (main.cpp next to that page): a declarative frameless application shell. The window is created
 * as an ordinary window (the spec's flags are 0); the frameless / shadow / sizeable attributes on <html> turn it into a frameless
 * one with a shadow and draggable edges when the page loads, so the host never touches the window style.
 *
 * The whole page is the application: a title bar (-kui-app-region: drag; the search box and the three window buttons on the
 * right are no-drag), a navigation column that switches the content panel, and a status bar (a drag region too; the theme
 * button on its right is no-drag). The host takes over the three window buttons (minimize, maximize / restore, close request)
 * and reads the real window state back from the window's resize / move / focus events: the Window panel writes frame mode,
 * shadow and edge resizing (the evidence that the page attributes took effect), state and size; the status bar writes
 * "state · width × height"; the maximize button's icon class and its title follow the state. The search box filters the inbox
 * by text, and the number on the navigation item is how many messages are left.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_TEXT_CAP 64
#define KX_TIMES "\xC3\x97" /* U+00D7 */
#define KX_DOT "\xC2\xB7"   /* U+00B7 */

static const char* const k_panels[] = {"inbox", "window", "about"};
#define KX_PANEL_COUNT (sizeof k_panels / sizeof k_panels[0])

static KuiDocument* g_doc;
static KuiWindow* g_window;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* What the window is right now: frame mode, shadow, edges, state and size (read again on resize, move and focus changes -
 * maximizing and restoring only bring resize events). */
static void read_window(void) {
    char size[KX_TEXT_CAP];
    char status[KX_TEXT_CAP];
    int frameless = 0;
    int shadow = 0;
    int sizeable = 0;
    int width = 0;
    int height = 0;
    int minimized = 0;
    int maximized = 0;
    const char* state;
    const char* max_title;
    (void)kui_window_get_frame_state(g_window, &frameless, &shadow, &sizeable);
    kuex_set_text(g_doc, "frameText", frameless ? "Frameless" : "Framed");
    kuex_set_text(g_doc, "shadowText", shadow ? "On" : "Off");
    kuex_set_text(g_doc, "edgeText", sizeable ? "Resizable" : "Fixed");
    (void)kui_window_get_size(g_window, &width, &height);
    snprintf(size, sizeof size, "%d " KX_TIMES " %d", width, height);
    kuex_set_text(g_doc, "sizeText", size);
    (void)kui_window_is_minimized(g_window, &minimized);
    (void)kui_window_is_maximized(g_window, &maximized);
    state = minimized ? "Minimized" : (maximized ? "Maximized" : "Normal");
    kuex_set_text(g_doc, "stateText", state);
    snprintf(status, sizeof status, "%s " KX_DOT " %s", state, size);
    kuex_set_text(g_doc, "statusText", status);
    /* When maximized the button turns into "restore": icon and tooltip. */
    kuex_set_class(g_doc, "maxIcon", maximized ? "ico ico-restore" : "ico ico-max");
    max_title = maximized ? "Restore" : "Maximize";
    set_attr("btn-max", "title", max_title);
    set_attr("btn-max", "aria-label", max_title);
}

static void on_window_changed(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    read_window();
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

/* Navigation: the chosen item is "nav-item active" and its panel is shown, the others are plain and hidden. */
static void show_panel(const char* name) {
    char id[32];
    size_t i;
    for (i = 0; i < KX_PANEL_COUNT; ++i) {
        const int on = strcmp(name, k_panels[i]) == 0;
        snprintf(id, sizeof id, "nav-%s", k_panels[i]);
        kuex_set_class(g_doc, id, on ? "nav-item active" : "nav-item");
        snprintf(id, sizeof id, "panel-%s", k_panels[i]);
        kuex_set_class(g_doc, id, on ? "panel" : "panel kx-hidden");
    }
}

/* The click callbacks get the panel's index in k_panels through user_data. */
static void on_nav(KuiEvent* event, void* user_data) {
    (void)event;
    show_panel(k_panels[(size_t)(intptr_t)user_data]);
}

/* An attribute as a malloc'd string of any length (the two-call convention: ask for the length, then read). NULL when the
 * element has no such attribute or memory runs out; free() the result. */
static char* read_attribute(KuiElement* element, const char* name) {
    size_t length = 0;
    char* text;
    if (kui_element_get_attribute(element, name, 0, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_element_get_attribute(element, name, 0, text, length + 1, &length) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* What the user has typed in the search box, with the blanks around it dropped (only ' ') and A-Z turned into a-z, as a
 * malloc'd string of any length. NULL only when memory runs out; free() the result. */
static char* search_query(void) {
    KuiElement* box = kuex_by_id(g_doc, "search");
    char* text = kuex_value_dup(box);
    char* first;
    char* end;
    size_t length;
    size_t i;
    if (box) kui_element_release(box);
    if (!text) {
        text = (char*)malloc(1);
        if (!text) return NULL;
        text[0] = '\0';
    }
    first = text;
    while (*first == ' ') ++first;
    end = first + strlen(first);
    while (end > first && end[-1] == ' ') --end;
    length = (size_t)(end - first);
    memmove(text, first, length);
    text[length] = '\0';
    for (i = 0; i < length; ++i) {
        if (text[i] >= 'A' && text[i] <= 'Z') text[i] = (char)(text[i] - 'A' + 'a');
    }
    return text;
}

/* Inbox filter: a message whose data-text (lower case) contains the query shows, the others get the class hidden; the
 * label on the navigation item is how many are left. */
static void filter_inbox(void) {
    char* query = search_query();
    KuiElement* panel = kuex_by_id(g_doc, "panel-inbox");
    KuiElement** messages = NULL;
    size_t count = 0;
    size_t i;
    int shown = 0;
    char number[16];
    if (!query || !panel) {
        if (panel) kui_element_release(panel);
        free(query);
        return;
    }
    if (kui_element_query_selector_all(panel, ".msg", 0, NULL, 0, &count) == KUI_OK && count > 0) {
        messages = (KuiElement**)calloc(count, sizeof *messages);
        if (messages && kui_element_query_selector_all(panel, ".msg", 0, messages, count, &count) != KUI_OK) {
            free(messages);
            messages = NULL;
            count = 0;
        }
    }
    for (i = 0; messages && i < count; ++i) {
        char* text = read_attribute(messages[i], "data-text");
        const int match = query[0] == '\0' || (text && strstr(text, query) != NULL);
        (void)kui_element_set_class_name(messages[i], match ? "msg" : "msg hidden", 0);
        if (match) ++shown;
        free(text);
        kui_element_release(messages[i]);
    }
    free(messages);
    kui_element_release(panel);
    free(query);
    snprintf(number, sizeof number, "%d", shown);
    kuex_set_text(g_doc, "inboxCount", number);
}

static void on_search(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    filter_inbox();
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
    char id[32];
    size_t i;
    g_doc = host->document;
    g_window = host->window;

    read_window();

    for (i = 0; i < sizeof k_changed_events / sizeof k_changed_events[0]; ++i) {
        if (kui_window_add_event_listener(g_window, k_changed_events[i], 0, on_window_changed, NULL, 0, NULL) != KUI_OK) {
            return 1;
        }
    }

    if (kuex_on(g_doc, "btn-min", "click", on_minimize, NULL)) return 1;
    if (kuex_on(g_doc, "btn-max", "click", on_maximize, NULL)) return 1;
    if (kuex_on(g_doc, "btn-close", "click", on_close_button, NULL)) return 1;

    for (i = 0; i < KX_PANEL_COUNT; ++i) {
        snprintf(id, sizeof id, "nav-%s", k_panels[i]);
        if (kuex_on(g_doc, id, "click", on_nav, (void*)(intptr_t)i)) return 1;
    }
    if (kuex_on(g_doc, "search", "input", on_search, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_frameless_window",
    "KUI — Frameless Window App",
    800, 600,
    0,
    "apps/frameless_window/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
