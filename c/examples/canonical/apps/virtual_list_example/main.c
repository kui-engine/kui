/* apps/virtual_list_example (C version). Same page (examples/apps/virtual_list_example/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): two virtualized components carrying a lot of data.
 *
 * Left, a VirtualList of 100,000 rows (32 px each, 5 extra rows rendered above and below the viewport): only the few dozen rows
 * near the viewport are in the DOM and they are recycled while scrolling. Each row is <div class="vrow even|odd [major|milestone]"
 * data-i=N> with three spans (idx, txt, par); the host only adds classes, the look is in page.html. The buttons insert 1000 rows
 * at the start / middle / end and remove 1000 rows in the middle (the row numbers shift, the row text is the row number); the
 * Index box + Go jump to any row, "Jump to 50,000" and Top are fixed jumps. Every action is timed with a monotonic clock and
 * written into the "VirtualList state" box (the times are for reference, they vary with the machine).
 *
 * That box is read back from the component and from the real DOM: total rows, the rendered range [start, end), the number of
 * .vrow elements in #vlist, the recycle pool, the total height, scrollTop, the time of the first setup and the last change. It is
 * refreshed from the scroll event of #vlist and after every action.
 *
 * Right, a ListView of 50,000 items (single selection, an icon letter and two lines of text, every 50th item is disabled); the
 * selection is written under the list and Clear drops it. The ListView does not handle the keyboard itself, so the host listens
 * for keydown on the list: Up / Down move the selection past the disabled items and keep the new item visible, Enter "opens" it.
 * The row colours follow the theme: the VirtualList rows only get classes (the colours are in page.html), the ListView gets
 * var(--kx-...) strings in its configuration, so switching the theme needs no rebuild.
 *
 * jump_to goes around kui_virtual_list_scroll_to_index for the rows of the last screen: they cannot reach the top of the
 * viewport, and scroll_to_index computes the rendered range from the unclamped target position while the container stops at its
 * largest scroll offset, which leaves the row at the top of the viewport unrendered (an empty row). Those jumps use
 * scroll_to_bottom instead.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* strict C11 only declares clock_gettime with this */
#endif

#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#define KX_ROWS 100000u
#define KX_BATCH 1000u
#define KX_ITEMS 50000
#define KX_ROW_HEIGHT 32.0f
#define KX_ITEM_HEIGHT 36.0f
#define KX_OVERSCAN 5u
#define KX_STATS_CAP 512
#define KX_TEXT_CAP 96
#define KX_DOT "\xC2\xB7" /* U+00B7 */

static const char* const k_kinds[] = {"Document", "Folder", "Tool", "Package", "Web", "Power"};

static KuiDocument* g_doc;
static KuiVirtualList* g_vlist;
static KuiListView* g_lview;
static double g_setup_ms;
static int g_changes;
static char g_last_change[KX_TEXT_CAP] = "none";
static int g_selected = -1;

/* ---- Clock ---- */

static double now_ms(void) {
#ifdef _WIN32
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)frequency.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1.0e6;
#endif
}

/* ---- Readings ---- */

static int round_px(float value) { return (int)(value + 0.5f); }

static uint32_t total_items(void) {
    KuiCVirtualListState state;
    memset(&state, 0, sizeof state);
    (void)kui_virtual_list_get_state(g_vlist, &state);
    return state.total_items;
}

/* The element's scrollTop (0 when the page has no such element). */
static float scroll_top_of(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    float top = 0.0f;
    if (!element) return 0.0f;
    (void)kui_element_get_scroll_metrics(element, NULL, &top, NULL, NULL);
    kui_element_release(element);
    return top;
}

/* The element's clientHeight (0 when the page has no such element). */
static float client_height_of(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    float height = 0.0f;
    if (!element) return 0.0f;
    (void)kui_element_get_client_metrics(element, NULL, NULL, NULL, &height);
    kui_element_release(element);
    return height;
}

/* The number of real .vrow elements in #vlist: ask for the count only (no buffer). */
static size_t count_rows(void) {
    KuiElement* box = kuex_by_id(g_doc, "vlist");
    size_t rows = 0;
    if (!box) return 0;
    if (kui_element_query_selector_all(box, ".vrow", 0, NULL, 0, &rows) != KUI_OK) rows = 0;
    kui_element_release(box);
    return rows;
}

