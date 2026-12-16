/* native/extension/01_hello_extension (C version). Same page (examples/native/extension/01_hello_extension/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): load an extension and use it. The
 * runner installs kui_ext_hello from the executable's directory after the window exists and before the page loads (the
 * KUI_C_EXAMPLE_EXTENSIONS flag), so the parser already knows <kui-hello> and the banner is what the extension's paint callback draws.
 *   Status   loaded: the green tag "Loaded", the plugin name and version (the first three results of getVersion and its name),
 *            the tag name (the last result of getVersion) and how many extensions are loaded; not loaded (kui_ext_hello is not
 *            beside the executable): the red tag "Not loaded", an explanation, and both buttons disabled.
 *   Greet    reads the live value of #name (what the user typed, not the value attribute): empty writes "Type a name first.";
 *            otherwise calls the extension's greet(name), writes the result into #greeting ("invoke(greet) failed: <error>" on
 *            failure) and sets the banner's name attribute to that name (an attribute change makes the extension repaint).
 *   Counters every 250 ms: Frames = the extension's own tick count (its getFrameCount method), Ticks / Paints = the callbacks the
 *            host measured for it (the perf stats). The extension only asks for ticks during its first 300 frames, after that
 *            the counters stop growing.
 *   Reset    host-side reset of the perf stats plus the extension-side resetStats(): both count from 0 again.
 *   Calls    the log below keeps the last 8 extension calls, newest last: getVersion() -> version, plugin, tag (at load time),
 *            greet("name") -> "result", resetStats() -> ok.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TAG "kui-hello"
#define KX_TICK_MS 250
#define KX_MAX_CALLS 8
#define KX_MAX_VALUES 5
#define KX_ATTR_CAP 16
#define KX_NUM_CAP 48

/* What one extension call gave back, read in one go so the handles can be released at once. */
typedef struct {
    int ok;                         /* the call itself succeeded (status 0) */
    size_t count;                   /* results returned (at most KX_MAX_VALUES are kept) */
    long long ints[KX_MAX_VALUES];  /* each result as an integer */
    char* strings[KX_MAX_VALUES];   /* each result as a string, malloc'd (NULL when it is not one) */
    char* error;                    /* the error text of a failed call, malloc'd (NULL when there is none) */
} KxResult;

static KuiDocument* g_doc;
static char* g_calls[KX_MAX_CALLS]; /* the log lines, oldest first, owned here */
static size_t g_call_count;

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

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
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

/* The log is the last KX_MAX_CALLS lines joined by "\n", written as one text. Takes ownership of `line`. */
static void log_call(char* line) {
    size_t total = 1;
    size_t i;
    char* text;
    char* at;
    if (!line) return;
    if (g_call_count == KX_MAX_CALLS) {
        free(g_calls[0]);
        memmove(&g_calls[0], &g_calls[1], (KX_MAX_CALLS - 1) * sizeof g_calls[0]);
        --g_call_count;
    }
    g_calls[g_call_count++] = line;
    for (i = 0; i < g_call_count; ++i) total += strlen(g_calls[i]) + 1;
    text = (char*)malloc(total);
    if (!text) return;
    at = text;
    for (i = 0; i < g_call_count; ++i) {
        const size_t length = strlen(g_calls[i]);
        if (i) *at++ = '\n';
        memcpy(at, g_calls[i], length);
        at += length;
    }
    *at = '\0';
    kuex_set_text(g_doc, "calls", text);
    free(text);
}

