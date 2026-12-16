/* native/advanced/03_class_toggling (C version). Same page (examples/native/advanced/03_class_toggling/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): the look of #panel is
 * decided entirely by the classes on it (expanded / highlight / danger / dim, styled in the page). The four buttons on the
 * right each toggle one class with classList.toggle; Add all / Remove all add / remove all four with classList.add /
 * classList.remove; Replace swaps the whole class attribute with setClassName ("panel highlight dim"); Reset goes back to
 * just "panel". After every change the host reads the panel's className, the hasClass result of each of the four classes
 * and the computed left border colour back into the page, and the on / off on the buttons and the chip highlight follow
 * what was read back. With highlight and danger both on, red wins (danger is written later in the stylesheet), which the
 * colour that is read back shows.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_CHIP_COUNT 4
#define KX_LOG_LINES 3
#define KX_LOG_LEN 80
#define KX_TEXT_CAP 256

typedef struct {
    const char* cls;
    const char* id;
} KxChip;

static const KxChip k_chips[KX_CHIP_COUNT] = {
    {"expanded", "toggleExpanded"},
    {"highlight", "toggleHighlight"},
    {"danger", "toggleDanger"},
    {"dim", "toggleDim"},
};

/* classList.add / remove / toggle share this shape. */
typedef KuiStatus (*KxClassFn)(KuiElement*, const char*, size_t);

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

/* Runs one classList call (add / remove / toggle) on #panel. */
static void panel_class(KxClassFn fn, const char* cls) {
    KuiElement* panel = kuex_by_id(g_doc, "panel");
    if (!panel) return;
    fn(panel, cls, 0);
    kui_element_release(panel);
}

/* classList.contains on #panel. */
static int panel_has(const char* cls) {
    KuiElement* panel = kuex_by_id(g_doc, "panel");
    int has = 0;
    if (!panel) return 0;
    if (kui_element_class_list_contains(panel, cls, 0, &has) != KUI_OK) has = 0;
    kui_element_release(panel);
    return has;
}

/* Reads the panel's class state back into the page: className, hasClass of each class, the computed left border colour,
 * and the on / off of every button. */
static void refresh(void) {
    KuiElement* panel = kuex_by_id(g_doc, "panel");
    char value[KX_TEXT_CAP];
    char contains[KX_TEXT_CAP];
    size_t length = 0;
    size_t used = 0;
    int i;
    if (!panel) return;
    value[0] = '\0';
    if (kui_element_get_class_name(panel, value, sizeof value, &length) != KUI_OK) value[0] = '\0';
    value[sizeof value - 1] = '\0';
    kuex_set_text(g_doc, "classes", value);
    contains[0] = '\0';
    for (i = 0; i < KX_CHIP_COUNT; ++i) {
        int on = 0;
        KuiElement* button;
        if (kui_element_class_list_contains(panel, k_chips[i].cls, 0, &on) != KUI_OK) on = 0;
        used += (size_t)snprintf(contains + used, sizeof contains - used, "%s%s=%s", used ? " " : "", k_chips[i].cls,
                                 on ? "1" : "0");
        button = kuex_by_id(g_doc, k_chips[i].id);
        if (!button) continue;
        if (on) kui_element_class_list_add(button, "on", 0);
        else kui_element_class_list_remove(button, "on", 0);
        {
            KuiElement* state = NULL;
            if (kui_element_query_selector(button, ".state", 0, &state) == KUI_OK && state) {
                kui_element_set_text_content(state, on ? "on" : "off", 0);
                kui_element_release(state);
            }
        }
        kui_element_release(button);
    }
    kuex_set_text(g_doc, "contains", contains);
    value[0] = '\0';
    if (kui_element_get_computed_style_value(panel, "border-left-color", 0, value, sizeof value, &length) != KUI_OK) {
        value[0] = '\0';
    }
    value[sizeof value - 1] = '\0';
    kuex_set_text(g_doc, "computed", value);
    kui_element_release(panel);
}

/* A chip button: toggle its class, read everything back, log the result. */
static void on_chip(KuiEvent* event, void* user_data) {
    const char* cls = k_chips[(int)(intptr_t)user_data].cls;
    char reason[48];
    (void)event;
    panel_class(kui_element_class_list_toggle, cls);
    refresh();
    snprintf(reason, sizeof reason, "toggle %s -> %s", cls, panel_has(cls) ? "on" : "off");
    push_log(reason);
}

static void on_add_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_CHIP_COUNT; ++i) panel_class(kui_element_class_list_add, k_chips[i].cls);
    refresh();
    push_log("addClass x4");
}

static void on_remove_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_CHIP_COUNT; ++i) panel_class(kui_element_class_list_remove, k_chips[i].cls);
    refresh();
    push_log("removeClass x4");
}

static void on_replace(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_class(g_doc, "panel", "panel highlight dim");
    refresh();
    push_log("replace -> highlight dim");
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_class(g_doc, "panel", "panel");
    refresh();
    push_log("reset -> panel");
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
    int i;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    refresh();
    for (i = 0; i < KX_CHIP_COUNT; ++i) {
        if (kuex_on(g_doc, k_chips[i].id, "click", on_chip, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "addAllBtn", "click", on_add_all, NULL) ||
           kuex_on(g_doc, "removeAllBtn", "click", on_remove_all, NULL) ||
           kuex_on(g_doc, "replaceBtn", "click", on_replace, NULL) ||
           kuex_on(g_doc, "resetBtn", "click", on_reset, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_03_class_toggling",
    "KUI — Class Toggling",
    800, 600,
    0,
    "native/advanced/03_class_toggling/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
