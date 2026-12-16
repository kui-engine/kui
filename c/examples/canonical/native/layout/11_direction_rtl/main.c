/* native/layout/11_direction_rtl (C version). Same page (examples/native/layout/11_direction_rtl/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #rt is the sample container and the
 * drop-down changes its direction (ltr / rtl); every demo inherits it: the three flex items A / B / C in #fx, the three-column
 * grid #gd, the three inline blocks in a row #ib, a line of text #tx whose text-align keeps its default (start) (the second
 * drop-down picks Latin / Arabic / Hebrew / mixed text; the value of each option is the sentence itself and #txs is the text's
 * inline box) and the block #mi with margin-inline-start: 40px. The host writes the direction as the inline style of #rt, then
 * reads the real positions the engine laid out: how far each item (or the text, or the block) sits from the left edge of its
 * container. The sample sentences live in the page, so this file holds no non-ASCII sample text.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_dir[KX_VALUE_CAP] = "ltr";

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

/* How far three items sit from the left edge of their container: "<a> . <b> . <c> px" (the dot is U+00B7). */
static void offsets_text(char* out, size_t capacity, const char* container, const char* a, const char* b, const char* c) {
    const KuiRect box = bounds_of(container);
    const KuiRect ra = bounds_of(a);
    const KuiRect rb = bounds_of(b);
    const KuiRect rc = bounds_of(c);
    snprintf(out, capacity, "%d \xC2\xB7 %d \xC2\xB7 %d px", rounded(ra.x - box.x), rounded(rb.x - box.x), rounded(rc.x - box.x));
}

/* Reads the real positions the engine laid out. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    KuiRect line;
    KuiRect run;
    KuiRect wrap;
    KuiRect block;
    float left_gap;
    float right_gap;

    offsets_text(text, sizeof text, "fx", "fa", "fb", "fc");
    kuex_set_text(g_doc, "rFlex", text);
    offsets_text(text, sizeof text, "gd", "g1", "g2", "g3");
    kuex_set_text(g_doc, "rGrid", text);
    offsets_text(text, sizeof text, "ib", "i1", "i2", "i3");
    kuex_set_text(g_doc, "rInline", text);

    /* Which edge the text starts from: is the text's inline box closer to the left or the right edge of the paragraph? */
    line = bounds_of("tx");
    run = bounds_of("txs");
    left_gap = run.x - line.x;
    right_gap = (line.x + line.width) - (run.x + run.width);
    kuex_set_text(g_doc, "rText", left_gap < right_gap ? "left" : "right");

    /* Which side the logical margin lands on: the gaps to the left and right of the block. */
    wrap = bounds_of("miw");
    block = bounds_of("mi");
    snprintf(text, sizeof text, "%d / %d px", rounded(block.x - wrap.x),
             rounded((wrap.x + wrap.width) - (block.x + block.width)));
    kuex_set_text(g_doc, "rMargin", text);
}

/* Writes the state as the inline style of the container, then reads the result back. */
static void update(void) {
    kuex_set_style(g_doc, "rt", "direction", g_dir);
    refresh();
}

static void on_dir(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "dir", g_dir, sizeof g_dir);
    update();
}

/* The value of each option is the sentence itself: copy it into #txs as it is, then read the positions again. */
static void on_text(KuiEvent* event, void* user_data) {
    char sentence[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "text", sentence, sizeof sentence);
    kuex_set_text(g_doc, "txs", sentence);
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
    return kuex_on(g_doc, "dir", "change", on_dir, NULL) || kuex_on(g_doc, "text", "change", on_text, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_11_direction_rtl",
    "KUI — RTL Direction",
    800, 600,
    0,
    "native/layout/11_direction_rtl/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
