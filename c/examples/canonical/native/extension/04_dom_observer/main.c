/* native/extension/04_dom_observer (C version). Same page (examples/native/extension/04_dom_observer/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): an extension element is
 * connected while it sits in the document tree and disconnected when it is taken out; moving it is take out + put back, a
 * whole subtree taken out gives every element one disconnected, and display: none takes nothing out. The runner installs
 * kui_ext_hello from the executable's directory after the window exists and before the page loads (the
 * KUI_C_EXAMPLE_EXTENSIONS flag), so <kui-hello> is already a registered tag.
 *   Probes   Box A holds #p1 (name P1, blue) and #p2 (P2, green), Box B holds #p3 (P3, orange); new probes are #p4, #p5 ...
 *            with name "P<number>" and colour teal / blue / green / orange / red / purple / slate by number % 7.
 *   Actions  nine buttons each do one DOM operation and write one line into #log: "<action> -> saw: <what the extension saw>".
 *            The host reads the extension's event ring (getEventCount / getEvent) before and after the change and counts the
 *            new events by kind, in the order attribute, disconnected, connected: "attribute x3 . connected x1" (U+00B7 as
 *            the dot; no event reads nothing). The log keeps 5 lines, newest last:
 *              Append to A         a new probe appendChild into A (id / name / color are set first, then it goes in)
 *              Remove from A       the last probe in A removeChild (an empty A reads "removeChild -> Box A is empty")
 *              Move A -> B         the first probe in A taken out and appended to B
 *              Replace in B        the first probe in B replaced by a new probe (replaceChild; an empty B reads
 *                                  "replaceChild -> Box B is empty")
 *              Clone into B        cloneNode(true) of the first probe in A (B's first when A is empty or detached), a new id,
 *                                  then appended to B ("cloneNode -> nothing to clone" without a source)
 *              Reset A (HTML)      A.innerHTML = markup of two new probes: the old probes are disconnected, the new ones are
 *                                  parsed and connected
 *              Rename first        setAttribute("name", "R<count>") on the first probe in A (B's first when A is empty or
 *                                  detached; "setAttribute -> no probe" without one)
 *              Hide A / Show A     A's class flips between box and box hidden (display: none takes nothing out); the
 *                                  button text follows
 *              Detach A / Attach A the whole Box A row (label + box) is removed from #boxes and kept, then inserted back
 *                                  before the Box B row; the button text follows
 *            While Box A is detached, an action that touches it (Append / Remove / Move / Reset / Hide) only writes
 *            "<action> -> Box A is detached" (the box is not in the document, so it cannot be looked up).
 *   Right    Connected / Disconnected = the extension's running totals (startup begins with resetStats); In the DOM =
 *            <kui-hello> probes in the document (not the hidden #handle the host calls the extension through); Live = the
 *            extension's own count (the 3rd result of getStats minus #handle), always equal; #events = the newest 8 entries
 *            of the event ring, newest first: "[seq] kind detail".
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TAG "kui-hello"
#define KX_SEP " \xC2\xB7 " /* " . " with U+00B7 */
#define KX_MAX_LOG 5
#define KX_SHOWN_EVENTS 8
#define KX_MAX_RESULTS 8
#define KX_MAX_VALUES 4
#define KX_ATTR_CAP 16
#define KX_NUM_CAP 48
#define KX_ID_CAP 32
#define KX_SUMMARY_CAP 256

static const char* const k_palette[7] = {"teal", "blue", "green", "orange", "red", "purple", "slate"};

/* What one extension call gave back, read in one go so the handles can be released at once. */
typedef struct {
    int ok;                         /* the call itself succeeded (status 0) */
    size_t count;                   /* results returned (at most KX_MAX_VALUES are kept) */
    long long ints[KX_MAX_VALUES];  /* each result as an integer */
    char* strings[KX_MAX_VALUES];   /* each result as a string, malloc'd (NULL when it is not one) */
} KxResult;

