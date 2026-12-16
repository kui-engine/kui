/* native/effects/07_outline (C version). Same page (examples/native/effects/07_outline/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #ob is the box being demonstrated
 * (120 x 72) with a neighbour box on each side. The first drop-down picks the line style (solid / dashed / dotted /
 * double / groove / ridge / inset / outset), the two sliders give the line width (1 to 12 px) and outline-offset (-8
 * to 16 px; a negative value pulls the line inside the box), the second drop-down picks the colour and the check box
 * turns the box into a 16px rounded one (the outline follows the corners). The host writes the four outline longhands
 * (and the border-radius) as #ob's inline style, reads back the outline's computed values, then #ob's laid-out size
 * and its gaps to the two neighbours: an outline takes no room, so however thick or far out it is drawn those numbers
 * never change; what the line really looks like is checked by the case's pixel assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_STYLE_CAP 64
#define KX_TEXT_CAP 160

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_style[KX_VALUE_CAP] = "solid";
static int g_width = 4;
static int g_offset = 0;
static char g_color[KX_VALUE_CAP] = "#f59e0b";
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

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* The leading integer of a form control's value (0 when there is none; atoi reads a minus sign, so "-8" is -8). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* Reads the real result the engine produced: the outline's computed values, the box's laid-out size and its gaps to the
 * two neighbours. */
static void refresh(void) {
    char width[KX_STYLE_CAP];
    char style[KX_STYLE_CAP];
    char color[KX_STYLE_CAP];
    char offset[KX_STYLE_CAP];
    char text[KX_TEXT_CAP];
    KuiRect box;
    KuiRect left;
    KuiRect right;

    computed("ob", "outline-width", width, sizeof width);
    computed("ob", "outline-style", style, sizeof style);
    computed("ob", "outline-color", color, sizeof color);
    snprintf(text, sizeof text, "%s %s %s", width, style, color);
    kuex_set_text(g_doc, "rOutline", text);
    computed("ob", "outline-offset", offset, sizeof offset);
    kuex_set_text(g_doc, "rOffset", offset);

    box = bounds_of("ob");
    left = bounds_of("left");
    right = bounds_of("right");
    /* "\xC3\x97" is the multiplication sign (U+00D7) and "\xC2\xB7" the middle dot (U+00B7); each has a space on both
     * sides in the text. */
    snprintf(text, sizeof text, "%ld \xC3\x97 %ld px", lround((double)box.width), lround((double)box.height));
    kuex_set_text(g_doc, "rBox", text);
    snprintf(text, sizeof text, "%ld \xC2\xB7 %ld px", lround((double)(box.x - (left.x + left.width))),
             lround((double)(right.x - (box.x + box.width))));
    kuex_set_text(g_doc, "rGap", text);
}

/* Writes the state as #ob's inline style, then reads it back. */
static void update(void) {
    char text[KX_VALUE_CAP + 4];

    kuex_set_style(g_doc, "ob", "outline-style", g_style);
    snprintf(text, sizeof text, "%dpx", g_width);
    kuex_set_style(g_doc, "ob", "outline-width", text);
    kuex_set_style(g_doc, "ob", "outline-color", g_color);
    snprintf(text, sizeof text, "%dpx", g_offset);
    kuex_set_style(g_doc, "ob", "outline-offset", text);
    kuex_set_style(g_doc, "ob", "border-radius", g_round ? "16px" : "0px");
    refresh();
}

static void on_style(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "style", g_style, sizeof g_style);
    update();
}

static void on_width(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_width = control_int("width");
    snprintf(text, sizeof text, "%d", g_width);
    kuex_set_text(g_doc, "widthValue", text);
    update();
}

static void on_offset(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_offset = control_int("offset");
    snprintf(text, sizeof text, "%d", g_offset);
    kuex_set_text(g_doc, "offsetValue", text);
    update();
}

static void on_color(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "color", g_color, sizeof g_color);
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
    return kuex_on(g_doc, "style", "change", on_style, NULL) || kuex_on(g_doc, "width", "input", on_width, NULL) ||
           kuex_on(g_doc, "offset", "input", on_offset, NULL) || kuex_on(g_doc, "color", "change", on_color, NULL) ||
           kuex_on(g_doc, "round", "change", on_round, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_07_outline",
    "KUI — Outline",
    800, 600,
    0,
    "native/effects/07_outline/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
