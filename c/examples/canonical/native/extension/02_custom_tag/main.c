/* native/extension/02_custom_tag (C version). Same page (examples/native/extension/02_custom_tag/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the extension kui_ext_hello
 * registers <kui-hello> with the document. The runner installs it from the executable's directory after the window exists
 * and before the page loads (the KUI_C_EXAMPLE_EXTENSIONS flag), so the parser already knows the tag: the page itself
 * writes two <kui-hello> (#h1 in the stage and #owner in the registry).
 *   Create    four buttons each make one instance in their own way and put it into #stage (ids are h2, h3 ...; data-via
 *             records how it was made): createElement + appendChild, insertAdjacentHTML("beforeend", markup) (the name and
 *             the colour are HTML-escaped), cloneNode(true) of the last <kui-hello> in the stage (new id, then appended;
 *             nothing happens without one, and no id is used up), and an unregistered <kui-unknown> (an ordinary unknown
 *             element: a dashed box with one sentence, the extension cannot see it). name / color are the live values of
 *             #name and #color.
 *   Remove    a click on an element in the stage takes it out (the extension gets disconnected); Clear all empties the
 *             stage; Size small / medium / large swaps the stage's class for s-sm / s-md / s-lg, which gives the instances
 *             a CSS size of 120 x 28 / 180 x 36 / 240 x 48 (the extension paints into the content box, the page's CSS says
 *             how big the box is).
 *   Registry  the number of <kui-hello> in the document (querySelectorAll) next to the number the extension counts itself
 *             (the 3rd result of getStats, called on #owner): they are always equal. Unregistered = the <kui-unknown> in
 *             the stage; Created by host = the instances the host made (not the two the page writes, not the unregistered
 *             ones). The list is one line per element in the stage: <id> . <how made> . <name> . <color> . <w> x <h>
 *             (an unregistered one reads <id> . unregistered . no extension), with U+00B7 as the dot.
 *   Refresh   after every operation and every 250 ms the counters and the list are redrawn (the size can only be read once
 *             layout has run); the list text is only written when it differs from the last one.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TAG "kui-hello"
#define KX_STAGE_ITEMS "kui-hello, .plain" /* everything the host puts into #stage */
#define KX_SEP " \xC2\xB7 "                /* " . " with U+00B7 */
#define KX_TICK_MS 250
#define KX_MAX_RESULTS 6
#define KX_ID_CAP 32
#define KX_NUM_CAP 48
#define KX_ATTR_CAP 16

static KuiDocument* g_doc;
static int g_seq = 1;      /* id numbers used so far (#h1 in the page is 1) */
static int g_created;      /* <kui-hello> instances the host made */
static char* g_last_list;  /* the list text written last (NULL: nothing written yet, same as "") */

/* A growing NUL-terminated string (the list and the markup are built in one). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxText;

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

/* The four replacements the master's escapeAttr makes: & < > ". */
static void text_append_escaped(KxText* text, const char* chunk) {
    for (; *chunk; ++chunk) {
        if (*chunk == '&') text_append_str(text, "&amp;");
        else if (*chunk == '<') text_append_str(text, "&lt;");
        else if (*chunk == '>') text_append_str(text, "&gt;");
        else if (*chunk == '"') text_append_str(text, "&quot;");
        else text_append(text, chunk, 1);
    }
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

/* An attribute appended to the text; a missing attribute appends nothing (the master reads it as ""). */
static void text_append_attr(KxText* text, KuiElement* element, const char* name) {
    char* value = read_attribute(element, name);
    if (value) text_append_str(text, value);
    free(value);
}

/* The live value of a form control as a malloc'd string ("" when it has none); NULL only when memory runs out. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* value = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    if (!value) {
        value = (char*)malloc(1);
        if (value) value[0] = '\0';
    }
    return value;
}

static void set_attr(KuiElement* element, const char* name, const char* value) {
    kui_element_set_attribute(element, name, 0, value, 0);
}

/* "h<N>" for the next new element: the number only ever goes up. */
static void next_id(char* id, size_t capacity) {
    snprintf(id, capacity, "h%d", ++g_seq);
}

/* Every element under scope that matches selector, in document order, as a malloc'd array of *out_count references (the
 * two-call convention: ask for the count, then read). NULL with a count of 0 when nothing matches. Release each element
 * with kui_element_release, then free() the array. */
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

/* The index-th result of an extension call as an integer; a failed call or a missing result gives -1. */
static long long invoke_int(KuiElement* element, const char* method, size_t max_results, size_t index) {
    KuiExtensionResult* result = NULL;
    long long number = -1;
    int status = -1;
    size_t count = 0;
    if (kui_document_extension_invoke(g_doc, element, method, 0, NULL, 0, max_results, &result) != KUI_OK || !result) {
        return -1;
    }
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0 &&
        kui_extension_result_get_count(result, &count) == KUI_OK && index < count) {
        KuiCExtensionValue value;
        memset(&value, 0, sizeof value);
        if (kui_extension_result_get_value(result, index, &value) == KUI_OK) number = (long long)value.int_value;
    }
    kui_extension_result_release(result);
    return number;
}

