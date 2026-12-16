/* native/styling/06_z_index (C version). Same page (examples/native/styling/06_z_index/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): z-index and stacking contexts. A and
 * B sit inside the outer #wrap, C is outside #wrap and later in document order, and the three positioned boxes overlap.
 * Three drop-downs write each box's own z-index (auto / -1 / 0 / 1 / 2 / 3); the fourth makes #wrap a stacking context
 * (z-index: 0 or opacity: 0.99), so the z-index values of A and B are only compared inside #wrap and #wrap as a whole is
 * compared with C. The host reads the engine's hit test (hit order is paint order): which box is on top where A and B
 * overlap, where B and C overlap, and where all three overlap; which box covers which on screen is checked by the case's
 * pixel assertions against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 32
#define KX_ID_CAP 128

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_za[KX_VALUE_CAP] = "auto";
static char g_zb[KX_VALUE_CAP] = "auto";
static char g_zc[KX_VALUE_CAP] = "auto";
static char g_ctx[KX_VALUE_CAP] = "none";

/* One drop-down: its id and the state string it writes. */
typedef struct {
    const char* id;
    char* state;
    size_t capacity;
} Select;

static Select g_selects[4] = {
    {"za", g_za, sizeof g_za},
    {"zb", g_zb, sizeof g_zb},
    {"zc", g_zc, sizeof g_zc},
    {"ctx", g_ctx, sizeof g_ctx},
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

/* Writes z-index as an inline style (auto is written as "z-index: auto" too, it overrides an earlier numeric value). */
static void set_z(const char* id, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_style_property(element, "z-index", 0, value, 0, 0);
    kui_element_release(element);
}

/* The topmost element at a point in the stage (relative to the stage's top-left corner): A / B / C as letters, any other
 * element by its id. */
static void top_at(float x, float y, char* out, size_t capacity) {
    const KuiRect arena = bounds_of("arena");
    KuiElement* hit = NULL;
    char id[KX_ID_CAP];
    size_t length = 0;
    snprintf(out, capacity, "none");
    if (kui_document_element_from_point(g_doc, arena.x + x, arena.y + y, &hit) != KUI_OK || !hit) return;
    id[0] = '\0';
    if (kui_element_get_id(hit, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
    id[sizeof id - 1] = '\0';
    kui_element_release(hit);
    if (strcmp(id, "sA") == 0) {
        snprintf(out, capacity, "A");
    } else if (strcmp(id, "sB") == 0) {
        snprintf(out, capacity, "B");
    } else if (strcmp(id, "sC") == 0) {
        snprintf(out, capacity, "C");
    } else if (id[0] != '\0') {
        snprintf(out, capacity, "%s", id);
    }
}

/* Reads the engine's hit test: who is on top in the three overlap areas (the points avoid the letters in the boxes). */
static void refresh(void) {
    char text[KX_ID_CAP];
    top_at(120.0f, 75.0f, text, sizeof text);
    kuex_set_text(g_doc, "rAB", text);
    top_at(200.0f, 125.0f, text, sizeof text);
    kuex_set_text(g_doc, "rBC", text);
    top_at(166.0f, 108.0f, text, sizeof text);
    kuex_set_text(g_doc, "rABC", text);
}

/* Writes the state as inline styles, then reads it back. */
static void update(void) {
    set_z("sA", g_za);
    set_z("sB", g_zb);
    set_z("sC", g_zc);
    set_z("wrap", strcmp(g_ctx, "z0") == 0 ? "0" : "auto");
    kuex_set_style(g_doc, "wrap", "opacity", strcmp(g_ctx, "op") == 0 ? "0.99" : "1");
    refresh();
}

static void on_select(KuiEvent* event, void* user_data) {
    const Select* select = (const Select*)user_data;
    (void)event;
    kuex_get_value(g_doc, select->id, select->state, select->capacity);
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
        if (kuex_on(g_doc, g_selects[i].id, "change", on_select, &g_selects[i])) return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_06_z_index",
    "KUI — z-index",
    800, 600,
    0,
    "native/styling/06_z_index/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
