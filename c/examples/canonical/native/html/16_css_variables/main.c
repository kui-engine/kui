/* native/html/16_css_variables (C version). Same page (examples/native/html/16_css_variables/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page's #scope is a "small app
 * preview" whose --primary / --primary-dark / --bg / --surface / --text / --radius / --gap are defined on itself; the
 * card, the swatches, the button and the note all read them with var() (the button radius is calc(var(--radius) / 2), the
 * note colour is var(--missing, #f59e0b) where --missing is not defined, so the fallback is used). The controls on the
 * right write the palette (pal-* classes redefine --primary / --primary-dark), the radius and the gap (inline custom
 * properties --radius / --gap) to #scope, and "Dark scope" adds the theme-dark class (which redefines the same variables
 * on that subtree). The readings on the left are what the engine resolved var() to: how far the card's content sits from
 * the card's left edge (= --gap), the card and button radii, the button colour and the note colour.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_CLASS_CAP 96
#define KX_STYLE_CAP 128

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_palette[KX_VALUE_CAP] = "blue";
static int g_radius = 12;
static int g_gap = 16;
static int g_dark = 0;

static int rounded(float value) { return (int)lround((double)value); }

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* The left edge (x of the bounding rect) of the element with that id (0 when it is missing). */
static float left_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return 0.0f;
    (void)kui_element_get_bounding_rect(element, &rect);
    kui_element_release(element);
    return rect.x;
}

/* The computed value of a property on the element with that id (empty when it is missing). */
static void computed(const char* id, const char* property, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (!element) return;
    if (kui_element_get_computed_style_value(element, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(element);
}

/* Reads one computed value into the table cell with that id. */
static void show_computed(const char* cell_id, const char* source_id, const char* property) {
    char value[KX_STYLE_CAP];
    computed(source_id, property, value, sizeof value);
    kuex_set_text(g_doc, cell_id, value);
}

/* What the engine resolved var() to. */
static void refresh(void) {
    char text[KX_VALUE_CAP];
    const float inset = left_of("pvTitle") - left_of("pvCard");
    snprintf(text, sizeof text, "%dpx", rounded(inset));
    kuex_set_text(g_doc, "vGap", text);
    show_computed("vRadius", "pvCard", "border-top-left-radius");
    show_computed("vBtnRadius", "pvBtn", "border-top-left-radius");
    show_computed("vPrimary", "pvBtn", "background-color");
    show_computed("vNote", "pvNote", "color");
}

/* Writes the state to #scope: the class names decide the palette and the light / dark scope, the inline custom properties
 * decide the radius and the gap. */
static void update(void) {
    char classes[KX_CLASS_CAP];
    char px[KX_VALUE_CAP];
    size_t used = 0;
    used += (size_t)snprintf(classes + used, sizeof classes - used, "scope");
    if (g_dark) used += (size_t)snprintf(classes + used, sizeof classes - used, " theme-dark");
    if (strcmp(g_palette, "blue") != 0) {
        used += (size_t)snprintf(classes + used, sizeof classes - used, " pal-%s", g_palette);
    }
    kuex_set_class(g_doc, "scope", classes);
    snprintf(px, sizeof px, "%dpx", g_radius);
    kuex_set_style(g_doc, "scope", "--radius", px);
    snprintf(px, sizeof px, "%dpx", g_gap);
    kuex_set_style(g_doc, "scope", "--gap", px);
    refresh();
}

static void on_palette(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "palette", g_palette, sizeof g_palette);
    update();
}

static void on_radius(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "radius", value, sizeof value);
    g_radius = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_radius);
    kuex_set_text(g_doc, "radiusValue", px);
    update();
}

static void on_gap(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "gap", value, sizeof value);
    g_gap = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_gap);
    kuex_set_text(g_doc, "gapValue", px);
    update();
}

static void on_dark(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_dark = is_checked("darkScope");
    update();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens (the
 * preview's own variables are not affected by it). */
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
    return kuex_on(g_doc, "palette", "change", on_palette, NULL) ||
           kuex_on(g_doc, "radius", "input", on_radius, NULL) ||
           kuex_on(g_doc, "gap", "input", on_gap, NULL) ||
           kuex_on(g_doc, "darkScope", "change", on_dark, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_16_css_variables",
    "KUI — CSS Variables",
    800, 600,
    0,
    "native/html/16_css_variables/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
