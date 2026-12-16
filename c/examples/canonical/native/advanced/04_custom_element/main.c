/* native/advanced/04_custom_element (C version). Same page (examples/native/advanced/04_custom_element/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): before the page
 * loads the host defines kui-card and kui-badge (kui-card observes every attribute, kui-badge only its type) and the page
 * writes the two tags directly. The three lifecycle callbacks (connected / disconnected / attributeChanged) only keep the
 * books in the host (counters, and a log line once the page is loaded) - they never touch the DOM - and after every
 * operation the host reads the counters, the registry state (custom_element_is_defined) and the log back into the page. The
 * 3 cards and 3 badges the page parses are connected once each (6) and the three type attributes each trigger one
 * attributeChanged (3); only events after the load go into the "Events since load" log (newest first, 6 lines). Four
 * buttons: Add service (createElement + innerHTML + appendChild: the card and the badge inside are connected once each),
 * Remove last (removeChild: disconnected once each), Cycle first status (the first badge's type goes success -> warning ->
 * error -> success: attributeChanged, and the colour follows through the kui-badge[type="..."] selector) and Set data-note
 * (an attribute nobody observes: no callback).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_LOG_LINES 6
#define KX_LOG_LEN 96
#define KX_ATTR_CAP 64

static KuiDocument* g_doc;
static int g_loaded; /* events before the page has loaded are only counted, not logged */
static int g_connected, g_disconnected, g_attributes;
static int g_seq = 1; /* running number of the log lines (#1 page loaded) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;
static int g_next_service = 4; /* the number of the next new card */
static int g_note_seq;         /* the number in the next data-note */

/* The tag names the callbacks are told apart by (passed as callbacks.user_data). */
static const char k_card_tag[] = "kui-card";
static const char k_badge_tag[] = "kui-badge";
static const char* const k_badge_observed[] = {"type"};

/* Keeps one log line, newest first, at most KX_LOG_LINES lines; nothing before the page has loaded. The page is not
 * touched here: render() writes the log back after the operation. */
static void record(const char* line) {
    int i;
    if (!g_loaded) return;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, line);
}

static void on_connected(KuiElement* element, void* user_data) {
    char line[KX_LOG_LEN];
    (void)element;
    ++g_connected;
    snprintf(line, sizeof line, "+ %s", (const char*)user_data);
    record(line);
}

static void on_disconnected(KuiElement* element, void* user_data) {
    char line[KX_LOG_LEN];
    (void)element;
    ++g_disconnected;
    snprintf(line, sizeof line, "- %s", (const char*)user_data);
    record(line);
}

static void on_attribute(KuiElement* element, const char* name, size_t name_len, const char* old_value,
                         size_t old_len, const char* new_value, size_t new_len, void* user_data) {
    char line[KX_LOG_LEN];
    (void)element;
    (void)old_value;
    (void)old_len;
    ++g_attributes;
    snprintf(line, sizeof line, "~ %s %.*s=%.*s", (const char*)user_data, (int)name_len, name ? name : "",
             (int)new_len, new_value ? new_value : "");
    record(line);
}

