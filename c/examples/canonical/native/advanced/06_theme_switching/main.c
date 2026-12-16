/* native/advanced/06_theme_switching (C version). Same page (examples/native/advanced/06_theme_switching/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): a theme is just the
 * data-theme attribute on <html> and every colour on the page is a var(--kx-*), so one attribute change re-colours the
 * whole page. On top of that the five swatches override --kx-accent / --kx-accent-soft in the root's inline style (default
 * removes the override). After every change the host reads the result back into the page: data-theme on <html>, whether
 * the accent comes from the theme or from the inline override, the computed background colour of the preview card and
 * the computed text colour of the draft tag; the selected styles of the buttons follow. Every change is logged and the
 * header button flips between the two themes.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_LOG_LINES 6
#define KX_ACCENT_COUNT 5

typedef struct {
    const char* key;        /* the name in the log and on the page */
    const char* button_id;
    const char* value;      /* --kx-accent; default has no override */
    const char* soft;       /* --kx-accent-soft */
} KxAccent;

static const KxAccent k_accents[KX_ACCENT_COUNT] = {
    {"default", "accDefault", "", ""},
    {"orange", "accOrange", "#f97316", "rgba(249, 115, 22, 0.2)"},
    {"green", "accGreen", "#10b981", "rgba(16, 185, 129, 0.2)"},
    {"pink", "accPink", "#ec4899", "rgba(236, 72, 153, 0.2)"},
    {"violet", "accViolet", "#8b5cf6", "rgba(139, 92, 246, 0.2)"}
};

static KuiDocument* g_doc;
static int g_accent;         /* index into k_accents */
static int g_seq = 1;        /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][64];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * 64 + 16];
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

/* The element's computed value now (getComputedStyle(el).getPropertyValue; empty when the element is missing). The host
 * reads the draft tag and not the Save button: the button has a transition, so right after the accent changes it would
 * still read the start of the transition (the old colour), which is what CSS should do. */
static void computed_value(const char* id, const char* property, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (!element) return;
    if (kui_element_get_computed_style_value(element, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(element);
}

/* Adds or removes one class token on the element with that id. */
static void set_class_token(const char* id, const char* token, int on) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (on) kui_element_class_list_add(element, token, 0);
    else kui_element_class_list_remove(element, token, 0);
    kui_element_release(element);
}

/* Whether data-theme on <html> is "light" right now (anything else counts as dark). */
static int root_is_light(void) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    current[0] = '\0';
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 0;
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    kui_element_release(root);
    return strcmp(current, "light") == 0;
}

/* Reads the current state back into the page: data-theme on <html>, where the accent comes from, the preview card's
 * computed background colour and the draft tag's computed text colour; then syncs the selected styles of the buttons. */
static void refresh(void) {
    const int light = root_is_light();
    const char* theme = light ? "light" : "dark";
    char text[128];
    char value[128];
    int i;
    snprintf(text, sizeof text, "<html data-theme=\"%s\">", theme);
    kuex_set_text(g_doc, "srcTheme", text);
    if (g_accent == 0) snprintf(text, sizeof text, "from the theme");
    else snprintf(text, sizeof text, "%s (inline override)", k_accents[g_accent].value);
    kuex_set_text(g_doc, "srcAccent", text);
    computed_value("preview", "background-color", value, sizeof value);
    kuex_set_text(g_doc, "srcCard", value);
    computed_value("pvTag", "color", value, sizeof value);
    kuex_set_text(g_doc, "srcTag", value);

    kuex_set_text(g_doc, "themeBtn", light ? "Dark theme" : "Light theme");
    set_class_token("themeDark", "kx-btn-primary", !light);
    set_class_token("themeLight", "kx-btn-primary", light);
    for (i = 0; i < KX_ACCENT_COUNT; ++i) set_class_token(k_accents[i].button_id, "swatch-on", i == g_accent);
}

static void set_theme(const char* theme) {
    KuiElement* root = NULL;
    char reason[32];
    if (kui_document_root(g_doc, &root) == KUI_OK && root) {
        kui_element_set_attribute(root, "data-theme", 0, theme, 0);
        kui_element_release(root);
    }
    refresh();
    snprintf(reason, sizeof reason, "theme: %s", theme);
    push_log(reason);
}

/* Accent: default drops the inline override (the colours go back to what the theme gives), the others write
 * --kx-accent / --kx-accent-soft. */
static void set_accent(int index) {
    KuiElement* root = NULL;
    char reason[32];
    g_accent = index;
    if (kui_document_root(g_doc, &root) == KUI_OK && root) {
        if (index == 0) {
            kui_element_remove_style_property(root, "--kx-accent", 0);
            kui_element_remove_style_property(root, "--kx-accent-soft", 0);
        } else {
            kui_element_set_style_property(root, "--kx-accent", 0, k_accents[index].value, 0, 0);
            kui_element_set_style_property(root, "--kx-accent-soft", 0, k_accents[index].soft, 0, 0);
        }
        kui_element_release(root);
    }
    refresh();
    snprintf(reason, sizeof reason, "accent: %s", k_accents[index].key);
    push_log(reason);
}

static void on_theme_dark(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_theme("dark");
}

static void on_theme_light(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_theme("light");
}

/* The header button is the light / dark switch every example has: back and forth between the two themes. */
static void on_theme_button(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_theme(root_is_light() ? "dark" : "light");
}

/* user_data is the swatch's index in k_accents. */
static void on_accent(KuiEvent* event, void* user_data) {
    (void)event;
    set_accent((int)(intptr_t)user_data);
}

static int ready(const KuiCExampleHost* host) {
    int i;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    refresh();
    if (kuex_on(g_doc, "themeDark", "click", on_theme_dark, NULL) ||
        kuex_on(g_doc, "themeLight", "click", on_theme_light, NULL) ||
        kuex_on(g_doc, "themeBtn", "click", on_theme_button, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_ACCENT_COUNT; ++i) {
        if (kuex_on(g_doc, k_accents[i].button_id, "click", on_accent, (void*)(intptr_t)i)) return 1;
    }
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_advanced_06_theme_switching",
    "KUI — Theme Switching",
    800, 600,
    0,
    "native/advanced/06_theme_switching/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
