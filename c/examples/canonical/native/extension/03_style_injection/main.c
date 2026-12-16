/* native/extension/03_style_injection (C version). Same page (examples/native/extension/03_style_injection/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): which changes reach the extension and
 * what makes it repaint. The runner installs kui_ext_hello from the executable's directory after the window exists and before the
 * page loads (the KUI_C_EXAMPLE_EXTENSIONS flag), so #target is already a <kui-hello name=KUI color=teal> (CSS 240 x 64).
 *   Target   the extension counts two things for the element: attribute changes (attributeChanged, any attribute) and the times
 *            its onPaint drew it. The host reads them with getElementStats (1st result paints, 3rd result attrChanges) every 250 ms
 *            and after every operation into #paints / #attrEvents; #lastEvent is the newest entry of the extension's event ring
 *            (getEvent(0)): "[seq] kind detail", or "No attribute event yet." while there is none. Startup begins with resetStats,
 *            which clears the connect / attribute events of page parsing.
 *   Actions  each button does one thing and writes one line into #log: "<action> -> told: yes - <newest event the extension got>"
 *            or "<action> -> told: no" (the host reads getEventCount before and after the change to see whether the extension was
 *            told; more than one event reads "told: yes (N events) - <newest event>"). The log keeps 6 lines, newest last:
 *              Set name            setAttribute("name", the live value of #name)
 *              Set color           setAttribute("color", the live value of #color)
 *              Remove color        removeAttribute("color") (the extension falls back to its default teal)
 *              Set data-note       setAttribute("data-note", counter) (nothing the picture shows: the extension is told anyway)
 *              Width (CSSOM)       style.setProperty("width", "<160|240>px") (the width flips between 240 and 160; a CSSOM write
 *                                  only syncs the style attribute and does not call the extension's attributeChanged)
 *              Width (style attr)  setAttribute("style", "width: <160|240>px") (the same width state; the whole style attribute is
 *                                  an attribute change, so the extension is told)
 *              Toggle class dim    setClassName("dim") / setClassName("") (the class attribute is an attribute change; .dim drops
 *                                  the opacity to 0.45)
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 250
#define KX_MAX_LOG 6
#define KX_MAX_RESULTS 8
#define KX_MAX_VALUES 4
#define KX_ATTR_CAP 16
#define KX_NUM_CAP 48

/* What one extension call gave back, read in one go so the handles can be released at once. */
typedef struct {
    int ok;                         /* the call itself succeeded (status 0) */
    size_t count;                   /* results returned (at most KX_MAX_VALUES are kept) */
    long long ints[KX_MAX_VALUES];  /* each result as an integer */
    char* strings[KX_MAX_VALUES];   /* each result as a string, malloc'd (NULL when it is not one) */
} KxResult;

/* The newest entry of the extension's event ring: {seq, kind, detail}; ok = 0 while there is none. */
typedef struct {
    int ok;
    long long seq;
    char* kind;
    char* detail;
} KxEvent;

typedef void (*KxChange)(KuiElement* target, const char* arg);

static KuiDocument* g_doc;
static char* g_log[KX_MAX_LOG]; /* the log lines, oldest first, owned here */
static size_t g_log_count;
static int g_note;          /* the data-note counter */
static int g_width_px = 240; /* #target's CSS width now (both width buttons share it) */
static int g_dim;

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

