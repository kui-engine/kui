/* native/extension/06_notification (C version). Same page (examples/native/extension/06_notification/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the extension keeps a notice
 * queue (first in, first out, 16 at most, the oldest is pushed out when it is full); the host puts notices in with
 * postNotice(level, text), takes them out with takeNotice() and draws them as a stack of toasts. Every call goes through the
 * hidden #handle, a <kui-hello mode="data">. The runner installs kui_ext_hello from the executable's directory after the
 * window exists and before the page loads (the KUI_C_EXAMPLE_EXTENSIONS flag), so <kui-hello> is already a registered tag.
 *   Post     reads the live values of #level and #message (an empty #message writes "Type a message first." into #hint and
 *            posts nothing), postNotice(level, text), #hint = "Posted #<id> (<level>)";
 *            Burst 20 posts "Burst <1..20>" twenty times, the level taking turns info / success / warning / error by number,
 *            #hint = "Posted 20 notices (#<first id>-#<last id>)." (the hyphen is ASCII -).
 *   Take     every 150 ms (and once at startup): without Pause polling ticked, takeNotice() is called until it has nothing
 *            (32 at most), each notice goes into the toast stack newest first (4 toasts at most, the oldest is pushed out),
 *            Received counts the notices taken; with Pause polling ticked nothing is taken (the notices stay in the
 *            extension's queue). Every poll refreshes Queued with noticeCount (the notices in the extension's queue, 16 at
 *            most).
 *            A toast is <div class="toast t-<level>" data-id="<id>"><span class="lvl"><level></span><span class="msg">
 *            <text, HTML-escaped></span><span class="nid">#<id></span></div>.
 *   Dismiss  clicking a toast closes it (the host's stack loses one; the extension is not touched); Dismiss all empties the
 *            stack (Received stays).
 *   Probe    #slot holds a <kui-hello id="probe" notify="true">; with notify on, the extension itself puts a notice into the
 *            queue when it connects, changes an attribute or leaves:
 *            Add probe (an existing probe writes "The probe is already there." into #hint): create_element, set id = probe,
 *            notify = true, name = Probe, color = purple in that order, then append it to #slot;
 *            Rename probe ("No probe to rename." without one): name becomes "Probe <n>", n counting from 2;
 *            Remove probe ("No probe to remove." without one): removed from #slot.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_MAX_TOASTS 4
#define KX_MAX_PER_POLL 32
#define KX_MAX_RESULTS 8
#define KX_MAX_VALUES 4
#define KX_ATTR_CAP 16
#define KX_POLL_MS 150

static const char* const k_levels[4] = {"info", "success", "warning", "error"};

/* What one extension call gave back, read in one go so the handles can be released at once. */
typedef struct {
    int ok;                         /* the call itself succeeded (status 0) */
    size_t count;                   /* results returned (at most KX_MAX_VALUES are kept) */
    long long ints[KX_MAX_VALUES];  /* each result as an integer */
    char* strings[KX_MAX_VALUES];   /* each result as a string, malloc'd (NULL when it is not one) */
} KxResult;

/* One toast: the notice's id, level and text (the strings are owned here). */
typedef struct {
    long long id;
    char* level;
    char* text;
} KxToast;

/* A growing NUL-terminated string (the toasts markup is built in one). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxText;

static KuiDocument* g_doc;
static KxToast g_toasts[KX_MAX_TOASTS]; /* newest first */
static size_t g_toast_count;
static long long g_received;
static int g_renames = 1;               /* the next rename uses g_renames + 1 */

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