/* One entry of the extension's event ring: {seq, kind, detail}; ok = 0 when there is none at that position. */
typedef struct {
    int ok;
    long long seq;
    char* kind;
    char* detail;
} KxEvent;

/* What a change works on (only the fields that change needs are set). */
typedef struct {
    int number;          /* the new probe's number (Reset: the first of the two) */
    int second;          /* Reset: the second new probe's number */
    KuiElement* element; /* the probe the change works on (retained by the caller) */
    const char* text;    /* the new name / class name */
} KxArgs;

typedef void (*KxChange)(KxArgs* args);

/* A growing NUL-terminated string (the events text is built in one). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxText;

static KuiDocument* g_doc;
static char* g_log[KX_MAX_LOG]; /* the log lines, oldest first, owned here */
static size_t g_log_count;
static int g_next_id = 4;       /* the next probe's number (the page already has p1 .. p3) */
static int g_renames;
static int g_hidden;
static int g_detached;
static KuiElement* g_row_a;     /* the Box A row Detach A took out (label + box), kept until Attach A */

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

static void set_attr(KuiElement* element, const char* name, const char* value) {
    kui_element_set_attribute(element, name, 0, value, 0);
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

static void result_free(KxResult* result) {
    size_t i;
    for (i = 0; i < KX_MAX_VALUES; ++i) free(result->strings[i]);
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

/* Calls an extension method on the hidden #handle and reads everything it returned. */
static void invoke_handle(const char* method, const KuiCExtensionValue* args, size_t arg_count, KxResult* out) {
    KuiElement* handle = kuex_by_id(g_doc, "handle");
    KuiExtensionResult* result = NULL;
    int status = -1;
    size_t count = 0;
    size_t kept;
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
        out->count = count;
        kept = count < KX_MAX_VALUES ? count : KX_MAX_VALUES;
        for (i = 0; i < kept; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) == KUI_OK) out->ints[i] = (long long)value.int_value;
            out->strings[i] = result_string(result, i);
        }
    }
    kui_extension_result_release(result);
}

/* The index-th result as an integer; a failed call or a missing result gives 0. */
static long long int_at(const KxResult* result, size_t index) {
    return result->ok && index < result->count && index < KX_MAX_VALUES ? result->ints[index] : 0;
}

static long long event_total(void) {
    KxResult result;
    long long count;
    invoke_handle("getEventCount", NULL, 0, &result);
    count = int_at(&result, 0);
    result_free(&result);
    return count;
}

static void event_free(KxEvent* event) {
    free(event->kind);
    free(event->detail);
    memset(event, 0, sizeof *event);
}

/* The index-th newest entry of the event ring (0 = newest); anything but exactly three results counts as none. */
static int event_at(long long index, KxEvent* out) {
    KuiCExtensionValue arg;
    KxResult result;
    memset(out, 0, sizeof *out);
    memset(&arg, 0, sizeof arg);
    arg.type = KUI_C_EXT_INT;
    arg.int_value = index;
    invoke_handle("getEvent", &arg, 1, &result);
    if (result.ok && result.count == 3) {
        out->ok = 1;
        out->seq = result.ints[0];
        out->kind = result.strings[1];
        out->detail = result.strings[2];
        result.strings[1] = NULL;
        result.strings[2] = NULL;
    }
    result_free(&result);
    return out->ok;
}

/* Appends "<kind> x<count>" (with the dot in front of every item but the first); a zero count adds nothing. */
static void add_count(char* text, size_t capacity, const char* kind, long long count) {
    const size_t used = strlen(text);
    if (count > 0) snprintf(text + used, capacity - used, "%s%s x%lld", used ? KX_SEP : "", kind, count);
}

/* The newest `new_events` entries counted by kind: "attribute x3 . disconnected x1 . connected x1" (only the non-zero
 * ones, in that order), or "nothing". Malloc'd. */
