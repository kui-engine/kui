/* native/showcase/01_dashboard (C version). Same page (examples/native/showcase/01_dashboard/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a sales dashboard. The host owns a list
 * of orders (36 of them, made by a formula: month = i / 3, customer = (5i + 1) % 6, product = (3i + i / 4) % 5,
 * quantity = 1 + i % 3 + i / 12, the ones with i % 9 == 5 are Cancelled, the last two are Pending and the rest Completed),
 * and every number on the page is worked out from the orders that pass "search text x time range": four KPI cards (revenue =
 * the amount of the Completed orders, orders, customers, completion rate; next to the revenue the change against the previous
 * period of the same length, integer arithmetic with one decimal), a monthly revenue bar chart (the bar height = the month's
 * revenue / the best month's revenue, the best bar turns green and its month and amount are written beside the title) and
 * the latest 4 orders. The side bar switches between four views, Overview / Orders / Customers / Products (the badge next to
 * Orders is the number of Pending orders; the Orders view has a status drop-down and every Pending order has a Complete
 * button that makes it Completed, and the revenue goes up at once; Customers / Products summarise by customer / product).
 * At the top: the search box (order number / customer / product, ASCII letters are folded, Esc clears it), the time range
 * drop-down (last 3 / 6 / 12 months) and the New order button (adds a Pending order in December by a formula).
 * #view is drawn again as a whole by the host every time; the side bar and the tool bar stay as they are.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_CUSTOMER_COUNT 6
#define KX_PRODUCT_COUNT 5
#define KX_ROW_CAP 6      /* the summary tables: the larger of the two counts above */
#define KX_ORDER_CAP 64   /* 36 seeded orders and the ones New order adds */
#define KX_NAME_CAP 32
#define KX_MONEY_CAP 40
#define KX_NOTE_CAP 64
#define KX_ATTR_CAP 32
#define KX_KEY_CAP 32
#define KX_DOT "\xC2\xB7" /* U+00B7 middle dot, kept in its own literal so no hex digit can run into it */

typedef struct {
    const char* name;
    int price;
} KxProduct;

