/* native/html/15_scroll (C version). Same page (examples/native/html/15_scroll/page.html, shared by every language) and
 * the same host logic as the C++ master (main.cpp next to that page): two scroll containers, #list (overflow-y: auto, 50
 * items under a sticky header row) and #wide (overflow: auto, 640px wide content), both focusable with Tab. The host
 * listens for the scroll event on each container (it does not bubble, so the listeners sit on the containers themselves),
 * reads scrollTop / scrollLeft and the largest scroll position (scroll extent minus visible area) back and counts the
 * events; the buttons scroll by code: list to the top / to Item 25 (just under the sticky header) / to the bottom /
 * +100px, wide to the left edge / the right edge. Wheel, keys and the scroll bar scroll the same containers and read
 * the same numbers.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

/* The example's state (the page is the view): how many scroll events each container has fired. */
static KuiDocument* g_doc;
static int g_list_events = 0;
static int g_wide_events = 0;

static int rounded(float value) { return (int)lround((double)value); }

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    (void)kui_element_get_bounding_rect(element, &rect);
    kui_element_release(element);
    return rect;
}

/* A container's scroll position (left / top), its whole scrollable extent and its visible area. */
typedef struct {
    float left, top;
    float scroll_width, scroll_height;
    float client_width, client_height;
} KxScroll;

static KxScroll scroll_of(const char* id) {
    KxScroll reading = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    float client_left = 0.0f, client_top = 0.0f;
    if (!element) return reading;
    if (kui_element_get_scroll_metrics(element, &reading.left, &reading.top, &reading.scroll_width,
                                       &reading.scroll_height) != KUI_OK) {
        reading.left = reading.top = reading.scroll_width = reading.scroll_height = 0.0f;
    }
    if (kui_element_get_client_metrics(element, &client_left, &client_top, &reading.client_width,
                                       &reading.client_height) != KUI_OK) {
        reading.client_width = reading.client_height = 0.0f;
    }
    kui_element_release(element);
    return reading;
}

/* Scrolls the container with that id to (left, top). The scroll event this fires reads the page again (on_list_scroll /
 * on_wide_scroll) before the call returns; no handle is kept in use meanwhile. */
static void scroll_to(const char* id, float left, float top) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_scroll_position(element, left, top);
    kui_element_release(element);
}

/* Reads the scroll positions and the largest ones back, and writes them with the event counts. */
static void refresh(void) {
    const KxScroll list = scroll_of("list");
    const KxScroll wide = scroll_of("wide");
    char text[96];
    snprintf(text, sizeof text, "%d / %d", rounded(list.top), rounded(list.scroll_height - list.client_height));
    kuex_set_text(g_doc, "vList", text);
    snprintf(text, sizeof text, "%d / %d · %d / %d", rounded(wide.left),
             rounded(wide.scroll_width - wide.client_width), rounded(wide.top),
             rounded(wide.scroll_height - wide.client_height));
    kuex_set_text(g_doc, "vWide", text);
    snprintf(text, sizeof text, "list %d · wide %d", g_list_events, g_wide_events);
    kuex_set_text(g_doc, "vEvents", text);
}

/* The containers scroll (wheel / keys / scroll bar / the buttons below): count the event and read everything again. */
static void on_list_scroll(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_list_events += 1;
    refresh();
}

static void on_wide_scroll(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_wide_events += 1;
    refresh();
}

static void on_to_top(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    scroll_to("list", 0.0f, 0.0f);
    refresh();
}

/* Item 25 goes just under the sticky header: its top offset inside the scrolled content, minus the header's height. */
static void on_to_item(KuiEvent* event, void* user_data) {
    const KuiRect item = bounds_of("i25");
    const KuiRect box = bounds_of("list");
    const KuiRect head = bounds_of("listHead");
    const KxScroll list = scroll_of("list");
    (void)event;
    (void)user_data;
    scroll_to("list", 0.0f, item.y - box.y + list.top - head.height);
    refresh();
}

/* A target past the largest scroll position is clamped by the engine. */
static void on_to_bottom(KuiEvent* event, void* user_data) {
    const KxScroll list = scroll_of("list");
    (void)event;
    (void)user_data;
    scroll_to("list", 0.0f, list.scroll_height);
    refresh();
}

static void on_plus(KuiEvent* event, void* user_data) {
    const KxScroll list = scroll_of("list");
    (void)event;
    (void)user_data;
    scroll_to("list", 0.0f, list.top + 100.0f);
    refresh();
}

static void on_to_left(KuiEvent* event, void* user_data) {
    const KxScroll wide = scroll_of("wide");
    (void)event;
    (void)user_data;
    scroll_to("wide", 0.0f, wide.top);
    refresh();
}

static void on_to_right(KuiEvent* event, void* user_data) {
    const KxScroll wide = scroll_of("wide");
    (void)event;
    (void)user_data;
    scroll_to("wide", wide.scroll_width, wide.top);
    refresh();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    dark = strcmp(current, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    refresh();
    return kuex_on(g_doc, "list", "scroll", on_list_scroll, NULL) ||
           kuex_on(g_doc, "wide", "scroll", on_wide_scroll, NULL) ||
           kuex_on(g_doc, "toTop", "click", on_to_top, NULL) || kuex_on(g_doc, "toItem", "click", on_to_item, NULL) ||
           kuex_on(g_doc, "toBottom", "click", on_to_bottom, NULL) || kuex_on(g_doc, "plus", "click", on_plus, NULL) ||
           kuex_on(g_doc, "toLeft", "click", on_to_left, NULL) || kuex_on(g_doc, "toRight", "click", on_to_right, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_15_scroll",
    "KUI — Scroll",
    800, 600,
    0,
    "native/html/15_scroll/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
