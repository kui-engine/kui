/* native/layout/06_min_max_sizes (C version). Same page (examples/native/layout/06_min_max_sizes/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #mw is a width bar (its width is
 * a percentage of the container #mwWrap), #mh is a box with a fixed width and a pixel height. The sliders give the
 * "wanted" width / height, the drop-downs give min-width / max-width / min-height / max-height, and the host writes them
 * as inline styles. It then reads the real result back once the engine has laid the page out: the bar's width and the
 * box's height, plus which rule decided each of them by the CSS rule (max clamps first, then min, so min wins when it is
 * larger than max).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_w = 60;
static char g_min_w[KX_VALUE_CAP] = "0px";
static char g_max_w[KX_VALUE_CAP] = "none";
static int g_h = 80;
static char g_min_h[KX_VALUE_CAP] = "0px";
static char g_max_h[KX_VALUE_CAP] = "none";

static int rounded(float value) { return (int)lround((double)value); }

/* "240px" -> 240, "none" -> 0 (no limit). */
static int pixels(const char* value) { return atoi(value); }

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

/* Clamped by max first, then by min (min wins when it is larger than max); writes the rule that decided the final size. */
static void decided_by(char* rule, size_t capacity, double wanted, const char* wanted_name, const char* wanted_text,
                       const char* min_value, const char* max_value, const char* min_name, const char* max_name) {
    double size = wanted;
    const int max_px = pixels(max_value);
    const int min_px = pixels(min_value);
    snprintf(rule, capacity, "%s: %s", wanted_name, wanted_text);
    if (max_px > 0 && size > max_px) {
        size = max_px;
        snprintf(rule, capacity, "%s: %s", max_name, max_value);
    }
    if (min_px > 0 && size < min_px) {
        snprintf(rule, capacity, "%s: %s", min_name, min_value);
    }
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    const KuiRect bar = bounds_of("mw");
    const KuiRect wrap = bounds_of("mwWrap");
    const KuiRect box = bounds_of("mh");
    char wanted[KX_VALUE_CAP];
    char text[KX_VALUE_CAP * 2];
    snprintf(text, sizeof text, "%d px", rounded(bar.width));
    kuex_set_text(g_doc, "rWidth", text);
    snprintf(wanted, sizeof wanted, "%d%%", g_w);
    decided_by(text, sizeof text, (double)wrap.width * g_w / 100.0, "width", wanted, g_min_w, g_max_w, "min-width",
               "max-width");
    kuex_set_text(g_doc, "rWidthBy", text);
    snprintf(text, sizeof text, "%d px", rounded(box.height));
    kuex_set_text(g_doc, "rHeight", text);
    snprintf(wanted, sizeof wanted, "%dpx", g_h);
    decided_by(text, sizeof text, (double)g_h, "height", wanted, g_min_h, g_max_h, "min-height", "max-height");
    kuex_set_text(g_doc, "rHeightBy", text);
}

/* Writes the state as the two boxes' inline styles, then reads the result back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    snprintf(size, sizeof size, "%d%%", g_w);
    kuex_set_style(g_doc, "mw", "width", size);
    kuex_set_style(g_doc, "mw", "min-width", g_min_w);
    kuex_set_style(g_doc, "mw", "max-width", g_max_w);
    snprintf(size, sizeof size, "%dpx", g_h);
    kuex_set_style(g_doc, "mh", "height", size);
    kuex_set_style(g_doc, "mh", "min-height", g_min_h);
    kuex_set_style(g_doc, "mh", "max-height", g_max_h);
    refresh();
}

static void on_width(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_w = control_int("w");
    snprintf(text, sizeof text, "%d%%", g_w);
    kuex_set_text(g_doc, "wValue", text);
    update();
}

static void on_min_width(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "minW", g_min_w, sizeof g_min_w);
    update();
}

static void on_max_width(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "maxW", g_max_w, sizeof g_max_w);
    update();
}

static void on_height(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_h = control_int("h");
    snprintf(text, sizeof text, "%dpx", g_h);
    kuex_set_text(g_doc, "hValue", text);
    update();
}

static void on_min_height(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "minH", g_min_h, sizeof g_min_h);
    update();
}

static void on_max_height(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "maxH", g_max_h, sizeof g_max_h);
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
    return kuex_on(g_doc, "w", "input", on_width, NULL) || kuex_on(g_doc, "minW", "change", on_min_width, NULL) ||
           kuex_on(g_doc, "maxW", "change", on_max_width, NULL) || kuex_on(g_doc, "h", "input", on_height, NULL) ||
           kuex_on(g_doc, "minH", "change", on_min_height, NULL) ||
           kuex_on(g_doc, "maxH", "change", on_max_height, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_06_min_max_sizes",
    "KUI — Min/Max Sizes",
    800, 600,
    0,
    "native/layout/06_min_max_sizes/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
