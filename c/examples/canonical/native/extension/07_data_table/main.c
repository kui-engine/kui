/* native/extension/07_data_table (C version). Same page (examples/native/extension/07_data_table/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): every cell of the table is something the host
 * asked the extension for - getRowCount() says how many rows there are, getRow(i) returns one row's six values (id integer, name,
 * team, score integer, trend float, active bool). The runner installs kui_ext_hello from the executable's directory after the
 * window exists and before the page loads (the KUI_C_EXAMPLE_EXTENSIONS flag); every call goes through the hidden #handle, which
 * is <kui-hello mode="data">.
 *   Load     at startup and on every Refresh data: getRowCount, then getRow(0..n-1) one by one (a call that does not return
 *            exactly 6 results is skipped); #revision says "revision <getRevision>". Refresh data = refreshData() (the
 *            extension switches to another version of the data: 10..13 rows and different values) and a reload, which also
 *            clears the selected row.
 *   Table    #rows holds one <tr class="row" data-id="<id>"> per visible row (a selected one also gets sel); its cells are c-id,
 *            c-name, c-team, c-score, c-trend (%+.1f, like +2.5, -1.0, +0.0) and c-active (yes / no, a no cell also gets no).
 *   Filter   #filter (input event): the name or the team contains that text (ASCII, case-insensitive); #activeOnly (change
 *            event): only the active rows.
 *   Sort     click Name / Team / Score / Trend: another column = ascending, the same column again flips ascending / descending
 *            (the header gets class asc / desc; Name and Team compare in ASCII lower case); never clicked = id ascending. Equal
 *            scores / trends / names fall back to id ascending (not flipped by descending).
 *   Summary  #summary: "<visible rows> of <all rows> rows · <active among the visible> active · avg score <the visible rows'
 *            average, one decimal, rounded half away from zero; — when no row is visible>".
 *   Detail   click a row to select it: #detail says "#<id> <name> · <team> · score <score> · trend <trend> · active / inactive";
 *            nothing selected says "Select a row." (the selected row is looked up among all rows, filtered out or not).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_MAX_RESULTS 8
#define KX_ROW_VALUES 6
#define KX_ATTR_CAP 16
#define KX_NUM_CAP 48
#define KX_LINE_CAP 192

/* What one extension call gave back, read in one go so the handles can be released at once. */
typedef struct {
    int ok;                                 /* the call itself succeeded (status 0) */
    size_t count;                           /* results returned */
    KuiCExtensionValue values[KX_MAX_RESULTS];
    char* strings[KX_MAX_RESULTS];          /* each result as a string, malloc'd (NULL when it is not one) */
} KxResult;

/* One row the extension gave, plus the lower-case copies the filter and the sort compare. */
typedef struct {
    long long id;
    char* name;
    char* team;
    char* name_lower;
    char* team_lower;
    long long score;
    double trend;
    int active;
} KxRow;

typedef enum { KX_SORT_NONE, KX_SORT_NAME, KX_SORT_TEAM, KX_SORT_SCORE, KX_SORT_TREND } KxColumn;

/* A sortable header: its id, the column it sorts and whether it is right-aligned (class r). */
typedef struct {
    const char* id;
    KxColumn column;
    int right;
} KxHeader;

static const KxHeader k_headers[] = {
    {"hName", KX_SORT_NAME, 0},
    {"hTeam", KX_SORT_TEAM, 0},
    {"hScore", KX_SORT_SCORE, 1},
    {"hTrend", KX_SORT_TREND, 1}
};

/* A growing NUL-terminated string (the table markup is built in one). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxText;

static KuiDocument* g_doc;
static KxRow* g_rows;           /* every row the extension gave, in the order it gave them */
static size_t g_row_count;
static size_t g_row_capacity;
static KxColumn g_sort_column = KX_SORT_NONE;
static int g_sort_desc;
static long long g_selected_id; /* 0 = nothing selected */

static const char* or_empty(const char* text) {
    return text ? text : "";
}

/* printf into a fresh malloc'd string; NULL when memory runs out. */
static char* format_alloc(const char* format, ...) {
    va_list args;
    va_list again;
    int needed;
    char* text;
    va_start(args, format);
    va_copy(again, args);
    needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed < 0) {
        va_end(again);
        return NULL;
    }
    text = (char*)malloc((size_t)needed + 1);
    if (text) vsnprintf(text, (size_t)needed + 1, format, again);
    va_end(again);
    return text;
}

