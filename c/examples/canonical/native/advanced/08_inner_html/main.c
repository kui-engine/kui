/* native/advanced/08_inner_html (C version). Same page (examples/native/advanced/08_inner_html/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the text in the text box can
 * be written into #target as markup (Set innerHTML: parsed into elements, replacing the children), as plain text (Set
 * textContent: the tags are shown as they are), parsed and appended at the end (Append, insertAdjacentHTML
 * "beforeend"), or cleared. After every write the host reads #target's innerHTML (the markup the parser built; broken
 * markup is repaired) and textContent back into the page. The four presets put valid markup, broken markup (unclosed
 * tags), escaped text or an empty string into the text box, and every action is logged.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_LOG_LINES 6
#define KX_LOG_LEN 64

/* Which way the text box's text is written into #target. */
enum { KX_SET_HTML, KX_SET_TEXT, KX_APPEND };

/* kui_element_get_inner_html / kui_element_get_text_content share this shape. */
typedef KuiStatus (*KxTextGetter)(KuiElement* element, char* buf, size_t capacity, size_t* out_len);

static KuiDocument* g_doc;
static int g_seq = 1; /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* The text box's value as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* markup(void) {
    KuiElement* box = kuex_by_id(g_doc, "markup");
    char* text = kuex_value_dup(box);
    if (box) kui_element_release(box);
    return text ? text : (char*)calloc(1, 1);
}

/* An element's innerHTML / textContent as a malloc'd string of any length (the two-call convention: ask for the
 * length, then read). NULL when the read fails or memory runs out; free() the result. */
static char* read_text(KuiElement* element, KxTextGetter getter) {
    size_t length = 0;
    char* text;
    if (getter(element, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (getter(element, text, length + 1, &length) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* Shows one read-back value in the page element with that id (an empty one as "(empty)"). */
static void show_readback(const char* id, const char* text) {
    kuex_set_text(g_doc, id, text && *text ? text : "(empty)");
}

/* Reads #target's innerHTML and textContent back into the page. */
static void refresh(void) {
    KuiElement* target = kuex_by_id(g_doc, "target");
    char* html;
    char* text;
    if (!target) return;
    html = read_text(target, kui_element_get_inner_html);
    text = read_text(target, kui_element_get_text_content);
    kui_element_release(target);
    show_readback("readback", html);
    show_readback("plain", text);
    free(html);
    free(text);
}

/* Preset: puts a piece of text into the text box (nothing is written to #target; Set does that). */
static void preset(const char* name, const char* text) {
    char reason[32];
    kuex_set_value(g_doc, "markup", text);
    snprintf(reason, sizeof reason, "preset: %s", name);
    push_log(reason);
}

static void on_preset_valid(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    preset("valid", "<b>Bold</b>, <i>italic</i> and a <a href=\"#\">link</a>.<ul><li>one</li><li>two</li></ul>");
}

/* Unclosed tags: the parser closes them (the read-back innerHTML shows the closing tags it added). */
static void on_preset_broken(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    preset("broken", "<p>Unclosed <b>bold <i>both</p><span>after</span>");
}

static void on_preset_escaped(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    preset("escaped", "&lt;b&gt;not bold&lt;/b&gt; &amp; &copy; 2026");
}

static void on_preset_empty(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    preset("empty", "");
}

/* Writes the text box's text into #target the way `mode` says, reads #target back, and logs "<label>: N bytes". */
static void write_target(int mode, const char* label) {
    char* text = markup();
    KuiElement* target;
    char reason[64];
    if (!text) return;
    target = kuex_by_id(g_doc, "target");
    if (target) {
        if (mode == KX_SET_HTML) {
            kui_element_set_inner_html(target, text, 0);
        } else if (mode == KX_SET_TEXT) {
            kui_element_set_text_content(target, text, 0);
        } else {
            kui_element_insert_adjacent_html(target, "beforeend", 0, text, 0);
        }
        kui_element_release(target);
    }
    refresh();
    snprintf(reason, sizeof reason, "%s: %lu bytes", label, (unsigned long)strlen(text));
    push_log(reason);
    free(text);
}

static void on_set_html(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    write_target(KX_SET_HTML, "set innerHTML");
}

static void on_set_text(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    write_target(KX_SET_TEXT, "set textContent");
}

static void on_append(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    write_target(KX_APPEND, "append");
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_inner_html(g_doc, "target", "");
    refresh();
    push_log("clear");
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
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    refresh();
    return kuex_on(g_doc, "presetValid", "click", on_preset_valid, NULL) ||
           kuex_on(g_doc, "presetBroken", "click", on_preset_broken, NULL) ||
           kuex_on(g_doc, "presetEscaped", "click", on_preset_escaped, NULL) ||
           kuex_on(g_doc, "presetEmpty", "click", on_preset_empty, NULL) ||
           kuex_on(g_doc, "setHtmlBtn", "click", on_set_html, NULL) ||
           kuex_on(g_doc, "setTextBtn", "click", on_set_text, NULL) ||
           kuex_on(g_doc, "appendBtn", "click", on_append, NULL) ||
           kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_08_inner_html",
    "KUI — innerHTML Manipulation",
    800, 600,
    0,
    "native/advanced/08_inner_html/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
