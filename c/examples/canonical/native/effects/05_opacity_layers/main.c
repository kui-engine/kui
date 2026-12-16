/* native/effects/05_opacity_layers (C version). Same page (examples/native/effects/05_opacity_layers/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the stage holds two groups of
 * overlapping red and blue boxes. On the left the opacity is written on the parent #ga (the group is composited first and
 * then faded as a whole, so the overlap shows only blue); on the right the same opacity is written on each child #b1 / #b2
 * (each box fades on its own, so the red shows through the blue). The slider gives the opacity (0 to 100 %) and the check
 * box swaps the boxes for rounded ones with a white border. The host writes the value as inline style, reads back the
 * opacity the engine resolved, and hit-tests the centre of each overlap (a box at opacity 0 is invisible but still takes
 * clicks); what colours the picture really mixes is checked by the case's pixel assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 32
#define KX_ID_CAP 64
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_op = 60;
static int g_round = 0;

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

/* A whole number is written "1", a fraction "0.6" (%g happens to be how opacity is written). */
static void opacity_text(int op, char* out, size_t capacity) {
    snprintf(out, capacity, "%g", op / 100.0);
}

/* Hit-tests the centre of the area where the two boxes overlap and writes the id of the element hit ("-" when nothing
 * is hit or the element has no id). */
static void hit_at_overlap(const char* first_id, const char* second_id, char* out, size_t capacity) {
    const KuiRect first = bounds_of(first_id);
    const KuiRect second = bounds_of(second_id);
    const float x = (second.x + first.x + first.width) / 2.0f;
    const float y = (second.y + first.y + first.height) / 2.0f;
    KuiElement* hit = NULL;
    size_t length = 0;
    if (capacity == 0) return;
    snprintf(out, capacity, "-");
    if (kui_document_element_from_point(g_doc, x, y, &hit) != KUI_OK || !hit) return;
    out[0] = '\0';
    if (kui_element_get_attribute(hit, "id", 0, out, capacity, &length) != KUI_OK) out[0] = '\0';
    out[capacity - 1] = '\0';
    kui_element_release(hit);
    if (out[0] == '\0') snprintf(out, capacity, "-");
}

/* Reads the real result the engine produced: the computed opacity of the three elements, and the hit test at the centre
 * of each overlap. */
static void refresh(void) {
    char first[KX_VALUE_CAP];
    char second[KX_VALUE_CAP];
    char hit_first[KX_ID_CAP];
    char hit_second[KX_ID_CAP];
    char text[KX_TEXT_CAP];

    computed("ga", "opacity", first, sizeof first);
    snprintf(text, sizeof text, "opacity: %s", first);
    kuex_set_text(g_doc, "rGroup", text);

    /* " \xC2\xB7 " is " · " (U+00B7 MIDDLE DOT) with a space on each side. */
    computed("b1", "opacity", first, sizeof first);
    computed("b2", "opacity", second, sizeof second);
    snprintf(text, sizeof text, "opacity: %s \xC2\xB7 %s", first, second);
    kuex_set_text(g_doc, "rBoxes", text);

    hit_at_overlap("a1", "a2", hit_first, sizeof hit_first);
    hit_at_overlap("b1", "b2", hit_second, sizeof hit_second);
    snprintf(text, sizeof text, "%s \xC2\xB7 %s", hit_first, hit_second);
    kuex_set_text(g_doc, "rHit", text);
}

/* Writes the state as inline style and class, then reads it back. The state is copied before any write: the writes can
 * fire events that run handlers. */
static void update(void) {
    char opacity[KX_VALUE_CAP];
    const int round = g_round;

    opacity_text(g_op, opacity, sizeof opacity);
    kuex_set_style(g_doc, "ga", "opacity", opacity);
    kuex_set_style(g_doc, "b1", "opacity", opacity);
    kuex_set_style(g_doc, "b2", "opacity", opacity);
    set_attr("stage", "class", round ? "stage round" : "stage");
    refresh();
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

static void on_round(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_round = is_checked("round");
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
    return kuex_on(g_doc, "op", "input", on_op, NULL) || kuex_on(g_doc, "round", "change", on_round, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_05_opacity_layers",
    "KUI — Opacity Layers",
    800, 600,
    0,
    "native/effects/05_opacity_layers/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
