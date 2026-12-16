/* native/effects/08_background_blend (C version). Same page (examples/native/effects/08_background_blend/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): #photo is the
 * background picture (a sunset made of four stacked gradients), #tint is a plain colour layer laid over it and #frame is
 * an isolation: isolate stack, so blending only happens between those two layers. KUI has no background-blend-mode
 * property yet, so "blend a colour into the background" is done with a colour layer plus mix-blend-mode: the drop-downs
 * pick the colour (blue / orange / green / pink / purple) and the blend mode (multiply / screen / overlay / soft-light /
 * color / luminosity), and the slider gives the colour layer's strength (opacity, 0 to 100 %). The host writes the three
 * as #tint's inline style and reads back the colour and the opacity the engine resolved; what the blended picture
 * really looks like is checked by the case's pixel assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 64
#define KX_TEXT_CAP 256

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_color[KX_VALUE_CAP] = "#3b82f6";
static char g_mode[KX_VALUE_CAP] = "multiply";
static int g_amt = 60;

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

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* A whole number is written "1", a fraction "0.6" (%g happens to be how opacity is written). */
static void opacity_text(int amt, char* out, size_t capacity) {
    snprintf(out, capacity, "%g", amt / 100.0);
}

/* Reads the real result the engine produced: the tint layer's background colour and opacity. */
static void refresh(void) {
    char value[KX_VALUE_CAP];
    computed("tint", "background-color", value, sizeof value);
    kuex_set_text(g_doc, "rColor", value);
    computed("tint", "opacity", value, sizeof value);
    kuex_set_text(g_doc, "rOpacity", value);
}

/* Writes the state as #tint's inline style, then reads it back. The state is copied before any write: the style writes
 * can fire events that run handlers. */
static void update(void) {
    char color[KX_VALUE_CAP];
    char mode[KX_VALUE_CAP];
    char opacity[KX_VALUE_CAP];
    char text[KX_TEXT_CAP];

    snprintf(color, sizeof color, "%s", g_color);
    snprintf(mode, sizeof mode, "%s", g_mode);
    opacity_text(g_amt, opacity, sizeof opacity);

    kuex_set_style(g_doc, "tint", "background-color", color);
    kuex_set_style(g_doc, "tint", "mix-blend-mode", mode);
    kuex_set_style(g_doc, "tint", "opacity", opacity);
    snprintf(text, sizeof text, "mix-blend-mode: %s; opacity: %s", mode, opacity);
    kuex_set_text(g_doc, "rWrote", text);
    refresh();
}

static void on_color(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "tintColor", g_color, sizeof g_color);
    update();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mode", g_mode, sizeof g_mode);
    update();
}

static void on_amt(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_amt = control_int("amt");
    snprintf(text, sizeof text, "%d", g_amt);
    kuex_set_text(g_doc, "amtValue", text);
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
    return kuex_on(g_doc, "tintColor", "change", on_color, NULL) || kuex_on(g_doc, "mode", "change", on_mode, NULL) ||
           kuex_on(g_doc, "amt", "input", on_amt, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_08_background_blend",
    "KUI — Background Blend",
    800, 600,
    0,
    "native/effects/08_background_blend/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
