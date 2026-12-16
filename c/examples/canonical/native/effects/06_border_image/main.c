/* native/effects/06_border_image (C version). Same page (examples/native/effects/06_border_image/page.html, shared by
 * every language, with the frame.png it draws the border from) and the same host logic as the C++ master (main.cpp next
 * to that page): #bi is the box being demonstrated, its border is painted from frame.png (a 90 x 90 nine-patch whose
 * address is written in the page's style sheet). The drop-down picks how the four edges are laid (stretch / repeat /
 * space / round), the two sliders give the slice (border-image-slice, 10 to 40 px) and the border thickness
 * (border-width, 10 to 40 px), and the check box adds fill (paint the middle piece of the picture too). The host writes
 * them as #bi's inline style, reads back the engine's border-image-slice / border-top-width / border-image-repeat
 * computed values, then the layout size of the content area #ct (the thicker the border, the smaller the content area
 * gets); how the picture is really laid out is checked by the case's pixel assertions against Chrome.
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
static char g_repeat[KX_VALUE_CAP] = "stretch";
static int g_slice = 30;
static int g_width = 30;
static int g_fill = 0;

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

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* Removes one inline style property of the element with that id. */
static void remove_style(const char* id, const char* property) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_remove_style_property(element, property, 0);
    kui_element_release(element);
}

/* Shows the computed value of a property of #bi in the element with the given id. */
static void show_computed(const char* target_id, const char* property) {
    char value[KX_STYLE_CAP];
    computed("bi", property, value, sizeof value);
    kuex_set_text(g_doc, target_id, value);
}

/* Reads the real result the engine produced: the three border-image computed values, the border thickness, and the
 * content area's laid-out size. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    KuiRect content;

    show_computed("rSlice", "border-image-slice");
    show_computed("rWidth", "border-top-width");
    show_computed("rRepeat", "border-image-repeat");
    content = bounds_of("ct");
    /* "\xC3\x97" is the multiplication sign (U+00D7), with a space on both sides in the text. */
    snprintf(text, sizeof text, "%ld \xC3\x97 %ld px", lround((double)content.width), lround((double)content.height));
    kuex_set_text(g_doc, "rContent", text);
}

/* Writes the state as #bi's inline style, then reads it back. */
static void update(void) {
    char text[KX_VALUE_CAP + 8];

    snprintf(text, sizeof text, "%dpx", g_width);
    kuex_set_style(g_doc, "bi", "border-width", text);
    /* Delete first, then write: in KUI `border-image-slice: 30` does not override an earlier `30 fill` (the fill flag
     * stays in the style, already tracked); dropping the old declaration is what clears it. */
    remove_style("bi", "border-image-slice");
    snprintf(text, sizeof text, "%d%s", g_slice, g_fill ? " fill" : "");
    kuex_set_style(g_doc, "bi", "border-image-slice", text);
    kuex_set_style(g_doc, "bi", "border-image-repeat", g_repeat);
    refresh();
}

static void on_repeat(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "repeat", g_repeat, sizeof g_repeat);
    update();
}

static void on_slice(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_slice = control_int("slice");
    snprintf(text, sizeof text, "%d", g_slice);
    kuex_set_text(g_doc, "sliceValue", text);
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

static void on_fill(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_fill = is_checked("fill");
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
    return kuex_on(g_doc, "repeat", "change", on_repeat, NULL) || kuex_on(g_doc, "slice", "input", on_slice, NULL) ||
           kuex_on(g_doc, "width", "input", on_width, NULL) || kuex_on(g_doc, "fill", "change", on_fill, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_06_border_image",
    "KUI — Border Image",
    800, 600,
    0,
    "native/effects/06_border_image/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
