/* native/effects/04_clip_path (C version). Same page (examples/native/effects/04_clip_path/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #shape is the box being
 * demonstrated (168 x 168 with an 8px amber border and 8px padding, a blue-to-purple gradient behind it). The first
 * drop-down picks a shape (circle, ellipse, inset rectangle, polygon, SVG path), the second picks the reference box
 * (border-box / padding-box / content-box: which layer the percentages and the centre are measured against, and whether
 * the amber border stays inside the shape), and the check box shows the element's original layout box (a dashed frame).
 * The host writes "shape + reference box" as #shape's inline clip-path and reads back the box's layout size (clip-path
 * only clips the painting, it never changes the layout); what the shape really looks like is checked by the case's pixel
 * assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_KIND_CAP 128
#define KX_REF_CAP 32
#define KX_TEXT_CAP 256

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_kind[KX_KIND_CAP] = "circle(50%)";
static char g_ref[KX_REF_CAP] = "border-box";
static int g_ghost = 0;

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

/* Writes one attribute of the element with that id. */
static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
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

/* Reads the real result the engine produced: the box's layout size (the shape does not change it). */
static void refresh(void) {
    const KuiRect box = bounds_of("shape");
    char text[KX_TEXT_CAP];
    /* " \xC3\x97 " is " x " written as U+00D7 MULTIPLICATION SIGN with a space on each side. */
    snprintf(text, sizeof text, "%ld \xC3\x97 %ld px", lround((double)box.width), lround((double)box.height));
    kuex_set_text(g_doc, "rBox", text);
}

/* Writes the state as #shape's inline clip-path (and the dashed layout box's class), then reads it back. The text is
 * built from the state before any write: the writes can fire events that run handlers. */
static void update(void) {
    char text[KX_TEXT_CAP];
    char wrote[KX_TEXT_CAP];
    const int ghost = g_ghost;

    snprintf(text, sizeof text, "%s %s", g_kind, g_ref);
    kuex_set_style(g_doc, "shape", "clip-path", text);
    set_attr("ghost", "class", ghost ? "ghost show" : "ghost");
    snprintf(wrote, sizeof wrote, "clip-path: %s", text);
    kuex_set_text(g_doc, "rWrote", wrote);
    refresh();
}

static void on_kind(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "kind", g_kind, sizeof g_kind);
    update();
}

static void on_ref(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "ref", g_ref, sizeof g_ref);
    update();
}

static void on_ghost(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_ghost = is_checked("ghostOn");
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
    return kuex_on(g_doc, "kind", "change", on_kind, NULL) || kuex_on(g_doc, "ref", "change", on_ref, NULL) ||
           kuex_on(g_doc, "ghostOn", "change", on_ghost, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_04_clip_path",
    "KUI — Clip Path",
    800, 600,
    0,
    "native/effects/04_clip_path/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