static void refresh_stats(void) {
    KuiCVirtualListState state;
    char text[KX_STATS_CAP];
    memset(&state, 0, sizeof state);
    if (!g_vlist || kui_virtual_list_get_state(g_vlist, &state) != KUI_OK) return;
    snprintf(text, sizeof text,
             "Total items   %u\n"
             "Rendered      [%u, %u)\n"
             "DOM rows      %lu\n"
             "Recycle pool  %u\n"
             "Total height  %d px\n"
             "Scroll top    %d px\n"
             "Setup         %.2f ms\n"
             "Last change   %s",
             (unsigned)state.total_items, (unsigned)state.visible_start, (unsigned)state.visible_end,
             (unsigned long)count_rows(), (unsigned)state.recycle_pool_size, round_px(state.total_height),
             round_px(scroll_top_of("vlist")), g_setup_ms, g_last_change);
    kuex_set_text(g_doc, "stats", text);
}

/* ---- VirtualList rows ---- */

/* "Item #N", with the milestone / major marks every 1000 / 10000 rows. */
static void row_text(uint32_t index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "Item #%u%s%s", (unsigned)index, index % 1000 == 0 ? "  ** milestone **" : "",
             index % 10000 == 0 ? "  >>> MAJOR <<<" : "");
}

static KuiElement* make_span(KuiDocument* document, const char* class_name, const char* text) {
    KuiElement* span = kuex_make_element(document, "span", text, NULL);
    if (span) kui_element_set_class_name(span, class_name, 0);
    return span;
}

/* Row <index>: classes vrow even|odd (+ major on every 10000th row, milestone on every other 1000th), data-i, a fixed height
 * and the idx / txt / par spans. */
static KuiElement* render_row(KuiDocument* document, uint32_t index, void* user_data) {
    KuiElement* row = NULL;
    char class_name[48];
    char number[16];
    char text[KX_TEXT_CAP];
    (void)user_data;
    if (kui_document_create_element(document, "div", 0, &row) != KUI_OK) return NULL;
    snprintf(class_name, sizeof class_name, "vrow %s%s", index % 2 == 0 ? "even" : "odd",
             index % 10000 == 0 ? " major" : index % 1000 == 0 ? " milestone" : "");
    kui_element_set_class_name(row, class_name, 0);
    snprintf(number, sizeof number, "%u", (unsigned)index);
    kui_element_set_attribute(row, "data-i", 0, number, 0);
    kui_element_set_style_property(row, "height", 0, "32px", 0, 0);
    kuex_append_release(row, make_span(document, "idx", number));
    row_text(index, text, sizeof text);
    kuex_append_release(row, make_span(document, "txt", text));
    kuex_append_release(row, make_span(document, "par", index % 2 == 0 ? "even" : "odd"));
    return row;
}

/* ---- VirtualList actions ---- */

/* One insert or remove of 1000 rows: timed, counted, written to the message line, then the reading is refreshed. */
static void change(int insert, uint32_t at) {
    char message[KX_TEXT_CAP];
    double ms;
    const double t0 = now_ms();
    if (insert) (void)kui_virtual_list_insert_items(g_vlist, at, KX_BATCH);
    else (void)kui_virtual_list_remove_items(g_vlist, at, KX_BATCH);
    ms = now_ms() - t0;
    ++g_changes;
    snprintf(g_last_change, sizeof g_last_change, "#%d %c%u at %u (%.2f ms)", g_changes, insert ? '+' : '-',
             (unsigned)KX_BATCH, (unsigned)at, ms);
    snprintf(message, sizeof message, "%s %u rows at %u", insert ? "Inserted" : "Removed", (unsigned)KX_BATCH,
             (unsigned)at);
    kuex_set_text(g_doc, "vmsg", message);
    refresh_stats();
}

/* The Index box takes a whole number below the row count (blanks around it are ignored, at most 100 million); anything else
 * gives -1. */
static long long parse_index(const char* text) {
    const char* first = text;
    const char* end;
    long long value = 0;
    while (*first == ' ') ++first;
    if (*first == '\0') return -1;
    end = first + strlen(first);
    while (end > first && end[-1] == ' ') --end;
    for (; first < end; ++first) {
        if (*first < '0' || *first > '9') return -1;
        value = value * 10 + (*first - '0');
        if (value > 100000000LL) return -1;
    }
    return value < (long long)total_items() ? value : -1;
}

