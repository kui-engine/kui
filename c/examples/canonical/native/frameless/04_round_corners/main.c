/* native/frameless/04_round_corners (C version). Same page (examples/native/frameless/04_round_corners/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the outline of a frameless window is
 * decided by kui_window_set_frame_radius - it is the window's own shape (on Windows it is cut out with a window region), not a
 * rounded corner drawn by the page. The slider (0-40, step 2) and the four presets (Square 0 / Soft 8 / Round 16 / Large 32)
 * change the radius at any time; the check boxes use kui_window_set_frameless_shadow / kui_window_set_frameless_sizeable to
 * switch the window shadow and "resize by dragging the edges". The title bar is drawn by the page (the whole bar is a drag
 * region); the three dots on its left are macOS-style window buttons: red = close request (kui_window_request_close), yellow =
 * minimize, green = maximize / restore.
 * The "preview" on the right of the page is a CSS rounded rectangle with the same radius, and "Window" reads shadow / edges /
 * state back (the radius is the value the host has just set). A maximized window is always square; the radius is kept and
 * applies again after restore.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_TEXT_CAP 64
#define KX_MAX_RADIUS 40
#define KX_PRESET_COUNT 4

static const int k_preset_radius[KX_PRESET_COUNT] = {0, 8, 16, 32};
static const char* const k_preset_ids[KX_PRESET_COUNT] = {"presetSquare", "presetSoft", "presetRound", "presetPill"};

static KuiDocument* g_doc;
static KuiWindow* g_window;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Whether the check box with that id is checked right now. */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* Sets the window's corner radius to `radius` (CSS px, 0-40): the window shape, the numbers, the slider, the preset highlight
 * and the CSS preview in the page change together. */
static void apply_radius(int radius) {
    char text[KX_TEXT_CAP];
    char value[KX_TEXT_CAP];
    char style[KX_TEXT_CAP];
    int i;
    if (radius < 0) radius = 0;
    if (radius > KX_MAX_RADIUS) radius = KX_MAX_RADIUS;
    (void)kui_window_set_frame_radius(g_window, (float)radius);
    snprintf(text, sizeof text, "%d px", radius);
    kuex_set_text(g_doc, "radiusText", text);
    kuex_set_text(g_doc, "radiusFact", text);
    snprintf(value, sizeof value, "%d", radius);
    kuex_set_value(g_doc, "radius", value);
    snprintf(style, sizeof style, "border-radius: %dpx", radius);
    set_attr("preview", "style", style);
    for (i = 0; i < KX_PRESET_COUNT; ++i) {
        kuex_set_class(g_doc, k_preset_ids[i], k_preset_radius[i] == radius ? "kx-btn on" : "kx-btn");
    }
}

/* Shadow / edges / state read back from the window (read again on resize and on maximize / restore). */
static void read_window(void) {
    int frameless = 0;
    int shadow = 0;
    int sizeable = 0;
    int minimized = 0;
    int maximized = 0;
    const char* max_title;
    (void)kui_window_get_frame_state(g_window, &frameless, &shadow, &sizeable);
    kuex_set_text(g_doc, "shadowFact", shadow ? "On" : "Off");
    kuex_set_text(g_doc, "edgeFact", sizeable ? "Resizable" : "Fixed");
    (void)kui_window_is_maximized(g_window, &maximized);
    (void)kui_window_is_minimized(g_window, &minimized);
    kuex_set_text(g_doc, "stateFact", minimized ? "Minimized" : (maximized ? "Maximized" : "Normal"));
    max_title = maximized ? "Restore" : "Maximize";
    set_attr("dot-max", "title", max_title);
    set_attr("dot-max", "aria-label", max_title);
}

static void on_window_resize(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    read_window();
}

static void on_radius_input(KuiEvent* event, void* user_data) {
    char value[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "radius", value, sizeof value);
    apply_radius(atoi(value));
}

/* user_data is the index of the preset button. */
static void on_preset(KuiEvent* event, void* user_data) {
    const size_t index = (size_t)user_data;
    (void)event;
    if (index < KX_PRESET_COUNT) apply_radius(k_preset_radius[index]);
}

static void on_shadow_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    (void)kui_window_set_frameless_shadow(g_window, control_checked("shadow"));
    read_window();
}

static void on_sizeable_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    (void)kui_window_set_frameless_sizeable(g_window, control_checked("sizeable"));
    read_window();
}

/* The close request: the "close" event listener (if any) decides whether the window really closes. */
static void on_close_button(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_request_close(g_window, &closed);
}

static void on_minimize(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    (void)kui_window_minimize(g_window);
}

static void on_maximize(KuiEvent* event, void* user_data) {
    int maximized = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_is_maximized(g_window, &maximized);
    if (maximized) (void)kui_window_restore(g_window);
    else (void)kui_window_maximize(g_window);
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
    size_t i;
    g_doc = host->document;
    g_window = host->window;

    apply_radius(16);
    read_window();
    if (kui_window_add_event_listener(g_window, "resize", 0, on_window_resize, NULL, 0, NULL) != KUI_OK) return 1;

    if (kuex_on(g_doc, "radius", "input", on_radius_input, NULL)) return 1;
    for (i = 0; i < KX_PRESET_COUNT; ++i) {
        if (kuex_on(g_doc, k_preset_ids[i], "click", on_preset, (void*)i)) return 1;
    }
    if (kuex_on(g_doc, "shadow", "change", on_shadow_change, NULL)) return 1;
    if (kuex_on(g_doc, "sizeable", "change", on_sizeable_change, NULL)) return 1;

    if (kuex_on(g_doc, "dot-close", "click", on_close_button, NULL)) return 1;
    if (kuex_on(g_doc, "dot-min", "click", on_minimize, NULL)) return 1;
    if (kuex_on(g_doc, "dot-max", "click", on_maximize, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_frameless_04_round_corners",
    "KUI — Round Corners",
    640, 440,
    KUI_C_EXAMPLE_FRAMELESS | KUI_C_EXAMPLE_FRAMELESS_SHADOW | KUI_C_EXAMPLE_FRAMELESS_SIZEABLE,
    "native/frameless/04_round_corners/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