static char* summarize(long long new_events) {
    long long attribute = 0;
    long long disconnected = 0;
    long long connected = 0;
    long long i;
    char text[KX_SUMMARY_CAP];
    for (i = 0; i < new_events; ++i) {
        KxEvent event;
        if (!event_at(i, &event)) break;
        if (event.kind && strcmp(event.kind, "attribute") == 0) ++attribute;
        else if (event.kind && strcmp(event.kind, "disconnected") == 0) ++disconnected;
        else if (event.kind && strcmp(event.kind, "connected") == 0) ++connected;
        event_free(&event);
    }
    text[0] = '\0';
    add_count(text, sizeof text, "attribute", attribute);
    add_count(text, sizeof text, "disconnected", disconnected);
    add_count(text, sizeof text, "connected", connected);
    return format_alloc("%s", text[0] ? text : "nothing");
}

/* The right-hand panel: the extension's totals, the probes in the document and the newest 8 ring entries. */
static void refresh(void) {
    KxResult stats;
    KxText events;
    char number[KX_NUM_CAP];
    size_t in_dom = 0;
    int i;

    invoke_handle("getStats", NULL, 0, &stats); /* connected, disconnected, live, attrChanges, paints, ticks */
    snprintf(number, sizeof number, "%lld", int_at(&stats, 0));
    kuex_set_text(g_doc, "connected", number);
    snprintf(number, sizeof number, "%lld", int_at(&stats, 1));
    kuex_set_text(g_doc, "disconnected", number);
    if (kui_document_query_selector_all(g_doc, KX_TAG ":not(#handle)", 0, NULL, 0, &in_dom) != KUI_OK) in_dom = 0;
    snprintf(number, sizeof number, "%zu", in_dom);
    kuex_set_text(g_doc, "inDom", number);
    snprintf(number, sizeof number, "%lld", int_at(&stats, 2) - 1); /* minus the hidden #handle */
    kuex_set_text(g_doc, "live", number);
    result_free(&stats);

    memset(&events, 0, sizeof events);
    for (i = 0; i < KX_SHOWN_EVENTS; ++i) {
        KxEvent event;
        char* line;
        if (!event_at(i, &event)) break;
        line = format_alloc("[%lld] %s %s", event.seq, or_empty(event.kind), or_empty(event.detail));
        if (line) {
            if (events.length) text_append_str(&events, "\n");
            text_append_str(&events, line);
        }
        free(line);
        event_free(&event);
    }
    if (!events.failed) kuex_set_text(g_doc, "events", events.data ? events.data : "");
    free(events.data);
}

/* The log is the last KX_MAX_LOG lines joined by "\n", written as one text; the right-hand panel is redrawn. Takes
 * ownership of `line`. */
static void log_line(char* line) {
    size_t total = 1;
    size_t i;
    char* text;
    char* at;
    if (!line) return;
    if (g_log_count == KX_MAX_LOG) {
        free(g_log[0]);
        memmove(&g_log[0], &g_log[1], (KX_MAX_LOG - 1) * sizeof g_log[0]);
        --g_log_count;
    }
    g_log[g_log_count++] = line;
    for (i = 0; i < g_log_count; ++i) total += strlen(g_log[i]) + 1;
    text = (char*)malloc(total);
    if (text) {
        at = text;
        for (i = 0; i < g_log_count; ++i) {
            const size_t length = strlen(g_log[i]);
            if (i) *at++ = '\n';
            memcpy(at, g_log[i], length);
            at += length;
        }
        *at = '\0';
        kuex_set_text(g_doc, "log", text);
        free(text);
    }
    refresh();
}

static void log_text(const char* text) {
    log_line(format_alloc("%s", text));
}

/* While Box A is detached an action that touches it only writes one line saying so. */
static int box_a_detached(const char* what) {
    if (!g_detached) return 0;
    log_line(format_alloc("%s -> Box A is detached", what));
    return 1;
}

/* Does one thing, and writes down what the extension saw of it. */
static void perform(const char* label, KxChange change, KxArgs* args) {
    const long long before = event_total();
    char* summary;
    char* line;
    change(args);
    summary = summarize(event_total() - before);
    line = format_alloc("%s -> saw: %s", label, or_empty(summary));
    free(summary);
    log_line(line);
}

