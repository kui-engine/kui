/* native/layout/04_multi_column (C version). Same page (examples/native/layout/04_multi_column/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #cols is the multi-column container
 * holding a heading #c1 and three paragraphs. The drop-down switches between column-count and column-width (120px / 180px,
 * the width decides the number of columns), the sliders write column-count and column-gap, and the check box writes the
 * column rule. Multi-column is outside KUI's supported scope: what the engine gets right is the column width (the heading
 * #c1 is never broken, so its width is the column width) and the number of columns, while how the text is balanced and
 * broken across the columns is not exactly a browser's. So the host only reads back the real column width and the column
 * count derived from the column width and gap; the container height and which column the text lands in are not read.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_mode[KX_VALUE_CAP] = "count";
static int g_count = 3;
static int g_gap = 16;
static int g_rule = 0;

static int rounded(float value) { return (int)lround((double)value); }

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    if (kui_element_get_bounding_rect(element, &rect) != KUI_OK) {
        rect.x = rect.y = rect.width = rect.height = 0.0f;
    }
    kui_element_release(element);
    return rect;
}

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* Reads the real result the engine laid out: the column width is the heading's width; the number of columns is
 * (container width + gap) / (column width + gap), rounded. */
static void refresh(void) {
    const int column_width = rounded(bounds_of("c1").width);
    const int container_width = rounded(bounds_of("cols").width);
    const long columns = lround((double)(container_width + g_gap) / (double)(column_width + g_gap));
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d px", column_width);
    kuex_set_text(g_doc, "rWidth", text);
    snprintf(text, sizeof text, "%ld", columns);
    kuex_set_text(g_doc, "rCount", text);
}

/* Writes the state as the container's inline styles, then reads the result back. */
static void update(void) {
    char value[KX_VALUE_CAP];
    const int by_count = strcmp(g_mode, "count") == 0;
    snprintf(value, sizeof value, "%d", g_count);
    kuex_set_style(g_doc, "cols", "column-count", by_count ? value : "auto");
    kuex_set_style(g_doc, "cols", "column-width", by_count ? "auto" : (strcmp(g_mode, "w120") == 0 ? "120px" : "180px"));
    snprintf(value, sizeof value, "%dpx", g_gap);
    kuex_set_style(g_doc, "cols", "column-gap", value);
    kuex_set_style(g_doc, "cols", "column-rule", g_rule ? "2px solid #f59e0b" : "none");
    refresh();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mode", g_mode, sizeof g_mode);
    update();
}

static void on_count(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_count = control_int("count");
    snprintf(text, sizeof text, "%d", g_count);
    kuex_set_text(g_doc, "countValue", text);
    update();
}

static void on_gap(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_gap = control_int("gap");
    snprintf(text, sizeof text, "%dpx", g_gap);
    kuex_set_text(g_doc, "gapValue", text);
    update();
}

static void on_rule(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_rule = is_checked("rule");
    update();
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
    return kuex_on(g_doc, "mode", "change", on_mode, NULL) || kuex_on(g_doc, "count", "input", on_count, NULL) ||
           kuex_on(g_doc, "gap", "input", on_gap, NULL) || kuex_on(g_doc, "rule", "change", on_rule, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_04_multi_column",
    "KUI — Multi-Column",
    800, 600,
    0,
    "native/layout/04_multi_column/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
