/* native/styling/05_visibility (C version). Same page (examples/native/styling/05_visibility/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #vC is the red box being
 * toggled (#vA is in front of it, #vD behind it, side by side). The drop-down makes #vC visibility: hidden /
 * display: none / opacity: 0 / opacity: 0.5, the check box hides the outer #pv (visibility: hidden) so that its child
 * #pk, which wrote visibility: visible itself, shows up on its own. The host writes all of that as inline styles, then
 * reads back what the engine laid out: how big C is, where D starts, which element is under the centre of C (a hit
 * test) and whether clicking C fired a click.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_ID_CAP 128
#define KX_TEXT_CAP 96

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_mode[KX_VALUE_CAP] = "visible";
static int g_parent_hidden = 0;
static int g_clicks = 0;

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

/* Rounds to the nearest whole number, halves away from zero (C++ std::lround). */
static int rounded(float value) {
    return (int)lround((double)value);
}

/* Reads the real result the engine produced. */
static void refresh(void) {
    const KuiRect c = bounds_of("vC");
    const KuiRect d = bounds_of("vD");
    const KuiRect row = bounds_of("row");
    const int has_box = c.width > 0.0f || c.height > 0.0f;
    char text[KX_TEXT_CAP];
    char id[KX_ID_CAP];
    size_t length = 0;
    KuiElement* hit = NULL;

    /* " \xC3\x97 " is " × " (U+00D7 MULTIPLICATION SIGN) with a space on each side. */
    snprintf(text, sizeof text, "%d \xC3\x97 %d px%s", rounded(c.width), rounded(c.height),
             has_box ? "" : " (no box)");
    kuex_set_text(g_doc, "rSize", text);
    snprintf(text, sizeof text, "%d px", rounded(d.x - row.x));
    kuex_set_text(g_doc, "rD", text);
    if (!has_box) {
        kuex_set_text(g_doc, "rHit", "none (no box)");
        return;
    }
    /* The element under the centre of C: a visibility: hidden box does not take the hit, so it goes through to #row;
     * an opacity: 0 box still takes it. */
    if (kui_document_element_from_point(g_doc, c.x + c.width / 2.0f, c.y + c.height / 2.0f, &hit) != KUI_OK) {
        hit = NULL;
    }
    if (!hit) {
        kuex_set_text(g_doc, "rHit", "none");
        return;
    }
    id[0] = '\0';
    if (kui_element_get_attribute(hit, "id", 0, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
    id[sizeof id - 1] = '\0';
    kui_element_release(hit);
    kuex_set_text(g_doc, "rHit", id);
}

/* Writes the state as inline styles, then reads it back. */
static void update(void) {
    kuex_set_style(g_doc, "vC", "visibility", strcmp(g_mode, "vis") == 0 ? "hidden" : "visible");
    kuex_set_style(g_doc, "vC", "display", strcmp(g_mode, "none") == 0 ? "none" : "flex");
    kuex_set_style(g_doc, "vC", "opacity",
                   strcmp(g_mode, "op0") == 0 ? "0" : (strcmp(g_mode, "op5") == 0 ? "0.5" : "1"));
    kuex_set_style(g_doc, "pv", "visibility", g_parent_hidden ? "hidden" : "visible");
    refresh();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mode", g_mode, sizeof g_mode);
    update();
}

static void on_parent_hidden(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_parent_hidden = is_checked("ph");
    update();
}

static void on_click_c(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    ++g_clicks;
    snprintf(text, sizeof text, "%d", g_clicks);
    kuex_set_text(g_doc, "rClicks", text);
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
    return kuex_on(g_doc, "mode", "change", on_mode, NULL) || kuex_on(g_doc, "ph", "change", on_parent_hidden, NULL) ||
           kuex_on(g_doc, "vC", "click", on_click_c, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_05_visibility",
    "KUI — Visibility",
    800, 600,
    0,
    "native/styling/05_visibility/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
