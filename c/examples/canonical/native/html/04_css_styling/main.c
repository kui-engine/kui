/* native/html/04_css_styling (C version). Same page (examples/native/html/04_css_styling/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the sample document on the left is
 * styled by selectors itself (:nth-child odd / even backgrounds, :first-child / :last-child bars, [data-status] text,
 * descendant / child combinators). "Style rule" on the right takes a selector (typed, or picked from the drop-down); the
 * host writes it into <style id="live"> as one rule "#doc <selector> { amber background }" (every comma-separated part
 * gets the #doc prefix), so the engine's own style matching decides what it selects (it is not querySelectorAll), and
 * then reads the computed background colour of every element in the document and counts how many became amber (the
 * amber is the computed value of the little reference swatch #amber). A selector that cannot be parsed matches nothing,
 * so the count is 0. "Cascade": four sources write the colour of the one text #spec (a p rule, a .hot rule, a #spec rule
 * - written in the source in the reverse order of specificity - and the style attribute) plus !important on the p rule;
 * the five check boxes switch them on and off (on-tag / on-class / on-id / imp classes on #casc, the style attribute as
 * an inline style), and the host reads the computed colour of #spec and finds the winner against the swatch in front of
 * every check box.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_COMPUTED_CAP 128
#define KX_VALUE_CAP 128
#define KX_CLASS_SWITCHES 4
#define KX_WINNERS 5
#define KX_CHECKS 5

static KuiDocument* g_doc;

typedef struct {
    const char* id;         /* the check box */
    const char* class_name; /* what it adds to #casc, with its leading space */
} KxSwitch;

typedef struct {
    const char* swatch; /* the colour swatch in front of the check box */
    const char* name;   /* what the winner line says when #spec has that colour */
} KxWinner;

/* The check boxes that add a class to #casc, in the order the classes are written. */
static const KxSwitch k_switches[KX_CLASS_SWITCHES] = {
    {"tagOn", " on-tag"},
    {"classOn", " on-class"},
    {"idOn", " on-id"},
    {"impOn", " imp"},
};

static const KxWinner k_winners[KX_WINNERS] = {
    {"swTag", "p rule"},
    {"swClass", ".hot rule"},
    {"swId", "#spec rule"},
    {"swInline", "style attribute"},
    {"swImp", "p rule with !important"},
};

static const char* const k_checks[KX_CHECKS] = {"tagOn", "classOn", "idOn", "inlineOn", "impOn"};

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