/* The Registry panel and the list: the counters and one line per element in the stage. */
static void refresh(void) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    KuiElement* owner;
    KuiElement** items = NULL;
    KxText list;
    const char* now;
    char number[KX_NUM_CAP];
    size_t in_dom = 0;
    size_t count = 0;
    size_t unregistered = 0;
    size_t i;
    long long live = -1;

    if (kui_document_query_selector_all(g_doc, KX_TAG, 0, NULL, 0, &in_dom) != KUI_OK) in_dom = 0;
    owner = kuex_by_id(g_doc, "owner");
    if (owner) {
        live = invoke_int(owner, "getStats", KX_MAX_RESULTS, 2); /* the 3rd result: how many the extension counts as present */
        kui_element_release(owner);
    }

    memset(&list, 0, sizeof list);
    if (stage) items = query_all(stage, KX_STAGE_ITEMS, &count);
    for (i = 0; i < count; ++i) {
        KuiElement* item = items[i];
        char* class_name = read_attribute(item, "class");
        if (list.length) text_append_str(&list, "\n");
        /* An unregistered element carries class plain; every other element in the stage is a <kui-hello>. */
        if (!class_name || strcmp(class_name, "plain") != 0) {
            KuiRect rect;
            memset(&rect, 0, sizeof rect);
            kui_element_get_bounding_rect(item, &rect);
            text_append_attr(&list, item, "id");
            text_append_str(&list, KX_SEP);
            text_append_attr(&list, item, "data-via");
            text_append_str(&list, KX_SEP);
            text_append_attr(&list, item, "name");
            text_append_str(&list, KX_SEP);
            text_append_attr(&list, item, "color");
            text_append_str(&list, KX_SEP);
            snprintf(number, sizeof number, "%ld", lround(rect.width));
            text_append_str(&list, number);
            text_append_str(&list, " x ");
            snprintf(number, sizeof number, "%ld", lround(rect.height));
            text_append_str(&list, number);
        } else {
            ++unregistered;
            text_append_attr(&list, item, "id");
            text_append_str(&list, KX_SEP "unregistered" KX_SEP "no extension");
        }
        free(class_name);
    }
    release_all(items, count);
    free(items);
    if (stage) kui_element_release(stage);

    snprintf(number, sizeof number, "%zu", in_dom);
    kuex_set_text(g_doc, "inDom", number);
    snprintf(number, sizeof number, "%lld", live);
    kuex_set_text(g_doc, "seen", number);
    snprintf(number, sizeof number, "%zu", unregistered);
    kuex_set_text(g_doc, "unregistered", number);
    snprintf(number, sizeof number, "%d", g_created);
    kuex_set_text(g_doc, "created", number);

    /* The list text is only written when it differs from the last one. */
    if (!list.failed) {
        now = list.data ? list.data : "";
        if (strcmp(now, g_last_list ? g_last_list : "") != 0) {
            const size_t length = strlen(now);
            char* copy = (char*)malloc(length + 1);
            if (copy) {
                memcpy(copy, now, length + 1);
                free(g_last_list);
                g_last_list = copy;
            }
            kuex_set_text(g_doc, "list", now);
        }
    }
    free(list.data);
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh();
}

/* createElement + setAttribute x4 + appendChild: name / color are the live values of #name and #color. */
static void on_add_dom(KuiEvent* event, void* user_data) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    KuiElement* element = NULL;
    char* name = control_value("name");
    char* color = control_value("color");
    (void)event;
    (void)user_data;
    if (stage && name && color && kui_document_create_element(g_doc, KX_TAG, 0, &element) == KUI_OK && element) {
        char id[KX_ID_CAP];
        next_id(id, sizeof id);
        set_attr(element, "id", id);
        set_attr(element, "name", name);
        set_attr(element, "color", color);
        set_attr(element, "data-via", "createElement");
        kui_element_append_child(stage, element);
        ++g_created;
    }
    if (element) kui_element_release(element);
    free(name);
    free(color);
    if (stage) kui_element_release(stage);
    refresh();
}