static const char* const k_customers[KX_CUSTOMER_COUNT] = {
    "Alice Liu", "Bob Kim", "Carol Wang", "Dave Miller", "Eve Johnson", "Frank Zhou",
};
static const KxProduct k_products[KX_PRODUCT_COUNT] = {
    {"Starter", 49}, {"Team", 149}, {"Business", 299}, {"Support", 79}, {"Training", 199},
};
static const char* const k_months[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* const k_status_names[3] = {"Completed", "Pending", "Cancelled"};
static const char* const k_status_classes[3] = {
    "kx-tag kx-tag-success", "kx-tag kx-tag-warning", "kx-tag kx-tag-danger",
};

/* The four side bar buttons: the view each one shows and its id. */
static const char* const k_nav_views[4] = {"overview", "orders", "customers", "products"};
static const char* const k_nav_ids[4] = {"navOverview", "navOrders", "navCustomers", "navProducts"};

typedef struct {
    int id;
    int customer;
    int product;
    int qty;
    int month;  /* 0..11 */
    int status; /* 0 Completed, 1 Pending, 2 Cancelled */
} KxOrder;

static KuiDocument* g_doc;
static KxOrder g_orders[KX_ORDER_CAP];
static int g_order_count;
static int g_new_count;
static char g_view[KX_NAME_CAP] = "overview";
static int g_range = 6;
static char g_status_filter[KX_NAME_CAP] = "all";

/* A string that grows as it is written to (every piece is measured first, so nothing is ever cut); when memory runs out the
 * buffer is marked failed and the rest of the writes are dropped. data is NULL until something has been written. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxBuf;

static void buf_free(KxBuf* buf) {
    free(buf->data);
    buf->data = NULL;
    buf->length = 0;
    buf->capacity = 0;
}

/* Makes room for `extra` more bytes and the NUL. */
static int buf_reserve(KxBuf* buf, size_t extra) {
    const size_t needed = buf->length + extra + 1;
    if (buf->failed) return 0;
    if (needed > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 1024;
        char* grown;
        while (capacity < needed) capacity *= 2;
        grown = (char*)realloc(buf->data, capacity);
        if (!grown) {
            buf->failed = 1;
            return 0;
        }
        buf->data = grown;
        buf->capacity = capacity;
    }
    return 1;
}

static void add(KxBuf* buf, const char* text) {
    const size_t length = strlen(text);
    if (!buf_reserve(buf, length)) return;
    memcpy(buf->data + buf->length, text, length + 1);
    buf->length += length;
}

/* printf at the end of the buffer. */
static void addf(KxBuf* buf, const char* format, ...) {
    va_list args;
    va_list measure;
    int needed;
    va_start(args, format);
    va_copy(measure, args);
    needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed > 0 && buf_reserve(buf, (size_t)needed)) {
        vsnprintf(buf->data + buf->length, buf->capacity - buf->length, format, args);
        buf->length += (size_t)needed;
    }
    va_end(args);
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Only the ASCII letters are folded. */
static void fold_in_place(char* text) {
    for (; *text; ++text) {
        if (*text >= 'A' && *text <= 'Z') *text = (char)(*text - 'A' + 'a');
    }
}

static char* dup_text(const char* text) {
    const size_t length = strlen(text);
    char* copy = (char*)malloc(length + 1);
    if (copy) memcpy(copy, text, length + 1);
    return copy;
}

/* The search box's text with the spaces (only ' ') cut off at both ends, as a malloc'd string of any length ("" when the box
 * is empty or missing); NULL when memory runs out. free() the result. */
static char* typed_dup(void) {
    KuiElement* input = kuex_by_id(g_doc, "search");
    char* text = kuex_value_dup(input);
    size_t begin = 0;
    size_t end;
    if (input) kui_element_release(input);
    if (!text) {
        text = (char*)malloc(1);
        if (text) text[0] = '\0';
        return text;
    }
    end = strlen(text);
    while (begin < end && text[begin] == ' ') ++begin;
    while (end > begin && text[end - 1] == ' ') --end;
    memmove(text, text + begin, end - begin);
    text[end - begin] = '\0';
    return text;
}

static int amount_of(const KxOrder* order) {
    return k_products[order->product].price * order->qty;
}

/* 12345 -> "$12,345" (a comma after every 3 digits, counted from the right). */
static void money(int value, char* out, size_t capacity) {
    char digits[24];
    char reversed[48];
    size_t length;
    size_t count = 0;
    size_t pos = 0;
    size_t n = 0;
    size_t i;
    snprintf(digits, sizeof digits, "%d", value);
    length = strlen(digits);
    for (i = length; i > 0; --i) {
        reversed[pos++] = digits[i - 1];
        if (++count % 3 == 0 && i > 1) reversed[pos++] = ',';
    }
    if (capacity == 0) return;
    if (n + 1 < capacity) out[n++] = '$';
    while (pos > 0 && n + 1 < capacity) out[n++] = reversed[--pos];
    out[n] = '\0';
}

static int percent(int part, int whole) {
    return whole > 0 ? part * 100 / whole : 0;
}

static void seed_orders(void) {
    int i;
    g_order_count = 0;
    for (i = 0; i < 36; ++i) {
        KxOrder* order = &g_orders[g_order_count++];
        order->id = 1001 + i;
        order->customer = (i * 5 + 1) % KX_CUSTOMER_COUNT;
        order->product = (i * 3 + i / 4) % KX_PRODUCT_COUNT;
        order->qty = 1 + i % 3 + i / 12;
        order->month = i / 3;
        order->status = i % 9 == 5 ? 2 : (i >= 34 ? 1 : 0);
    }
}

/* Whether the order's number, customer or product contains `needle` (already folded; empty matches everything). */
static int matches(const KxOrder* order, const char* needle) {
    char text[KX_NAME_CAP];
    if (needle[0] == '\0') return 1;
    snprintf(text, sizeof text, "%d", order->id);
    if (strstr(text, needle) != NULL) return 1;
    snprintf(text, sizeof text, "%s", k_customers[order->customer]);
    fold_in_place(text);
    if (strstr(text, needle) != NULL) return 1;
    snprintf(text, sizeof text, "%s", k_products[order->product].name);
    fold_in_place(text);
    return strstr(text, needle) != NULL;
}

/* The orders inside the time range (the last g_range months, moved back by `shift` months) that match the search text, as
 * indexes into g_orders in their original order; returns how many. */
static int visible(const char* needle, int shift, int* out) {
    const int lo = 12 - g_range - shift;
    const int hi = 12 - shift;
    int count = 0;
    int i;
    for (i = 0; i < g_order_count; ++i) {
        const KxOrder* order = &g_orders[i];
        if (order->month >= lo && order->month < hi && matches(order, needle)) out[count++] = i;
    }
    return count;
}

static int revenue_of(const int* vis, int count) {
    int sum = 0;
    int n;
    for (n = 0; n < count; ++n) {
        const KxOrder* order = &g_orders[vis[n]];
        if (order->status == 0) sum += amount_of(order);
    }
    return sum;
}

/* The revenue change against the previous period of the same length: per mille in integers (rounded toward zero), shown with
 * one decimal; "n/a" when there is no such period or its revenue is 0. */
static void delta_text(int current, int previous, int has_previous, char* out, size_t capacity) {
    int d;
    int a;
    if (!has_previous || previous == 0) {
        snprintf(out, capacity, "n/a");
        return;
    }
    d = (current - previous) * 1000 / previous;
    a = d < 0 ? -d : d;
    snprintf(out, capacity, "%c%d.%d%%", d >= 0 ? '+' : '-', a / 10, a % 10);
}

static void add_kpi(KxBuf* html, const char* label, const char* id, const char* value, const char* note_id,
                    const char* note_class, const char* note) {
    addf(html,
         "<div class=\"kpi kx-stat\"><span class=\"kx-stat-label\">%s</span>"
         "<span id=\"%s\" class=\"kx-stat-value\">%s</span><span id=\"%s\" class=\"%s\">%s</span></div>",
         label, id, value, note_id, note_class, note);
}

static void overview_html(KxBuf* html, const int* vis, int count, const char* needle) {
    int previous_vis[KX_ORDER_CAP] = {0};
    int seen[KX_CUSTOMER_COUNT] = {0};
    int values[12] = {0};
    int completed = 0;
    int pending = 0;
    int cancelled = 0;
    int customers = 0;
    int max_value = 0;
    int peak = -1;
    int previous_count = 0;
    int has_previous;
    int revenue;
    int rate;
    int shown;
    int first;
    int m;
    int n;
    char money_text[KX_MONEY_CAP];
    char delta[KX_NAME_CAP];
    char delta_note[KX_NAME_CAP + 16];
    char orders_note[KX_NAME_CAP];
    char customers_note[KX_NAME_CAP];
    char rate_text[KX_NAME_CAP];
    char rate_note[KX_NAME_CAP];
    char orders_text[KX_NAME_CAP];
    char customers_text[KX_NAME_CAP];
    const char* delta_class = "kpi-note";

    for (n = 0; n < count; ++n) {
        const KxOrder* order = &g_orders[vis[n]];
        if (order->status == 0) ++completed;
        else if (order->status == 1) ++pending;
        else ++cancelled;
        if (!seen[order->customer]) {
            seen[order->customer] = 1;
            ++customers;
        }
    }
    revenue = revenue_of(vis, count);
    has_previous = g_range * 2 <= 12;
    if (has_previous) previous_count = visible(needle, g_range, previous_vis);
    delta_text(revenue, revenue_of(previous_vis, previous_count), has_previous, delta, sizeof delta);
    rate = count == 0 ? 0 : completed * 100 / count;

    if (strcmp(delta, "n/a") == 0) {
        snprintf(delta_note, sizeof delta_note, "no prior period");
    } else {
        delta_class = delta[0] == '+' ? "kpi-note up" : "kpi-note down";
        snprintf(delta_note, sizeof delta_note, "%s vs prev", delta);
    }
    money(revenue, money_text, sizeof money_text);
    snprintf(orders_text, sizeof orders_text, "%d", count);
    snprintf(orders_note, sizeof orders_note, "%d pending", pending);
    snprintf(customers_text, sizeof customers_text, "%d", customers);
    snprintf(customers_note, sizeof customers_note, "of %d total", KX_CUSTOMER_COUNT);
    snprintf(rate_text, sizeof rate_text, "%d%%", rate);
    snprintf(rate_note, sizeof rate_note, "%d cancelled", cancelled);

    add(html, "<div class=\"kpis\">");
    add_kpi(html, "Revenue", "kRevenue", money_text, "dRevenue", delta_class, delta_note);
    add_kpi(html, "Orders", "kOrders", orders_text, "dOrders", "kpi-note", orders_note);
    add_kpi(html, "Customers", "kCustomers", customers_text, "dCustomers", "kpi-note", customers_note);
    add_kpi(html, "Completion", "kRate", rate_text, "dRate", "kpi-note", rate_note);
    add(html, "</div>");

    /* Monthly revenue: the last g_range months, the Completed orders' amounts added up per month. */
    first = 12 - g_range;
    for (n = 0; n < count; ++n) {
        const KxOrder* order = &g_orders[vis[n]];
        if (order->status == 0) values[order->month] += amount_of(order);
    }
    for (m = first; m < 12; ++m) {
        if (values[m] > max_value) {
            max_value = values[m];
            peak = m;
        }
    }
    add(html, "<div class=\"panel\"><div class=\"panel-head\"><span>Monthly revenue</span>");
    if (peak < 0) {
        add(html, "<span id=\"peakTag\" class=\"kx-tag\">No completed sales</span></div>");
    } else {
        money(max_value, money_text, sizeof money_text);
        addf(html, "<span id=\"peakTag\" class=\"kx-tag kx-tag-success\">Peak %s " KX_DOT " %s</span></div>", k_months[peak],
             money_text);
    }
    add(html, "<div id=\"bars\" class=\"bars\">");
    for (m = first; m < 12; ++m) {
        money(values[m], money_text, sizeof money_text);
        addf(html, "<div class=\"bar%s\" style=\"height:%d%%\" title=\"%s: %s\" data-month=\"%d\" data-value=\"%d\"></div>",
             m == peak ? " peak" : "", percent(values[m], max_value), k_months[m], money_text, m, values[m]);
    }
    add(html, "</div><div class=\"labels\">");
    for (m = first; m < 12; ++m) addf(html, "<span class=\"mlabel\">%s</span>", k_months[m]);
    add(html, "</div></div>");

    /* The latest 4 orders (the larger numbers first). */
    add(html, "<div class=\"panel\"><div class=\"panel-head\"><span>Recent orders</span>");
    add(html, "<span class=\"kx-muted\">latest 4</span></div>");
    if (count == 0) {
        add(html, "<div class=\"empty\">No orders match</div>");
    } else {
        add(html,
            "<table id=\"recent\" class=\"grid\"><tr><th>ID</th><th>Customer</th><th>Product</th><th class=\"num\">Amount</th>"
            "<th>Status</th></tr>");
        shown = 0;
        for (n = count - 1; n >= 0 && shown < 4; --n, ++shown) {
            const KxOrder* order = &g_orders[vis[n]];
            money(amount_of(order), money_text, sizeof money_text);
            addf(html,
                 "<tr><td>#%d</td><td class=\"who\">%s</td><td>%s</td><td class=\"num\">%s</td>"
                 "<td><span class=\"%s\">%s</span></td></tr>",
                 order->id, k_customers[order->customer], k_products[order->product].name, money_text,
                 k_status_classes[order->status], k_status_names[order->status]);
        }
        add(html, "</table>");
    }
    add(html, "</div>");
}

/* The Orders view: the shown orders newest first, narrowed by the status drop-down; returns how many rows are shown. */
static int orders_html(KxBuf* html, const int* vis, int count) {
    KxBuf rows = {0};
    char money_text[KX_MONEY_CAP];
    int shown = 0;
    int n;
    for (n = count - 1; n >= 0; --n) {
        const KxOrder* order = &g_orders[vis[n]];
        if (strcmp(g_status_filter, "all") != 0 && strcmp(g_status_filter, k_status_names[order->status]) != 0) continue;
        ++shown;
        money(amount_of(order), money_text, sizeof money_text);
        addf(&rows,
             "<tr><td>#%d</td><td class=\"who\">%s</td><td>%s</td><td>%s</td><td class=\"num\">%s</td>"
             "<td><span class=\"%s\">%s</span></td><td>",
             order->id, k_customers[order->customer], k_products[order->product].name, k_months[order->month], money_text,
             k_status_classes[order->status], k_status_names[order->status]);
        if (order->status == 1) {
            addf(&rows, "<button class=\"kx-btn kx-btn-sm\" type=\"button\" data-complete=\"%d\">Complete</button>", order->id);
        }
        add(&rows, "</td></tr>");
    }
    if (shown == 0) {
        add(html, "<div class=\"empty\">No orders match</div>");
    } else {
        add(html,
            "<table id=\"ordersTable\" class=\"grid\"><tr><th>ID</th><th>Customer</th><th>Product</th><th>Month</th>"
            "<th class=\"num\">Amount</th><th>Status</th><th></th></tr>");
        add(html, rows.data ? rows.data : "");
        add(html, "</table>");
    }
    buf_free(&rows);
    return shown;
}

/* One line of a summary table: the name, the orders (customers) or units (products) and the revenue. */
typedef struct {
    const char* name;
    int count;
    int revenue;
} KxRow;

/* Revenue high to low, the same revenue by name (byte order). */
static int compare_rows(const void* left, const void* right) {
    const KxRow* a = (const KxRow*)left;
    const KxRow* b = (const KxRow*)right;
    if (a->revenue != b->revenue) return a->revenue > b->revenue ? -1 : 1;
    return strcmp(a->name, b->name);
}

/* The table both summary views use; the share bar is the row's revenue over the best row's revenue. */
static void summary_table(KxBuf* html, const char* id, const char* first_head, const char* count_head, KxRow* rows,
                          int row_count) {
    char money_text[KX_MONEY_CAP];
    int top;
    int i;
    if (row_count == 0) {
        add(html, "<div class=\"empty\">No orders match</div>");
        return;
    }
    qsort(rows, (size_t)row_count, sizeof rows[0], compare_rows);
    top = rows[0].revenue;
    addf(html,
         "<table id=\"%s\" class=\"grid\"><tr><th>%s</th><th class=\"num\">%s</th><th class=\"num\">Revenue</th>"
         "<th>Share</th></tr>",
         id, first_head, count_head);
    for (i = 0; i < row_count; ++i) {
        money(rows[i].revenue, money_text, sizeof money_text);
        addf(html,
             "<tr><td class=\"who\">%s</td><td class=\"num\">%d</td><td class=\"num\">%s</td>"
             "<td><div class=\"share\"><div class=\"share-fill\" style=\"width:%d%%\"></div></div></td></tr>",
             rows[i].name, rows[i].count, money_text, percent(rows[i].revenue, top));
    }
    add(html, "</table>");
}

static void customers_html(KxBuf* html, const int* vis, int count) {
    KxRow rows[KX_ROW_CAP];
    int row_count = 0;
    int c;
    int n;
    for (c = 0; c < KX_CUSTOMER_COUNT; ++c) {
        KxRow row;
        int any = 0;
        row.name = k_customers[c];
        row.count = 0;
        row.revenue = 0;
        for (n = 0; n < count; ++n) {
            const KxOrder* order = &g_orders[vis[n]];
            if (order->customer != c) continue;
            any = 1;
            ++row.count;
            if (order->status == 0) row.revenue += amount_of(order);
        }
        if (any) rows[row_count++] = row;
    }
    summary_table(html, "customersTable", "Customer", "Orders", rows, row_count);
}

static void products_html(KxBuf* html, const int* vis, int count) {
    KxRow rows[KX_ROW_CAP];
    int row_count = 0;
    int p;
    int n;
    for (p = 0; p < KX_PRODUCT_COUNT; ++p) {
        KxRow row;
        int any = 0;
        row.name = k_products[p].name;
        row.count = 0;
        row.revenue = 0;
        for (n = 0; n < count; ++n) {
            const KxOrder* order = &g_orders[vis[n]];
            if (order->product != p) continue;
            any = 1;
            if (order->status == 0) {
                row.count += order->qty;
                row.revenue += amount_of(order);
            }
        }
        if (any) rows[row_count++] = row;
    }
    summary_table(html, "productsTable", "Product", "Units", rows, row_count);
}

/* Draws the page again: `note` is a one-line report of what has just happened (which order was added / completed), shown at
 * the end of the summary line for this one redraw only. */
static void render(const char* note) {
    int vis[KX_ORDER_CAP];
    KxBuf html = {0};
    KxBuf summary = {0};
    char* typed = typed_dup();
    char* needle = typed ? dup_text(typed) : NULL;
    KuiElement* view;
    int count;
    int shown;
    int pending = 0;
    int i;
    int n;

    if (!typed || !needle) {
        free(typed);
        free(needle);
        return;
    }
    fold_in_place(needle);
    count = visible(needle, 0, vis);
    shown = count;
    if (strcmp(g_view, "overview") == 0) overview_html(&html, vis, count, needle);
    else if (strcmp(g_view, "orders") == 0) shown = orders_html(&html, vis, count);
    else if (strcmp(g_view, "customers") == 0) customers_html(&html, vis, count);
    else products_html(&html, vis, count);
    view = kuex_by_id(g_doc, "view");
    if (view) {
        kui_element_set_inner_html(view, html.data ? html.data : "", 0);
        kui_element_release(view);
    }

    addf(&summary, "Last %d months " KX_DOT " %d order%s", g_range, count, count == 1 ? "" : "s");
    if (typed[0] != '\0') addf(&summary, " matching \"%s\"", typed);
    if (strcmp(g_view, "orders") == 0 && strcmp(g_status_filter, "all") != 0) {
        addf(&summary, " " KX_DOT " %d %s", shown, g_status_filter);
    }
    if (note[0] != '\0') addf(&summary, " " KX_DOT " %s", note);
    kuex_set_text(g_doc, "summary", summary.data ? summary.data : "");

    for (n = 0; n < count; ++n) pending += g_orders[vis[n]].status == 1 ? 1 : 0;
    {
        char text[KX_NAME_CAP];
        snprintf(text, sizeof text, "%d", pending);
        kuex_set_text(g_doc, "navOrdersCount", text);
    }
    kuex_set_class(g_doc, "navOrdersCount", pending > 0 ? "kx-tag kx-tag-warning" : "kx-tag");
    for (i = 0; i < 4; ++i) set_attr(k_nav_ids[i], "aria-current", strcmp(g_view, k_nav_views[i]) == 0 ? "page" : "false");
    kuex_set_class(g_doc, "statusFilter", strcmp(g_view, "orders") == 0 ? "kx-select" : "kx-select kx-hidden");

    buf_free(&html);
    buf_free(&summary);
    free(typed);
    free(needle);
}

/* Event delegation: copies the attribute `name` of the target's nearest ancestor (or itself) that matches `selector`.
 * Returns 0 when there is none or it has no such attribute. The handles are released before the caller draws again. */
static int closest_attr(KuiEvent* event, const char* selector, const char* name, char* value, size_t capacity) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    size_t length = 0;
    int has = 0;
    int found = 0;
    if (capacity == 0 || kui_event_get_target(event, &target) != KUI_OK || !target) return 0;
    if (kui_element_closest(target, selector, 0, &hit) == KUI_OK && hit) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit, name, 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit, name, 0, value, capacity, &length) == KUI_OK) {
            value[capacity - 1] = '\0';
            found = 1;
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return found;
}

