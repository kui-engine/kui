/* native/layout/01_block_flow (C version). Same page (examples/native/layout/01_block_flow/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #wrap is the parent element holding
 * block A and block B, #bC is the block after it. Three sliders write A's margin-bottom, B's margin-top and A's
 * margin-top, "Parent padding" gives the parent an 8px padding, "Parent display" switches it between block and a column
 * flex container (flex items' margins do not collapse), and the C width slider and the max-width drop-down write #bC's
 * width / max-width. The host reads the real result back once the engine has laid the page out: the gap between A and B,
 * where A sits inside the parent, where the parent sits inside the stage, and C's width (getBoundingClientRect).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_ma = 24;
static int g_mb = 16;
static int g_mt = 16;
static int g_pad = 0;
static char g_disp[KX_VALUE_CAP] = "block";
static int g_wc = 60;
static char g_maxc[KX_VALUE_CAP] = "none";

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

/* Sets the text of #id to "<value><unit>" (the unit is "px" or "%", no space). */
static void set_value_text(const char* id, int value, const char* unit) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d%s", value, unit);
    kuex_set_text(g_doc, id, text);
}

/* Sets the text of #id to "<value> px" (a space before px, the way the readings are written). */
static void set_reading(const char* id, int value) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d px", value);
    kuex_set_text(g_doc, id, text);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    const KuiRect stage = bounds_of("stage");
    const KuiRect wrap = bounds_of("wrap");
    const KuiRect a = bounds_of("bA");
    const KuiRect b = bounds_of("bB");
    const KuiRect c = bounds_of("bC");
    const float a_bottom = a.y + a.height;
    char text[KX_VALUE_CAP * 2];
    set_reading("rGap", rounded(b.y) - rounded(a_bottom));
    set_reading("rIn", rounded(a.y) - rounded(wrap.y));
    set_reading("rOut", rounded(wrap.y) - rounded(stage.y));
    snprintf(text, sizeof text, "%d px of %d px", rounded(c.width), rounded(wrap.width));
    kuex_set_text(g_doc, "rC", text);
}

/* Writes the state as the blocks' inline styles, then reads the result back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    snprintf(size, sizeof size, "%dpx", g_ma);
    kuex_set_style(g_doc, "bA", "margin-bottom", size);
    snprintf(size, sizeof size, "%dpx", g_mt);
    kuex_set_style(g_doc, "bA", "margin-top", size);
    snprintf(size, sizeof size, "%dpx", g_mb);
    kuex_set_style(g_doc, "bB", "margin-top", size);
    kuex_set_style(g_doc, "wrap", "padding", g_pad ? "8px 0" : "0");
    kuex_set_style(g_doc, "wrap", "display", strcmp(g_disp, "flex") == 0 ? "flex" : "block");
    kuex_set_style(g_doc, "wrap", "flex-direction", "column");
    snprintf(size, sizeof size, "%d%%", g_wc);
    kuex_set_style(g_doc, "bC", "width", size);
    kuex_set_style(g_doc, "bC", "max-width", g_maxc);
    refresh();
}

static void on_ma(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_ma = control_int("mA");
    set_value_text("mAValue", g_ma, "px");
    update();
}

static void on_mb(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_mb = control_int("mB");
    set_value_text("mBValue", g_mb, "px");
    update();
}

static void on_mt(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_mt = control_int("mT");
    set_value_text("mTValue", g_mt, "px");
    update();
}

static void on_pad(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_pad = is_checked("pad");
    update();
}

static void on_disp(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "disp", g_disp, sizeof g_disp);
    update();
}

static void on_wc(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_wc = control_int("wC");
    set_value_text("wCValue", g_wc, "%");
    update();
}

static void on_maxc(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "maxC", g_maxc, sizeof g_maxc);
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
    return kuex_on(g_doc, "mA", "input", on_ma, NULL) || kuex_on(g_doc, "mB", "input", on_mb, NULL) ||
           kuex_on(g_doc, "mT", "input", on_mt, NULL) || kuex_on(g_doc, "pad", "change", on_pad, NULL) ||
           kuex_on(g_doc, "disp", "change", on_disp, NULL) || kuex_on(g_doc, "wC", "input", on_wc, NULL) ||
           kuex_on(g_doc, "maxC", "change", on_maxc, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_01_block_flow",
    "KUI — Block Flow",
    800, 600,
    0,
    "native/layout/01_block_flow/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