/* insertAdjacentHTML("beforeend", markup): the name and the colour are escaped as HTML attribute values. */
static void on_add_markup(KuiEvent* event, void* user_data) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    char* name = control_value("name");
    char* color = control_value("color");
    (void)event;
    (void)user_data;
    if (stage && name && color) {
        KxText html;
        char id[KX_ID_CAP];
        memset(&html, 0, sizeof html);
        next_id(id, sizeof id);
        text_append_str(&html, "<kui-hello id=\"");
        text_append_str(&html, id);
        text_append_str(&html, "\" name=\"");
        text_append_escaped(&html, name);
        text_append_str(&html, "\" color=\"");
        text_append_escaped(&html, color);
        text_append_str(&html, "\" data-via=\"insertAdjacentHTML\"></kui-hello>");
        if (!html.failed && html.data) {
            kui_element_insert_adjacent_html(stage, "beforeend", 0, html.data, 0);
            ++g_created;
        }
        free(html.data);
    }
    free(name);
    free(color);
    if (stage) kui_element_release(stage);
    refresh();
}

/* cloneNode(true) of the last <kui-hello> in the stage; nothing happens (no id used up, no count) when there is none. */
static void on_add_clone(KuiEvent* event, void* user_data) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    size_t count = 0;
    KuiElement** hellos = stage ? query_all(stage, KX_TAG, &count) : NULL;
    (void)event;
    (void)user_data;
    if (count > 0) {
        KuiElement* copy = NULL;
        if (kui_element_clone(hellos[count - 1], 1, &copy) == KUI_OK && copy) {
            char id[KX_ID_CAP];
            next_id(id, sizeof id); /* the copy's id equals the original's: swap it before it goes in */
            set_attr(copy, "id", id);
            set_attr(copy, "data-via", "cloneNode");
            kui_element_append_child(stage, copy);
            ++g_created;
            kui_element_release(copy);
        }
    }
    release_all(hellos, count);
    free(hellos);
    if (stage) kui_element_release(stage);
    refresh();
}

/* An unregistered tag: an ordinary unknown element. It does not count as created by the host. */
static void on_add_unknown(KuiEvent* event, void* user_data) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    KuiElement* element = NULL;
    (void)event;
    (void)user_data;
    if (stage && kui_document_create_element(g_doc, "kui-unknown", 0, &element) == KUI_OK && element) {
        char id[KX_ID_CAP];
        next_id(id, sizeof id);
        set_attr(element, "id", id);
        kui_element_set_class_name(element, "plain", 0);
        kui_element_set_text_content(element, "<kui-unknown> is not registered", 0);
        kui_element_append_child(stage, element);
    }
    if (element) kui_element_release(element);
    if (stage) kui_element_release(stage);
    refresh();
}

static void on_clear(KuiEvent* event, void* user_data) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    (void)event;
    (void)user_data;
    if (stage) {
        kui_element_set_inner_html(stage, "", 0);
        kui_element_release(stage);
    }
    refresh();
}

/* Size: the stage's class becomes s-<value> (s-sm / s-md / s-lg); the page's CSS turns it into the instances' size. */
static void on_size(KuiEvent* event, void* user_data) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    char* value = control_value("size");
    (void)event;
    (void)user_data;
    if (stage && value) {
        KxText class_name;
        memset(&class_name, 0, sizeof class_name);
        text_append_str(&class_name, "s-");
        text_append_str(&class_name, value);
        if (!class_name.failed && class_name.data) kui_element_set_class_name(stage, class_name.data, 0);
        free(class_name.data);
    }
    free(value);
    if (stage) kui_element_release(stage);
    refresh();
}

/* A click in the stage takes the clicked element out (event delegation: the target may be the instance itself or the text
 * of an unregistered element, so the nearest <kui-hello> / .plain is the one hit). */
static void on_stage(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* item = NULL;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, KX_STAGE_ITEMS, 0, &item) == KUI_OK && item) {
        KuiElement* stage = kuex_by_id(g_doc, "stage");
        if (stage) {
            kui_element_remove_child(stage, item);
            kui_element_release(stage);
        }
        kui_element_release(item);
        refresh();
    }
    kui_element_release(target);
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
    g_doc = host->document;

    /* The extension was installed before the page loaded (the runner does it), so <kui-hello> is already a registered tag. */
    if (kuex_on(g_doc, "addDom", "click", on_add_dom, NULL)) return 1;
    if (kuex_on(g_doc, "addMarkup", "click", on_add_markup, NULL)) return 1;
    if (kuex_on(g_doc, "addClone", "click", on_add_clone, NULL)) return 1;
    if (kuex_on(g_doc, "addUnknown", "click", on_add_unknown, NULL)) return 1;
    if (kuex_on(g_doc, "clear", "click", on_clear, NULL)) return 1;
    if (kuex_on(g_doc, "size", "change", on_size, NULL)) return 1;
    if (kuex_on(g_doc, "stage", "click", on_stage, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    refresh();
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_extension_02_custom_tag",
    "KUI — Custom Tag",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/02_custom_tag/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