/* A malloc'd copy of the text ("" for NULL); NULL when memory runs out. */
static char* dup_text(const char* text) {
    const size_t length = text ? strlen(text) : 0;
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    if (length) memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

/* A malloc'd copy with A-Z turned into a-z and nothing else changed; NULL when memory runs out. */
static char* lower_dup(const char* text) {
    char* copy = dup_text(text);
    char* at;
    if (!copy) return NULL;
    for (at = copy; *at; ++at) {
        if (*at >= 'A' && *at <= 'Z') *at = (char)(*at - 'A' + 'a');
    }
    return copy;
}

static void text_append(KxText* text, const char* chunk, size_t length) {
    if (text->failed) return;
    if (text->length + length + 1 > text->capacity) {
        size_t wanted = text->capacity ? text->capacity : 256;
        char* grown;
        while (wanted < text->length + length + 1) wanted *= 2;
        grown = (char*)realloc(text->data, wanted);
        if (!grown) {
            text->failed = 1;
            return;
        }
        text->data = grown;
        text->capacity = wanted;
    }
    memcpy(text->data + text->length, chunk, length);
    text->length += length;
    text->data[text->length] = '\0';
}

static void text_append_str(KxText* text, const char* chunk) {
    text_append(text, chunk, strlen(chunk));
}

/* The three replacements the master's escapeHtml makes: & < >. */
static void text_append_escaped(KxText* text, const char* chunk) {
    for (; *chunk; ++chunk) {
        if (*chunk == '&') text_append_str(text, "&amp;");
        else if (*chunk == '<') text_append_str(text, "&lt;");
        else if (*chunk == '>') text_append_str(text, "&gt;");
        else text_append(text, chunk, 1);
    }
}

/* The live value of a form control as a malloc'd string ("" when it has none); NULL only when memory runs out. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* value = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    if (!value) value = dup_text("");
    return value;
}

/* The live checked state of a checkbox. */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    return checked;
}

/* An attribute as a malloc'd string of any length (the two-call convention: ask for the length, then read). NULL when the
 * element has no such attribute or memory runs out; free() the result. */