/* A click on the side bar: the nearest .nav-item says which view to show in data-view. */
static void on_nav_click(KuiEvent* event, void* user_data) {
    char value[KX_NAME_CAP];
    (void)user_data;
    if (!closest_attr(event, ".nav-item", "data-view", value, sizeof value)) return;
    snprintf(g_view, sizeof g_view, "%s", value);
    render("");
}

static void on_search_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render("");
}

/* Esc in the search box clears it. */
static void on_search_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Escape") != 0) return;
    kuex_set_value(g_doc, "search", "");
    render("");
}

static void on_range_change(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    char* end = NULL;
    long parsed;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "range", value, sizeof value);
    parsed = strtol(value, &end, 10);
    if (end != value && *end == '\0' && parsed >= 1 && parsed <= 12) g_range = (int)parsed;
    render("");
}

static void on_status_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "statusFilter", g_status_filter, sizeof g_status_filter);
    render("");
}

/* New order: the number follows the largest one, the customer / product / quantity come from how many have been added so far
 * (n), and it is always a Pending order in December. */
static void on_new_order(KuiEvent* event, void* user_data) {
    const int n = g_new_count;
    char note[KX_NOTE_CAP];
    int next_id = 0;
    int i;
    KxOrder* order;
    (void)event;
    (void)user_data;
    if (g_order_count >= KX_ORDER_CAP) return;
    for (i = 0; i < g_order_count; ++i) next_id = g_orders[i].id > next_id ? g_orders[i].id : next_id;
    order = &g_orders[g_order_count++];
    order->id = next_id + 1;
    order->customer = (n * 5 + 3) % KX_CUSTOMER_COUNT;
    order->product = (n * 2 + 1) % KX_PRODUCT_COUNT;
    order->qty = 1 + n % 3;
    order->month = 11;
    order->status = 1;
    ++g_new_count;
    snprintf(note, sizeof note, "Order #%d added", order->id);
    render(note);
}

