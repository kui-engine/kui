/* native/layout/09_auto_margins (C version). Same page (examples/native/layout/09_auto_margins/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): an auto margin takes the free space on
 * its side. #bk is a fixed-width block in the block flow (auto on both sides centres it, auto on one side pushes it to the
 * other; with auto on all four sides the vertical ones do nothing), #fa / #fb / #fc are three items in a flex row (the auto
 * margins of B and C eat the free space on the main axis) and #vb is the only item of another flex container (auto margins
 * push it to the bottom / to the right, or centre it in both directions). The drop-downs and the slider change the margins;
 * the host writes them as inline styles (long-hand only), then reads the real positions back once the engine has laid the
 * page out.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_blk[KX_VALUE_CAP] = "none";
static int g_bw = 160;
static char g_fx[KX_VALUE_CAP] = "none";
static char g_cx[KX_VALUE_CAP] = "none";

static int rounded(float value) { return (int)lround((double)value); }

static int is(const char* value, const char* expected) { return strcmp(value, expected) == 0; }

static const char* auto_if(int on) { return on ? "auto" : "0px"; }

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

/* The four margins as long-hands (shorthands rewritten at run time have a registered defect): "auto" where the flag is
 * set, "0px" elsewhere. */
static void set_margins(const char* id, int top, int right, int bottom, int left) {
    kuex_set_style(g_doc, id, "margin-top", auto_if(top));
    kuex_set_style(g_doc, id, "margin-right", auto_if(right));
    kuex_set_style(g_doc, id, "margin-bottom", auto_if(bottom));
    kuex_set_style(g_doc, id, "margin-left", auto_if(left));
}

/* Reads the real positions the engine laid out. */
static void refresh(void) {
    char text[KX_TEXT_CAP];

    const KuiRect d1 = bounds_of("d1");
    const KuiRect bk = bounds_of("bk");
    snprintf(text, sizeof text, "%d / %d px", rounded(bk.x - d1.x), rounded((d1.x + d1.width) - (bk.x + bk.width)));
    kuex_set_text(g_doc, "rBlockX", text);
    snprintf(text, sizeof text, "%d / %d px", rounded(bk.y - d1.y), rounded((d1.y + d1.height) - (bk.y + bk.height)));
    kuex_set_text(g_doc, "rBlockY", text);

    {
        const KuiRect d2 = bounds_of("d2");
        const KuiRect fa = bounds_of("fa");
        const KuiRect fb = bounds_of("fb");
        const KuiRect fc = bounds_of("fc");
        snprintf(text, sizeof text, "%d · %d · %d px", rounded(fa.x - d2.x), rounded(fb.x - d2.x),
                 rounded(fc.x - d2.x));
        kuex_set_text(g_doc, "rFlex", text);
    }

    {
        const KuiRect d3 = bounds_of("d3");
        const KuiRect vb = bounds_of("vb");
        snprintf(text, sizeof text, "x %d · y %d px", rounded(vb.x - d3.x), rounded(vb.y - d3.y));
        kuex_set_text(g_doc, "rItem", text);
    }
}

/* Writes the state as inline styles, then reads the result back. */
static void update(void) {
    char text[KX_VALUE_CAP];
    const int left = is(g_blk, "left") || is(g_blk, "both") || is(g_blk, "all");
    const int right = is(g_blk, "right") || is(g_blk, "both") || is(g_blk, "all");
    const int vertical = is(g_blk, "all");
    const int all = is(g_cx, "all");

    set_margins("bk", vertical, right, vertical, left);
    snprintf(text, sizeof text, "%dpx", g_bw);
    kuex_set_style(g_doc, "bk", "width", text);

    set_margins("fa", 0, 0, 0, 0);
    set_margins("fb", 0, is(g_fx, "bboth"), 0, is(g_fx, "b") || is(g_fx, "bboth"));
    set_margins("fc", 0, 0, 0, is(g_fx, "c"));

    set_margins("vb", is(g_cx, "top") || all, all, all, is(g_cx, "left") || all);
    refresh();
}

static void on_blk(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "blk", g_blk, sizeof g_blk);
    update();
}

static void on_bw(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_bw = control_int("bw");
    snprintf(text, sizeof text, "%dpx", g_bw);
    kuex_set_text(g_doc, "bwValue", text);
    update();
}

static void on_fx(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "fx", g_fx, sizeof g_fx);
    update();
}

static void on_cx(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "cx", g_cx, sizeof g_cx);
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
    return kuex_on(g_doc, "blk", "change", on_blk, NULL) || kuex_on(g_doc, "bw", "input", on_bw, NULL) ||
           kuex_on(g_doc, "fx", "change", on_fx, NULL) || kuex_on(g_doc, "cx", "change", on_cx, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_09_auto_margins",
    "KUI — Auto Margins",
    800, 600,
    0,
    "native/layout/09_auto_margins/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
