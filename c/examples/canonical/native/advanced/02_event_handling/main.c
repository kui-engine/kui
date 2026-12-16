/* native/advanced/02_event_handling (C version). Same page (examples/native/advanced/02_event_handling/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): #target (a small
 * tabindex=0 square) carries mouseenter / mouseleave / click / dblclick / focus / blur / keydown listeners, all of them the
 * same handler: it looks at the event's type tag first (mouse / keyboard / anything else) and only then reads the mouse
 * position or the key fields, it never casts blindly. Every event adds one log line and refreshes the counters (click /
 * dblclick / enter / leave / key). The Propagation card below is three nested boxes outer > middle > inner, each with one
 * click listener that logs, which shows bubbling (inner -> middle -> outer); ticking "Capture on outer" gives outer one more
 * listener in the capture phase that runs before the target's; ticking "Stop at middle" makes the middle listener call
 * stopPropagation, so outer's bubbling listener never hears the click. The log is newest first and keeps 8 lines.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_LOG_LINES 8
#define KX_LOG_LEN 192
#define KX_TYPE_CAP 32
#define KX_FIELD_CAP 64
#define KX_DETAIL_CAP 160

static KuiDocument* g_doc;
static int g_seq = 1; /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;
static int g_click, g_dblclick, g_enter, g_leave, g_key;

static void show_counts(void) {
    char text[96];
    snprintf(text, sizeof text, "click %d | dblclick %d | enter %d | leave %d | key %d", g_click, g_dblclick,
             g_enter, g_leave, g_key);
    kuex_set_text(g_doc, "counts", text);
}

/* Newest line first, at most KX_LOG_LINES lines; the "last:" line is always the type of the newest event. */
static void push_log(const char* type, const char* detail) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    char last[KX_TYPE_CAP + 8];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    if (detail[0]) {
        snprintf(g_log[0], sizeof g_log[0], "#%d %s %s", ++g_seq, type, detail);
    } else {
        snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, type);
    }
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
    snprintf(last, sizeof last, "last: %s", type);
    kuex_set_text(g_doc, "last", last);
}

/* The modifiers as " +ctrl +shift ..." (an empty string when none is held). */
static void modifiers_text(int ctrl, int shift, int alt, int meta, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%s%s%s%s", ctrl ? " +ctrl" : "", shift ? " +shift" : "", alt ? " +alt" : "",
             meta ? " +meta" : "");
}

/* The handler every event on #target shares: the type tag decides how the event is read. */
static void on_pad_event(KuiEvent* event, void* user_data) {
    char type[KX_TYPE_CAP];
    char detail[KX_DETAIL_CAP];
    KuiCEventTypeTag tag = KUI_C_EVENT_BASE;
    size_t length = 0;
    (void)user_data;
    type[0] = '\0';
    detail[0] = '\0';
    if (kui_event_get_type(event, type, sizeof type, &length) != KUI_OK) type[0] = '\0';
    if (kui_event_get_type_tag(event, &tag) != KUI_OK) tag = KUI_C_EVENT_BASE;
    if (tag == KUI_C_EVENT_MOUSE) {
        if (strcmp(type, "click") == 0 || strcmp(type, "dblclick") == 0) {
            float x = 0.0f, y = 0.0f;
            kui_event_mouse_get_client_xy(event, &x, &y);
            snprintf(detail, sizeof detail, "x=%d y=%d", (int)x, (int)y);
            if (strcmp(type, "click") == 0) {
                ++g_click;
            } else {
                ++g_dblclick;
            }
        } else if (strcmp(type, "mouseenter") == 0) {
            ++g_enter;
        } else if (strcmp(type, "mouseleave") == 0) {
            ++g_leave;
        }
        push_log(type, detail);
    } else if (tag == KUI_C_EVENT_KEYBOARD) {
        char key[KX_FIELD_CAP];
        char code[KX_FIELD_CAP];
        char mods[32];
        int ctrl = 0, shift = 0, alt = 0, meta = 0;
        key[0] = '\0';
        code[0] = '\0';
        if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
        if (kui_event_key_get_code(event, code, sizeof code, &length) != KUI_OK) code[0] = '\0';
        kui_event_key_get_modifiers(event, &ctrl, &shift, &alt, &meta);
        modifiers_text(ctrl, shift, alt, meta, mods, sizeof mods);
        ++g_key;
        snprintf(detail, sizeof detail, "key=%s code=%s%s", key, code, mods);
        push_log(type, detail);
    } else {
        push_log(type, ""); /* focus / blur have no extra fields */
    }
    show_counts();
}

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* Propagation: outer's capture-phase listener only logs when "Capture on outer" is ticked. */
static void on_outer_capture(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (is_checked("chkCapture")) push_log("click", "outer (capture)");
}

static void on_inner(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_log("click", "inner");
}

static void on_middle(KuiEvent* event, void* user_data) {
    (void)user_data;
    push_log("click", "middle");
    if (is_checked("chkStop")) kui_event_stop_propagation(event);
}

static void on_outer(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_log("click", "outer");
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_seq = 1;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 cleared");
    g_click = g_dblclick = g_enter = g_leave = g_key = 0;
    kuex_set_text(g_doc, "log", g_log[0]);
    kuex_set_text(g_doc, "last", "last: none");
    show_counts();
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

/* Like kuex_on, but the listener runs in the capture phase. Returns 0 on success. */
static int on_capture(const char* id, const char* event, KuiEventListenerFn fn) {
    KuiElement* element = kuex_by_id(g_doc, id);
    KuiStatus status;
    if (!element) {
        fprintf(stderr, "example port: no element with id '%s'\n", id);
        return 1;
    }
    status = kui_element_add_event_listener_ex(element, event, 0, fn, NULL, 1, NULL);
    kui_element_release(element);
    return status == KUI_OK ? 0 : 1;
}

static int ready(const KuiCExampleHost* host) {
    static const char* const k_pad_events[] = {"mouseenter", "mouseleave", "click", "dblclick",
                                               "focus",      "blur",       "keydown"};
    size_t i;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    for (i = 0; i < sizeof k_pad_events / sizeof k_pad_events[0]; ++i) {
        if (kuex_on(g_doc, "target", k_pad_events[i], on_pad_event, NULL)) return 1;
    }
    /* Propagation: one click listener per box (bubbling phase); outer gets a second one in the capture phase, a separate
     * listener on the same element. */
    return on_capture("outer", "click", on_outer_capture) ||
           kuex_on(g_doc, "inner", "click", on_inner, NULL) ||
           kuex_on(g_doc, "middle", "click", on_middle, NULL) ||
           kuex_on(g_doc, "outer", "click", on_outer, NULL) ||
           kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_02_event_handling",
    "KUI — Event Handling",
    800, 600,
    0,
    "native/advanced/02_event_handling/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