/* Calls an extension method on #target and reads everything it returned. */
static void invoke_target(const char* method, const KuiCExtensionValue* args, size_t arg_count, KxResult* out) {
    KuiElement* target = kuex_by_id(g_doc, "target");
    KuiExtensionResult* result = NULL;
    int status = -1;
    size_t count = 0;
    size_t kept;
    size_t i;
    memset(out, 0, sizeof *out);
    if (!target) return;
    if (kui_document_extension_invoke(g_doc, target, method, 0, args, arg_count, KX_MAX_RESULTS, &result) != KUI_OK ||
        !result) {
        kui_element_release(target);
        return;
    }
    kui_element_release(target);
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

static long long event_count(void) {
    KxResult result;
    long long count;
    invoke_target("getEventCount", NULL, 0, &result);
    count = int_at(&result, 0);
    result_free(&result);
    return count;
}

static void event_free(KxEvent* event) {
    free(event->kind);
    free(event->detail);
    memset(event, 0, sizeof *event);
}

/* The extension's newest event (getEvent(0)); anything but exactly three results counts as no event. */
static void last_event(KxEvent* out) {
    KuiCExtensionValue index;
    KxResult result;
    memset(out, 0, sizeof *out);
    memset(&index, 0, sizeof index);
    index.type = KUI_C_EXT_INT;
    index.int_value = 0;
    invoke_target("getEvent", &index, 1, &result);
    if (result.ok && result.count == 3) {
        out->ok = 1;
        out->seq = result.ints[0];
        out->kind = result.strings[1];
        out->detail = result.strings[2];
        result.strings[1] = NULL;
        result.strings[2] = NULL;
    }
    result_free(&result);
}

static void refresh_counters(void) {
    KxResult stats;
    KxEvent last;
    char number[KX_NUM_CAP];
    char* text;
    invoke_target("getElementStats", NULL, 0, &stats); /* paints, ticks, attrChanges, frame */
    snprintf(number, sizeof number, "%lld", int_at(&stats, 0));
    kuex_set_text(g_doc, "paints", number);
    snprintf(number, sizeof number, "%lld", int_at(&stats, 2));
    kuex_set_text(g_doc, "attrEvents", number);
    result_free(&stats);
    last_event(&last);
    if (last.ok) {
        text = format_alloc("[%lld] %s %s", last.seq, or_empty(last.kind), or_empty(last.detail));
        if (text) kuex_set_text(g_doc, "lastEvent", text);
        free(text);
    } else {
        kuex_set_text(g_doc, "lastEvent", "No attribute event yet.");
    }
    event_free(&last);
}

/* The log is the last KX_MAX_LOG lines joined by "\n", written as one text. Takes ownership of `line`. */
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
    if (!text) return;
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

/* Does one thing to #target, and writes down whether the extension was told. */
static void perform(const char* label, KxChange change, const char* arg) {
    const long long before = event_count();
    KuiElement* target = kuex_by_id(g_doc, "target");
    long long events;
    char* line;
    if (target) {
        change(target, arg);
        kui_element_release(target);
    }
    events = event_count() - before;
    if (events > 0) {
        KxEvent last;
        last_event(&last);
        if (events > 1) {
            line = format_alloc("%s -> told: yes (%lld events) - %s", label, events, or_empty(last.detail));
        } else {
            line = format_alloc("%s -> told: yes - %s", label, or_empty(last.detail));
        }
        event_free(&last);
    } else {
        line = format_alloc("%s -> told: no", label);
    }
    log_line(line);
    refresh_counters();
}

static void change_set_name(KuiElement* target, const char* arg) {
    kui_element_set_attribute(target, "name", 0, arg, 0);
}

static void change_set_color(KuiElement* target, const char* arg) {
    kui_element_set_attribute(target, "color", 0, arg, 0);
}

static void change_remove_color(KuiElement* target, const char* arg) {
    (void)arg;
    kui_element_remove_attribute(target, "color", 0);
}

static void change_set_note(KuiElement* target, const char* arg) {
    kui_element_set_attribute(target, "data-note", 0, arg, 0);
}

/* The CSSOM write: only the style attribute is synced, the extension is not called. */
static void change_css_width(KuiElement* target, const char* arg) {
    kui_element_set_style_property(target, "width", 0, arg, 0, 0);
}

static void change_attr_style(KuiElement* target, const char* arg) {
    kui_element_set_attribute(target, "style", 0, arg, 0);
}

static void change_class(KuiElement* target, const char* arg) {
    kui_element_set_class_name(target, arg, 0);
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh_counters();
}

static void on_set_name(KuiEvent* event, void* user_data) {
    char* name = control_value("name");
    char* label;
    (void)event;
    (void)user_data;
    if (!name) return;
    label = format_alloc("setAttribute(\"name\", \"%s\")", name);
    if (label) perform(label, change_set_name, name);
    free(label);
    free(name);
}

static void on_set_color(KuiEvent* event, void* user_data) {
    char* color = control_value("color");
    char* label;
    (void)event;
    (void)user_data;
    if (!color) return;
    label = format_alloc("setAttribute(\"color\", \"%s\")", color);
    if (label) perform(label, change_set_color, color);
    free(label);
    free(color);
}

static void on_remove_color(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    perform("removeAttribute(\"color\")", change_remove_color, NULL);
}

static void on_set_note(KuiEvent* event, void* user_data) {
    char value[KX_NUM_CAP];
    char* label;
    (void)event;
    (void)user_data;
    snprintf(value, sizeof value, "%d", ++g_note);
    label = format_alloc("setAttribute(\"data-note\", \"%s\")", value);
    if (label) perform(label, change_set_note, value);
    free(label);
}

static void on_css_width(KuiEvent* event, void* user_data) {
    char value[KX_NUM_CAP];
    char* label;
    (void)event;
    (void)user_data;
    g_width_px = g_width_px == 240 ? 160 : 240;
    snprintf(value, sizeof value, "%dpx", g_width_px);
    label = format_alloc("style.setProperty(\"width\", \"%s\")", value);
    if (label) perform(label, change_css_width, value);
    free(label);
}

static void on_attr_style(KuiEvent* event, void* user_data) {
    char value[KX_NUM_CAP];
    char* label;
    (void)event;
    (void)user_data;
    g_width_px = g_width_px == 240 ? 160 : 240;
    snprintf(value, sizeof value, "width: %dpx", g_width_px);
    label = format_alloc("setAttribute(\"style\", \"%s\")", value);
    if (label) perform(label, change_attr_style, value);
    free(label);
}

static void on_toggle_class(KuiEvent* event, void* user_data) {
    const char* value;
    char* label;
    (void)event;
    (void)user_data;
    g_dim = !g_dim;
    value = g_dim ? "dim" : "";
    label = format_alloc("setClassName(\"%s\")", value);
    if (label) perform(label, change_class, value);
    free(label);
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

    /* The extension was installed before the page loaded (the runner does it); clear what page parsing already made it count. */
    invoke_target("resetStats", NULL, 0, &reset);
    result_free(&reset);
    refresh_counters();

    if (kuex_on(g_doc, "setName", "click", on_set_name, NULL)) return 1;
    if (kuex_on(g_doc, "setColor", "click", on_set_color, NULL)) return 1;
    if (kuex_on(g_doc, "removeColor", "click", on_remove_color, NULL)) return 1;
    if (kuex_on(g_doc, "setNote", "click", on_set_note, NULL)) return 1;
    if (kuex_on(g_doc, "cssWidth", "click", on_css_width, NULL)) return 1;
    if (kuex_on(g_doc, "attrStyle", "click", on_attr_style, NULL)) return 1;
    if (kuex_on(g_doc, "toggleClass", "click", on_toggle_class, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_extension_03_style_injection",
    "KUI — Style & Attribute Invalidation",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/03_style_injection/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
