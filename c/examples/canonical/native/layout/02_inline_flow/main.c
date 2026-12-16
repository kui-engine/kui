/* native/layout/02_inline_flow (C version). Same page (examples/native/layout/02_inline_flow/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #line is a fixed-line-height
 * container holding six inline-blocks of different sizes (A to F, ids ib1 .. ib6) and a few words. The slider writes the
 * container's width, the two drop-downs write the container's line-height and the boxes' vertical-align, and the check
 * box switches white-space: nowrap. The host reads the real result back once the engine has laid the page out: the number
 * of lines (a box whose left edge no longer grows has wrapped), the container height and the six boxes' tops relative to
 * the container's top (getBoundingClientRect).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

static const char* const k_box_ids[6] = {"ib1", "ib2", "ib3", "ib4", "ib5", "ib6"};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_lw = 400;
static char g_va[KX_VALUE_CAP] = "baseline";
static char g_lh[KX_VALUE_CAP] = "20px";
static int g_nowrap = 0;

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

/* Reads the real result the engine laid out. */
static void refresh(void) {
    const KuiRect line = bounds_of("line");
    int lines = 1;
    int previous_left = 0;
    char tops[128];
    size_t used = 0;
    char text[KX_VALUE_CAP];
    int i;
    tops[0] = '\0';
    for (i = 0; i < 6; ++i) {
        const KuiRect box = bounds_of(k_box_ids[i]);
        const int left = rounded(box.x);
        int written;
        if (i > 0 && left <= previous_left) ++lines;
        previous_left = left;
        written = snprintf(tops + used, sizeof tops - used, "%s%d", i > 0 ? " · " : "",
                           rounded(box.y) - rounded(line.y));
        if (written > 0 && (size_t)written < sizeof tops - used) used += (size_t)written;
    }
    snprintf(text, sizeof text, "%d", lines);
    kuex_set_text(g_doc, "rLines", text);
    snprintf(text, sizeof text, "%d px", rounded(line.height));
    kuex_set_text(g_doc, "rHeight", text);
    kuex_set_text(g_doc, "rTops", tops);
}

/* Writes the state as the container's and the boxes' inline styles, then reads the result back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    int i;
    snprintf(size, sizeof size, "%dpx", g_lw);
    kuex_set_style(g_doc, "line", "width", size);
    kuex_set_style(g_doc, "line", "line-height", g_lh);
    kuex_set_style(g_doc, "line", "white-space", g_nowrap ? "nowrap" : "normal");
    for (i = 0; i < 6; ++i) kuex_set_style(g_doc, k_box_ids[i], "vertical-align", g_va);
    refresh();
}

static void on_lw(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "lw", value, sizeof value);
    g_lw = atoi(value);
    snprintf(text, sizeof text, "%dpx", g_lw);
    kuex_set_text(g_doc, "lwValue", text);
    update();
}

static void on_va(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "va", g_va, sizeof g_va);
    update();
}

static void on_lh(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "lh", g_lh, sizeof g_lh);
    update();
}

static void on_nowrap(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_nowrap = is_checked("nowrap");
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
    return kuex_on(g_doc, "lw", "input", on_lw, NULL) || kuex_on(g_doc, "va", "change", on_va, NULL) ||
           kuex_on(g_doc, "lh", "change", on_lh, NULL) || kuex_on(g_doc, "nowrap", "change", on_nowrap, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_02_inline_flow",
    "KUI — Inline Flow",
    800, 600,
    0,
    "native/layout/02_inline_flow/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