/* Writes the counters, the registry state and the log back into the page. */
static void render(void) {
    static const char* const tags[] = {"kui-card", "kui-badge", "kui-pill"};
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    char registry[160];
    size_t used = 0;
    int i;
    snprintf(text, sizeof text, "%d", g_connected);
    kuex_set_text(g_doc, "connected", text);
    snprintf(text, sizeof text, "%d", g_disconnected);
    kuex_set_text(g_doc, "disconnected", text);
    snprintf(text, sizeof text, "%d", g_attributes);
    kuex_set_text(g_doc, "attributes", text);
    registry[0] = '\0';
    for (i = 0; i < 3; ++i) {
        int defined = 0;
        if (kui_document_custom_element_is_defined(g_doc, tags[i], 0, &defined) != KUI_OK) defined = 0;
        used += (size_t)snprintf(registry + used, sizeof registry - used, "%s%s: %s", i ? "\n" : "", tags[i],
                                 defined ? "defined" : "not defined");
    }
    kuex_set_text(g_doc, "registry", registry);
    used = 0;
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* Registers one custom tag; observed_count 0 means every attribute is observed. */
static int define_tag(KuiDocument* doc, const char* tag, const char* const* observed, size_t observed_count) {
    KuiCCustomElementCallbacks callbacks;
    memset(&callbacks, 0, sizeof callbacks);
    callbacks.connected = on_connected;
    callbacks.disconnected = on_disconnected;
    callbacks.attribute_changed = on_attribute;
    callbacks.observed_attributes = observed;
    callbacks.observed_attribute_count = observed_count;
    callbacks.user_data = (void*)tag;
    return kui_document_define_custom_element(doc, tag, 0, &callbacks) == KUI_OK ? 0 : 1;
}

/* Before the page loads: the tags have to be defined before the parser meets them. */
static int before_load(const KuiCExampleHost* host) {
    return define_tag(host->document, k_card_tag, NULL, 0) ||
           define_tag(host->document, k_badge_tag, k_badge_observed, 1);
}

/* #services, retained (kui_element_release it); NULL when the page has none. */
static KuiElement* services(void) {
    return kuex_by_id(g_doc, "services");
}

/* setScrollTop(scrollHeight): the list scrolled to its end. */
static void scroll_to_bottom(KuiElement* box) {
    float left = 0, top = 0, width = 0, height = 0;
    if (kui_element_get_scroll_metrics(box, &left, &top, &width, &height) == KUI_OK) {
        kui_element_set_scroll_position(box, left, height);
    }
}

static void on_add(KuiEvent* event, void* user_data) {
    KuiElement* box = services();
    KuiElement* card = NULL;
    (void)event;
    (void)user_data;
    if (box && kui_document_create_element(g_doc, "kui-card", 0, &card) == KUI_OK && card) {
        char html[192];
        snprintf(html, sizeof html,
                 "<h3>Service #%d</h3><p>Just registered <kui-badge type=\"success\">Online</kui-badge></p>",
                 g_next_service++);
        kui_element_set_inner_html(card, html, 0);
        kui_element_append_child(box, card);
        scroll_to_bottom(box);
    }
    if (card) kui_element_release(card);
    if (box) kui_element_release(box);
    render();
}

static void on_remove(KuiEvent* event, void* user_data) {
    KuiElement* box = services();
    KuiElement* last = NULL;
    (void)event;
    (void)user_data;
    if (box) {
        kui_element_last_child(box, &last);
        if (last) {
            kui_element_remove_child(box, last);
            kui_element_release(last);
        }
        kui_element_release(box);
    }
    render();
}

/* The first badge's type goes success -> warning -> error -> success. */
static void on_status(KuiEvent* event, void* user_data) {
    KuiElement* box = services();
    KuiElement* badge = NULL;
    (void)event;
    (void)user_data;
    if (box) {
        kui_element_query_selector(box, "kui-badge", 0, &badge);
        if (badge) {
            char type[KX_ATTR_CAP];
            size_t length = 0;
            const char* next;
            type[0] = '\0';
            if (kui_element_get_attribute(badge, "type", 0, type, sizeof type, &length) != KUI_OK) type[0] = '\0';
            next = strcmp(type, "success") == 0 ? "warning" : strcmp(type, "warning") == 0 ? "error" : "success";
            kui_element_set_attribute(badge, "type", 0, next, 0);
            kui_element_release(badge);
        }
        kui_element_release(box);
    }
    render();
}

/* data-note is not observed: changing it triggers no attributeChanged. */
static void on_note(KuiEvent* event, void* user_data) {
    KuiElement* box = services();
    KuiElement* badge = NULL;
    (void)event;
    (void)user_data;
    if (box) {
        kui_element_query_selector(box, "kui-badge", 0, &badge);
        if (badge) {
            char note[32];
            snprintf(note, sizeof note, "note-%d", ++g_note_seq);
            kui_element_set_attribute(badge, "data-note", 0, note, 0);
            kui_element_release(badge);
        }
        kui_element_release(box);
    }
    render();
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
    g_loaded = 1;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 page loaded");
    render();
    return kuex_on(g_doc, "addBtn", "click", on_add, NULL) ||
           kuex_on(g_doc, "removeBtn", "click", on_remove, NULL) ||
           kuex_on(g_doc, "statusBtn", "click", on_status, NULL) ||
           kuex_on(g_doc, "noteBtn", "click", on_note, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_04_custom_element",
    "KUI — Custom Element",
    800, 600,
    0,
    "native/advanced/04_custom_element/page.html",
    ready,
    NULL,
    before_load
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
