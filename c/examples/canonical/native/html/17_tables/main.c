/* native/html/17_tables (C version). Same page (examples/native/html/17_tables/page.html, shared by every language) and
 * the same host logic as the C++ master (main.cpp next to that page): #tbl is a table with a caption, two header rows
 * (Team spans two rows with rowspan, Q1 / Q2 each span two columns with colspan) and three body rows. The drop-downs and
 * the sliders on the right write border-collapse, border-spacing, caption-side, table-layout and the cell padding (the
 * custom property --pad) as #tbl's inline style, and Zebra rows toggles the stripe class; the host reads the real result
 * back after the engine has laid the page out: the size of the table, where the caption is and how tall, the size of the
 * rowspan / colspan cells, the widths of the five columns and the heights of the three body rows. With collapsed borders
 * border-spacing has no effect, so its slider is disabled.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_collapse[KX_VALUE_CAP] = "separate";
static int g_spacing = 2;
static char g_side[KX_VALUE_CAP] = "top";
static char g_layout[KX_VALUE_CAP] = "auto";
static int g_pad = 4;
static int g_zebra = 0;

static int rounded(float value) { return (int)lround((double)value); }

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    (void)kui_element_get_bounding_rect(element, &rect);
    kui_element_release(element);
    return rect;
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

/* Sets (or removes) the disabled attribute of the element with that id. */
static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) {
        kui_element_set_attribute(element, "disabled", 0, "", 0);
    } else {
        kui_element_remove_attribute(element, "disabled", 0);
    }
    kui_element_release(element);
}

/* Shows the rounded widths (or heights) of the elements with those ids, joined with " · ", in the cell with that id. */
static void show_joined(const char* cell_id, const char* const* ids, size_t count, int use_height) {
    char text[160];
    size_t used = 0;
    size_t i;
    text[0] = '\0';
    for (i = 0; i < count; ++i) {
        const KuiRect rect = bounds_of(ids[i]);
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%d", i ? " · " : "",
                                 rounded(use_height ? rect.height : rect.width));
        if (used >= sizeof text) break;
    }
    kuex_set_text(g_doc, cell_id, text);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    static const char* const k_cols[] = {"hTeam", "hQ1p", "hQ1a", "hQ2p", "hQ2a"};
    static const char* const k_rows[] = {"r1", "r2", "r3"};
    const KuiRect table = bounds_of("tbl");
    const KuiRect cap = bounds_of("cap");
    char text[64];
    snprintf(text, sizeof text, "%d × %d", rounded(table.width), rounded(table.height));
    kuex_set_text(g_doc, "rTable", text);
    snprintf(text, sizeof text, "y %d  h %d", rounded(cap.y - table.y), rounded(cap.height));
    kuex_set_text(g_doc, "rCaption", text);
    snprintf(text, sizeof text, "%d", rounded(bounds_of("hTeam").height));
    kuex_set_text(g_doc, "rRowspan", text);
    snprintf(text, sizeof text, "%d", rounded(bounds_of("hQ1").width));
    kuex_set_text(g_doc, "rColspan", text);
    show_joined("rCols", k_cols, sizeof k_cols / sizeof k_cols[0], 0);
    show_joined("rRows", k_rows, sizeof k_rows / sizeof k_rows[0], 1);
}

/* Writes the state as #tbl's inline style and class, then reads the result back. */
static void update(void) {
    const int collapsed = strcmp(g_collapse, "collapse") == 0;
    char px[KX_VALUE_CAP + 4];
    char css[96];
    kuex_set_style(g_doc, "tbl", "border-collapse", g_collapse);
    snprintf(px, sizeof px, "%dpx", g_spacing);
    kuex_set_style(g_doc, "tbl", "border-spacing", px);
    kuex_set_style(g_doc, "tbl", "caption-side", g_side);
    kuex_set_style(g_doc, "tbl", "table-layout", g_layout);
    snprintf(px, sizeof px, "%dpx", g_pad);
    kuex_set_style(g_doc, "tbl", "--pad", px);
    kuex_set_class(g_doc, "tbl", g_zebra ? "tbl zebra" : "tbl");
    set_disabled("spacing", collapsed);
    if (collapsed) {
        snprintf(css, sizeof css, "collapse");
    } else {
        snprintf(css, sizeof css, "separate · spacing %dpx", g_spacing);
    }
    kuex_set_text(g_doc, "css", css);
    refresh();
}

static void on_collapse(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "collapse", g_collapse, sizeof g_collapse);
    update();
}

static void on_spacing(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "spacing", value, sizeof value);
    g_spacing = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_spacing);
    kuex_set_text(g_doc, "spacingValue", px);
    update();
}

static void on_side(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "side", g_side, sizeof g_side);
    update();
}

static void on_layout(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "layout", g_layout, sizeof g_layout);
    update();
}

static void on_pad(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char px[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "pad", value, sizeof value);
    g_pad = atoi(value);
    snprintf(px, sizeof px, "%dpx", g_pad);
    kuex_set_text(g_doc, "padValue", px);
    update();
}

static void on_zebra(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_zebra = is_checked("zebra");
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
    return kuex_on(g_doc, "collapse", "change", on_collapse, NULL) ||
           kuex_on(g_doc, "spacing", "input", on_spacing, NULL) ||
           kuex_on(g_doc, "side", "change", on_side, NULL) ||
           kuex_on(g_doc, "layout", "change", on_layout, NULL) ||
           kuex_on(g_doc, "pad", "input", on_pad, NULL) ||
           kuex_on(g_doc, "zebra", "change", on_zebra, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_17_tables",
    "KUI — Tables",
    800, 600,
    0,
    "native/html/17_tables/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