/* An element's computed value of a property now (getComputedStyle(el).getPropertyValue; empty when it fails). */
static void computed_value(KuiElement* element, const char* property, char* buf, size_t capacity) {
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (!element) return;
    if (kui_element_get_computed_style_value(element, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
}

/* The computed value of a property of the element with that id (empty when the element is missing). */
static void computed_of(const char* id, const char* property, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    computed_value(element, property, buf, capacity);
    if (element) kui_element_release(element);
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

static int is_blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* text[*begin, *end) is text[0, length) without the leading and trailing space, tab, CR and LF. */
static void trim_bounds(const char* text, size_t length, size_t* begin, size_t* end) {
    size_t first = 0;
    size_t last = length;
    while (first < last && is_blank(text[first])) ++first;
    while (last > first && is_blank(text[last - 1])) --last;
    *begin = first;
    *end = last;
}

/* Every comma-separated part of the selector gets the #doc prefix, so the rule only acts inside the sample document;
 * empty parts are dropped. A malloc'd string (empty when no part is left), NULL when memory runs out; free() the
 * result. */
static char* scoped(const char* text, size_t length) {
    static const char prefix[] = "#doc ";
    const size_t prefix_length = sizeof prefix - 1;
    /* every kept part adds at most ", #doc " (7 bytes) to its own length, and there are at most `length` kept parts */
    char* out = (char*)malloc(length * 8 + 16);
    size_t used = 0;
    size_t start = 0;
    if (!out) return NULL;
    out[0] = '\0';
    while (start <= length) {
        const char* comma = start < length ? (const char*)memchr(text + start, ',', length - start) : NULL;
        const size_t stop = comma ? (size_t)(comma - text) : length;
        size_t begin, end;
        trim_bounds(text + start, stop - start, &begin, &end);
        if (end > begin) {
            if (used) {
                memcpy(out + used, ", ", 2);
                used += 2;
            }
            memcpy(out + used, prefix, prefix_length);
            used += prefix_length;
            memcpy(out + used, text + start + begin, end - begin);
            used += end - begin;
            out[used] = '\0';
        }
        start = stop + 1;
    }
    return out;
}

/* How many elements under #doc (its descendants) have a computed background colour equal to the reference amber. */
static int count_amber(void) {
    char amber[KX_COMPUTED_CAP];
    char value[KX_COMPUTED_CAP];
    KuiElement* scope = kuex_by_id(g_doc, "doc");
    KuiElement** items;
    size_t count = 0;
    size_t i;
    int matches = 0;
    computed_of("amber", "background-color", amber, sizeof amber);
    if (!scope) return 0;
    items = query_all(scope, "*", &count);
    for (i = 0; i < count; ++i) {
        computed_value(items[i], "background-color", value, sizeof value);
        if (strcmp(value, amber) == 0) ++matches;
        kui_element_release(items[i]);
    }
    free(items);
    kui_element_release(scope);
    return matches;
}

/* Writes the selector in the text box as the live rule and counts how many elements it turned amber. */
static void apply_rule(void) {
    KuiElement* box = kuex_by_id(g_doc, "sel");
    char* typed = kuex_value_dup(box);
    const char* source = typed ? typed : "";
    char* rule;
    char* css;
    size_t begin, end, size;
    char text[48];
    int count;
    if (box) kui_element_release(box);
    trim_bounds(source, strlen(source), &begin, &end);
    rule = scoped(source + begin, end - begin);
    free(typed);
    if (!rule) return;
    if (!*rule) {
        free(rule);
        kuex_set_text(g_doc, "live", "");
        kuex_set_text(g_doc, "query", "/* no rule written */");
        kuex_set_text(g_doc, "countText", "No rule yet");
        return;
    }
    size = strlen(rule) + 64;
    css = (char*)malloc(size);
    if (!css) {
        free(rule);
        return;
    }
    snprintf(css, size, "%s { background-color: #f59e0b; color: #1c1405; }", rule);
    free(rule);
    kuex_set_text(g_doc, "live", css);
    kuex_set_text(g_doc, "query", css);
    free(css);
    count = count_amber();
    snprintf(text, sizeof text, "%d %s", count, count == 1 ? "element styled" : "elements styled");
    kuex_set_text(g_doc, "countText", text);
}

/* Five sources / switches: adds or removes the switch classes on #casc, writes or removes the inline colour on #spec,
 * then reads the computed colour of #spec and finds the winner. */
static void apply_cascade(void) {
    char classes[64] = "casc";
    char color[KX_COMPUTED_CAP];
    char other[KX_COMPUTED_CAP];
    const char* winner = "no rule applies";
    int i;
    for (i = 0; i < KX_CLASS_SWITCHES; ++i) {
        if (is_checked(k_switches[i].id)) strcat(classes, k_switches[i].class_name);
    }
    kuex_set_class(g_doc, "casc", classes);
    if (is_checked("inlineOn")) kuex_set_style(g_doc, "spec", "color", "#ef4444");
    else clear_style("spec", "color");

    computed_of("spec", "color", color, sizeof color);
    for (i = 0; i < KX_WINNERS; ++i) {
        computed_of(k_winners[i].swatch, "color", other, sizeof other);
        if (strcmp(other, color) == 0) {
            winner = k_winners[i].name;
            break;
        }
    }
    kuex_set_text(g_doc, "winner", winner);
}

/* The selector text box: every typed character rewrites the rule. */
static void on_selector_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_rule();
}

/* An example picked from the drop-down: put it into the text box (silently: no input event) and write the rule. */
static void on_preset(KuiEvent* event, void* user_data) {
    char selector[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "preset", selector, sizeof selector);
    if (!selector[0]) return;
    kuex_set_value(g_doc, "sel", selector);
    apply_rule();
}

static void on_check(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_cascade();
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
    int i;
    g_doc = host->document;
    apply_cascade();
    if (kuex_on(g_doc, "sel", "input", on_selector_input, NULL) || kuex_on(g_doc, "preset", "change", on_preset, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_CHECKS; ++i) {
        if (kuex_on(g_doc, k_checks[i], "change", on_check, NULL)) return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_04_css_styling",
    "KUI — CSS Styling",
    800, 600,
    0,
    "native/html/04_css_styling/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