/* Scrolls row <index> to the top of the viewport; the rows of the last screen cannot reach the top, so they go to the bottom
 * (see the header comment). */
static void jump_to(uint32_t index) {
    KuiCVirtualListState state;
    char message[KX_TEXT_CAP];
    float max_top;
    memset(&state, 0, sizeof state);
    (void)kui_virtual_list_get_state(g_vlist, &state);
    max_top = state.total_height - client_height_of("vlist");
    if ((float)index * KX_ROW_HEIGHT > max_top) (void)kui_virtual_list_scroll_to_bottom(g_vlist);
    else (void)kui_virtual_list_scroll_to_index(g_vlist, index);
    snprintf(message, sizeof message, "Scrolled to row %u", (unsigned)index);
    kuex_set_text(g_doc, "vmsg", message);
    refresh_stats();
}

static void on_vlist_scroll(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh_stats();
}

static void on_insert_start(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    change(1, 0);
}

static void on_insert_middle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    change(1, total_items() / 2);
}

static void on_insert_end(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    change(1, total_items());
}

static void on_remove_middle(KuiEvent* event, void* user_data) {
    const uint32_t total = total_items();
    (void)event;
    (void)user_data;
    if (total < KX_BATCH) return;
    change(0, total / 2);
}

static void on_go(KuiEvent* event, void* user_data) {
    KuiElement* input = kuex_by_id(g_doc, "indexInput");
    char* text = kuex_value_dup(input);
    long long index;
    (void)event;
    (void)user_data;
    index = parse_index(text ? text : "");
    free(text);
    if (input) kui_element_release(input);
    if (index < 0) {
        char message[KX_TEXT_CAP];
        snprintf(message, sizeof message, "Enter an index from 0 to %u", (unsigned)(total_items() - 1u));
        kuex_set_text(g_doc, "vmsg", message);
        return;
    }
    jump_to((uint32_t)index);
}

static void on_jump(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    jump_to(50000);
}

static void on_top(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    jump_to(0);
}

/* ---- ListView ---- */

static int item_disabled(int index) { return index % 50 == 49; }

/* The provider's strings stay in static buffers: KUI copies them right after the callback returns. */
static void provide_item(uint32_t index, KuiCListViewItem* item, void* user_data) {
    static char icon[2];
    static char text[32];
    static char subtitle[48];
    const char* kind = k_kinds[index % 6];
    const int disabled = item_disabled((int)index);
    (void)user_data;
    icon[0] = kind[0];
    icon[1] = '\0';
    snprintf(text, sizeof text, "List item %u", (unsigned)index);
    snprintf(subtitle, sizeof subtitle, "%s%s", kind, disabled ? " " KX_DOT " disabled" : "");
    item->icon = icon;
    item->text = text;
    item->subtitle = subtitle;
    item->disabled = disabled;
}

static void show_selected(void) {
    char text[KX_TEXT_CAP];
    if (g_selected < 0) {
        snprintf(text, sizeof text, "Selected: none");
    } else {
        snprintf(text, sizeof text, "Selected: #%d " KX_DOT " List item %d", g_selected, g_selected);
    }
    kuex_set_text(g_doc, "lvRead", text);
}

static void on_select(uint32_t index, void* user_data) {
    (void)user_data;
    g_selected = (int)index;
    show_selected();
}

/* Makes item <index> fully visible: above the viewport it scrolls to the top of the viewport, below it lines up with the
 * bottom edge. */
static void reveal_item(int index) {
    KuiElement* box = kuex_by_id(g_doc, "lview");
    float top = 0.0f;
    float height = 0.0f;
    float item_top;
    if (!box) return;
    (void)kui_element_get_scroll_metrics(box, NULL, &top, NULL, NULL);
    (void)kui_element_get_client_metrics(box, NULL, NULL, NULL, &height);
    item_top = (float)index * KX_ITEM_HEIGHT;
    if (item_top < top) {
        (void)kui_list_view_scroll_to_index(g_lview, (uint32_t)index);
    } else if (item_top + KX_ITEM_HEIGHT > top + height) {
        (void)kui_element_set_scroll_position(box, 0.0f, item_top + KX_ITEM_HEIGHT - height);
    }
    kui_element_release(box);
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    (void)kui_list_view_clear_selection(g_lview);
    g_selected = -1;
    show_selected();
}

