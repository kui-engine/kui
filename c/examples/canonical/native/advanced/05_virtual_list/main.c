/* native/advanced/05_virtual_list (C version). Same page (examples/native/advanced/05_virtual_list/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the 10,000 rows are the host's
 * own data (an array of ids, row i shows "Item <id>"); the VirtualList keeps only the rows around the viewport in
 * #listContainer (row height 36 px, overscan 5, keyboard on), each one <div class=row data-i=N> with
 * <span class=idx>#N</span><span class=name>Item id</span> and the focus class on the focused row (render_item reads the
 * list's focused index). Top / Row 5000 / Bottom and Go (the row number in the text box, clamped to 1..total, anything
 * else is reported) jump with scroll_to_top / scroll_to_index / scroll_to_bottom; Insert 100 at top / Remove 100 from
 * top change the data set with insert_items / remove_items (the host changes its id array first; the focused row moves
 * with its own data).
 * Clicking a row (one click listener on #listContainer, closest(".row") finds the row, its data-i is the index for
 * set_focused_index) or the keys (arrows, PageUp / PageDown, Home / End; Enter / Space activate) move the focus row;
 * on_focus_change refreshes the list so the old and the new focus row change their look. The Read back panel is read
 * from the list and from the real DOM: logical rows, the rendered range [visible_start, visible_end), the number of
 * real .row elements, the focused and the last activated row; a 250 ms timer refreshes it too, so it follows the wheel.
 * Every action is logged (newest first, 5 lines).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_LOG_LINES 5
#define KX_LOG_LEN 48
#define KX_BATCH 100u      /* rows Insert / Remove handle at a time */
#define KX_MAX_ROWS 20000u /* the demo's limit */

static KuiDocument* g_doc;
static KuiVirtualList* g_list;
static uint32_t g_ids[KX_MAX_ROWS]; /* row i shows "Item g_ids[i]"; Insert's new rows are numbered on from g_next_id */
static size_t g_id_count;
static uint32_t g_next_id = 10001;
static int g_seq = 1; /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* The list's state. Returns 0 (focused_index -1, the rest zero) while the list does not exist yet: the first rows are
 * rendered inside kui_virtual_list_create, before g_list is set. */
static int list_state(KuiCVirtualListState* state) {
    memset(state, 0, sizeof *state);
    if (g_list && kui_virtual_list_get_state(g_list, state) == KUI_OK) return 1;
    memset(state, 0, sizeof *state);
    state->focused_index = -1;
    return 0;
}

/* The focused row now (-1 for none). */
static int32_t focused_index(void) {
    KuiCVirtualListState state;
    list_state(&state);
    return state.focused_index;
}

static uint32_t total_items(void) {
    KuiCVirtualListState state;
    list_state(&state);
    return state.total_items;
}

/* The text box's value as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* jump_text(void) {
    KuiElement* box = kuex_by_id(g_doc, "jump");
    char* text = kuex_value_dup(box);
    if (box) kui_element_release(box);
    if (text) return text;
    text = (char*)malloc(1);
    if (text) text[0] = '\0';
    return text;
}

/* The Read back panel: everything comes from the list and from the real DOM. */
static void render(void) {
    KuiCVirtualListState state;
    KuiElement* container;
    size_t rows = 0;
    char text[96];
    if (!list_state(&state)) return;
    snprintf(text, sizeof text, "%u", (unsigned)state.total_items);
    kuex_set_text(g_doc, "total", text);
    snprintf(text, sizeof text, "[%u, %u)", (unsigned)state.visible_start, (unsigned)state.visible_end);
    kuex_set_text(g_doc, "range", text);
    container = kuex_by_id(g_doc, "listContainer");
    if (container) {
        /* Ask for the number of .row elements only (no buffer): that is all the panel shows. */
        if (kui_element_query_selector_all(container, ".row", 0, NULL, 0, &rows) != KUI_OK) rows = 0;
        kui_element_release(container);
    }
    snprintf(text, sizeof text, "%lu", (unsigned long)rows);
    kuex_set_text(g_doc, "domRows", text);
    if (state.focused_index < 0) {
        snprintf(text, sizeof text, "none");
    } else {
        snprintf(text, sizeof text, "row #%ld (Item %u)", (long)state.focused_index + 1,
                 (unsigned)g_ids[state.focused_index]);
    }
    kuex_set_text(g_doc, "focused", text);
}

/* Row <index>: class row (plus focus on the focused row), data-i, a fixed height and the two spans. */
static KuiElement* render_row(KuiDocument* document, uint32_t index, void* user_data) {
    KuiElement* row = NULL;
    char number[16];
    char html[128];
    (void)user_data;
    if (kui_document_create_element(document, "div", 0, &row) != KUI_OK) return NULL;
    kui_element_set_class_name(row, (int32_t)index == focused_index() ? "row focus" : "row", 0);
    snprintf(number, sizeof number, "%u", (unsigned)index);
    kui_element_set_attribute(row, "data-i", 0, number, 0);
    kui_element_set_style_property(row, "height", 0, "36px", 0, 0);
    snprintf(html, sizeof html, "<span class=\"idx\">#%u</span><span class=\"name\">Item %u</span>",
             (unsigned)index + 1, (unsigned)g_ids[index]);
    kui_element_set_inner_html(row, html, 0);
    return row;
}

static void on_focus_change(int32_t old_index, int32_t new_index, void* user_data) {
    char reason[32];
    (void)old_index;
    (void)user_data;
    /* The old and the new focus row change their look (the focus class is decided while rendering). */
    kui_virtual_list_refresh(g_list);
    if (new_index >= 0) {
        snprintf(reason, sizeof reason, "focus row #%ld", (long)new_index + 1);
        push_log(reason);
    }
    render();
}

