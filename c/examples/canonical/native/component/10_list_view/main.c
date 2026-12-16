/* native/component/10_list_view (C version). Same page (examples/native/component/10_list_view/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a list view component (the ARIA listbox
 * pattern). The host owns 8 members (name, role, status Active / Away / Offline) and whether each one is still there and
 * whether it is selected; after every change the rows that pass the filter, in sorted order, are drawn again as role="option"
 * items into #list: an avatar (the initials of the name), the name, the role and a status tag. A selected row gets .sel and
 * aria-selected="true", and only the current row has tabindex="0" (roving tabindex). The text box #filter looks for a
 * substring in the name and the role (ASCII letters are folded); the sort key Name / Role / Status (#sortName and so on,
 * aria-pressed) and the direction button decide the order (rows with the same key keep the smaller member number first, so the
 * order is total). In single mode a click selects only that row; tick Multi-select and a click toggles it; going back to single
 * keeps only the first selected row in display order. Keyboard: the keydown listener is on #list (event delegation: the target's
 * nearest .li gives data-id) - Up / Down / Home / End move the current row (in single mode the selection follows, in multi mode
 * only the focus moves), Space or Enter select (single) or toggle (multi). Select all (multi only), Clear selection, Remove
 * selected (drops the selected rows that are shown) and Restore (brings the removed members back) sit under the list. After every
 * draw the focus goes to the current row (the row that was just clicked or keyed has been drawn away). The State card on the
 * right reads back the selected names, the current row, the sort and the mode.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_COUNT 8
#define KX_HTML_CAP 4096  /* 8 rows of about 270 bytes */
#define KX_NAMES_CAP 256  /* up to 8 names and 7 separators */
#define KX_TEXT_CAP 128
#define KX_ID_CAP 64
#define KX_KEY_CAP 32
#define KX_ATTR_CAP 16

typedef struct {
    const char* name;
    const char* role;
    int status; /* 0 Active, 1 Away, 2 Offline */
} KxMember;

static const KxMember k_members[KX_COUNT] = {
    {"Alice Liu", "Frontend", 0},   /* 0 */
    {"Bob Kim", "Backend", 0},      /* 1 */
    {"Carol Wang", "Designer", 1},  /* 2 */
    {"Dave Miller", "DevOps", 2},   /* 3 */
    {"Eve Johnson", "PM", 0},       /* 4 */
    {"Frank Zhou", "Backend", 1},   /* 5 */
    {"Grace Park", "Frontend", 2},  /* 6 */
    {"Henry Ito", "Designer", 0},   /* 7 */
};
static const char* const k_status_names[3] = {"Active", "Away", "Offline"};
static const char* const k_status_classes[3] = {"kx-tag kx-tag-success", "kx-tag kx-tag-warning", "kx-tag"};

enum { KX_SORT_NAME = 0, KX_SORT_ROLE = 1, KX_SORT_STATUS = 2, KX_SORT_COUNT = 3 };
static const char* const k_sort_labels[KX_SORT_COUNT] = {"Name", "Role", "Status"};
static const char* const k_sort_ids[KX_SORT_COUNT] = {"sortName", "sortRole", "sortStatus"};

static KuiDocument* g_doc;
static int g_present[KX_COUNT];
static int g_selected[KX_COUNT];
static int g_active = -1; /* the current row (member number), -1 = none yet */
static int g_sort = KX_SORT_NAME;
static int g_ascending = 1;
static int g_multi = 0;

