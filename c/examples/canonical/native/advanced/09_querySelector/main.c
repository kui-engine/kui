/* native/advanced/09_querySelector (C version). Same page (examples/native/advanced/09_querySelector/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): the text box holds a
 * CSS selector; Query all finds every match under #sandbox (an inventory list) with Element::querySelectorAll, Query
 * first only the first one with querySelector. The hits get the class hit (the first one also first), and the host shows
 * the count and the names of the hits (the id when the element has one, otherwise its text). The preset buttons put
 * common selectors (class, id, compound, :nth-child, attribute, child combinator) into the text box and run Query all;
 * the last one is an incomplete selector: KUI reports no error for a selector it cannot parse, it simply matches
 * nothing. Every query is logged.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_LOG_LINES 6
#define KX_CHIP_COUNT 7

typedef struct {
    const char* button_id;
    const char* selector;   /* what the preset puts into the text box */
} KxChip;

static const KxChip k_chips[KX_CHIP_COUNT] = {
    {"chipFruit", ".fruit"},
    {"chipId", "#carrot"},
    {"chipNew", "li.new"},
    {"chipOdd", "li:nth-child(odd)"},
    {"chipAttr", "[data-kind=\"veg\"]"},
    {"chipChild", ".item > .qty"},
    {"chipBroken", "li["}   /* incomplete: matches nothing, no error */
};

static KuiDocument* g_doc;
static int g_seq = 1;               /* running number of the log lines (#1 start) */
static char* g_log[KX_LOG_LINES];   /* malloc'd lines, newest first (a line is as long as the selector in it) */
static int g_log_count;

/* A malloc'd copy of text (NULL when memory runs out). */
static char* copy_text(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/* Appends piece to the malloc'd string *text (*length bytes long); the piece is dropped when memory runs out. */
static void append_text(char** text, size_t* length, const char* piece) {
    const size_t add = strlen(piece);
    char* grown = (char*)realloc(*text, *length + add + 1);
    if (!grown) return;
    memcpy(grown + *length, piece, add + 1);
    *text = grown;
    *length += add;
}

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    const size_t size = strlen(reason) + 24;
    char* line = (char*)malloc(size);
    char* text;
    size_t total = 1;
    size_t used = 0;
    int i;
    ++g_seq;
    if (!line) return;
    snprintf(line, size, "#%d %s", g_seq, reason);
    if (g_log_count == KX_LOG_LINES) free(g_log[--g_log_count]);
    for (i = g_log_count; i > 0; --i) g_log[i] = g_log[i - 1];
    g_log[0] = line;
    g_log_count++;
    for (i = 0; i < g_log_count; ++i) total += strlen(g_log[i]) + 1;
    text = (char*)malloc(total);
    if (!text) return;
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, total - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
    free(text);
}

/* The text box's value as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* selector_text(void) {
    KuiElement* box = kuex_by_id(g_doc, "selector");
    char* text = kuex_value_dup(box);
    if (box) kui_element_release(box);
    return text ? text : copy_text("");
}

/* An attribute as a malloc'd string of any length (the two-call convention: ask for the length, then read). NULL when
 * the element has no such attribute or memory runs out; free() the result. */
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

/* An element's textContent as a malloc'd string of any length. NULL when the read fails or memory runs out; free() the
 * result. */
