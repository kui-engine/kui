/* native/component/06_pagination (C version). Same page (examples/native/component/06_pagination/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a pagination component. 87 invoices are
 * shown a page at a time; the host works every row out from its index (number, invoice id, customer, amount and status, no
 * storage) and draws the current page's rows into #rows. The page size is 5 / 10 / 25 (changing it keeps the first row of the
 * page on the page: new page = index of that row / new page size + 1). The pager has page buttons with ellipses - with 7 pages
 * or fewer all of them are drawn, otherwise there are always 7 slots: near the start (page <= 4) 1-5 ... last, near the end
 * the first, an ellipsis and the last 5, in the middle 1 ... current -1 / +1 ... last. Prev / Next are disabled at the two
 * ends, the current page's button carries aria-current="page", every page button has aria-label="Page N". Clicks use event
 * delegation (one click listener on #pager; the target's nearest .pg is looked up and its data-page is read, a disabled one
 * is ignored); the page buttons are drawn again after a click, so the focus goes to the new current page's button. The State
 * card on the right reads back the page, the range shown and the page size, Rows per page is three aria-pressed segmented
 * buttons, and Jump to page takes a number in the text box (Go or Enter; out of range is clamped to the ends, a non-number
 * gets a hint).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>

#define KX_TOTAL 87
#define KX_WINDOW_CAP 7 /* the pager never has more than 7 slots besides Prev / Next */
#define KX_TEXT_CAP 256
#define KX_ROWS_CAP 8192  /* 25 rows of about 220 bytes */
#define KX_PAGER_CAP 4096 /* 9 buttons of about 170 bytes plus two ellipses */
#define KX_ID_CAP 16
#define KX_LABEL_CAP 32
#define KX_KEY_CAP 32

static int k_sizes[] = {5, 10, 25}; /* not const: &k_sizes[i] is the click listener's user data */
#define KX_SIZE_COUNT ((int)(sizeof k_sizes / sizeof k_sizes[0]))
static const char* const k_customers[] = {"Acme Corp", "Globex", "Initech", "Umbrella", "Hooli", "Stark Ind"};
static const char* const k_statuses[] = {"Paid", "Pending", "Overdue"};
static const char* const k_status_classes[] = {"kx-tag-success", "kx-tag-warning", "kx-tag-danger"};

static const char k_glyph_prev[] = "\xE2\x80\xB9"; /* the single left-pointing angle quote, U+2039 */
static const char k_glyph_next[] = "\xE2\x80\xBA"; /* the single right-pointing angle quote, U+203A */
static const char k_glyph_gap[] = "\xE2\x80\xA6";  /* the horizontal ellipsis, U+2026 */

static KuiDocument* g_doc;
static int g_page = 1;
static int g_size = 10;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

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

static int page_count(void) {
    return (KX_TOTAL + g_size - 1) / g_size;
}

/* The row of invoice n (counted from 1): number, invoice id, customer, amount and a status tag. */
static void put_row(char* buf, size_t capacity, size_t* pos, int n) {
    const int amount = (n * 37) % 900 + 100;
    const int status = n % 3;
    put(buf, capacity, pos,
        "<div class=\"row\"><span class=\"num\">#%d</span><span class=\"name\">INV-%04d</span><span class=\"who\">%s</span>"
        "<span class=\"amt\">$%d</span><span class=\"kx-tag %s\">%s</span></div>",
        n, n, k_customers[n % 6], amount, k_status_classes[status], k_statuses[status]);
}

static void put_page_button(char* buf, size_t capacity, size_t* pos, int page, const char* label, const char* aria_label,
                            int current, int disabled) {
    put(buf, capacity, pos, "<button class=\"kx-btn kx-btn-sm pg\" type=\"button\" data-page=\"%d\" aria-label=\"%s\"", page,
        aria_label);
    if (current) put(buf, capacity, pos, " aria-current=\"page\"");
    if (disabled) put(buf, capacity, pos, " disabled");
    put(buf, capacity, pos, ">%s</button>", label);
}

/* Fills the 7 slots of a pager that has to leave pages out. */
static int fill_window(int* items, int a, int b, int c, int d, int e, int f, int g) {
    items[0] = a;
    items[1] = b;
    items[2] = c;
    items[3] = d;
    items[4] = e;
    items[5] = f;
    items[6] = g;
    return 7;
}

/* The page numbers to draw (0 = an ellipsis): all of them up to 7 pages, otherwise always 7 slots. Returns how many slots. */
static int page_window(int page, int pages, int* items) {
    int count = 0;
    int i;
    if (pages <= 7) {
        for (i = 1; i <= pages; ++i) items[count++] = i;
        return count;
    }
    if (page <= 4) return fill_window(items, 1, 2, 3, 4, 5, 0, pages);
    if (page >= pages - 3) return fill_window(items, 1, 0, pages - 4, pages - 3, pages - 2, pages - 1, pages);
    return fill_window(items, 1, 0, page - 1, page, page + 1, 0, pages);
}