/* snprintf at an offset: appends to buf and keeps pos inside the buffer (the text is cut, never overrun). */
static void put(char* buf, size_t capacity, size_t* pos, const char* format, ...) {
    va_list args;
    int written;
    if (*pos >= capacity) return;
    va_start(args, format);
    written = vsnprintf(buf + *pos, capacity - *pos, format, args);
    va_end(args);
    if (written < 0) return;
    *pos += (size_t)written;
    if (*pos >= capacity) *pos = capacity - 1;
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* Whether the Multi-select check box is ticked right now. */
static int multi_checked(void) {
    KuiElement* element = kuex_by_id(g_doc, "multi");
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* The text box's value as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* filter_dup(void) {
    KuiElement* input = kuex_by_id(g_doc, "filter");
    char* text = kuex_value_dup(input);
    if (input) kui_element_release(input);
    if (text) return text;
    text = (char*)malloc(1);
    if (text) text[0] = '\0';
    return text;
}

/* Only the ASCII letters are folded. */
static void fold_in_place(char* text) {
    for (; *text; ++text) {
        if (*text >= 'A' && *text <= 'Z') *text = (char)(*text - 'A' + 'a');
    }
}

/* Whether `haystack` (folded here) contains `needle` (already folded). The names and roles are short. */
static int contains_folded(const char* haystack, const char* needle) {
    char folded[KX_TEXT_CAP];
    snprintf(folded, sizeof folded, "%s", haystack);
    fold_in_place(folded);
    return strstr(folded, needle) != NULL;
}

/* & < > " become &amp; &lt; &gt; &quot; (the text is cut if it does not fit, never overrun). */
static void escape_html(const char* text, char* out, size_t capacity) {
    size_t pos = 0;
    char single[2] = {0, 0};
    if (capacity == 0) return;
    for (; *text; ++text) {
        const char* piece;
        size_t length;
        switch (*text) {
            case '&': piece = "&amp;"; break;
            case '<': piece = "&lt;"; break;
            case '>': piece = "&gt;"; break;
            case '"': piece = "&quot;"; break;
            default:
                single[0] = *text;
                piece = single;
        }
        length = strlen(piece);
        if (pos + length >= capacity) break;
        memcpy(out + pos, piece, length);
        pos += length;
    }
    out[pos] = '\0';
}

/* The sort order: the key's comparison (the direction reverses it), and for rows with the same key the smaller member number
 * first (the direction does not reverse that), so the order is total. */
static int compare_rows(const void* left, const void* right) {
    const int a = *(const int*)left;
    const int b = *(const int*)right;
    int cmp;
    if (g_sort == KX_SORT_NAME) cmp = strcmp(k_members[a].name, k_members[b].name);
    else if (g_sort == KX_SORT_ROLE) cmp = strcmp(k_members[a].role, k_members[b].role);
    else cmp = k_members[a].status - k_members[b].status;
    cmp = (cmp > 0) - (cmp < 0);
    if (!g_ascending) cmp = -cmp;
    if (cmp != 0) return cmp;
    return (a > b) - (a < b);
}

/* Fills rows with the member numbers that are still there and match the filter, in display order; returns how many. */
static int shown_rows(int* rows) {
    char* needle = filter_dup();
    int count = 0;
    int i;
    if (needle) fold_in_place(needle);
    for (i = 0; i < KX_COUNT; ++i) {
        if (!g_present[i]) continue;
        if (!needle || needle[0] == '\0' || contains_folded(k_members[i].name, needle) ||
            contains_folded(k_members[i].role, needle)) {
            rows[count++] = i;
        }
    }
    free(needle);
    qsort(rows, (size_t)count, sizeof rows[0], compare_rows);
    return count;
}

/* The first letter of each word of the name, at most two. */
static void initials(const char* name, char* out, size_t capacity) {
    size_t length = 0;
    int start = 1;
    for (; *name; ++name) {
        if (*name == ' ') {
            start = 1;
        } else if (start && length < 2 && length + 1 < capacity) {
            out[length++] = *name;
            start = 0;
        } else {
            start = 0;
        }
    }
    out[length] = '\0';
}

/* Draws the whole list again; when focus_id >= 0 the focus goes to that row. */
static void render(int focus_id) {
    int rows[KX_COUNT];
    char html[KX_HTML_CAP];
    char names[KX_NAMES_CAP];
    char text[KX_TEXT_CAP];
    char initial[4];
    char* empty_html = NULL;
    const char* shown_html;
    size_t pos = 0;
    size_t names_pos = 0;
    int count = shown_rows(rows);
    int total = 0;
    int selected_shown = 0;
    int active_shown = 0;
    int current;
    int i;
    int n;
    KuiElement* list;

    for (i = 0; i < KX_COUNT; ++i) total += g_present[i] ? 1 : 0;
    for (n = 0; n < count; ++n) {
        if (rows[n] == g_active) active_shown = 1;
    }
    current = active_shown ? g_active : (count == 0 ? -1 : rows[0]);

    html[0] = '\0';
    names[0] = '\0';
    for (n = 0; n < count; ++n) {
        const KxMember* member;
        int selected;
        i = rows[n];
        member = &k_members[i];
        selected = g_selected[i];
        if (selected) {
            put(names, sizeof names, &names_pos, "%s%s", selected_shown ? ", " : "", member->name);
            ++selected_shown;
        }
        initials(member->name, initial, sizeof initial);
        put(html, sizeof html, &pos,
            "<div class=\"li%s\" role=\"option\" aria-selected=\"%s\" tabindex=\"%s\" data-id=\"%d\">"
            "<span class=\"av c%d\">%s</span><span class=\"who\">%s</span><span class=\"role\">%s</span>"
            "<span class=\"%s\">%s</span></div>",
            selected ? " sel" : "", selected ? "true" : "false", i == current ? "0" : "-1", i, i % 5, initial,
            member->name, member->role, k_status_classes[member->status], k_status_names[member->status]);
    }
    if (count == 0) {
        if (total == 0) {
            snprintf(html, sizeof html, "<div class=\"empty\">No members</div>");
        } else {
            /* The filter text can be of any length and every byte of it may be escaped (at most 6 bytes each). */
            char* filter = filter_dup();
            const size_t filter_length = filter ? strlen(filter) : 0;
            const size_t escaped_capacity = filter_length * 6 + 1;
            const size_t empty_capacity = escaped_capacity + 64;
            char* escaped = (char*)malloc(escaped_capacity);
            empty_html = (char*)malloc(empty_capacity);
            if (empty_html) empty_html[0] = '\0';
            if (escaped && empty_html) {
                escape_html(filter ? filter : "", escaped, escaped_capacity);
                snprintf(empty_html, empty_capacity, "<div class=\"empty\">No members match \"%s\"</div>", escaped);
            }
            free(escaped);
            free(filter);
        }
    }
    shown_html = empty_html ? empty_html : html;

    list = kuex_by_id(g_doc, "list");
    if (list) {
        kui_element_set_inner_html(list, shown_html, 0);
        kui_element_set_attribute(list, "aria-multiselectable", 0, g_multi ? "true" : "false", 0);
    }
    free(empty_html);

    snprintf(text, sizeof text, "%d of %d shown, %d selected", count, total, selected_shown);
    kuex_set_text(g_doc, "status", text);
    kuex_set_text(g_doc, "selected", selected_shown ? names : "none");
    kuex_set_text(g_doc, "active", active_shown ? k_members[g_active].name : "-");
    snprintf(text, sizeof text, "%s, %s", k_sort_labels[g_sort], g_ascending ? "ascending" : "descending");
    kuex_set_text(g_doc, "sortInfo", text);
    kuex_set_text(g_doc, "modeInfo", g_multi ? "multi" : "single");
    kuex_set_text(g_doc, "dirBtn", g_ascending ? "Ascending" : "Descending");
    for (i = 0; i < KX_SORT_COUNT; ++i) set_attr(k_sort_ids[i], "aria-pressed", g_sort == i ? "true" : "false");
    set_disabled("selAll", !g_multi || count == 0);
    set_disabled("removeSel", selected_shown == 0);
    set_disabled("restore", total == KX_COUNT);

    if (focus_id >= 0 && list) {
        char selector[KX_ID_CAP];
        KuiElement* row = NULL;
        snprintf(selector, sizeof selector, ".li[data-id=\"%d\"]", focus_id);
        if (kui_element_query_selector(list, selector, 0, &row) == KUI_OK && row) {
            kui_element_focus(row);
            kui_element_release(row);
        }
    }
    if (list) kui_element_release(list);
}

/* A click / the key "select a row": single mode keeps only that row, multi mode toggles it; the current row follows. */
static void choose(int id) {
    if (!g_multi) {
        memset(g_selected, 0, sizeof g_selected);
        g_selected[id] = 1;
    } else {
        g_selected[id] = !g_selected[id];
    }
    g_active = id;
    render(id);
}

/* The arrow keys / Home / End: the current row moves; in single mode the selection follows, in multi mode it stays. */
static void move_to(int id) {
    g_active = id;
    if (!g_multi) {
        memset(g_selected, 0, sizeof g_selected);
        g_selected[id] = 1;
    }
    render(id);
}

/* Event delegation: the target's nearest .li carries the member number in data-id; `fallback` when there is none. */
static int row_of(KuiEvent* event, int fallback) {
    KuiElement* target = NULL;
    KuiElement* row = NULL;
    int result = fallback;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return fallback;
    if (kui_element_closest(target, ".li", 0, &row) == KUI_OK && row) {
        char value[KX_ATTR_CAP];
        size_t length = 0;
        int has = 0;
        value[0] = '\0';
        if (kui_element_has_attribute(row, "data-id", 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(row, "data-id", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0' && parsed >= 0 && parsed < KX_COUNT) result = (int)parsed;
        }
        kui_element_release(row);
    }
    kui_element_release(target);
    return result;
}

static void on_row_click(KuiEvent* event, void* user_data) {
    const int id = row_of(event, -1); /* the handles are released before the list is drawn again */
    (void)user_data;
    if (id >= 0) choose(id);
}

/* Up / Down / Home / End move, Enter / Space choose; the keys that were handled get preventDefault. */
static void on_key_down(KuiEvent* event, void* user_data) {
    int rows[KX_COUNT];
    char key[KX_KEY_CAP];
    size_t length = 0;
    int count;
    int current;
    int pos = 0;
    int n;
    int handled = 1;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    count = shown_rows(rows);
    if (count == 0) return;
    current = row_of(event, g_active >= 0 ? g_active : rows[0]);
    for (n = 0; n < count; ++n) {
        if (rows[n] == current) pos = n;
    }
    if (strcmp(key, "ArrowDown") == 0) {
        if (pos + 1 < count) move_to(rows[pos + 1]);
    } else if (strcmp(key, "ArrowUp") == 0) {
        if (pos > 0) move_to(rows[pos - 1]);
    } else if (strcmp(key, "Home") == 0) {
        move_to(rows[0]);
    } else if (strcmp(key, "End") == 0) {
        move_to(rows[count - 1]);
    } else if (strcmp(key, "Enter") == 0 || strcmp(key, " ") == 0) {
        choose(current);
    } else {
        handled = 0;
    }
    if (handled) kui_event_prevent_default(event);
}

static void on_filter_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render(-1);
}

static void on_sort_click(KuiEvent* event, void* user_data) {
    (void)event;
    g_sort = (int)(intptr_t)user_data;
    render(-1);
}

static void on_direction_click(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_ascending = !g_ascending;
    render(-1);
}

/* Multi <-> single: going back to single keeps only the first selected row in display order. */
static void on_multi_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_multi = multi_checked();
    if (!g_multi) {
        int rows[KX_COUNT];
        const int count = shown_rows(rows);
        int keep = -1;
        int n;
        for (n = 0; n < count; ++n) {
            if (g_selected[rows[n]]) {
                keep = rows[n];
                break;
            }
        }
        memset(g_selected, 0, sizeof g_selected);
        if (keep >= 0) g_selected[keep] = 1;
    }
    render(-1);
}

static void on_select_all(KuiEvent* event, void* user_data) {
    int rows[KX_COUNT];
    const int count = shown_rows(rows);
    int n;
    (void)event;
    (void)user_data;
    for (n = 0; n < count; ++n) g_selected[rows[n]] = 1;
    render(-1);
}

static void on_clear_selection(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    memset(g_selected, 0, sizeof g_selected);
    render(-1);
}

static void on_remove_selected(KuiEvent* event, void* user_data) {
    int rows[KX_COUNT];
    const int count = shown_rows(rows);
    int n;
    (void)event;
    (void)user_data;
    for (n = 0; n < count; ++n) {
        const int i = rows[n];
        if (!g_selected[i]) continue;
        g_present[i] = 0;
        g_selected[i] = 0;
        if (g_active == i) g_active = -1;
    }
    render(-1);
}

static void on_restore(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_COUNT; ++i) g_present[i] = 1;
    render(-1);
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
    int i;
    g_doc = host->document;
    for (i = 0; i < KX_COUNT; ++i) g_present[i] = 1;
    render(-1);
    if (kuex_on(g_doc, "list", "click", on_row_click, NULL) || kuex_on(g_doc, "list", "keydown", on_key_down, NULL) ||
        kuex_on(g_doc, "filter", "input", on_filter_input, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_SORT_COUNT; ++i) {
        if (kuex_on(g_doc, k_sort_ids[i], "click", on_sort_click, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "dirBtn", "click", on_direction_click, NULL) ||
           kuex_on(g_doc, "multi", "change", on_multi_change, NULL) ||
           kuex_on(g_doc, "selAll", "click", on_select_all, NULL) ||
           kuex_on(g_doc, "clearSel", "click", on_clear_selection, NULL) ||
           kuex_on(g_doc, "removeSel", "click", on_remove_selected, NULL) ||
           kuex_on(g_doc, "restore", "click", on_restore, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_10_list_view",
    "KUI — List View",
    800, 600,
    0,
    "native/component/10_list_view/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