/* A click on a Complete button (event delegation on #view): that order becomes Completed. */
static void on_view_click(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    char note[KX_NOTE_CAP];
    char* end = NULL;
    long parsed;
    int i;
    (void)user_data;
    if (!closest_attr(event, "button[data-complete]", "data-complete", value, sizeof value)) return;
    parsed = strtol(value, &end, 10);
    if (end == value || *end != '\0') return;
    for (i = 0; i < g_order_count; ++i) {
        if (g_orders[i].id == (int)parsed) g_orders[i].status = 0;
    }
    snprintf(note, sizeof note, "Order #%d completed", (int)parsed);
    render(note);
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
    g_doc = host->document;
    seed_orders();
    render("");
    return kuex_on(g_doc, "nav", "click", on_nav_click, NULL) || kuex_on(g_doc, "search", "input", on_search_input, NULL) ||
           kuex_on(g_doc, "search", "keydown", on_search_key, NULL) || kuex_on(g_doc, "range", "change", on_range_change, NULL) ||
           kuex_on(g_doc, "statusFilter", "change", on_status_change, NULL) ||
           kuex_on(g_doc, "newOrder", "click", on_new_order, NULL) || kuex_on(g_doc, "view", "click", on_view_click, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_showcase_01_dashboard",
    "KUI — Dashboard",
    1024, 700,
    0,
    "native/showcase/01_dashboard/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
