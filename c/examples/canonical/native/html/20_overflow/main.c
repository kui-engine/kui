/* native/html/20_overflow (C version). Same page (examples/native/html/20_overflow/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): #oBox is a 200 x 120 box holding a resizable
 * grid #oContent (the two sliders change its width and height; the content only overflows when it is bigger than the
 * box). Two drop-downs write overflow-x / overflow-y (visible / hidden / scroll / auto / clip) as the inline style of
 * #oBox, and Round clip gives it a 50% border-radius (once overflow is not visible the content is clipped by the rounded
 * corners). The host reads the real result back once the engine has laid the page out: whether scroll bars showed up (the
 * box's border-box size minus clientWidth / clientHeight is not zero when a bar took room), the content's scroll size
 * (scrollWidth x scrollHeight) and whether it is scrolled to the end. To end / To start scroll by code; wheel and
 * scroll-bar scrolling fire the scroll event (it does not bubble, so the listener sits on the box itself), which
 * refreshes the readings too.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_ox[KX_VALUE_CAP] = "auto";
static char g_oy[KX_VALUE_CAP] = "auto";
static int g_cw = 280;
static int g_ch = 150;
static int g_round = 0;

static int rounded(float value) { return (int)lround((double)value); }

static const char* yes_no(int value) { return value ? "yes" : "no"; }

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* Four numbers the engine reports for #oBox: the scroll position (left, top) and the whole scrollable extent
 * (width, height), or the client area (width, height). */
typedef struct {
    float left, top, width, height;
} KxMetrics;

/* The bounding rect of #oBox (all zero when it is missing). */
static KuiRect box_bounds(void) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, "oBox");
    if (!element) return rect;
    if (kui_element_get_bounding_rect(element, &rect) != KUI_OK) {
        rect.x = rect.y = rect.width = rect.height = 0.0f;
    }
    kui_element_release(element);
    return rect;
}

/* #oBox's visible area (clientWidth / clientHeight, whole pixels; a rendered scroll bar is not part of it). */
static KxMetrics box_client(void) {
    KxMetrics metrics = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, "oBox");
    if (!element) return metrics;
    if (kui_element_get_client_metrics(element, &metrics.left, &metrics.top, &metrics.width, &metrics.height) !=
        KUI_OK) {
        metrics.left = metrics.top = metrics.width = metrics.height = 0.0f;
    }
    kui_element_release(element);
    return metrics;
}

/* #oBox's scroll position and its whole scrollable extent (scrollWidth / scrollHeight, whole pixels). */
static KxMetrics box_scroll(void) {
    KxMetrics metrics = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, "oBox");
    if (!element) return metrics;
    if (kui_element_get_scroll_metrics(element, &metrics.left, &metrics.top, &metrics.width, &metrics.height) !=
        KUI_OK) {
        metrics.left = metrics.top = metrics.width = metrics.height = 0.0f;
    }
    kui_element_release(element);
    return metrics;
}

/* Scrolls #oBox to (left, top); the engine clamps each to its largest position. The scroll event this fires reads the
 * page again (on_box_scroll) before the call returns, so nothing is held in global state meanwhile. */
static void box_scroll_to(float left, float top) {
    KuiElement* element = kuex_by_id(g_doc, "oBox");
    if (!element) return;
    (void)kui_element_set_scroll_position(element, left, top);
    kui_element_release(element);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    const KuiRect rect = box_bounds();
    const KxMetrics client = box_client();
    const KxMetrics scroll = box_scroll();
    const int vertical_bar = rounded(rect.width) - rounded(client.width) > 0;
    const int horizontal_bar = rounded(rect.height) - rounded(client.height) > 0;
    const int end_x = scroll.left + client.width >= scroll.width - 1.0f;
    const int end_y = scroll.top + client.height >= scroll.height - 1.0f;
    char text[64];
    snprintf(text, sizeof text, "%s · %s", yes_no(vertical_bar), yes_no(horizontal_bar));
    kuex_set_text(g_doc, "rBars", text);
    snprintf(text, sizeof text, "%d × %d", rounded(scroll.width), rounded(scroll.height));
    kuex_set_text(g_doc, "rScroll", text);
    snprintf(text, sizeof text, "%s · %s", yes_no(end_x), yes_no(end_y));
    kuex_set_text(g_doc, "rEnd", text);
}

/* Writes the state as #oBox's and #oContent's inline styles, then reads the result back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    kuex_set_style(g_doc, "oBox", "overflow-x", g_ox);
    kuex_set_style(g_doc, "oBox", "overflow-y", g_oy);
    kuex_set_style(g_doc, "oBox", "border-radius", g_round ? "50%" : "0");
    snprintf(size, sizeof size, "%dpx", g_cw);
    kuex_set_style(g_doc, "oContent", "width", size);
    snprintf(size, sizeof size, "%dpx", g_ch);
    kuex_set_style(g_doc, "oContent", "height", size);
    refresh();
}

static void on_ox(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "ox", g_ox, sizeof g_ox);
    update();
}

static void on_oy(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "oy", g_oy, sizeof g_oy);
    update();
}

static void on_cw(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "cw", value, sizeof value);
    g_cw = atoi(value);
    snprintf(text, sizeof text, "%dpx", g_cw);
    kuex_set_text(g_doc, "cwValue", text);
    update();
}

static void on_ch(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "ch", value, sizeof value);
    g_ch = atoi(value);
    snprintf(text, sizeof text, "%dpx", g_ch);
    kuex_set_text(g_doc, "chValue", text);
    update();
}

static void on_round(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_round = is_checked("round");
    update();
}

/* To end: horizontal first, then vertical, each set once to the whole extent (the engine clamps it to the largest
 * position). The vertical target is read after the horizontal scroll, which has already fired its scroll event. */
static void on_to_end(KuiEvent* event, void* user_data) {
    KxMetrics scroll = box_scroll();
    (void)event;
    (void)user_data;
    box_scroll_to(scroll.width, scroll.top);
    scroll = box_scroll();
    box_scroll_to(scroll.left, scroll.height);
    refresh();
}

static void on_to_start(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    box_scroll_to(0.0f, 0.0f);
    refresh();
}

/* The wheel / the scroll bar / the keys scroll the box: read everything again. */
static void on_box_scroll(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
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
    update();
    return kuex_on(g_doc, "ox", "change", on_ox, NULL) || kuex_on(g_doc, "oy", "change", on_oy, NULL) ||
           kuex_on(g_doc, "cw", "input", on_cw, NULL) || kuex_on(g_doc, "ch", "input", on_ch, NULL) ||
           kuex_on(g_doc, "round", "change", on_round, NULL) || kuex_on(g_doc, "toEnd", "click", on_to_end, NULL) ||
           kuex_on(g_doc, "toStart", "click", on_to_start, NULL) ||
           kuex_on(g_doc, "oBox", "scroll", on_box_scroll, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_20_overflow",
    "KUI — Overflow",
    800, 600,
    0,
    "native/html/20_overflow/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