static char* copy_text(const char* text) {
    return format_alloc("%s", or_empty(text));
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

/* The text with & < > " turned into &amp; &lt; &gt; &quot; (HTML escaping, one character at a time). */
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

static void set_attr(KuiElement* element, const char* name, const char* value) {
    kui_element_set_attribute(element, name, 0, value, 0);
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

/* postNotice(level, text): the new notice's id (0 when the call failed). */
static long long post_notice(const char* level, const char* text) {
    KuiCExtensionValue args[2];
    KxResult result;
    long long id;
    memset(args, 0, sizeof args);
    args[0].type = KUI_C_EXT_STRING;
    args[0].string_value = level;
    args[0].string_len = strlen(level);
    args[1].type = KUI_C_EXT_STRING;
    args[1].string_value = text;
    args[1].string_len = strlen(text);
    invoke_handle("postNotice", args, 2, &result);
    id = int_at(&result, 0);
    result_free(&result);
    return id;
}

static void toast_free(KxToast* toast) {
    free(toast->level);
    free(toast->text);
    memset(toast, 0, sizeof *toast);
}

/* #toasts is rebuilt from the stack, newest first. */
static void render_toasts(void) {
    KxText html;
    size_t i;
    memset(&html, 0, sizeof html);
    for (i = 0; i < g_toast_count; ++i) {
        char id[32];
        snprintf(id, sizeof id, "%lld", g_toasts[i].id);
        text_append_str(&html, "<div class=\"toast t-");
        text_append_str(&html, or_empty(g_toasts[i].level));
        text_append_str(&html, "\" data-id=\"");
        text_append_str(&html, id);
        text_append_str(&html, "\"><span class=\"lvl\">");
        text_append_str(&html, or_empty(g_toasts[i].level));
        text_append_str(&html, "</span><span class=\"msg\">");
        text_append_escaped(&html, or_empty(g_toasts[i].text));
        text_append_str(&html, "</span><span class=\"nid\">#");
        text_append_str(&html, id);
        text_append_str(&html, "</span></div>");
    }
    if (!html.failed) kuex_set_inner_html(g_doc, "toasts", html.data ? html.data : "");
    free(html.data);
}

/* Puts a notice on top of the stack and pushes the oldest out when there are more than KX_MAX_TOASTS. Takes the strings. */
static void push_front(long long id, char* level, char* text) {
    if (g_toast_count == KX_MAX_TOASTS) {
        toast_free(&g_toasts[KX_MAX_TOASTS - 1]);
        --g_toast_count;
    }
    memmove(&g_toasts[1], &g_toasts[0], g_toast_count * sizeof g_toasts[0]);
    g_toasts[0].id = id;
    g_toasts[0].level = level;
    g_toasts[0].text = text;
    ++g_toast_count;
}

static void poll(void) {
    int changed = 0;
    KxResult queued;
    char number[48];
    if (!control_checked("paused")) {
        int i;
        for (i = 0; i < KX_MAX_PER_POLL; ++i) {
            KxResult taken;
            invoke_handle("takeNotice", NULL, 0, &taken);
            if (!taken.ok || taken.count != 3) {
                result_free(&taken);
                break;
            }
            push_front(taken.ints[0], taken.strings[1] ? taken.strings[1] : copy_text(""),
                       taken.strings[2] ? taken.strings[2] : copy_text(""));
            taken.strings[1] = NULL; /* the stack owns them now */
            taken.strings[2] = NULL;
            result_free(&taken);
            ++g_received;
            changed = 1;
        }
    }
    invoke_handle("noticeCount", NULL, 0, &queued);
    snprintf(number, sizeof number, "%lld", int_at(&queued, 0));
    result_free(&queued);
    kuex_set_text(g_doc, "queued", number);
    snprintf(number, sizeof number, "%lld", g_received);
    kuex_set_text(g_doc, "received", number);
    if (changed) render_toasts();
}

static void on_tick(void* user_data) {
    (void)user_data;
    poll();
}

static void on_post(KuiEvent* event, void* user_data) {
    char* level = control_value("level");
    char* text = control_value("message");
    (void)event;
    (void)user_data;
    if (!level || !text) {
        free(level);
        free(text);
        return;
    }
    if (!text[0]) {
        kuex_set_text(g_doc, "hint", "Type a message first.");
    } else {
        char* hint = format_alloc("Posted #%lld (%s)", post_notice(level, text), level);
        if (hint) kuex_set_text(g_doc, "hint", hint);
        free(hint);
    }
    free(level);
    free(text);
}

static void on_burst(KuiEvent* event, void* user_data) {
    long long first = 0;
    long long last = 0;
    char* hint;
    int i;
    (void)event;
    (void)user_data;
    for (i = 1; i <= 20; ++i) {
        char text[32];
        snprintf(text, sizeof text, "Burst %d", i);
        last = post_notice(k_levels[(i - 1) % 4], text);
        if (i == 1) first = last;
    }
    hint = format_alloc("Posted 20 notices (#%lld-#%lld).", first, last);
    if (hint) kuex_set_text(g_doc, "hint", hint);
    free(hint);
}

static void on_probe_add(KuiEvent* event, void* user_data) {
    KuiElement* existing;
    KuiElement* probe = NULL;
    KuiElement* slot;
    (void)event;
    (void)user_data;
    existing = kuex_by_id(g_doc, "probe");
    if (existing) {
        kui_element_release(existing);
        kuex_set_text(g_doc, "hint", "The probe is already there.");
        return;
    }
    if (kui_document_create_element(g_doc, "kui-hello", 0, &probe) != KUI_OK || !probe) return;
    set_attr(probe, "id", "probe");
    set_attr(probe, "notify", "true");
    set_attr(probe, "name", "Probe");
    set_attr(probe, "color", "purple");
    slot = kuex_by_id(g_doc, "slot");
    if (slot) {
        kui_element_append_child(slot, probe);
        kui_element_release(slot);
    }
    kui_element_release(probe);
    g_renames = 1;
}

static void on_probe_rename(KuiEvent* event, void* user_data) {
    KuiElement* probe = kuex_by_id(g_doc, "probe");
    char name[48];
    (void)event;
    (void)user_data;
    if (!probe) {
        kuex_set_text(g_doc, "hint", "No probe to rename.");
        return;
    }
    snprintf(name, sizeof name, "Probe %d", ++g_renames);
    set_attr(probe, "name", name);
    kui_element_release(probe);
}

static void on_probe_remove(KuiEvent* event, void* user_data) {
    KuiElement* probe = kuex_by_id(g_doc, "probe");
    KuiElement* slot;
    (void)event;
    (void)user_data;
    if (!probe) {
        kuex_set_text(g_doc, "hint", "No probe to remove.");
        return;
    }
    slot = kuex_by_id(g_doc, "slot");
    if (slot) {
        kui_element_remove_child(slot, probe);
        kui_element_release(slot);
    }
    kui_element_release(probe);
}

static void on_dismiss_all(KuiEvent* event, void* user_data) {
    size_t i;
    (void)event;
    (void)user_data;
    for (i = 0; i < g_toast_count; ++i) toast_free(&g_toasts[i]);
    g_toast_count = 0;
    render_toasts();
}

/* Clicking anywhere in #toasts: the nearest .toast (the target itself included) is closed. */
static void on_toasts_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* toast = NULL;
    char* id;
    size_t i;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, ".toast", 0, &toast) != KUI_OK || !toast) {
        kui_element_release(target);
        return;
    }
    kui_element_release(target);
    id = read_attribute(toast, "data-id");
    kui_element_release(toast);
    for (i = 0; i < g_toast_count; ++i) {
        char number[32];
        snprintf(number, sizeof number, "%lld", g_toasts[i].id);
        if (strcmp(number, or_empty(id)) == 0) {
            toast_free(&g_toasts[i]);
            memmove(&g_toasts[i], &g_toasts[i + 1], (g_toast_count - i - 1) * sizeof g_toasts[0]);
            --g_toast_count;
            break;
        }
    }
    free(id);
    render_toasts();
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

    if (kuex_on(g_doc, "post", "click", on_post, NULL)) return 1;
    if (kuex_on(g_doc, "burst", "click", on_burst, NULL)) return 1;
    if (kuex_on(g_doc, "probeAdd", "click", on_probe_add, NULL)) return 1;
    if (kuex_on(g_doc, "probeRename", "click", on_probe_rename, NULL)) return 1;
    if (kuex_on(g_doc, "probeRemove", "click", on_probe_remove, NULL)) return 1;
    if (kuex_on(g_doc, "dismissAll", "click", on_dismiss_all, NULL)) return 1;
    if (kuex_on(g_doc, "toasts", "click", on_toasts_click, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    poll();
    return kui_platform_set_interval(on_tick, NULL, KX_POLL_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_extension_06_notification",
    "KUI — Extension Notification",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/06_notification/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
