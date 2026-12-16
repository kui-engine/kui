/* native/effects/01_css_filters (C version). Same page (examples/native/effects/01_css_filters/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #fb is the picture being
 * demonstrated (six solid colour bands on top, a black-to-white ramp below). The first drop-down picks a filter function,
 * the slider gives its amount (0..100, converted to each function's own unit), the second drop-down chains another
 * filter and the check box decides whether it runs before or after (filters apply in written order, so the order
 * matters). The host writes the joined string as the inline filter of #fb, then reads back the computed value the engine
 * resolved (percentages become decimals) and the box's layout size (a filter does not change layout); what each filter
 * really looks like is checked by the case's pixel assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 64
#define KX_TEXT_CAP 256

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_fn[KX_VALUE_CAP] = "blur";
static int g_amt = 50;
static char g_chain[KX_VALUE_CAP] = "";
static int g_first = 0;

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

/* The slider's amount (0..100, step 10) converted to each function's own unit: blur 0..10px; brightness / contrast /
 * saturate 0..200% (50 = unchanged); grayscale / invert / sepia / opacity 0..100%; hue-rotate 0..360deg; drop-shadow
 * offset 0..10px with a blur of twice the offset. */
static void function_text(const char* fn, int amt, char* out, size_t capacity) {
    const int tens = amt / 10;
    if (strcmp(fn, "blur") == 0) {
        snprintf(out, capacity, "blur(%dpx)", tens);
    } else if (strcmp(fn, "brightness") == 0 || strcmp(fn, "contrast") == 0 || strcmp(fn, "saturate") == 0) {
        snprintf(out, capacity, "%s(%d%%)", fn, amt * 2);
    } else if (strcmp(fn, "hue-rotate") == 0) {
        snprintf(out, capacity, "hue-rotate(%ddeg)", tens * 36);
    } else if (strcmp(fn, "drop-shadow") == 0) {
        snprintf(out, capacity, "drop-shadow(%dpx %dpx %dpx rgba(0, 0, 0, 0.6))", tens, tens, tens * 2);
    } else {
        snprintf(out, capacity, "%s(%d%%)", fn, amt);
    }
}

/* The main function alone, or joined with the chained one (the check box puts the chained one first). */
static void filter_text(char* out, size_t capacity) {
    char primary[KX_TEXT_CAP];
    function_text(g_fn, g_amt, primary, sizeof primary);
    if (g_chain[0] == '\0') {
        snprintf(out, capacity, "%s", primary);
    } else if (g_first) {
        snprintf(out, capacity, "%s %s", g_chain, primary);
    } else {
        snprintf(out, capacity, "%s %s", primary, g_chain);
    }
}

/* Reads the real result the engine produced: the computed filter, and the box's layout size. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    KuiRect box;

    computed("fb", "filter", text, sizeof text);
    kuex_set_text(g_doc, "rReport", text);
    box = bounds_of("fb");
    /* " \xC3\x97 " is " × " (U+00D7 MULTIPLICATION SIGN) with a space on each side. */
    snprintf(text, sizeof text, "%ld \xC3\x97 %ld px", lround((double)box.width), lround((double)box.height));
    kuex_set_text(g_doc, "rBox", text);
}

/* Writes the state as #fb's inline filter, then reads it back. */
static void update(void) {
    char text[KX_TEXT_CAP];
    filter_text(text, sizeof text);
    kuex_set_style(g_doc, "fb", "filter", text);
    kuex_set_text(g_doc, "rWrote", text);
    refresh();
}

static void on_fn(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "fn", g_fn, sizeof g_fn);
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

static void on_chain(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "chain", g_chain, sizeof g_chain);
    update();
}

static void on_first(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_first = is_checked("first");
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
    return kuex_on(g_doc, "fn", "change", on_fn, NULL) || kuex_on(g_doc, "amt", "input", on_amt, NULL) ||
           kuex_on(g_doc, "chain", "change", on_chain, NULL) || kuex_on(g_doc, "first", "change", on_first, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_01_css_filters",
    "KUI — CSS Filters",
    800, 600,
    0,
    "native/effects/01_css_filters/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