/* A new <kui-hello> with id p<number>, name P<number> and the palette colour of number % 7, not yet in the tree. */
static KuiElement* make_probe(int number) {
    KuiElement* probe = NULL;
    char text[KX_ID_CAP];
    if (kui_document_create_element(g_doc, KX_TAG, 0, &probe) != KUI_OK || !probe) return NULL;
    snprintf(text, sizeof text, "p%d", number);
    set_attr(probe, "id", text);
    snprintf(text, sizeof text, "P%d", number);
    set_attr(probe, "name", text);
    set_attr(probe, "color", k_palette[number % 7]);
    return probe;
}

/* The markup of one probe, as Reset A writes it. */
static char* probe_markup(int number) {
    return format_alloc("<kui-hello id=\"p%d\" name=\"P%d\" color=\"%s\"></kui-hello>", number, number,
                        k_palette[number % 7]);
}

/* The first (or last) <kui-hello> in a box, retained (release it), or NULL when the box is empty or not in the document
 * (Box A is not while it is detached). */
static KuiElement* pick_probe(const char* box_id, int last) {
    KuiElement* box = kuex_by_id(g_doc, box_id);
    KuiElement** items;
    KuiElement* picked = NULL;
    size_t count = 0;
    size_t keep;
    size_t i;
    if (!box) return NULL;
    items = query_all(box, KX_TAG, &count);
    kui_element_release(box);
    if (count > 0) {
        keep = last ? count - 1 : 0;
        picked = items[keep];
        for (i = 0; i < count; ++i) {
            if (i != keep) kui_element_release(items[i]);
        }
    }
    free(items);
    return picked;
}

/* The first probe in A; B's first when A is empty or detached. Retained, or NULL. */
static KuiElement* first_probe(void) {
    KuiElement* probe = pick_probe("boxA", 0);
    return probe ? probe : pick_probe("boxB", 0);
}

static void change_append(KxArgs* args) {
    KuiElement* box = kuex_by_id(g_doc, "boxA");
    KuiElement* probe = make_probe(args->number);
    if (box && probe) kui_element_append_child(box, probe);
    if (probe) kui_element_release(probe);
    if (box) kui_element_release(box);
}

static void change_remove_last(KxArgs* args) {
    KuiElement* box = kuex_by_id(g_doc, "boxA");
    if (!box) return;
    kui_element_remove_child(box, args->element);
    kui_element_release(box);
}

static void change_move(KxArgs* args) {
    KuiElement* from = kuex_by_id(g_doc, "boxA");
    KuiElement* to = kuex_by_id(g_doc, "boxB");
    if (from && to) {
        kui_element_remove_child(from, args->element); /* the handle keeps the probe alive while it is out */
        kui_element_append_child(to, args->element);
    }
    if (from) kui_element_release(from);
    if (to) kui_element_release(to);
}

static void change_replace(KxArgs* args) {
    KuiElement* box = kuex_by_id(g_doc, "boxB");
    KuiElement* probe = make_probe(args->number);
    if (box && probe) kui_element_replace_child(box, probe, args->element);
    if (probe) kui_element_release(probe);
    if (box) kui_element_release(box);
}

static void change_clone(KxArgs* args) {
    KuiElement* box = kuex_by_id(g_doc, "boxB");
    KuiElement* copy = NULL;
    if (kui_element_clone(args->element, 1, &copy) == KUI_OK && copy) {
        char id[KX_ID_CAP];
        snprintf(id, sizeof id, "p%d", args->number);
        set_attr(copy, "id", id); /* the copy's id equals the original's: swap it before it goes in */
        if (box) kui_element_append_child(box, copy);
    }
    if (copy) kui_element_release(copy);
    if (box) kui_element_release(box);
}

