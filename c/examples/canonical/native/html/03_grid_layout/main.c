/* native/html/03_grid_layout (C version). Same page (examples/native/html/03_grid_layout/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page's #grid is a display: grid
 * container (140px high, 44px rows) with six cells. The controls on the right change grid-template (three track
 * writings: equal repeat(3, 1fr), fixed + flexible 120px 1fr 80px, auto-fill + minmax(96px, 1fr); plus a named-areas
 * template with grid-template-areas: header / side / main / footer), grid-auto-flow (row / row dense / column) and gap
 * as inline styles, and two check boxes let cell 1 span two columns (grid-column: span 2) and cell 4 span two rows
 * (grid-row: span 2); the named-areas template places cells 1..4 by name with grid-area and hides cells 5 and 6. After
 * every change the host lists the position and size of every visible cell relative to the container
 * (getBoundingClientRect minus the container's) in "Cell rectangles" as the engine really laid them out, counts how many
 * columns and rows there are now (how many different x and y the visible cells have), and "Written CSS" shows the
 * declarations just written to the container.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_CELLS 6
#define KX_AREA_CELLS 4
#define KX_VALUE_CAP 32
#define KX_LINE_CAP 64
#define KX_AREAS "\"header header\" \"side main\" \"footer footer\""

static const char* const k_cell_ids[KX_CELLS] = {"c1", "c2", "c3", "c4", "c5", "c6"};
static const char* const k_area_names[KX_AREA_CELLS] = {"header", "side", "main", "footer"};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_template[KX_VALUE_CAP] = "equal";
static char g_flow[KX_VALUE_CAP] = "row";
static int g_gap = 8;
static int g_span1 = 0;
static int g_span4 = 0;

typedef struct {
    const char* id; /* the <select> */
    char* value;    /* the state field it fills */
} KxSelect;

static const KxSelect k_selects[] = {
    {"template", g_template},
    {"flow", g_flow},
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

/* Removes one inline style property of the element with that id. */
static void clear_style(const char* id, const char* property) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_remove_style_property(element, property, 0);
    kui_element_release(element);
}

/* Writes the state as the container's and the cells' inline style and lists the written declarations in "Written CSS". */
static void apply_all(void) {
    const int areas = strcmp(g_template, "areas") == 0;
    const char* columns;
    char px[KX_VALUE_CAP + 4];
    char css[384];
    int i;
    if (strcmp(g_template, "equal") == 0) columns = "repeat(3, 1fr)";
    else if (strcmp(g_template, "mixed") == 0) columns = "120px 1fr 80px";
    else if (strcmp(g_template, "autofill") == 0) columns = "repeat(auto-fill, minmax(96px, 1fr))";
    else columns = "110px 1fr";
    snprintf(px, sizeof px, "%dpx", g_gap);
    kuex_set_style(g_doc, "grid", "grid-template-columns", columns);
    kuex_set_style(g_doc, "grid", "grid-template-rows", areas ? "44px 1fr 44px" : "none");
    kuex_set_style(g_doc, "grid", "grid-template-areas", areas ? KX_AREAS : "none");
    kuex_set_style(g_doc, "grid", "grid-auto-flow", g_flow);
    kuex_set_style(g_doc, "grid", "gap", px);
    for (i = 0; i < KX_CELLS; ++i) {
        kuex_set_style(g_doc, k_cell_ids[i], "display", areas && i >= KX_AREA_CELLS ? "none" : "flex");
        /* The named-areas template places cells 1..4 by name; the other templates do not write grid-area (writing it as
         * auto collapses the cell), and spans are written only when wanted. */
        if (areas && i < KX_AREA_CELLS) kuex_set_style(g_doc, k_cell_ids[i], "grid-area", k_area_names[i]);
        else clear_style(k_cell_ids[i], "grid-area");
    }
    if (!areas && g_span1) kuex_set_style(g_doc, "c1", "grid-column", "span 2");
    else if (!areas) clear_style("c1", "grid-column");
    if (!areas && g_span4) kuex_set_style(g_doc, "c4", "grid-row", "span 2");
    else if (!areas) clear_style("c4", "grid-row");
    if (areas) {
        snprintf(css, sizeof css,
                 "grid-template-areas: " KX_AREAS ";\ngrid-template-columns: 110px 1fr;\n"
                 "grid-template-rows: 44px 1fr 44px; gap: %dpx;",
                 g_gap);
    } else {
        snprintf(css, sizeof css, "grid-template-columns: %s;\ngrid-auto-flow: %s; gap: %dpx;", columns, g_flow, g_gap);
    }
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

/* Adds value to a small set of distinct ints (at most KX_CELLS of them). */
static void add_distinct(int* values, int* count, int value) {
    int i;
    for (i = 0; i < *count; ++i) {
        if (values[i] == value) return;
    }
    values[(*count)++] = value;
}

/* Position and size of every visible cell relative to the container, and how many columns and rows there are now. */
static void refresh(void) {
    const KuiRect container = bounds_of("grid");
    const int areas = strcmp(g_template, "areas") == 0;
    const int visible = areas ? KX_AREA_CELLS : KX_CELLS;
    char text[KX_CELLS * KX_LINE_CAP + 16];
    char line[KX_LINE_CAP];
    char tracks_text[64];
    int xs[KX_CELLS], ys[KX_CELLS];
    int column_count = 0, row_count = 0;
    size_t used = 0;
    int i;
    text[0] = '\0';
    for (i = 0; i < visible; ++i) {
        const KuiRect r = bounds_of(k_cell_ids[i]);
        const int x = rounded(r.x - container.x), y = rounded(r.y - container.y);
        snprintf(line, sizeof line, "%d  x %3d  y %3d  w %3d  h %3d", i + 1, x, y, rounded(r.width), rounded(r.height));
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", line);
        add_distinct(xs, &column_count, x);
        add_distinct(ys, &row_count, y);
    }
    kuex_set_text(g_doc, "rects", text);
    snprintf(tracks_text, sizeof tracks_text, "Columns %d \xC2\xB7 Rows %d", column_count, row_count);
    kuex_set_text(g_doc, "tracks", tracks_text);
}

static void update(void) {
    apply_all();
    refresh();
}

/* The two drop-downs: grid-template and grid-auto-flow. */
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

static void on_span1(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_span1 = is_checked("span1");
    update();
}

static void on_span4(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_span4 = is_checked("span4");
    update();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --gd-ink token. */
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
    return kuex_on(g_doc, "gap", "input", on_gap, NULL) || kuex_on(g_doc, "span1", "change", on_span1, NULL) ||
           kuex_on(g_doc, "span4", "change", on_span4, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_03_grid_layout",
    "KUI — CSS Grid",
    800, 600,
    0,
    "native/html/03_grid_layout/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
