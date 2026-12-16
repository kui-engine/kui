/* native/frameless/02_transparent_window (C version). Same page (examples/native/frameless/02_transparent_window/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): a frameless window created
 * with the per-pixel alpha option (KuiWindowProps.transparent = 1): the page background is transparent and the page draws its own
 * "glass card" (translucent background plus a drop shadow), so the area around the card and the card's rounded corners are not
 * painted and the desktop shows through exactly there. The whole card header is a drag region; the slider and the three presets
 * (Solid 100% / Glass 75% / Ghost 40%) call kui_window_set_opacity to fade the whole window (content included) on top of that; the
 * check box switches the card between "glass" and an opaque "solid". The three lines at the bottom read the settings back. That the
 * transparent areas really have alpha 0 is checked by the test through the alpha channel of the GPU frame buffer (DevTools screenshot).
 * The window is created 85% opaque (KuiWindowProps.opacity, set in prepare; it takes effect at creation).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_MIN_PERCENT 30
#define KX_MAX_PERCENT 100
#define KX_START_PERCENT 85 /* the opacity the window is created with (KuiWindowProps.opacity); no set_opacity call at start-up */

static KuiDocument* g_doc;
static KuiWindow* g_window;

/* Shows percent% (30..100) in the numbers and the slider on the page; the window itself is not touched. */
static void show_opacity(int percent) {
    char text[16];
    if (percent < KX_MIN_PERCENT) percent = KX_MIN_PERCENT;
    if (percent > KX_MAX_PERCENT) percent = KX_MAX_PERCENT;
    snprintf(text, sizeof text, "%d%%", percent);
    kuex_set_text(g_doc, "opacityText", text);
    kuex_set_text(g_doc, "opacityFact", text);
    snprintf(text, sizeof text, "%d", percent);
    kuex_set_value(g_doc, "opacity", text);
}

/* Sets the opacity of the whole window to percent% (30..100); the page follows. */
static void apply_opacity(int percent) {
    if (percent < KX_MIN_PERCENT) percent = KX_MIN_PERCENT;
    if (percent > KX_MAX_PERCENT) percent = KX_MAX_PERCENT;
    (void)kui_window_set_opacity(g_window, (float)percent / 100.0f);
    show_opacity(percent);
}

/* The glass card (translucent + blur) or the solid card. */
static void apply_card(int glass) {
    kuex_set_class(g_doc, "card", glass ? "glass" : "glass solid");
    kuex_set_text(g_doc, "cardFact", glass ? "Glass" : "Solid");
}

/* Whether the "Glass card" check box is checked right now. */
static int frosted_checked(void) {
    KuiElement* element = kuex_by_id(g_doc, "frosted");
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

static void on_opacity_input(KuiEvent* event, void* user_data) {
    char text[32];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "opacity", text, sizeof text);
    apply_opacity(atoi(text));
}

static void on_preset_solid(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_opacity(100);
}

static void on_preset_glass(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_opacity(75);
}

static void on_preset_ghost(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_opacity(40);
}

static void on_frosted_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_card(frosted_checked());
}

/* The close request: the "close" event listener (if any) decides whether the window really closes. */
static void on_close_button(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_request_close(g_window, &closed);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    g_window = host->window;

    show_opacity(KX_START_PERCENT); /* the window is already created with this opacity; this only fills in the page readings */
    apply_card(1);

    if (kuex_on(g_doc, "opacity", "input", on_opacity_input, NULL)) return 1;
    if (kuex_on(g_doc, "presetSolid", "click", on_preset_solid, NULL)) return 1;
    if (kuex_on(g_doc, "presetGlass", "click", on_preset_glass, NULL)) return 1;
    if (kuex_on(g_doc, "presetGhost", "click", on_preset_ghost, NULL)) return 1;
    if (kuex_on(g_doc, "frosted", "change", on_frosted_change, NULL)) return 1;

    if (kuex_on(g_doc, "btn-close", "click", on_close_button, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

/* Runs before the window exists: the transparent option and the opacity the window is created with. */
static int prepare(int argc, char** argv, KuiWindowProps* props, int* exit_code) {
    (void)argc;
    (void)argv;
    (void)exit_code;
    props->transparent = 1; /* per-pixel alpha: where the page paints nothing the desktop shows through */
    props->opacity = (float)KX_START_PERCENT / 100.0f;
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_frameless_02_transparent_window",
    "KUI — Transparent Window",
    640, 560,
    KUI_C_EXAMPLE_FRAMELESS,
    "native/frameless/02_transparent_window/page.html",
    ready,
    prepare,
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