static void change_reset(KxArgs* args) {
    KuiElement* box = kuex_by_id(g_doc, "boxA");
    char* first = probe_markup(args->number);
    char* second = probe_markup(args->second);
    char* html = first && second ? format_alloc("%s%s", first, second) : NULL;
    if (box && html) kui_element_set_inner_html(box, html, 0);
    free(html);
    free(first);
    free(second);
    if (box) kui_element_release(box);
}

static void change_rename(KxArgs* args) {
    set_attr(args->element, "name", args->text);
}

static void change_hide(KxArgs* args) {
    KuiElement* box = kuex_by_id(g_doc, "boxA");
    if (!box) return;
    kui_element_set_class_name(box, args->text, 0);
    kui_element_release(box);
}

/* removeChild(rowA) from #boxes; the handle is kept so the row (and the probes in it) can go back later. */
static void change_detach(KxArgs* args) {
    KuiElement* boxes = kuex_by_id(g_doc, "boxes");
    KuiElement* row = kuex_by_id(g_doc, "rowA");
    (void)args;
    if (boxes && row && kui_element_remove_child(boxes, row) == KUI_OK) {
        g_row_a = row;
        row = NULL;
    }
    if (row) kui_element_release(row);
    if (boxes) kui_element_release(boxes);
}

/* insertBefore(rowA, rowB) into #boxes, then the kept handle is let go. */
static void change_attach(KxArgs* args) {
    KuiElement* boxes = kuex_by_id(g_doc, "boxes");
    KuiElement* row_b = kuex_by_id(g_doc, "rowB");
    (void)args;
    if (boxes && g_row_a) kui_element_insert_before(boxes, g_row_a, row_b);
    if (g_row_a) {
        kui_element_release(g_row_a);
        g_row_a = NULL;
    }
    if (row_b) kui_element_release(row_b);
    if (boxes) kui_element_release(boxes);
}

static void on_append(KuiEvent* event, void* user_data) {
    KxArgs args;
    char label[KX_NUM_CAP];
    (void)event;
    (void)user_data;
    if (box_a_detached("appendChild")) return;
    memset(&args, 0, sizeof args);
    args.number = g_next_id++;
    snprintf(label, sizeof label, "appendChild(#p%d)", args.number);
    perform(label, change_append, &args);
}

static void on_remove_last(KuiEvent* event, void* user_data) {
    KxArgs args;
    KuiElement* last;
    char* id;
    char* label;
    (void)event;
    (void)user_data;
    if (box_a_detached("removeChild")) return;
    last = pick_probe("boxA", 1);
    if (!last) {
        log_text("removeChild -> Box A is empty");
        return;
    }
    id = read_attribute(last, "id");
    label = format_alloc("removeChild(#%s)", or_empty(id));
    memset(&args, 0, sizeof args);
    args.element = last;
    if (label) perform(label, change_remove_last, &args);
    free(label);
    free(id);
    kui_element_release(last);
}

static void on_move(KuiEvent* event, void* user_data) {
    KxArgs args;
    KuiElement* first;
    char* id;
    char* label;
    (void)event;
    (void)user_data;
    if (box_a_detached("move")) return;
    first = pick_probe("boxA", 0);
    if (!first) {
        log_text("move -> Box A is empty");
        return;
    }
    id = read_attribute(first, "id");
    label = format_alloc("move #%s A -> B", or_empty(id));
    memset(&args, 0, sizeof args);
    args.element = first;
    if (label) perform(label, change_move, &args);
    free(label);
    free(id);
    kui_element_release(first);
}

static void on_replace(KuiEvent* event, void* user_data) {
    KxArgs args;
    KuiElement* old;
    char* id;
    char* label;
    (void)event;
    (void)user_data;
    old = pick_probe("boxB", 0);
    if (!old) {
        log_text("replaceChild -> Box B is empty");
        return;
    }
    memset(&args, 0, sizeof args);
    args.number = g_next_id++;
    args.element = old;
    id = read_attribute(old, "id");
    label = format_alloc("replaceChild(#%s -> #p%d)", or_empty(id), args.number);
    if (label) perform(label, change_replace, &args);
    free(label);
    free(id);
    kui_element_release(old);
}