static char* read_text_content(KuiElement* element) {
    size_t length = 0;
    char* text;
    if (kui_element_get_text_content(element, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_element_get_text_content(element, text, length + 1, &length) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* A hit's name: its id when it has one (the li in #sandbox), otherwise its text (the number in a .qty). A malloc'd
 * string, NULL when memory runs out; free() the result. */
static char* label_of(KuiElement* element) {
    char* id = read_attribute(element, "id");
    if (id && *id) return id;
    free(id);
    return read_text_content(element);
}

/* Every element under scope that matches selector, as a malloc'd array of *out_count references (the two-call
 * convention: ask for the count, then read). NULL with a count of 0 when nothing matches or the selector does not
 * parse. Release each element with kui_element_release, then free() the array. */
static KuiElement** query_all(KuiElement* scope, const char* selector, size_t* out_count) {
    size_t count = 0;
    KuiElement** items;
    *out_count = 0;
    if (kui_element_query_selector_all(scope, selector, 0, NULL, 0, &count) != KUI_OK || count == 0) return NULL;
    items = (KuiElement**)calloc(count, sizeof *items);
    if (!items) return NULL;
    if (kui_element_query_selector_all(scope, selector, 0, items, count, &count) != KUI_OK) {
        free(items);
        return NULL;
    }
    *out_count = count;
    return items;
}

static void release_all(KuiElement** items, size_t count) {
    size_t i;
    for (i = 0; i < count; ++i) kui_element_release(items[i]);
}

/* Takes the highlight left by the last query off every element under #sandbox. */
static void clear_hits(KuiElement* sandbox) {
    size_t count = 0;
    size_t i;
    KuiElement** hits = query_all(sandbox, ".hit", &count);
    for (i = 0; i < count; ++i) {
        kui_element_class_list_remove(hits[i], "hit", 0);
        kui_element_class_list_remove(hits[i], "first", 0);
    }
    release_all(hits, count);
    free(hits);
}

/* Queries #sandbox with the text box's selector: all uses querySelectorAll, otherwise querySelector (the first match
 * only); the hits get hit, the first one also first. */
static void run(int all) {
    char* selector = selector_text();
    KuiElement* sandbox = kuex_by_id(g_doc, "sandbox");
    KuiElement* first = NULL;
    KuiElement** hits = NULL;
    char* names = NULL;
    size_t names_length = 0;
    size_t count = 0;
    size_t i;
    char text[48];
    if (!selector || !sandbox) {
        if (sandbox) kui_element_release(sandbox);
        free(selector);
        return;
    }
    clear_hits(sandbox);
    if (all) {
        hits = query_all(sandbox, selector, &count);
    } else if (kui_element_query_selector(sandbox, selector, 0, &first) == KUI_OK && first) {
        hits = &first;
        count = 1;
    }
    for (i = 0; i < count; ++i) {
        char* label;
        kui_element_class_list_add(hits[i], "hit", 0);
        if (i == 0) kui_element_class_list_add(hits[i], "first", 0);
        label = label_of(hits[i]);
        if (i) append_text(&names, &names_length, ", ");
        append_text(&names, &names_length, label ? label : "");
        free(label);
    }
    release_all(hits, count);
    if (hits != &first) free(hits);
    kui_element_release(sandbox);
    snprintf(text, sizeof text, "%lu %s", (unsigned long)count, count == 1 ? "match" : "matches");
    kuex_set_text(g_doc, "count", text);
    if (count == 0) {
        kuex_set_text(g_doc, "hits", "(none)");
    } else {
        kuex_set_text(g_doc, "hits", names ? names : "");
    }
    {
        const size_t size = strlen(selector) + 48;
        char* reason = (char*)malloc(size);
        if (reason) {
            snprintf(reason, size, "%s%s -> %lu", all ? "query all: " : "query first: ", selector,
                     (unsigned long)count);
            push_log(reason);
            free(reason);
        }
    }
    free(names);
    free(selector);
}

static void on_query_all(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    run(1);
}

static void on_query_first(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    run(0);
}

/* A preset: puts its selector into the text box and runs Query all. user_data is the preset's index in k_chips. */
static void on_chip(KuiEvent* event, void* user_data) {
    (void)event;
    kuex_set_value(g_doc, "selector", k_chips[(int)(intptr_t)user_data].selector);
    run(1);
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
    g_log[0] = copy_text("#1 start");
    if (!g_log[0]) return 1;
    g_log_count = 1;
    if (kuex_on(g_doc, "queryAllBtn", "click", on_query_all, NULL) ||
        kuex_on(g_doc, "queryOneBtn", "click", on_query_first, NULL) ||
        kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_CHIP_COUNT; ++i) {
        if (kuex_on(g_doc, k_chips[i].button_id, "click", on_chip, (void*)(intptr_t)i)) return 1;
    }
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_advanced_09_querySelector",
    "KUI — Query Selectors",
    800, 600,
    0,
    "native/advanced/09_querySelector/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
