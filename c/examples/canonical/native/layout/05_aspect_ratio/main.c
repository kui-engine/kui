/* native/layout/05_aspect_ratio (C version). Same page (examples/native/layout/05_aspect_ratio/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #ar is the demo box, #stage is its
 * container. The first drop-down picks the ratio (1:1, 16:9, 4:3, 3:2, 21:9, 9:16), the second picks how the box is sized
 * (width only with height auto so height = width / ratio, height only with width auto so width = height * ratio since the
 * box is a flex item, both set so the ratio no longer matters, or a cell of a three-column grid whose width the cell
 * decides), and the two sliders give the width / height. The host reads the real result back once the engine has laid
 * the page out: the box's width x height, its actual width-to-height ratio and the declared ratio.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_RATIO_COUNT 6

typedef struct KxRatio {
    const char* value;
    const char* label;
    int w;
    int h;
} KxRatio;

static const KxRatio k_ratios[KX_RATIO_COUNT] = {
    {"1 / 1", "1:1", 1, 1}, {"16 / 9", "16:9", 16, 9}, {"4 / 3", "4:3", 4, 3},
    {"3 / 2", "3:2", 3, 2}, {"21 / 9", "21:9", 21, 9}, {"9 / 16", "9:16", 9, 16},
};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_ratio = 1;
static char g_mode[KX_VALUE_CAP] = "width";
static int g_w = 100;
static int g_h = 80;

static int rounded(float value) { return (int)lround((double)value); }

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

/* Writes a count of hundredths as a two-decimal number into buf: 178 -> "1.78", 150 -> "1.50", 56 -> "0.56". */
static void two_decimals(long hundredths, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%ld.%02ld", hundredths / 100, hundredths % 100);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    const KuiRect box = bounds_of("ar");
    const int width = rounded(box.width);
    const int height = rounded(box.height);
    const KxRatio* declared = &k_ratios[g_ratio];
    char text[KX_VALUE_CAP * 2];
    snprintf(text, sizeof text, "%d × %d", width, height);
    kuex_set_text(g_doc, "rSize", text);
    if (height > 0) {
        two_decimals(lround(100.0 * width / height), text, sizeof text);
    } else {
        snprintf(text, sizeof text, "-");
    }
    kuex_set_text(g_doc, "rRatio", text);
    two_decimals(lround(100.0 * declared->w / declared->h), text, sizeof text);
    kuex_set_text(g_doc, "rDeclared", text);
}

/* Writes the state as the container's and the box's inline styles, then reads the result back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    const int set_width = strcmp(g_mode, "width") == 0 || strcmp(g_mode, "both") == 0;
    const int set_height = strcmp(g_mode, "height") == 0 || strcmp(g_mode, "both") == 0;
    kuex_set_style(g_doc, "stage", "display", strcmp(g_mode, "grid") == 0 ? "grid" : "flex");
    kuex_set_style(g_doc, "ar", "aspect-ratio", k_ratios[g_ratio].value);
    snprintf(size, sizeof size, "%dpx", g_w);
    kuex_set_style(g_doc, "ar", "width", set_width ? size : "auto");
    snprintf(size, sizeof size, "%dpx", g_h);
    kuex_set_style(g_doc, "ar", "height", set_height ? size : "auto");
    kuex_set_text(g_doc, "arLabel", k_ratios[g_ratio].label);
    refresh();
}

static void on_ratio(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    int i;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "ratio", value, sizeof value);
    for (i = 0; i < KX_RATIO_COUNT; ++i) {
        if (strcmp(value, k_ratios[i].value) == 0) g_ratio = i;
    }
    update();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mode", g_mode, sizeof g_mode);
    update();
}

static void on_width(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_w = control_int("w");
    snprintf(text, sizeof text, "%dpx", g_w);
    kuex_set_text(g_doc, "wValue", text);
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
    return kuex_on(g_doc, "ratio", "change", on_ratio, NULL) || kuex_on(g_doc, "mode", "change", on_mode, NULL) ||
           kuex_on(g_doc, "w", "input", on_width, NULL) || kuex_on(g_doc, "h", "input", on_height, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_05_aspect_ratio",
    "KUI — Aspect Ratio",
    800, 600,
    0,
    "native/layout/05_aspect_ratio/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