static char* read_attribute(KuiElement* element, const char* name) {
    size_t length = 0;
    char* text;
    if (kui_element_get_attribute(element, name, 0, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_element_get_attribute(element, name, 0, text, length + 1, &length) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* ---- The extension ------------------------------------------------------------------------------------------------- */

static void result_free(KxResult* result) {
    size_t i;
    for (i = 0; i < KX_MAX_RESULTS; ++i) free(result->strings[i]);
    memset(result, 0, sizeof *result);
}

/* A string result of any length, malloc'd; NULL when it is not a string or memory runs out. */
static char* result_string(KuiExtensionResult* result, size_t index) {
    size_t length = 0;
    char* text;
    if (kui_extension_result_get_string(result, index, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_extension_result_get_string(result, index, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* Calls an extension method on #handle and reads everything it returned; a failed call gives ok = 0. */
static void invoke_handle(const char* method, const KuiCExtensionValue* args, size_t arg_count, KxResult* out) {
    KuiElement* handle = kuex_by_id(g_doc, "handle");
    KuiExtensionResult* result = NULL;
    int status = -1;
    size_t count = 0;
    size_t i;
    memset(out, 0, sizeof *out);
    if (!handle) return;
    if (kui_document_extension_invoke(g_doc, handle, method, 0, args, arg_count, KX_MAX_RESULTS, &result) != KUI_OK ||
        !result) {
        kui_element_release(handle);
        return;
    }
    kui_element_release(handle);
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0) {
        out->ok = 1;
        kui_extension_result_get_count(result, &count);
        out->count = count < KX_MAX_RESULTS ? count : KX_MAX_RESULTS;
        for (i = 0; i < out->count; ++i) {
            if (kui_extension_result_get_value(result, i, &out->values[i]) != KUI_OK) {
                memset(&out->values[i], 0, sizeof out->values[i]);
            }
            out->strings[i] = result_string(result, i);
        }
    }
    kui_extension_result_release(result);
}

/* ---- Rows ---------------------------------------------------------------------------------------------------------- */

static void rows_clear(void) {
    size_t i;
    for (i = 0; i < g_row_count; ++i) {
        free(g_rows[i].name);
        free(g_rows[i].team);
        free(g_rows[i].name_lower);
        free(g_rows[i].team_lower);
    }
    g_row_count = 0;
}

/* Adds the row a getRow call returned (exactly 6 results); takes the result's strings. */
static void rows_push(KxResult* result) {
    KxRow* row;
    if (g_row_count == g_row_capacity) {
        const size_t wanted = g_row_capacity ? g_row_capacity * 2 : 16;
        KxRow* grown = (KxRow*)realloc(g_rows, wanted * sizeof *g_rows);
        if (!grown) return;
        g_rows = grown;
        g_row_capacity = wanted;
    }
    row = &g_rows[g_row_count++];
    memset(row, 0, sizeof *row);
    row->id = (long long)result->values[0].int_value;
    row->name = result->strings[1] ? result->strings[1] : dup_text("");
    result->strings[1] = NULL;
    row->team = result->strings[2] ? result->strings[2] : dup_text("");
    result->strings[2] = NULL;
    row->name_lower = lower_dup(row->name);
    row->team_lower = lower_dup(row->team);
    row->score = (long long)result->values[3].int_value;
    row->trend = result->values[4].float_value;
    row->active = result->values[5].bool_value != 0;
}

/* Reloads every row from the extension and writes the revision. */
static void load_rows(void) {
    KxResult count;
    KxResult revision;
    long long total;
    long long i;
    char text[KX_NUM_CAP];
    rows_clear();
    invoke_handle("getRowCount", NULL, 0, &count);
    total = count.ok && count.count > 0 ? (long long)count.values[0].int_value : 0;
    result_free(&count);
    for (i = 0; i < total; ++i) {
        KuiCExtensionValue index;
        KxResult row;
        memset(&index, 0, sizeof index);
        index.type = KUI_C_EXT_INT;
        index.int_value = i;
        invoke_handle("getRow", &index, 1, &row);
        if (row.ok && row.count == KX_ROW_VALUES) rows_push(&row);
        result_free(&row);
    }
    invoke_handle("getRevision", NULL, 0, &revision);
    snprintf(text, sizeof text, "revision %lld",
             revision.ok && revision.count > 0 ? (long long)revision.values[0].int_value : 0LL);
    result_free(&revision);
    kuex_set_text(g_doc, "revision", text);
}

/* The sort order of the table: does `a` come before `b`? Equal keys fall back to id ascending (not flipped by descending). */
static int row_before(const KxRow* a, const KxRow* b) {
    int order = 0; /* < 0: a first */
    switch (g_sort_column) {
    case KX_SORT_NAME:
        order = strcmp(or_empty(a->name_lower), or_empty(b->name_lower));
        break;
    case KX_SORT_TEAM:
        order = strcmp(or_empty(a->team_lower), or_empty(b->team_lower));
        break;
    case KX_SORT_SCORE:
        order = a->score < b->score ? -1 : (a->score > b->score ? 1 : 0);
        break;
    case KX_SORT_TREND:
        order = a->trend < b->trend ? -1 : (a->trend > b->trend ? 1 : 0);
        break;
    default:
        break;
    }
    if (order != 0) return g_sort_desc ? order > 0 : order < 0;
    return a->id < b->id;
}

/* A stable insertion sort (the table is small). */
static void sort_rows(const KxRow** rows, size_t count) {
    size_t i;
    for (i = 1; i < count; ++i) {
        const KxRow* key = rows[i];
        size_t j = i;
        while (j > 0 && row_before(key, rows[j - 1])) {
            rows[j] = rows[j - 1];
            --j;
        }
        rows[j] = key;
    }
}

/* Everything the page shows follows from the rows, the filter, the active-only box, the sort and the selection. */
static void render(void) {
    char* filter_raw = control_value("filter");
    char* filter = lower_dup(or_empty(filter_raw));
    const int active_only = control_checked("activeOnly");
    const KxRow** shown = (const KxRow**)malloc((g_row_count ? g_row_count : 1) * sizeof *shown);
    size_t shown_count = 0;
    size_t i;
    long long active = 0;
    long long score_sum = 0;
    KxText html;
    char average[KX_NUM_CAP];
    char summary[KX_LINE_CAP];
    const KxRow* selected = NULL;
    char* detail;

    free(filter_raw);
    if (!shown) {
        free(filter);
        return;
    }
    for (i = 0; i < g_row_count; ++i) {
        const KxRow* row = &g_rows[i];
        if (active_only && !row->active) continue;
        if (or_empty(filter)[0] && !strstr(or_empty(row->name_lower), filter) && !strstr(or_empty(row->team_lower), filter)) {
            continue;
        }
        shown[shown_count++] = row;
    }
    free(filter);
    sort_rows(shown, shown_count);

    memset(&html, 0, sizeof html);
    for (i = 0; i < shown_count; ++i) {
        const KxRow* row = shown[i];
        char number[KX_NUM_CAP];
        if (row->active) ++active;
        score_sum += row->score;
        text_append_str(&html, "<tr class=\"row");
        if (row->id == g_selected_id) text_append_str(&html, " sel");
        snprintf(number, sizeof number, "%lld", row->id);
        text_append_str(&html, "\" data-id=\"");
        text_append_str(&html, number);
        text_append_str(&html, "\"><td class=\"c-id\">");
        text_append_str(&html, number);
        text_append_str(&html, "</td><td class=\"c-name\">");
        text_append_escaped(&html, or_empty(row->name));
        text_append_str(&html, "</td><td class=\"c-team\">");
        text_append_escaped(&html, or_empty(row->team));
        text_append_str(&html, "</td><td class=\"c-score\">");
        snprintf(number, sizeof number, "%lld", row->score);
        text_append_str(&html, number);
        text_append_str(&html, "</td><td class=\"c-trend\">");
        snprintf(number, sizeof number, "%+.1f", row->trend);
        text_append_str(&html, number);
        text_append_str(&html, "</td><td class=\"c-active");
        if (!row->active) text_append_str(&html, " no");
        text_append_str(&html, row->active ? "\">yes</td></tr>" : "\">no</td></tr>");
    }
    if (!html.failed) kuex_set_inner_html(g_doc, "rows", html.data ? html.data : "");
    free(html.data);

    if (shown_count == 0) {
        snprintf(average, sizeof average, "%s", "—");
    } else {
        snprintf(average, sizeof average, "%.1f", round((double)score_sum / (double)shown_count * 10.0) / 10.0);
    }
    snprintf(summary, sizeof summary, "%llu of %llu rows · %lld active · avg score %s",
             (unsigned long long)shown_count, (unsigned long long)g_row_count, active, average);
    kuex_set_text(g_doc, "summary", summary);
    free(shown);

    for (i = 0; i < sizeof k_headers / sizeof k_headers[0]; ++i) {
        char class_name[KX_ATTR_CAP * 2];
        snprintf(class_name, sizeof class_name, "sortable%s%s", k_headers[i].right ? " r" : "",
                 k_headers[i].column == g_sort_column ? (g_sort_desc ? " desc" : " asc") : "");
        kuex_set_class(g_doc, k_headers[i].id, class_name);
    }

    for (i = 0; i < g_row_count; ++i) {
        if (g_rows[i].id == g_selected_id) selected = &g_rows[i];
    }
    if (selected) {
        char trend[KX_NUM_CAP];
        snprintf(trend, sizeof trend, "%+.1f", selected->trend);
        detail = format_alloc("#%lld %s · %s · score %lld · trend %s · %s", selected->id,
                              or_empty(selected->name), or_empty(selected->team), selected->score, trend,
                              selected->active ? "active" : "inactive");
    } else {
        detail = dup_text("Select a row.");
    }
    kuex_set_text(g_doc, "detail", or_empty(detail));
    free(detail);
}

static void sort_by(KxColumn column) {
    if (g_sort_column == column) {
        g_sort_desc = !g_sort_desc;
    } else {
        g_sort_column = column;
        g_sort_desc = 0;
    }
    render();
}

/* ---- Listeners ----------------------------------------------------------------------------------------------------- */

static void on_refresh(KuiEvent* event, void* user_data) {
    KxResult ignored;
    (void)event;
    (void)user_data;
    invoke_handle("refreshData", NULL, 0, &ignored);
    result_free(&ignored);
    g_selected_id = 0;
    load_rows();
    render();
}

static void on_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render();
}

static void on_header(KuiEvent* event, void* user_data) {
    (void)event;
    sort_by(((const KxHeader*)user_data)->column);
}

/* A click in the table body selects the row it hit (event delegation: the target may be a cell, so the nearest tr.row is the
 * row). */
static void on_rows(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* row = NULL;
    char* id = NULL;
    int found = 0;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, "tr.row", 0, &row) == KUI_OK && row) {
        found = 1;
        id = read_attribute(row, "data-id");
        kui_element_release(row);
    }
    kui_element_release(target);
    if (!found) return;
    g_selected_id = id ? atoll(id) : 0;
    free(id);
    render();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[KX_ATTR_CAP];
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
    size_t i;
    g_doc = host->document;

    load_rows();
    render();

    if (kuex_on(g_doc, "refresh", "click", on_refresh, NULL)) return 1;
    if (kuex_on(g_doc, "filter", "input", on_change, NULL)) return 1;
    if (kuex_on(g_doc, "activeOnly", "change", on_change, NULL)) return 1;
    for (i = 0; i < sizeof k_headers / sizeof k_headers[0]; ++i) {
        if (kuex_on(g_doc, k_headers[i].id, "click", on_header, (void*)&k_headers[i])) return 1;
    }
    if (kuex_on(g_doc, "rows", "click", on_rows, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_extension_07_data_table",
    "KUI — Extension Data Table",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/07_data_table/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
