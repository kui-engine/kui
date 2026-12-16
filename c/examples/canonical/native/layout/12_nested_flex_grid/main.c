/* native/layout/12_nested_flex_grid (C version). Same page (examples/native/layout/12_nested_flex_grid/page.html, shared
 * by every language) and the same host logic as the C++ master (main.cpp next to that page): an app shell. #app is a grid
 * (sidebar + 1fr main area, 32px header + 1fr), the header #hdr spans both columns and is a flex row (the avatar #av is
 * pushed to the right by margin-left: auto), the sidebar #sb is a flex column, the main area #mn holds the card grid #cg
 * (repeat(auto-fill, minmax(min width, 1fr))) and every card #c1..#c6 is itself a flex column (value / label / progress
 * bar whose fill is a percentage of the track). The drop-down and the sliders change the sidebar width, the card minimum
 * width, the gap between cards and the number of cards; the host writes them as inline styles (long-hand only), then reads
 * the real result back once the engine has laid the page out: the sidebar width, the main area (w x h), how many columns
 * and rows the cards form, one card (w x h), the avatar's distance to the header's right edge and the first bar's fill
 * against its track.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 96
#define KX_CARDS 6

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_sb[KX_VALUE_CAP] = "160px";
static int g_minw = 100;
static int g_gap = 8;
static int g_n = 6;

static const char* const k_card_ids[KX_CARDS] = {"c1", "c2", "c3", "c4", "c5", "c6"};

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

/* Writes "<value>px" (no space: it is a CSS length) into the element with that id as text. */
static void set_px_text(const char* id, int value) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%dpx", value);
    kuex_set_text(g_doc, id, text);
}

/* Writes "<w> x <h> px" (x is U+00D7) into the element with that id. */
static void set_size_text(const char* id, float width, float height) {
    char text[KX_TEXT_CAP];
    snprintf(text, sizeof text, "%d \xC3\x97 %d px", rounded(width), rounded(height));
    kuex_set_text(g_doc, id, text);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    char text[KX_TEXT_CAP];
    KuiRect main_area, first, header, avatar, track, fill;
    int columns = 0;
    int rows = 0;
    int i;
    float last_y;

    snprintf(text, sizeof text, "%d px", rounded(bounds_of("sb").width));
    kuex_set_text(g_doc, "rSb", text);
    main_area = bounds_of("mn");
    set_size_text("rMain", main_area.width, main_area.height);

    /* How many columns and rows the cards form: the cards on the first card's line are the columns, every lower line
     * below that adds a row. */
    first = bounds_of("c1");
    last_y = first.y - 1.0f;
    for (i = 0; i < g_n && i < KX_CARDS; ++i) {
        const KuiRect card = bounds_of(k_card_ids[i]);
        if (fabsf(card.y - first.y) < 0.5f) ++columns;
        if (card.y > last_y + 0.5f) {
            ++rows;
            last_y = card.y;
        }
    }
    snprintf(text, sizeof text, "%d \xC3\x97 %d", columns, rows);
    kuex_set_text(g_doc, "rGrid", text);
    set_size_text("rCard", first.width, first.height);

    header = bounds_of("hdr");
    avatar = bounds_of("av");
    snprintf(text, sizeof text, "%d px", rounded((header.x + header.width) - (avatar.x + avatar.width)));
    kuex_set_text(g_doc, "rAvatar", text);

    track = bounds_of("t1");
    fill = bounds_of("f1");
    snprintf(text, sizeof text, "%d of %d px", rounded(fill.width), rounded(track.width));
    kuex_set_text(g_doc, "rBar", text);
}

/* Writes the state as inline styles (long-hand only), then reads the result back. */
static void update(void) {
    char text[KX_TEXT_CAP];
    int i;

    snprintf(text, sizeof text, "%s 1fr", g_sb);
    kuex_set_style(g_doc, "app", "grid-template-columns", text);
    snprintf(text, sizeof text, "repeat(auto-fill, minmax(%dpx, 1fr))", g_minw);
    kuex_set_style(g_doc, "cg", "grid-template-columns", text);
    snprintf(text, sizeof text, "%dpx", g_gap);
    kuex_set_style(g_doc, "cg", "column-gap", text);
    kuex_set_style(g_doc, "cg", "row-gap", text);
    for (i = 0; i < KX_CARDS; ++i) {
        kuex_set_style(g_doc, k_card_ids[i], "display", i < g_n ? "flex" : "none");
    }
    refresh();
}

static void on_sb(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "sbw", g_sb, sizeof g_sb);
    update();
}

static void on_minw(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_minw = control_int("minw");
    set_px_text("minwValue", g_minw);
    update();
}

static void on_gap(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_gap = control_int("gap");
    set_px_text("gapValue", g_gap);
    update();
}

static void on_n(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_n = control_int("n");
    snprintf(text, sizeof text, "%d", g_n);
    kuex_set_text(g_doc, "nValue", text);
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
    return kuex_on(g_doc, "sbw", "change", on_sb, NULL) || kuex_on(g_doc, "minw", "input", on_minw, NULL) ||
           kuex_on(g_doc, "gap", "input", on_gap, NULL) || kuex_on(g_doc, "n", "input", on_n, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_layout_12_nested_flex_grid",
    "KUI — Nested Flex+Grid",
    800, 600,
    0,
    "native/layout/12_nested_flex_grid/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
