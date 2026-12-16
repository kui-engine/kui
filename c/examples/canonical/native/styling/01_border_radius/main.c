/* native/styling/01_border_radius (C version). Same page (examples/native/styling/01_border_radius/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #rb is the box being
 * demonstrated (its #rc child is the orange block in the top half; the two top arcs are cut by the parent). The four
 * sliders write the four corner radii, the drop-downs change the unit (px / %) and the box size, the check boxes switch
 * "elliptical corners" (the vertical radius after the slash is half of the horizontal one) and an 8px border. The host
 * writes all of that as one inline border-radius shorthand on #rb, reads back the four computed corner values the engine
 * resolved, and works out the "adjacent radii overlap" scale factor from the box size the engine laid out; what the arcs
 * really look like is checked by the case's pixel assertions against Chrome.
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
static int g_tl = 40;
static int g_tr = 0;
static int g_br = 40;
static int g_bl = 0;
static char g_unit[KX_VALUE_CAP] = "px";
static char g_size[KX_VALUE_CAP] = "180x120";
static int g_ell = 0;
static int g_bd = 0;

/* One corner slider: its id, the id of the label that shows its value, and the state it writes. */
typedef struct {
    const char* id;
    const char* value_id;
    int* state;
} Slider;

static Slider g_sliders[4] = {
    {"tl", "tlValue", &g_tl},
    {"tr", "trValue", &g_tr},
    {"br", "brValue", &g_br},
    {"bl", "blValue", &g_bl},
};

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

/* The four radii in the shorthand's order (top-left, top-right, bottom-right, bottom-left), each scaled by `factor` and
 * followed by the unit, separated by single spaces: a whole number is written "5", half a unit "2.5" (%g is that form). */
static void radius_list(double factor, char* out, size_t capacity) {
    const int values[4] = {g_tl, g_tr, g_br, g_bl};
    size_t used = 0;
    int i;
    out[0] = '\0';
    for (i = 0; i < 4; ++i) {
        const int written = snprintf(out + used, capacity - used, "%s%g%s", i ? " " : "", (double)values[i] * factor, g_unit);
        if (written < 0 || (size_t)written >= capacity - used) break;
        used += (size_t)written;
    }
}

/* When two adjacent corners' radii add up to more than the side between them, the four radii shrink by one common factor:
 * factor = min(side / sum of the two radii on that side). Horizontal radii run along the width, vertical ones along the
 * height; for % the horizontal radius is a percentage of the width and the vertical one a percentage of the height. */
static void limit(double* factor, double length, double sum) {
    if (sum > length && length / sum < *factor) *factor = length / sum;
}

static double horizontal(int value, int percent, double width) {
    return percent ? (double)value * width / 100.0 : (double)value;
}

static double vertical(int value, int percent, double ky, double height) {
    return percent ? (double)value * ky * height / 100.0 : (double)value * ky;
}

static void overlap_text(char* out, size_t capacity) {
    const KuiRect box = bounds_of("rb");
    const double width = (double)box.width;
    const double height = (double)box.height;
    const double ky = g_ell ? 0.5 : 1.0;
    const int percent = strcmp(g_unit, "%") == 0;
    double factor = 1.0;
    limit(&factor, width, horizontal(g_tl, percent, width) + horizontal(g_tr, percent, width));
    limit(&factor, width, horizontal(g_bl, percent, width) + horizontal(g_br, percent, width));
    limit(&factor, height, vertical(g_tl, percent, ky, height) + vertical(g_bl, percent, ky, height));
    limit(&factor, height, vertical(g_tr, percent, ky, height) + vertical(g_br, percent, ky, height));
    if (factor >= 1.0) {
        snprintf(out, capacity, "none (radii fit)");
    } else {
        snprintf(out, capacity, "scaled to %ld %%", lround(factor * 100.0));
    }
}

/* Reads the real result the engine produced: the four computed corner values, and the scale factor from the box size. */
static void refresh(void) {
    char first[KX_STYLE_CAP];
    char second[KX_STYLE_CAP];
    char text[KX_TEXT_CAP];

    /* " \xC2\xB7 " is " · " (U+00B7 MIDDLE DOT) with a space on each side. */
    computed("rb", "border-top-left-radius", first, sizeof first);
    computed("rb", "border-top-right-radius", second, sizeof second);
    snprintf(text, sizeof text, "%s \xC2\xB7 %s", first, second);
    kuex_set_text(g_doc, "rTop", text);
    computed("rb", "border-bottom-right-radius", first, sizeof first);
    computed("rb", "border-bottom-left-radius", second, sizeof second);
    snprintf(text, sizeof text, "%s \xC2\xB7 %s", first, second);
    kuex_set_text(g_doc, "rBottom", text);
    overlap_text(text, sizeof text);
    kuex_set_text(g_doc, "rScale", text);
}

/* Writes the state as #rb's inline style, then reads it back. */
static void update(void) {
    char text[KX_VALUE_CAP + 4];
    char radius[KX_TEXT_CAP];
    char radii[KX_TEXT_CAP];
    char joined[2 * KX_TEXT_CAP + 4];
    const char* x = strchr(g_size, 'x');
    const int width_length = x ? (int)(x - g_size) : (int)strlen(g_size);
    const char* height = x ? x + 1 : g_size;

    snprintf(text, sizeof text, "%.*spx", width_length, g_size);
    kuex_set_style(g_doc, "rb", "width", text);
    snprintf(text, sizeof text, "%spx", height);
    kuex_set_style(g_doc, "rb", "height", text);
    kuex_set_style(g_doc, "rb", "border-width", g_bd ? "8px" : "0px");
    radius_list(1.0, radius, sizeof radius);
    if (g_ell) {
        radius_list(0.5, radii, sizeof radii);
        snprintf(joined, sizeof joined, "%s / %s", radius, radii);
    } else {
        snprintf(joined, sizeof joined, "%s", radius);
    }
    kuex_set_style(g_doc, "rb", "border-radius", joined);
    refresh();
}

static void on_slider(KuiEvent* event, void* user_data) {
    const Slider* slider = (const Slider*)user_data;
    char text[KX_VALUE_CAP];
    (void)event;
    *slider->state = control_int(slider->id);
    snprintf(text, sizeof text, "%d", *slider->state);
    kuex_set_text(g_doc, slider->value_id, text);
    update();
}

static void on_unit(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "unit", g_unit, sizeof g_unit);
    update();
}

static void on_size(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "size", g_size, sizeof g_size);
    update();
}

static void on_ell(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_ell = is_checked("ell");
    update();
}

static void on_bd(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_bd = is_checked("bd");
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
    int i;
    g_doc = host->document;
    update();
    for (i = 0; i < 4; ++i) {
        if (kuex_on(g_doc, g_sliders[i].id, "input", on_slider, &g_sliders[i])) return 1;
    }
    return kuex_on(g_doc, "unit", "change", on_unit, NULL) || kuex_on(g_doc, "size", "change", on_size, NULL) ||
           kuex_on(g_doc, "ell", "change", on_ell, NULL) || kuex_on(g_doc, "bd", "change", on_bd, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_01_border_radius",
    "KUI — Border Radius",
    800, 600,
    0,
    "native/styling/01_border_radius/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
