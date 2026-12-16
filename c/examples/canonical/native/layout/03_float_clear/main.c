/* native/layout/03_float_clear (C version). Same page (examples/native/layout/03_float_clear/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #fbox is the container holding a
 * resizable float #fl (the blue box: left / right / none, its side length is adjustable), a fixed float #fr on the right
 * and a paragraph #fp; #after is the block after the container. The drop-downs write #fl's float and #after's clear, the
 * slider writes #fl's side length, and the check box switches the container's display between block and flow-root
 * (flow-root makes the container contain its floats). The host reads the real result back once the engine has laid the
 * page out (positions are relative to the container): the container height, where the blue box sits, the paragraph's top
 * (when the blue box does not float it sits in the normal flow and pushes the paragraph down) and the next block's top
 * (getBoundingClientRect).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_side[KX_VALUE_CAP] = "left";
static int g_size = 80;
static int g_contain = 0;
static char g_clear[KX_VALUE_CAP] = "none";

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

/* Sets the text of #id to "<value> px" (a space before px, the way the readings are written). */
static void set_reading(const char* id, int value) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d px", value);
    kuex_set_text(g_doc, id, text);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    const KuiRect box = bounds_of("fbox");
    const KuiRect blue = bounds_of("fl");
    const KuiRect text = bounds_of("fp");
    const KuiRect after = bounds_of("after");
    char position[KX_VALUE_CAP * 2];
    set_reading("rHeight", rounded(box.height));
    snprintf(position, sizeof position, "%d · %d", rounded(blue.x) - rounded(box.x), rounded(blue.y) - rounded(box.y));
    kuex_set_text(g_doc, "rBlue", position);
    set_reading("rText", rounded(text.y) - rounded(box.y));
    set_reading("rAfter", rounded(after.y) - rounded(box.y));
}

/* Writes the state as the boxes' inline styles, then reads the result back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    kuex_set_style(g_doc, "fl", "float", g_side);
    snprintf(size, sizeof size, "%dpx", g_size);
    kuex_set_style(g_doc, "fl", "width", size);
    kuex_set_style(g_doc, "fl", "height", size);
    kuex_set_style(g_doc, "fbox", "display", g_contain ? "flow-root" : "block");
    kuex_set_style(g_doc, "after", "clear", g_clear);
    refresh();
}

static void on_side(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "side", g_side, sizeof g_side);
    update();
}

static void on_size(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_size = control_int("size");
    snprintf(text, sizeof text, "%dpx", g_size);
    kuex_set_text(g_doc, "sizeValue", text);
    update();
}

static void on_contain(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_contain = is_checked("contain");
    update();
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "clear", g_clear, sizeof g_clear);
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
    return kuex_on(g_doc, "side", "change", on_side, NULL) || kuex_on(g_doc, "size", "input", on_size, NULL) ||
           kuex_on(g_doc, "contain", "change", on_contain, NULL) || kuex_on(g_doc, "clear", "change", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_03_float_clear",
    "KUI — Float & Clear",
    800, 600,
    0,
    "native/layout/03_float_clear/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