static void result_free(KxResult* result) {
    size_t i;
    for (i = 0; i < KX_MAX_VALUES; ++i) free(result->strings[i]);
    free(result->error);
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

/* The error text of a failed call, malloc'd; NULL when there is none. */
static char* result_error(KuiExtensionResult* result) {
    size_t length = 0;
    char* text;
    if (kui_extension_result_get_error(result, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_extension_result_get_error(result, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* Calls an extension method on `element` and reads everything it returned. */
static void invoke_ext(KuiElement* element, const char* method, const KuiCExtensionValue* args, size_t arg_count,
                       size_t max_results, KxResult* out) {
    KuiExtensionResult* result = NULL;
    int status = -1;
    size_t count = 0;
    size_t i;
    memset(out, 0, sizeof *out);
    if (kui_document_extension_invoke(g_doc, element, method, 0, args, arg_count, max_results, &result) != KUI_OK || !result) {
        return;
    }
    if (kui_extension_result_get_status(result, &status) != KUI_OK) status = -1;
    if (status != 0) {
        out->error = result_error(result);
    } else {
        out->ok = 1;
        kui_extension_result_get_count(result, &count);
        out->count = count < KX_MAX_VALUES ? count : KX_MAX_VALUES;
        for (i = 0; i < out->count; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) == KUI_OK) out->ints[i] = (long long)value.int_value;
            out->strings[i] = result_string(result, i);
        }
    }
    kui_extension_result_release(result);
}

/* The index-th result as an integer / string; a failed call or a missing result gives -1 / "". */
static long long int_result(const KxResult* result, size_t index) {
    return result->ok && index < result->count ? result->ints[index] : -1;
}

static const char* string_result(const KxResult* result, size_t index) {
    return result->ok && index < result->count ? or_empty(result->strings[index]) : "";
}

/* Frames from the extension (getFrameCount, -1 when the call fails), Ticks / Paints measured by the host. */
static void refresh_counters(void) {
    KuiElement* hello = kuex_by_id(g_doc, "hello");
    KxResult frames;
    KuiCExtensionPerfStats perf;
    char text[KX_NUM_CAP];
    if (!hello) return;
    invoke_ext(hello, "getFrameCount", NULL, 0, 1, &frames);
    kui_element_release(hello);
    memset(&perf, 0, sizeof perf);
    kui_document_extension_get_perf_stats(g_doc, KX_TAG, 0, &perf);
    snprintf(text, sizeof text, "%lld", int_result(&frames, 0));
    kuex_set_text(g_doc, "frames", text);
    snprintf(text, sizeof text, "%llu", (unsigned long long)perf.tick_count);
    kuex_set_text(g_doc, "ticks", text);
    snprintf(text, sizeof text, "%llu", (unsigned long long)perf.paint_count);
    kuex_set_text(g_doc, "paints", text);
    result_free(&frames);
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh_counters();
}

/* Greet: the live value of #name through greet(name), the answer into #greeting, the banner's name attribute to the name. */
static void on_greet(KuiEvent* event, void* user_data) {
    KuiElement* banner = kuex_by_id(g_doc, "hello");
    char* name = control_value("name"); /* the live value: what the user typed */
    KuiCExtensionValue argument;
    KxResult result;
    int ok;
    char* greeting;
    char* outcome;
    (void)event;
    (void)user_data;
    if (!banner || !name) {
        if (banner) kui_element_release(banner);
        free(name);
        return;
    }
    if (name[0] == '\0') {
        kuex_set_text(g_doc, "greeting", "Type a name first.");
        kui_element_release(banner);
        free(name);
        return;
    }
    memset(&argument, 0, sizeof argument);
    argument.type = KUI_C_EXT_STRING;
    argument.string_value = name;
    argument.string_len = strlen(name);
    invoke_ext(banner, "greet", &argument, 1, 1, &result);
    ok = result.ok && result.count > 0;
    if (ok) {
        greeting = format_alloc("%s", string_result(&result, 0));
        outcome = format_alloc("\"%s\"", string_result(&result, 0));
    } else {
        greeting = format_alloc("invoke(greet) failed: %s", or_empty(result.error));
        outcome = format_alloc("failed: %s", or_empty(result.error));
    }
    if (greeting) kuex_set_text(g_doc, "greeting", greeting);
    free(greeting);
    if (outcome) log_call(format_alloc("greet(\"%s\") -> %s", name, outcome));
    free(outcome);
    kui_element_set_attribute(banner, "name", 0, name, 0); /* attribute change: the extension repaints */
    kui_element_release(banner);
    refresh_counters();
    result_free(&result);
    free(name);
}

/* Reset: the host-side callback counters, the extension-side counters, one log line. */
static void on_reset(KuiEvent* event, void* user_data) {
    KuiElement* hello;
    (void)event;
    (void)user_data;
    kui_document_extension_reset_perf_stats(g_doc); /* the host's callback counts */
    hello = kuex_by_id(g_doc, "hello");
    if (hello) {
        KxResult result;
        invoke_ext(hello, "resetStats", NULL, 0, 0, &result); /* the extension's counts (frames, lifecycle, event ring) */
        result_free(&result);
        kui_element_release(hello);
    }
    log_call(format_alloc("resetStats() -> ok"));
    refresh_counters();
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

/* Loaded: the status, the plugin facts from getVersion, the first log line, the counters, the two buttons and the timer. */
static int show_loaded(KuiElement* hello) {
    KxResult version;
    char* version_text;
    char* plugin;
    char* element_text;
    size_t count = 0;
    int watching = 0;
    kuex_set_class(g_doc, "status", "kx-tag kx-tag-success");
    kuex_set_text(g_doc, "status", "Loaded");
    invoke_ext(hello, "getVersion", NULL, 0, 5, &version);
    version_text = format_alloc("%lld.%lld.%lld", int_result(&version, 0), int_result(&version, 1), int_result(&version, 2));
    plugin = format_alloc("%s %s", string_result(&version, 3), or_empty(version_text));
    if (plugin) kuex_set_text(g_doc, "plugin", plugin);
    free(plugin);
    log_call(format_alloc("getVersion() -> %s, %s, %s", or_empty(version_text), string_result(&version, 3),
                          string_result(&version, 4)));
    element_text = format_alloc("<%s>", string_result(&version, 4));
    if (element_text) kuex_set_text(g_doc, "element", element_text);
    free(element_text);
    free(version_text);
    result_free(&version);

    if (kui_document_get_extension_state(g_doc, &count, &watching) != KUI_OK) count = 0;
    if (count == 1) {
        kuex_set_text(g_doc, "loadedCount", "1 extension");
    } else {
        char text[KX_NUM_CAP];
        snprintf(text, sizeof text, "%zu extensions", count);
        kuex_set_text(g_doc, "loadedCount", text);
    }
    refresh_counters();

    if (kuex_on(g_doc, "greet", "click", on_greet, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static int ready(const KuiCExampleHost* host) {
    KuiElement* hello;
    int loaded = 0;
    g_doc = host->document;

    /* The extension was installed before the page loaded (the runner does it); ask whether it is there. */
    if (kui_document_extension_is_loaded(g_doc, KX_TAG, 0, &loaded) != KUI_OK) loaded = 0;
    hello = kuex_by_id(g_doc, "hello");
    if (!loaded || !hello) {
        kuex_set_class(g_doc, "status", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "status", "Not loaded");
        kuex_set_text(g_doc, "note",
                      "kui_ext_hello was not found next to the executable, so <kui-hello> stays an ordinary unknown element.");
        set_attr("greet", "disabled", "");
        set_attr("reset", "disabled", "");
    } else if (show_loaded(hello)) {
        kui_element_release(hello);
        return 1;
    }
    if (hello) kui_element_release(hello);

    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_extension_01_hello_extension",
    "KUI — Hello Extension",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/01_hello_extension/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
