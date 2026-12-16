/* native/layout/07_calc_values (C version). Same page (examples/native/layout/07_calc_values/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #cb is a bar whose width is
 * calc(<percentage> +/- <pixels>) of its container #cwWrap; #sbSide is a fixed-width sidebar and #sbMain fills the rest
 * with calc(100% - <sidebar width>); #t1..#t3 are three equal columns of calc((100% - 2 * <gap>) / 3). The sliders and
 * the drop-down give those numbers, the host writes them as inline styles and then reads the real widths back once the
 * engine has laid the page out, next to what the formula gives by hand (when the two agree calc() is doing its job).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_a = 50;
static char g_op[KX_VALUE_CAP] = "+";
static int g_b = 20;
static int g_sb = 160;
static int g_gap = 16;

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

/* Reads the real result the engine laid out, next to the number the formula gives by hand. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    const KuiRect wrap = bounds_of("cwWrap");
    const KuiRect bar = bounds_of("cb");
    const double bar_by_hand = wrap.width * g_a / 100.0 + (strcmp(g_op, "+") == 0 ? g_b : -g_b);
    const KuiRect line = bounds_of("sbWrap");
    const KuiRect side = bounds_of("sbSide");
    const KuiRect main_part = bounds_of("sbMain");
    const KuiRect cols = bounds_of("trWrap");
    const KuiRect cell = bounds_of("t1");
    const double col_by_hand = (cols.width - 2.0 * g_gap) / 3.0;

    snprintf(text, sizeof text, "%d px", rounded(bar.width));
    kuex_set_text(g_doc, "rBar", text);
    snprintf(text, sizeof text, "%d%% of %d %s %d = %ld px", g_a, rounded(wrap.width), g_op, g_b, lround(bar_by_hand));
    kuex_set_text(g_doc, "rBarHand", text);

    snprintf(text, sizeof text, "%d + %d = %d px", rounded(side.width), rounded(main_part.width),
             rounded(side.width + main_part.width));
    kuex_set_text(g_doc, "rSb", text);
    kuex_set_text(g_doc, "rFill", fabsf((side.width + main_part.width) - line.width) < 0.5 ? "yes" : "no");

    snprintf(text, sizeof text, "%d px", rounded(cell.width));
    kuex_set_text(g_doc, "rCol", text);
    snprintf(text, sizeof text, "(%d - 2 \xC3\x97 %d) \xC3\xB7 3 = %ld px", rounded(cols.width), g_gap,
             lround(col_by_hand));
    kuex_set_text(g_doc, "rColHand", text);
}

/* Writes the state as inline styles (long-hand only: shorthands rewritten at run time have a registered defect), then
 * reads the result back. */
static void update(void) {
    char expr[KX_TEXT_CAP];
    char side[KX_VALUE_CAP];
    char gap[KX_VALUE_CAP];
    static const char* const k_cells[] = {"t1", "t2", "t3"};
    size_t i;

    snprintf(expr, sizeof expr, "calc(%d%% %s %dpx)", g_a, g_op, g_b);
    kuex_set_style(g_doc, "cb", "width", expr);
    kuex_set_text(g_doc, "cbLabel", expr);

    snprintf(side, sizeof side, "%dpx", g_sb);
    kuex_set_style(g_doc, "sbSide", "width", side);
    kuex_set_text(g_doc, "sbSide", side);
    snprintf(expr, sizeof expr, "calc(100%% - %dpx)", g_sb);
    kuex_set_style(g_doc, "sbMain", "width", expr);
    kuex_set_text(g_doc, "sbLabel", expr);

    snprintf(gap, sizeof gap, "%dpx", g_gap);
    kuex_set_style(g_doc, "trWrap", "column-gap", gap);
    snprintf(expr, sizeof expr, "calc((100%% - 2 * %dpx) / 3)", g_gap);
    for (i = 0; i < sizeof k_cells / sizeof k_cells[0]; i++) kuex_set_style(g_doc, k_cells[i], "width", expr);
    refresh();
}

static void on_a(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_a = control_int("a");
    snprintf(text, sizeof text, "%d%%", g_a);
    kuex_set_text(g_doc, "aValue", text);
    update();
}

static void on_op(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "op", g_op, sizeof g_op);
    update();
}

static void on_b(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_b = control_int("b");
    snprintf(text, sizeof text, "%dpx", g_b);
    kuex_set_text(g_doc, "bValue", text);
    update();
}

static void on_sb(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_sb = control_int("sb");
    snprintf(text, sizeof text, "%dpx", g_sb);
    kuex_set_text(g_doc, "sbValue", text);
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
    return kuex_on(g_doc, "a", "input", on_a, NULL) || kuex_on(g_doc, "op", "change", on_op, NULL) ||
           kuex_on(g_doc, "b", "input", on_b, NULL) || kuex_on(g_doc, "sb", "input", on_sb, NULL) ||
           kuex_on(g_doc, "gap", "input", on_gap, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_07_calc_values",
    "KUI — calc()",
    800, 600,
    0,
    "native/layout/07_calc_values/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
