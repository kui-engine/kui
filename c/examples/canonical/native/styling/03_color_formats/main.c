/* native/styling/03_color_formats (C version). Same page (examples/native/styling/03_color_formats/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #sw is the colour swatch, laid
 * over a white left half and a black right half so a translucent colour shows what it lets through. Its background-color
 * is written as an inline style from the drop-down (a preset) or the text box (anything typed). Each time the host first
 * clears the old inline background-color and then writes the new one; it then reads the inline declaration back (a valid
 * colour stays in it, an invalid one such as #12 or notacolor is dropped by the engine, so the read-back is empty) and
 * reads the computed value the engine resolved (hex / named / hsl() all become rgb() or rgba(), transparent is
 * rgba(0, 0, 0, 0), currentcolor takes the swatch's own color).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 256

/* There is no state: the page is the view. */
static KuiDocument* g_doc;

/* Whether the swatch's inline declaration holds a background-color right now. kui_element_get_style_property reports
 * KUI_ERR_NOT_FOUND when the property is not set, so asking for the length alone is enough. */
static int has_inline_color(KuiElement* element) {
    size_t length = 0;
    if (kui_element_get_style_property(element, "background-color", 0, NULL, 0, &length) != KUI_OK) return 0;
    return length > 0;
}

/* Writes one piece of text as the swatch's background-color, then reads back the declaration and the computed value. */
static void apply(const char* text) {
    KuiElement* swatch = kuex_by_id(g_doc, "sw");
    char computed[KX_VALUE_CAP];
    size_t length = 0;
    int accepted;
    if (!swatch) return;
    kui_element_remove_style_property(swatch, "background-color", 0);
    kui_element_set_style_property(swatch, "background-color", 0, text, 0, 0);
    accepted = has_inline_color(swatch);
    computed[0] = '\0';
    if (kui_element_get_computed_style_value(swatch, "background-color", 0, computed, sizeof computed, &length) !=
        KUI_OK) {
        computed[0] = '\0';
    }
    computed[sizeof computed - 1] = '\0';
    kui_element_release(swatch);
    kuex_set_text(g_doc, "rValid", accepted ? "yes" : "no (dropped)");
    kuex_set_text(g_doc, "rComputed", computed);
}

/* Pick a preset in the drop-down: write it into the text box (no input event), then apply it. */
static void on_preset(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "preset", text, sizeof text);
    kuex_set_value(g_doc, "cin", text);
    apply(text);
}

/* Every character typed into the text box is applied. */
static void on_input(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "cin", text, sizeof text);
    apply(text);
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
    char text[KX_VALUE_CAP];
    g_doc = host->document;
    kuex_get_value(g_doc, "cin", text, sizeof text);
    apply(text);
    return kuex_on(g_doc, "preset", "change", on_preset, NULL) || kuex_on(g_doc, "cin", "input", on_input, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_03_color_formats",
    "KUI — Color Formats",
    800, 600,
    0,
    "native/styling/03_color_formats/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
