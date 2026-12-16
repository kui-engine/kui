/* native/html/02_flexbox (C version). Same page (examples/native/html/02_flexbox/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): the page's #flex is a display: flex container
 * (160px high) with up to five 84px-wide items A..E. The controls on the right change its flex-direction / flex-wrap /
 * justify-content / align-items / gap as inline styles, the "items" slider decides how many items are shown (3..5, the
 * rest get display: none) and the check box gives item C flex-grow: 1. After every change the host lists the position and
 * size of every visible item relative to the container (getBoundingClientRect minus the container's) in "Item rectangles"
 * as the engine really laid them out, counts how many lines there are now (along the main axis the items keep moving
 * forward inside a line and fold back at a wrap: row looks at x not growing, row-reverse at x not shrinking, column /
 * column-reverse at y; nowrap is always 1 line), and "Written CSS" shows the declarations just written to the container.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_ITEMS 5
#define KX_VALUE_CAP 32
#define KX_LINE_CAP 64

static const char* const k_item_ids[KX_ITEMS] = {"i1", "i2", "i3", "i4", "i5"};
static const char k_item_names[KX_ITEMS] = {'A', 'B', 'C', 'D', 'E'};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_direction[KX_VALUE_CAP] = "row";
static char g_wrap[KX_VALUE_CAP] = "nowrap";
static char g_justify[KX_VALUE_CAP] = "flex-start";
static char g_align[KX_VALUE_CAP] = "stretch";
static int g_gap = 8;
static int g_count = 4;
static int g_grow = 0;

typedef struct {
    const char* id; /* the <select> */
    char* value;    /* the state field it fills */
} KxSelect;

static const KxSelect k_selects[] = {
    {"direction", g_direction},
    {"wrap", g_wrap},
    {"justify", g_justify},
    {"align", g_align},
};

static int rounded(float value) { return (int)lround((double)value); }

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* Writes the state as the container's inline style, decides which items show and whether C grows, and lists the
 * written declarations in "Written CSS". */
static void apply_all(void) {
    char px[KX_VALUE_CAP + 4];
    char css[384];
    int i;
    snprintf(px, sizeof px, "%dpx", g_gap);
    kuex_set_style(g_doc, "flex", "flex-direction", g_direction);
    kuex_set_style(g_doc, "flex", "flex-wrap", g_wrap);
    kuex_set_style(g_doc, "flex", "justify-content", g_justify);
    kuex_set_style(g_doc, "flex", "align-items", g_align);
    kuex_set_style(g_doc, "flex", "gap", px);
    for (i = 0; i < KX_ITEMS; ++i) kuex_set_style(g_doc, k_item_ids[i], "display", i < g_count ? "block" : "none");
    kuex_set_style(g_doc, "i3", "flex-grow", g_grow ? "1" : "0");
    snprintf(css, sizeof css, "flex-direction: %s; flex-wrap: %s;\njustify-content: %s;\nalign-items: %s; gap: %dpx;",
             g_direction, g_wrap, g_justify, g_align, g_gap);
    kuex_set_text(g_doc, "css", css);
}

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    (void)kui_element_get_bounding_rect(element, &rect);
    kui_element_release(element);
    return rect;
}

/* Position and size of every visible item relative to the container, and how many lines there are now. */
static void refresh(void) {
    const KuiRect container = bounds_of("flex");
    const int vertical = strcmp(g_direction, "column") == 0 || strcmp(g_direction, "column-reverse") == 0;
    const int reversed = strcmp(g_direction, "row-reverse") == 0 || strcmp(g_direction, "column-reverse") == 0;
    char text[KX_ITEMS * KX_LINE_CAP + 16];
    char line[KX_LINE_CAP];
    char lines_text[32];
    size_t used = 0;
    int lines = 1, previous = 0;
    int i;
    text[0] = '\0';
    for (i = 0; i < g_count && i < KX_ITEMS; ++i) {
        const KuiRect r = bounds_of(k_item_ids[i]);
        const int x = rounded(r.x - container.x), y = rounded(r.y - container.y);
        const int along = vertical ? y : x; /* main-axis coordinate: moves forward inside a line, folds back at a wrap */
        snprintf(line, sizeof line, "%c  x %3d  y %3d  w %3d  h %3d", k_item_names[i], x, y, rounded(r.width),
                 rounded(r.height));
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", line);
        if (i > 0 && (reversed ? along >= previous : along <= previous)) ++lines;
        previous = along;
    }
    kuex_set_text(g_doc, "rects", text);
    snprintf(lines_text, sizeof lines_text, "Lines: %d", lines);
    kuex_set_text(g_doc, "lines", lines_text);
}

static void update(void) {
    apply_all();
    refresh();
}

/* The four drop-downs: the value is the CSS keyword, written to the container as it is. */
static void on_select(KuiEvent* event, void* user_data) {
    const KxSelect* entry = (const KxSelect*)user_data;
    (void)event;
    kuex_get_value(g_doc, entry->id, entry->value, KX_VALUE_CAP);
    update();
}

static void on_gap(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "gap", value, sizeof value);
    g_gap = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_gap);
    kuex_set_text(g_doc, "gapValue", px);
    update();
}

static void on_count(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "count", value, sizeof value);
    g_count = atoi(value);
    if (g_count < 3) g_count = 3;
    if (g_count > KX_ITEMS) g_count = KX_ITEMS;
    snprintf(text, sizeof text, "%d", g_count);
    kuex_set_text(g_doc, "countValue", text);
    update();
}

static void on_grow(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_grow = is_checked("grow");
    update();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --fx-ink token. */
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
    size_t i;
    g_doc = host->document;
    update();
    for (i = 0; i < sizeof k_selects / sizeof k_selects[0]; ++i) {
        if (kuex_on(g_doc, k_selects[i].id, "change", on_select, (void*)&k_selects[i])) return 1;
    }
    return kuex_on(g_doc, "gap", "input", on_gap, NULL) || kuex_on(g_doc, "count", "input", on_count, NULL) ||
           kuex_on(g_doc, "grow", "change", on_grow, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_02_flexbox",
    "KUI — Flexbox Layout",
    800, 600,
    0,
    "native/html/02_flexbox/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