static void on_activate(uint32_t index, void* user_data) {
    char text[48];
    char reason[32];
    (void)user_data;
    snprintf(text, sizeof text, "row #%lu (Item %u)", (unsigned long)index + 1, (unsigned)g_ids[index]);
    kuex_set_text(g_doc, "activated", text);
    snprintf(reason, sizeof reason, "activate row #%lu", (unsigned long)index + 1);
    push_log(reason);
}

/* The row's data-i (0 when it has none, like atoi on an empty string). */
static int32_t row_index(KuiElement* row) {
    char text[16];
    size_t length = 0;
    int has = 0;
    text[0] = '\0';
    if (kui_element_has_attribute(row, "data-i", 0, &has) == KUI_OK && has &&
        kui_element_get_attribute(row, "data-i", 0, text, sizeof text, &length) != KUI_OK) {
        text[0] = '\0';
    }
    return (int32_t)atoi(text);
}

/* A click anywhere in the list: only #listContainer carries a listener (event delegation), the target's nearest .row is
 * the one hit. */
static void on_rows_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* row = NULL;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, ".row", 0, &row) == KUI_OK && row) {
        kui_virtual_list_set_focused_index(g_list, row_index(row));
        kui_element_release(row);
    }
    kui_element_release(target);
}

static void on_top(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_virtual_list_scroll_to_top(g_list);
    push_log("scrollToTop");
    render();
}

static void on_middle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_virtual_list_scroll_to_index(g_list, 4999);
    push_log("scrollToIndex 4999");
    render();
}

static void on_bottom(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_virtual_list_scroll_to_bottom(g_list);
    push_log("scrollToBottom");
    render();
}

/* Go: a row number 1..total in the text box; not a number is reported, one out of range is clamped. */
static void on_go(KuiEvent* event, void* user_data) {
    char* text;
    char* end = NULL;
    char reason[48];
    long number;
    long total;
    long row;
    int bad;
    (void)event;
    (void)user_data;
    text = jump_text();
    if (!text) return;
    number = strtol(text, &end, 10);
    bad = text[0] == '\0' || *end != '\0';
    free(text);
    if (bad) {
        push_log("jump: bad row number");
        return;
    }
    total = (long)total_items();
    row = number < 1 ? 1 : number > total ? total : number;
    kui_virtual_list_scroll_to_index(g_list, (uint32_t)(row - 1));
    snprintf(reason, sizeof reason, "scrollToIndex %ld", row - 1);
    push_log(reason);
    render();
}

/* Insert 100 rows at the top: the host puts 100 new ids (numbered on from 10001) in front of its array first, then tells
 * the list. The focused row moves with its own data. */
static void on_insert(KuiEvent* event, void* user_data) {
    char reason[48];
    uint32_t i;
    (void)event;
    (void)user_data;
    if (g_id_count + KX_BATCH > KX_MAX_ROWS) {
        snprintf(reason, sizeof reason, "insert: demo limit %u", KX_MAX_ROWS);
        push_log(reason);
        return;
    }
    memmove(g_ids + KX_BATCH, g_ids, g_id_count * sizeof g_ids[0]);
    for (i = 0; i < KX_BATCH; ++i) g_ids[i] = g_next_id++;
    g_id_count += KX_BATCH;
    kui_virtual_list_insert_items(g_list, 0, KX_BATCH);
    push_log("insertItems(0, 100)");
    render();
}

/* Remove the first 100 rows: the host drops 100 ids from the front of its array first, then tells the list. */
static void on_remove(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_id_count < KX_BATCH) {
        push_log("remove: fewer than 100 rows");
        return;
    }
    memmove(g_ids, g_ids + KX_BATCH, (g_id_count - KX_BATCH) * sizeof g_ids[0]);
    g_id_count -= KX_BATCH;
    kui_virtual_list_remove_items(g_list, 0, KX_BATCH);
    push_log("removeItems(0, 100)");
    render();
}

/* The wheel and the scroll bar move the list without any click: the timer keeps the panel in step. */
static void on_tick(void* user_data) {
    (void)user_data;
    render();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

static int ready(const KuiCExampleHost* host) {
    KuiCVirtualListConfig config;
    KuiElement* container;
    KuiStatus status;
    uint32_t i;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    for (i = 0; i < 10000; ++i) g_ids[i] = i + 1;
    g_id_count = 10000;

    container = kuex_by_id(g_doc, "listContainer");
    if (!container) return 1;
    memset(&config, 0, sizeof config);
    config.total_items = 10000;
    config.item_height = 36.0f;
    config.overscan = 5;
    config.enable_keyboard = 1;
    config.render_item = render_row;
    config.on_focus_change = on_focus_change;
    config.on_activate = on_activate;
    status = kui_virtual_list_create(container, &config, &g_list);
    kui_element_release(container);
    if (status != KUI_OK) return 1;
    render();

    if (kuex_on(g_doc, "listContainer", "click", on_rows_click, NULL) ||
        kuex_on(g_doc, "topBtn", "click", on_top, NULL) ||
        kuex_on(g_doc, "middleBtn", "click", on_middle, NULL) ||
        kuex_on(g_doc, "bottomBtn", "click", on_bottom, NULL) ||
        kuex_on(g_doc, "goBtn", "click", on_go, NULL) ||
        kuex_on(g_doc, "insertBtn", "click", on_insert, NULL) ||
        kuex_on(g_doc, "removeBtn", "click", on_remove, NULL)) {
        return 1;
    }
    if (kui_platform_set_interval(on_tick, NULL, 250, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_05_virtual_list",
    "KUI — Virtual List",
    800, 600,
    0,
    "native/advanced/05_virtual_list/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