/* The ListView does not handle the keyboard: the host listens on the list for Up / Down (past the disabled items) and Enter. */
static void on_lview_keydown(KuiEvent* event, void* user_data) {
    char key[32];
    size_t length = 0;
    int step;
    int next;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) return;
    if (strcmp(key, "Enter") == 0) {
        if (g_selected >= 0) {
            char text[KX_TEXT_CAP];
            snprintf(text, sizeof text, "Opened: List item %d", g_selected);
            kuex_set_text(g_doc, "lvRead", text);
        }
        (void)kui_event_prevent_default(event);
        return;
    }
    step = strcmp(key, "ArrowDown") == 0 ? 1 : strcmp(key, "ArrowUp") == 0 ? -1 : 0;
    if (step == 0) return;
    (void)kui_event_prevent_default(event);
    next = g_selected < 0 ? (step > 0 ? 0 : KX_ITEMS - 1) : g_selected + step;
    while (next >= 0 && next < KX_ITEMS && item_disabled(next)) next += step;
    if (next < 0 || next >= KX_ITEMS) return;
    g_selected = next;
    (void)kui_list_view_select(g_lview, (uint32_t)next);
    reveal_item(next);
    show_selected();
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
    KuiCVirtualListConfig vconfig;
    KuiCListViewConfig lconfig;
    KuiElement* container;
    KuiStatus status;
    double t0;
    g_doc = host->document;

    container = kuex_by_id(g_doc, "vlist");
    if (!container) return 1;
    memset(&vconfig, 0, sizeof vconfig);
    vconfig.total_items = KX_ROWS;
    vconfig.item_height = KX_ROW_HEIGHT;
    vconfig.overscan = KX_OVERSCAN;
    vconfig.render_item = render_row;
    t0 = now_ms();
    status = kui_virtual_list_create(container, &vconfig, &g_vlist);
    g_setup_ms = now_ms() - t0;
    kui_element_release(container);
    if (status != KUI_OK) return 1;

    /* The ListView's row colours are CSS strings in its configuration; the shared style's variables make them follow the theme. */
    container = kuex_by_id(g_doc, "lview");
    if (!container) return 1;
    memset(&lconfig, 0, sizeof lconfig);
    lconfig.item_count = KX_ITEMS;
    lconfig.item_height = KX_ITEM_HEIGHT;
    lconfig.overscan = KX_OVERSCAN;
    lconfig.selection_mode = KUI_C_SELECTION_SINGLE;
    lconfig.item_bg = "transparent";
    lconfig.item_hover_bg = "var(--kx-accent-soft)";
    lconfig.item_selected_bg = "var(--kx-accent)";
    lconfig.item_text_color = "var(--kx-text)";
    lconfig.item_sub_color = "var(--kx-muted)";
    lconfig.item_provider = provide_item;
    lconfig.on_select = on_select;
    status = kui_list_view_create(container, &lconfig, &g_lview);
    kui_element_release(container);
    if (status != KUI_OK) return 1;
    refresh_stats();

    if (kuex_on(g_doc, "vlist", "scroll", on_vlist_scroll, NULL)) return 1;
    if (kuex_on(g_doc, "insStart", "click", on_insert_start, NULL)) return 1;
    if (kuex_on(g_doc, "insMid", "click", on_insert_middle, NULL)) return 1;
    if (kuex_on(g_doc, "insEnd", "click", on_insert_end, NULL)) return 1;
    if (kuex_on(g_doc, "remMid", "click", on_remove_middle, NULL)) return 1;
    if (kuex_on(g_doc, "goBtn", "click", on_go, NULL)) return 1;
    if (kuex_on(g_doc, "jumpBtn", "click", on_jump, NULL)) return 1;
    if (kuex_on(g_doc, "topBtn", "click", on_top, NULL)) return 1;
    if (kuex_on(g_doc, "clearBtn", "click", on_clear, NULL)) return 1;
    if (kuex_on(g_doc, "lview", "keydown", on_lview_keydown, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_virtual_list_example",
    "KUI — Virtual List Example",
    800, 600,
    0,
    "apps/virtual_list_example/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
