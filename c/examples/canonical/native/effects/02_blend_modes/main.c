/* native/effects/02_blend_modes (C version). Same page (examples/native/effects/02_blend_modes/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #sb is an isolation: isolate
 * layer stack (the blending happens only inside it), the bottom layer is four solid colour bands and the top layer #fg
 * is the one being blended (two solid blocks, or a black-to-white ramp). The first drop-down picks the blend mode (12
 * of them; B is what is already painted below, S is this layer's colour), the slider gives the top layer's opacity and
 * the second drop-down swaps the top layer's picture. The host writes the mode and the opacity as #fg's inline style
 * and reads back the opacity the engine resolved; each mode's per-channel formula is fixed explanatory text, and what
 * the blended colours really look like is checked by the case's pixel assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 64
#define KX_TEXT_CAP 256

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_mode[KX_VALUE_CAP] = "normal";
static int g_op = 100;
static char g_src[KX_VALUE_CAP] = "blocks";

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

/* Writes one attribute of the element with that id. */
static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* Each mode's per-channel formula (B = what is already painted below, S = this layer's colour, both 0..1). */
static const char* formula_for(const char* mode) {
    if (strcmp(mode, "multiply") == 0) return "B x S";
    if (strcmp(mode, "screen") == 0) return "B + S - B x S";
    if (strcmp(mode, "overlay") == 0) return "hard-light with B and S swapped";
    if (strcmp(mode, "darken") == 0) return "min(B, S)";
    if (strcmp(mode, "lighten") == 0) return "max(B, S)";
    if (strcmp(mode, "color-dodge") == 0) return "B / (1 - S)";
    if (strcmp(mode, "color-burn") == 0) return "1 - (1 - B) / S";
    if (strcmp(mode, "hard-light") == 0) return "multiply if S <= 0.5, else screen";
    if (strcmp(mode, "soft-light") == 0) return "a softer hard-light";
    if (strcmp(mode, "difference") == 0) return "|B - S|";
    if (strcmp(mode, "exclusion") == 0) return "B + S - 2 x B x S";
    return "S (the layer just covers B)";
}

/* A whole number is written "1", a fraction "0.5" (%g happens to be how opacity is written). */
static void opacity_text(int op, char* out, size_t capacity) {
    snprintf(out, capacity, "%g", op / 100.0);
}

/* Reads the real result the engine produced: the computed opacity. */
static void refresh(void) {
    char value[KX_VALUE_CAP];
    char text[KX_TEXT_CAP];
    computed("fg", "opacity", value, sizeof value);
    snprintf(text, sizeof text, "opacity: %s", value);
    kuex_set_text(g_doc, "rOpacity", text);
}

/* Writes the state as #fg's inline style and class, then reads it back. The state is copied before any write: the
 * style writes can fire events that run handlers. */
static void update(void) {
    char mode[KX_VALUE_CAP];
    char src[KX_VALUE_CAP];
    char opacity[KX_VALUE_CAP];
    char text[KX_TEXT_CAP];

    snprintf(mode, sizeof mode, "%s", g_mode);
    snprintf(src, sizeof src, "%s", g_src);
    opacity_text(g_op, opacity, sizeof opacity);

    kuex_set_style(g_doc, "fg", "mix-blend-mode", mode);
    kuex_set_style(g_doc, "fg", "opacity", opacity);
    snprintf(text, sizeof text, "fg %s", src);
    set_attr("fg", "class", text);
    snprintf(text, sizeof text, "mix-blend-mode: %s; opacity: %s", mode, opacity);
    kuex_set_text(g_doc, "rWrote", text);
    kuex_set_text(g_doc, "rFormula", formula_for(mode));
    refresh();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mode", g_mode, sizeof g_mode);
    update();
}

static void on_op(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_op = control_int("op");
    snprintf(text, sizeof text, "%d", g_op);
    kuex_set_text(g_doc, "opValue", text);
    update();
}

static void on_src(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "src", g_src, sizeof g_src);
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
    return kuex_on(g_doc, "mode", "change", on_mode, NULL) || kuex_on(g_doc, "op", "input", on_op, NULL) ||
           kuex_on(g_doc, "src", "change", on_src, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_02_blend_modes",
    "KUI — Blend Modes",
    800, 600,
    0,
    "native/effects/02_blend_modes/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
