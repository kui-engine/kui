/* native/html/10_positioning (C version). Same page (examples/native/html/10_positioning/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page has a scrollable container
 * #sc (240px high) holding a position: relative #track; the box being positioned, #subject, sits in #track and is followed
 * by a #marker that stays in normal flow. The drop-down and the sliders on the right write position / top / left as
 * #subject's inline style and then scroll #sc to the chosen offset; the host reads the real positions back after the engine
 * has laid the page out: where the subject is relative to the container and to the window, where #marker is in the
 * container (when the subject leaves the flow the marker moves up), and the scroll position with the largest scroll
 * position. The container scrolling by itself (wheel / dragging the scroll bar) reads everything again.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_position[KX_VALUE_CAP] = "static";
static int g_top = 20;
static int g_left = 20;
static int g_scroll_to = 0;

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

/* "x <x>  y <y>": the two numbers are separated by two spaces. */
static void set_pair(const char* id, int x, int y) {
    char text[64];
    snprintf(text, sizeof text, "x %d  y %d", x, y);
    kuex_set_text(g_doc, id, text);
}

/* Reads the positions the engine laid out. */
static void refresh(void) {
    const KuiRect box = bounds_of("sc");
    const KuiRect subject = bounds_of("subject");
    const KuiRect marker = bounds_of("marker");
    KuiElement* scroller = kuex_by_id(g_doc, "sc");
    float scroll_left = 0.0f, scroll_top = 0.0f, scroll_width = 0.0f, scroll_height = 0.0f;
    float client_left = 0.0f, client_top = 0.0f, client_width = 0.0f, client_height = 0.0f;
    char text[64];
    set_pair("inBox", rounded(subject.x - box.x), rounded(subject.y - box.y));
    set_pair("inWin", rounded(subject.x), rounded(subject.y));
    snprintf(text, sizeof text, "%d", rounded(marker.y - box.y));
    kuex_set_text(g_doc, "markerY", text);
    if (scroller) {
        if (kui_element_get_scroll_metrics(scroller, &scroll_left, &scroll_top, &scroll_width, &scroll_height) !=
            KUI_OK) {
            scroll_top = scroll_height = 0.0f;
        }
        if (kui_element_get_client_metrics(scroller, &client_left, &client_top, &client_width, &client_height) !=
            KUI_OK) {
            client_height = 0.0f;
        }
        kui_element_release(scroller);
    }
    snprintf(text, sizeof text, "%d / %d", rounded(scroll_top), rounded(scroll_height - client_height));
    kuex_set_text(g_doc, "scroll", text);
}

/* Writes the state as the subject's inline style, scrolls the container to its position, then reads everything back. */
static void update(void) {
    char px[KX_VALUE_CAP + 4];
    char css[160];
    KuiElement* scroller;
    kuex_set_style(g_doc, "subject", "position", g_position);
    snprintf(px, sizeof px, "%dpx", g_top);
    kuex_set_style(g_doc, "subject", "top", px);
    snprintf(px, sizeof px, "%dpx", g_left);
    kuex_set_style(g_doc, "subject", "left", px);
    if (strcmp(g_position, "static") == 0) {
        snprintf(css, sizeof css, "position: %s", g_position);
    } else {
        snprintf(css, sizeof css, "position: %s; top: %dpx; left: %dpx", g_position, g_top, g_left);
    }
    kuex_set_text(g_doc, "css", css);
    scroller = kuex_by_id(g_doc, "sc");
    if (scroller) {
        /* The scroll event this fires reads the page again (on_scroll); no handle is kept in use meanwhile. */
        kui_element_set_scroll_position(scroller, 0.0f, (float)g_scroll_to);
        kui_element_release(scroller);
    }
    refresh();
}

static void on_position(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "position", g_position, sizeof g_position);
    update();
}

static void on_top(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "top", value, sizeof value);
    g_top = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_top);
    kuex_set_text(g_doc, "topValue", px);
    update();
}

static void on_left(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "left", value, sizeof value);
    g_left = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_left);
    kuex_set_text(g_doc, "leftValue", px);
    update();
}

static void on_scroll_to(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "scrollTo", value, sizeof value);
    g_scroll_to = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_scroll_to);
    kuex_set_text(g_doc, "scrollValue", px);
    update();
}

/* The user scrolls the container (wheel / dragging the scroll bar): the readings follow. */
static void on_scroll(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --po-ink token. */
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
    update();
    return kuex_on(g_doc, "position", "change", on_position, NULL) || kuex_on(g_doc, "top", "input", on_top, NULL) ||
           kuex_on(g_doc, "left", "input", on_left, NULL) || kuex_on(g_doc, "scrollTo", "input", on_scroll_to, NULL) ||
           kuex_on(g_doc, "sc", "scroll", on_scroll, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_10_positioning",
    "KUI — Positioning",
    800, 600,
    0,
    "native/html/10_positioning/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
