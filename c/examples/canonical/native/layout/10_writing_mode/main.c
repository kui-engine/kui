/* native/layout/10_writing_mode (C version). Same page (examples/native/layout/10_writing_mode/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #w1 .. #w3 are three inline blocks that
 * each hold one Latin word (#wm is their container). The drop-down changes the writing-mode of the three words (horizontal /
 * vertical right-to-left / vertical left-to-right), the slider changes the line-height of #wm (the thickness of one line);
 * the host writes them as inline styles, then reads the real size the engine laid out: the width x height of each word's
 * box, which way the text runs (inferred from whether the first box is wider than tall) and the line thickness (the
 * narrower side of the box, which should equal the line-height). Vertical writing is out of KUI's scope (ADR-001 D-01):
 * only a block of plain text can turn vertical, a block with an inline element or a line break stays horizontal, and there
 * is no text-orientation, so the page only holds single Latin words and the host reads box sizes.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_mode[KX_VALUE_CAP] = "horizontal-tb";
static int g_lh = 28;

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

/* "<w> x <h> px" (the sign is U+00D7). */
static void size_text(char* out, size_t capacity, float width, float height) {
    snprintf(out, capacity, "%d \xC3\x97 %d px", rounded(width), rounded(height));
}

/* Reads the real size the engine laid out. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    const KuiRect w1 = bounds_of("w1");
    const KuiRect w2 = bounds_of("w2");
    const KuiRect w3 = bounds_of("w3");

    size_text(text, sizeof text, w1.width, w1.height);
    kuex_set_text(g_doc, "rW1", text);
    size_text(text, sizeof text, w2.width, w2.height);
    kuex_set_text(g_doc, "rW2", text);
    size_text(text, sizeof text, w3.width, w3.height);
    kuex_set_text(g_doc, "rW3", text);
    kuex_set_text(g_doc, "rRuns", w1.width > w1.height ? "left to right" : "top to bottom");
    snprintf(text, sizeof text, "%d px", rounded(w1.height < w1.width ? w1.height : w1.width));
    kuex_set_text(g_doc, "rThick", text);
}

/* Writes the state as inline styles, then reads the result back. */
static void update(void) {
    char text[KX_VALUE_CAP];
    kuex_set_style(g_doc, "w1", "writing-mode", g_mode);
    kuex_set_style(g_doc, "w2", "writing-mode", g_mode);
    kuex_set_style(g_doc, "w3", "writing-mode", g_mode);
    snprintf(text, sizeof text, "%dpx", g_lh);
    kuex_set_style(g_doc, "wm", "line-height", text);
    refresh();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mode", g_mode, sizeof g_mode);
    update();
}

static void on_lh(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_lh = control_int("lh");
    snprintf(text, sizeof text, "%dpx", g_lh);
    kuex_set_text(g_doc, "lhValue", text);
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
    return kuex_on(g_doc, "mode", "change", on_mode, NULL) || kuex_on(g_doc, "lh", "input", on_lh, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_10_writing_mode",
    "KUI — Writing Mode",
    800, 600,
    0,
    "native/layout/10_writing_mode/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
