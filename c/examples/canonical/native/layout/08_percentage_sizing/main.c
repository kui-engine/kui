/* native/layout/08_percentage_sizing (C version). Same page (examples/native/layout/08_percentage_sizing/page.html, shared
 * by every language) and the same host logic as the C++ master (main.cpp next to that page): #pc is the container (its
 * width and height come from the drop-downs), #pk is its child (width / height / padding-top / margin-left are all
 * percentages) and #pg is the small square inside #pk (50% of #pk's content width). A percentage is always taken against the
 * containing block, but the base differs: width, margin and padding use the containing block's width, height uses its
 * height (and counts as auto when that height is auto). The host writes the sliders and drop-downs as inline styles, then
 * reads the real result back once the engine has laid the page out, next to the rule that applies.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_cw[KX_VALUE_CAP] = "320px";
static char g_ch[KX_VALUE_CAP] = "200px";
static int g_w = 50;
static int g_h = 50;
static int g_pad = 10;
static int g_ml = 5;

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

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* Writes "<value>%" into the element with that id. */
static void set_percent(const char* id, int value) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d%%", value);
    kuex_set_text(g_doc, id, text);
}

/* Reads the real result the engine laid out, next to the rule that applies. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    const KuiRect pc = bounds_of("pc");
    const KuiRect pk = bounds_of("pk");
    const KuiRect pg = bounds_of("pg");

    snprintf(text, sizeof text, "%d px", rounded(pk.width));
    kuex_set_text(g_doc, "rWidth", text);
    snprintf(text, sizeof text, "%d px", rounded(pg.width));
    kuex_set_text(g_doc, "rInner", text);
    snprintf(text, sizeof text, "%d px", rounded(pk.height));
    kuex_set_text(g_doc, "rHeight", text);
    if (strcmp(g_ch, "auto") == 0) {
        kuex_set_text(g_doc, "rHeightBy", "auto (percentage ignored)");
    } else {
        snprintf(text, sizeof text, "%d%% of %d px", g_h, rounded(pc.height));
        kuex_set_text(g_doc, "rHeightBy", text);
    }
    snprintf(text, sizeof text, "%d px = %d%% of the width (%d px)", rounded(pg.y - pk.y), g_pad, rounded(pc.width));
    kuex_set_text(g_doc, "rPad", text);
    snprintf(text, sizeof text, "%d px", rounded(pk.x - pc.x));
    kuex_set_text(g_doc, "rMargin", text);
}

/* Writes the state as inline styles (long-hand only: shorthands rewritten at run time have a registered defect), then
 * reads the result back. */
static void update(void) {
    char text[KX_VALUE_CAP];

    kuex_set_style(g_doc, "pc", "width", g_cw);
    kuex_set_style(g_doc, "pc", "height", g_ch);
    snprintf(text, sizeof text, "%d%%", g_w);
    kuex_set_style(g_doc, "pk", "width", text);
    snprintf(text, sizeof text, "%d%%", g_h);
    kuex_set_style(g_doc, "pk", "height", text);
    snprintf(text, sizeof text, "%d%%", g_pad);
    kuex_set_style(g_doc, "pk", "padding-top", text);
    snprintf(text, sizeof text, "%d%%", g_ml);
    kuex_set_style(g_doc, "pk", "margin-left", text);
    refresh();
}

static void on_cw(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "cw", g_cw, sizeof g_cw);
    update();
}

static void on_ch(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "ch", g_ch, sizeof g_ch);
    update();
}

static void on_w(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_w = control_int("w");
    set_percent("wValue", g_w);
    update();
}

static void on_h(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_h = control_int("h");
    set_percent("hValue", g_h);
    update();
}

static void on_pad(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_pad = control_int("pad");
    set_percent("padValue", g_pad);
    update();
}

static void on_ml(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_ml = control_int("ml");
    set_percent("mlValue", g_ml);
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
    return kuex_on(g_doc, "cw", "change", on_cw, NULL) || kuex_on(g_doc, "ch", "change", on_ch, NULL) ||
           kuex_on(g_doc, "w", "input", on_w, NULL) || kuex_on(g_doc, "h", "input", on_h, NULL) ||
           kuex_on(g_doc, "pad", "input", on_pad, NULL) || kuex_on(g_doc, "ml", "input", on_ml, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_08_percentage_sizing",
    "KUI — Percentage Sizing",
    800, 600,
    0,
    "native/layout/08_percentage_sizing/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