static void on_clone(KuiEvent* event, void* user_data) {
    KxArgs args;
    KuiElement* source;
    char* id;
    char* label;
    (void)event;
    (void)user_data;
    source = first_probe();
    if (!source) {
        log_text("cloneNode -> nothing to clone");
        return;
    }
    memset(&args, 0, sizeof args);
    args.number = g_next_id++;
    args.element = source;
    id = read_attribute(source, "id");
    label = format_alloc("cloneNode(#%s) into B", or_empty(id));
    if (label) perform(label, change_clone, &args);
    free(label);
    free(id);
    kui_element_release(source);
}

static void on_reset(KuiEvent* event, void* user_data) {
    KxArgs args;
    char* label;
    (void)event;
    (void)user_data;
    if (box_a_detached("innerHTML")) return;
    memset(&args, 0, sizeof args);
    args.number = g_next_id++;
    args.second = g_next_id++;
    label = format_alloc("A.innerHTML = #p%d, #p%d", args.number, args.second);
    if (label) perform(label, change_reset, &args);
    free(label);
}

static void on_rename(KuiEvent* event, void* user_data) {
    KxArgs args;
    KuiElement* probe;
    char name[KX_NUM_CAP];
    char* id;
    char* label;
    (void)event;
    (void)user_data;
    probe = first_probe();
    if (!probe) {
        log_text("setAttribute -> no probe");
        return;
    }
    snprintf(name, sizeof name, "R%d", ++g_renames);
    id = read_attribute(probe, "id");
    label = format_alloc("setAttribute(\"name\", \"%s\") on #%s", name, or_empty(id));
    memset(&args, 0, sizeof args);
    args.element = probe;
    args.text = name;
    if (label) perform(label, change_rename, &args);
    free(label);
    free(id);
    kui_element_release(probe);
}

static void on_hide(KuiEvent* event, void* user_data) {
    KxArgs args;
    char* label;
    (void)event;
    (void)user_data;
    if (box_a_detached("display")) return;
    g_hidden = !g_hidden;
    memset(&args, 0, sizeof args);
    args.text = g_hidden ? "box hidden" : "box";
    label = format_alloc("Box A display: %s", g_hidden ? "none" : "block");
    if (label) perform(label, change_hide, &args);
    free(label);
    kuex_set_text(g_doc, "hide", g_hidden ? "Show A" : "Hide A");
}

static void on_detach(KuiEvent* event, void* user_data) {
    KxArgs args;
    (void)event;
    (void)user_data;
    memset(&args, 0, sizeof args);
    if (!g_detached) perform("removeChild(Box A)", change_detach, &args);
    else perform("insertBefore(Box A)", change_attach, &args);
    g_detached = !g_detached;
    kuex_set_text(g_doc, "detach", g_detached ? "Attach A" : "Detach A");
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
    KxResult reset;
    g_doc = host->document;

    /* The extension was installed before the page loaded (the runner does it); the connect / attribute events of page
     * parsing do not count. */
    invoke_handle("resetStats", NULL, 0, &reset);
    result_free(&reset);
    refresh();

    if (kuex_on(g_doc, "append", "click", on_append, NULL)) return 1;
    if (kuex_on(g_doc, "removeLast", "click", on_remove_last, NULL)) return 1;
    if (kuex_on(g_doc, "move", "click", on_move, NULL)) return 1;
    if (kuex_on(g_doc, "replace", "click", on_replace, NULL)) return 1;
    if (kuex_on(g_doc, "clone", "click", on_clone, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "rename", "click", on_rename, NULL)) return 1;
    if (kuex_on(g_doc, "hide", "click", on_hide, NULL)) return 1;
    if (kuex_on(g_doc, "detach", "click", on_detach, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_extension_04_dom_observer",
    "KUI — DOM Lifecycle",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/04_dom_observer/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
