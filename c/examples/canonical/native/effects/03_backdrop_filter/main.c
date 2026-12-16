/* native/effects/03_backdrop_filter (C version). Same page (examples/native/effects/03_backdrop_filter/page.html, shared
 * by every language) and the same host logic as the C++ master (main.cpp next to that page): #back is a hard-edged
 * vertical-stripe picture and #glass is the glass panel laid over it (with a translucent tint of its own). The first
 * drop-down picks a filter function, the first slider gives its amount (0..100, converted to each function's own unit),
 * the second drop-down changes the glass tint and the second slider pushes the glass from left to right (over different
 * stripes). The host writes the filter, the tint and the position as inline styles of #glass, then reads back the panel's
 * layout size and where it sits inside the picture (backdrop-filter changes only what is behind, never the layout); what
 * colours the glass really shows is checked by the case's pixel assertions against Chrome.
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
static char g_tint[KX_VALUE_CAP] = "rgba(255, 255, 255, 0.12)";
static int g_pos = 50;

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

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* The slider's amount (0..100, step 10) converted to each function's own unit: blur 0..10px; brightness / contrast /
 * saturate 0..200% (50 = unchanged); grayscale / invert / sepia 0..100%; hue-rotate 0..360deg. */
static void function_text(const char* fn, int amt, char* out, size_t capacity) {
    const int tens = amt / 10;
    if (strcmp(fn, "blur") == 0) {
        snprintf(out, capacity, "blur(%dpx)", tens);
    } else if (strcmp(fn, "brightness") == 0 || strcmp(fn, "contrast") == 0 || strcmp(fn, "saturate") == 0) {
        snprintf(out, capacity, "%s(%d%%)", fn, amt * 2);
    } else if (strcmp(fn, "hue-rotate") == 0) {
        snprintf(out, capacity, "hue-rotate(%ddeg)", tens * 36);
    } else {
        snprintf(out, capacity, "%s(%d%%)", fn, amt);
    }
}

/* Reads the real result the engine produced: the glass panel's layout size, and where it sits inside the picture. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    const KuiRect glass = bounds_of("glass");
    const KuiRect back = bounds_of("back");

    /* " \xC3\x97 " is " × " (U+00D7 MULTIPLICATION SIGN) with a space on each side. */
    snprintf(text, sizeof text, "%ld \xC3\x97 %ld px", lround((double)glass.width), lround((double)glass.height));
    kuex_set_text(g_doc, "rBox", text);
    snprintf(text, sizeof text, "%ld, %ld px", lround((double)(glass.x - back.x)), lround((double)(glass.y - back.y)));
    kuex_set_text(g_doc, "rAt", text);
}

/* Writes the state as #glass's inline styles, then reads them back. */
static void update(void) {
    char filter[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    function_text(g_fn, g_amt, filter, sizeof filter);
    kuex_set_style(g_doc, "glass", "backdrop-filter", filter);
    kuex_set_style(g_doc, "glass", "background-color", g_tint);
    snprintf(text, sizeof text, "%dpx", 20 + g_pos);
    kuex_set_style(g_doc, "glass", "left", text);
    snprintf(text, sizeof text, "backdrop-filter: %s", filter);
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

static void on_tint(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "tint", g_tint, sizeof g_tint);
    update();
}

static void on_pos(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_pos = control_int("pos");
    snprintf(text, sizeof text, "%d", g_pos);
    kuex_set_text(g_doc, "posValue", text);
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
           kuex_on(g_doc, "tint", "change", on_tint, NULL) || kuex_on(g_doc, "pos", "input", on_pos, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_effects_03_backdrop_filter",
    "KUI — Backdrop Filter",
    800, 600,
    0,
    "native/effects/03_backdrop_filter/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