static void render(void) {
    const int pages = page_count();
    int window[KX_WINDOW_CAP];
    char rows[KX_ROWS_CAP];
    char pager[KX_PAGER_CAP];
    char text[KX_TEXT_CAP];
    char number[KX_LABEL_CAP];
    char label[KX_LABEL_CAP];
    char id[KX_ID_CAP];
    size_t pos = 0;
    int first;
    int last;
    int count;
    int i;

    if (g_page < 1) g_page = 1;
    if (g_page > pages) g_page = pages;
    first = (g_page - 1) * g_size + 1;
    last = first + g_size - 1 > KX_TOTAL ? KX_TOTAL : first + g_size - 1;

    rows[0] = '\0';
    for (i = first; i <= last; ++i) put_row(rows, sizeof rows, &pos, i);
    kuex_set_inner_html(g_doc, "rows", rows);

    pos = 0;
    pager[0] = '\0';
    put_page_button(pager, sizeof pager, &pos, g_page - 1, k_glyph_prev, "Previous page", 0, g_page <= 1);
    count = page_window(g_page, pages, window);
    for (i = 0; i < count; ++i) {
        if (window[i] == 0) {
            put(pager, sizeof pager, &pos, "<span class=\"gap\" aria-hidden=\"true\">%s</span>", k_glyph_gap);
        } else {
            snprintf(number, sizeof number, "%d", window[i]);
            snprintf(label, sizeof label, "Page %d", window[i]);
            put_page_button(pager, sizeof pager, &pos, window[i], number, label, window[i] == g_page, 0);
        }
    }
    put_page_button(pager, sizeof pager, &pos, g_page + 1, k_glyph_next, "Next page", 0, g_page >= pages);
    kuex_set_inner_html(g_doc, "pager", pager);

    snprintf(text, sizeof text, "Page %d of %d", g_page, pages);
    kuex_set_text(g_doc, "pageInfo", text);
    snprintf(text, sizeof text, "%d-%d of %d", first, last, KX_TOTAL);
    kuex_set_text(g_doc, "showing", text);
    snprintf(text, sizeof text, "%d", g_size);
    kuex_set_text(g_doc, "sizeInfo", text);
    for (i = 0; i < KX_SIZE_COUNT; ++i) {
        snprintf(id, sizeof id, "size%d", k_sizes[i]);
        set_attr(id, "aria-pressed", k_sizes[i] == g_size ? "true" : "false");
    }
}

/* Go to page `page` (render() clamps it to 1..pages); from_pager puts the focus on the new current page's button, because
 * the button that was clicked has been drawn away. */
static void go_to(int page, int from_pager) {
    KuiElement* pager;
    KuiElement* current = NULL;
    g_page = page;
    render();
    if (!from_pager) return;
    pager = kuex_by_id(g_doc, "pager");
    if (!pager) return;
    if (kui_element_query_selector(pager, "[aria-current=\"page\"]", 0, &current) == KUI_OK && current) {
        kui_element_focus(current);
        kui_element_release(current);
    }
    kui_element_release(pager);
}

/* Jump to page: the text box -> a page number. White space is ignored, anything but 1 to 6 digits gets a hint. */
static void jump(void) {
    KuiElement* input = kuex_by_id(g_doc, "jump");
    char* text = kuex_value_dup(input);
    const int pages = page_count();
    char message[KX_TEXT_CAP];
    size_t length = 0;
    size_t i;
    int numeric;
    int wanted;
    int page;
    if (input) kui_element_release(input);
    if (text) { /* drop the white space in place */
        for (i = 0; text[i]; ++i) {
            if (!isspace((unsigned char)text[i])) text[length++] = text[i];
        }
        text[length] = '\0';
    }
    numeric = text && length > 0;
    for (i = 0; numeric && i < length; ++i) {
        if (!isdigit((unsigned char)text[i])) numeric = 0;
    }
    if (!numeric || length > 6) {
        free(text);
        snprintf(message, sizeof message, "Enter a number from 1 to %d", pages);
        kuex_set_text(g_doc, "jumpMsg", message);
        return;
    }
    wanted = (int)strtol(text, NULL, 10);
    free(text);
    page = wanted < 1 ? 1 : wanted > pages ? pages : wanted;
    go_to(page, 0);
    snprintf(message, sizeof message, "%s%d", page == wanted ? "Went to page " : "Clamped to page ", page);
    kuex_set_text(g_doc, "jumpMsg", message);
}

/* Event delegation: the target's nearest .pg (Prev / Next / a number) carries the page in data-page. Returns -1 when the
 * target has no such ancestor, or the button is disabled, or has no usable data-page. */
static int pager_page(KuiEvent* event) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    char value[KX_ID_CAP];
    size_t length = 0;
    int has = 0;
    int disabled = 0;
    int page = -1;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return -1;
    if (kui_element_closest(target, ".pg", 0, &hit) == KUI_OK && hit) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit, "data-page", 0, &has) == KUI_OK && has &&
            kui_element_has_attribute(hit, "disabled", 0, &disabled) == KUI_OK && !disabled &&
            kui_element_get_attribute(hit, "data-page", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0') page = (int)parsed;
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return page;
}

static void on_pager_click(KuiEvent* event, void* user_data) {
    const int page = pager_page(event); /* the handles are released before the page is drawn again */
    (void)user_data;
    if (page >= 0) go_to(page, 1);
}

static void on_size(KuiEvent* event, void* user_data) {
    const int size = *(const int*)user_data;
    int first_index;
    (void)event;
    if (size == g_size) return;
    first_index = (g_page - 1) * g_size; /* the index of the first row of the page (from 0) */
    g_size = size;
    g_page = first_index / size + 1; /* the first row is still on the page after the page size changed */
    render();
}

static void on_go(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    jump();
}

static void on_jump_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") == 0) jump();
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
    char id[KX_ID_CAP];
    int i;
    g_doc = host->document;
    render();
    if (kuex_on(g_doc, "pager", "click", on_pager_click, NULL)) return 1;
    for (i = 0; i < KX_SIZE_COUNT; ++i) {
        snprintf(id, sizeof id, "size%d", k_sizes[i]);
        if (kuex_on(g_doc, id, "click", on_size, &k_sizes[i])) return 1;
    }
    return kuex_on(g_doc, "goBtn", "click", on_go, NULL) || kuex_on(g_doc, "jump", "keydown", on_jump_key, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_06_pagination",
    "KUI — Pagination",
    800, 600,
    0,
    "native/component/06_pagination/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
