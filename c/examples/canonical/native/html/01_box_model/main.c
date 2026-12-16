/* native/html/01_box_model (C version). Same page (examples/native/html/01_box_model/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): the page's #target has four layers (content,
 * padding, border, margin), and the controls on the right change its margin / border-width / padding / box-sizing /
 * border-style as inline styles. After every change the host reads the boxes the engine really laid out back into the
 * table: margin box = the bounding rect of #mlayer (it exactly wraps #target's margin), border box = the bounding rect of
 * #target, padding box / content box = the border box minus twice the computed border-left-width / padding-left. The sizes
 * in the table are read, not derived from a formula; the same width: 160px measures the content box under content-box
 * and the border box under border-box. Every change is logged (newest first, three lines).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_LOG_LINES 3
#define KX_LOG_LEN 80
#define KX_VALUE_CAP 32

typedef struct {
    const char* id;        /* the range input */
    const char* value_id;  /* the label that shows its value */
    const char* property;  /* the inline style property it writes on #target */
} KxSlider;

static const KxSlider k_sliders[] = {
    {"margin", "marginValue", "margin"},
    {"border", "borderValue", "border-width"},
    {"padding", "paddingValue", "padding"},
};

static KuiDocument* g_doc;
static int g_seq = 1; /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

static int rounded(float value) { return (int)lround((double)value); }

/* "<w> x <h>" with U+00D7 between the numbers. */
static void size_text(char* buf, size_t capacity, int w, int h) {
    snprintf(buf, capacity, "%d \xC3\x97 %d", w, h);
}

/* Writes "<w> x <h>" into the element with that id. */
static void show_size(const char* id, int w, int h) {
    char text[64];
    size_text(text, sizeof text, w, h);
    kuex_set_text(g_doc, id, text);
}

/* An element's computed pixel value ("8px" -> 8; 0 when the value is empty). */
static int computed_pixels(KuiElement* element, const char* property) {
    char value[64];
    size_t length = 0;
    value[0] = '\0';
    if (kui_element_get_computed_style_value(element, property, 0, value, sizeof value, &length) != KUI_OK) {
        value[0] = '\0';
    }
    value[sizeof value - 1] = '\0';
    return atoi(value);
}

/* Reads the boxes the engine laid out into the table; #content shows its own size. */
static void measure(void) {
    KuiElement* target = kuex_by_id(g_doc, "target");
    KuiElement* layer = kuex_by_id(g_doc, "mlayer");
    KuiRect margin = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiRect border = {0.0f, 0.0f, 0.0f, 0.0f};
    int border_width, padding;
    int m_w, m_h, b_w, b_h, p_w, p_h, c_w, c_h;
    if (!target || !layer) {
        if (target) kui_element_release(target);
        if (layer) kui_element_release(layer);
        return;
    }
    (void)kui_element_get_bounding_rect(layer, &margin);
    (void)kui_element_get_bounding_rect(target, &border);
    border_width = computed_pixels(target, "border-left-width");
    padding = computed_pixels(target, "padding-left");
    kui_element_release(target);
    kui_element_release(layer);
    m_w = rounded(margin.width);
    m_h = rounded(margin.height);
    b_w = rounded(border.width);
    b_h = rounded(border.height);
    p_w = b_w - 2 * border_width;
    p_h = b_h - 2 * border_width;
    c_w = p_w - 2 * padding;
    c_h = p_h - 2 * padding;
    show_size("mBox", m_w, m_h);
    show_size("bBox", b_w, b_h);
    show_size("pBox", p_w, p_h);
    show_size("cBox", c_w, c_h);
    show_size("content", c_w, c_h);
}

/* Which layer width: 160px measures follows box-sizing. */
static void show_sizing(const char* sizing) {
    int content_box = strcmp(sizing, "content-box") == 0;
    kuex_set_text(g_doc, "bHow", content_box ? "width + padding + border" : "width: 160px is this box");
    kuex_set_text(g_doc, "cHow", content_box ? "width: 160px is this box" : "border box - padding - border");
}

/* The three sliders: margin / border-width / padding in px; every change measures again. */
static void on_slider(KuiEvent* event, void* user_data) {
    const KxSlider* slider = (const KxSlider*)user_data;
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    char reason[96];
    (void)event;
    kuex_get_value(g_doc, slider->id, value, sizeof value);
    snprintf(px, sizeof px, "%spx", value);
    kuex_set_style(g_doc, "target", slider->property, px);
    kuex_set_text(g_doc, slider->value_id, px);
    measure();
    snprintf(reason, sizeof reason, "%s: %s", slider->property, px);
    push_log(reason);
}

static void on_sizing(KuiEvent* event, void* user_data) {
    char sizing[KX_VALUE_CAP];
    char reason[96];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "sizing", sizing, sizeof sizing);
    kuex_set_style(g_doc, "target", "box-sizing", sizing);
    show_sizing(sizing);
    measure();
    snprintf(reason, sizeof reason, "box-sizing: %s", sizing);
    push_log(reason);
}

static void on_border_style(KuiEvent* event, void* user_data) {
    char style[KX_VALUE_CAP];
    char reason[96];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "style", style, sizeof style);
    kuex_set_style(g_doc, "target", "border-style", style);
    measure();
    snprintf(reason, sizeof reason, "border-style: %s", style);
    push_log(reason);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --bm-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    char reason[32];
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
    snprintf(reason, sizeof reason, "theme: %s", dark ? "light" : "dark");
    push_log(reason);
}

static int ready(const KuiCExampleHost* host) {
    size_t i;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    measure();
    for (i = 0; i < sizeof k_sliders / sizeof k_sliders[0]; ++i) {
        if (kuex_on(g_doc, k_sliders[i].id, "input", on_slider, (void*)&k_sliders[i])) return 1;
    }
    return kuex_on(g_doc, "sizing", "change", on_sizing, NULL) ||
           kuex_on(g_doc, "style", "change", on_border_style, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_01_box_model",
    "KUI — Box Model",
    800, 600,
    0,
    "native/html/01_box_model/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
