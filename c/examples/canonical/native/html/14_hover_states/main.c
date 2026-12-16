/* native/html/14_hover_states (C version). Same page (examples/native/html/14_hover_states/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): six cards (Tab can focus them) and
 * five buttons (four variants plus a disabled one) show :hover (background, border, lift, shadow, colour), the
 * :focus-visible ring and that :disabled does not react to hovering; the transition length (custom property --dur) is
 * changed by the drop-down. The host listens for mouseenter / mouseleave / focus / blur on every interactive element and
 * writes "who is hovered now, who has the focus, how many times the pointer entered and left" into the "Pointer log" on
 * the right; "Reset counters" clears the two counters.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_NAME_CAP 32
#define KX_VALUE_CAP 32

typedef struct {
    const char* id;
    const char* name;
} KxItem;

/* The disabled button (bDisabled) gets no listeners: a disabled form control gets no mouse events in a browser either. */
static const KxItem k_items[] = {
    {"c1", "Analytics"}, {"c2", "Settings"}, {"c3", "Users"}, {"c4", "Storage"}, {"c5", "Security"}, {"c6", "Billing"},
    {"bPrimary", "Primary"}, {"bDanger", "Danger"}, {"bOutline", "Outline"}, {"bGhost", "Ghost"},
};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_hovering[KX_NAME_CAP] = "none";
static char g_focused[KX_NAME_CAP] = "none";
static int g_entered = 0;
static int g_left = 0;

static void set_name(char* target, const char* name) { snprintf(target, KX_NAME_CAP, "%s", name); }

/* Writes the state into the "Pointer log". */
static void refresh(void) {
    char number[KX_VALUE_CAP];
    kuex_set_text(g_doc, "vHover", g_hovering);
    kuex_set_text(g_doc, "vFocus", g_focused);
    snprintf(number, sizeof number, "%d", g_entered);
    kuex_set_text(g_doc, "vEntered", number);
    snprintf(number, sizeof number, "%d", g_left);
    kuex_set_text(g_doc, "vLeft", number);
}

static void on_enter(KuiEvent* event, void* user_data) {
    const KxItem* item = (const KxItem*)user_data;
    (void)event;
    ++g_entered;
    set_name(g_hovering, item->name);
    refresh();
}

static void on_leave(KuiEvent* event, void* user_data) {
    const KxItem* item = (const KxItem*)user_data;
    (void)event;
    ++g_left;
    if (strcmp(g_hovering, item->name) == 0) set_name(g_hovering, "none");
    refresh();
}

static void on_focus(KuiEvent* event, void* user_data) {
    const KxItem* item = (const KxItem*)user_data;
    (void)event;
    set_name(g_focused, item->name);
    refresh();
}

static void on_blur(KuiEvent* event, void* user_data) {
    const KxItem* item = (const KxItem*)user_data;
    (void)event;
    if (strcmp(g_focused, item->name) == 0) set_name(g_focused, "none");
    refresh();
}

/* Transition length: written on #board, which wraps the cards and buttons (custom property --dur); their
 * transition-duration is var(--dur). */
static void on_duration(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "dur", value, sizeof value);
    kuex_set_style(g_doc, "board", "--dur", value);
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_entered = 0;
    g_left = 0;
    refresh();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --hv-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    dark = strcmp(current, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
}

static int ready(const KuiCExampleHost* host) {
    size_t i;
    g_doc = host->document;
    refresh();
    for (i = 0; i < sizeof k_items / sizeof k_items[0]; ++i) {
        void* item = (void*)&k_items[i];
        if (kuex_on(g_doc, k_items[i].id, "mouseenter", on_enter, item) ||
            kuex_on(g_doc, k_items[i].id, "mouseleave", on_leave, item) ||
            kuex_on(g_doc, k_items[i].id, "focus", on_focus, item) ||
            kuex_on(g_doc, k_items[i].id, "blur", on_blur, item)) {
            return 1;
        }
    }
    return kuex_on(g_doc, "dur", "change", on_duration, NULL) || kuex_on(g_doc, "resetBtn", "click", on_reset, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_14_hover_states",
    "KUI — Hover States",
    800, 600,
    0,
    "native/html/14_hover_states/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
