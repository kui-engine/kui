/* native/component/01_tabs (C version). Same page (examples/native/component/01_tabs/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): a tab component - role=tablist / tab / tabpanel
 * with aria-selected / aria-controls / aria-labelledby and a roving tabindex (the whole group has one Tab stop, the tab with
 * tabindex=0). A click selects a tab (Pricing carries aria-disabled and cannot be selected); the keydown listener on #tablist
 * moves with Left / Right (wrapping) and Home / End, skipping the disabled tab. Two activation modes: automatic (default,
 * the arrow keys select as they move) and manual (tick Manual activation: the arrow keys only move the focus and the Tab
 * stop, Enter / Space - the button's own keyboard activation, which the engine dispatches as a click - selects). The State
 * card reads back the selected tab, the focused tab (focusin writes it, focusout writes none), the Tab stop and the mode;
 * the panels switch with the hidden attribute.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_TAB_COUNT 5
#define KX_ID_CAP 64 /* the page's ids are short; an id that does not fit is not one of the tabs */
#define KX_KEY_CAP 32
#define KX_ATTR_CAP 16

static const char* const k_names[KX_TAB_COUNT] = {"Overview", "Features", "Specs", "Reviews", "Pricing"};

static KuiDocument* g_doc;
static int g_selected; /* the selected tab */
static int g_stop;     /* Tab stop (the tab with tabindex=0): the arrow keys move it, selecting does not always follow */

static void tab_id(int index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "tab%d", index);
}

static void panel_id(int index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "panel%d", index);
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(const char* id, const char* name) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

static void focus_by_id(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_focus(element);
    kui_element_release(element);
}

/* Whether the Manual activation check box is ticked right now. */
static int is_manual(void) {
    KuiElement* element = kuex_by_id(g_doc, "manual");
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* Whether the tab can be used: Pricing carries aria-disabled, it cannot be selected and the arrow keys skip it. */
static int enabled(int index) {
    char id[KX_ID_CAP];
    char value[KX_ATTR_CAP];
    tab_id(index, id, sizeof id);
    kuex_get_attr(g_doc, id, "aria-disabled", value, sizeof value);
    return strcmp(value, "true") != 0;
}

static void show_state(void) {
    kuex_set_text(g_doc, "selected", k_names[g_selected]);
    kuex_set_text(g_doc, "stop", k_names[g_stop]);
    kuex_set_text(g_doc, "mode", is_manual() ? "Manual" : "Automatic");
}

/* Select tab <index>: aria-selected and the panel's hidden change together. */
static void select_tab(int index) {
    int k;
    if (!enabled(index)) return;
    g_selected = index;
    for (k = 0; k < KX_TAB_COUNT; ++k) {
        char tab[KX_ID_CAP];
        char panel[KX_ID_CAP];
        tab_id(k, tab, sizeof tab);
        panel_id(k, panel, sizeof panel);
        set_attr(tab, "aria-selected", k == index ? "true" : "false");
        if (k == index) remove_attr(panel, "hidden");
        else set_attr(panel, "hidden", "");
    }
    show_state();
}

/* Roving tabindex: only the Tab stop has tabindex 0, the others -1. */
static void set_stop(int index) {
    int k;
    g_stop = index;
    for (k = 0; k < KX_TAB_COUNT; ++k) {
        char tab[KX_ID_CAP];
        tab_id(k, tab, sizeof tab);
        set_attr(tab, "tabindex", k == index ? "0" : "-1");
    }
    show_state();
}

/* From <from> towards <step> (+1 / -1), the next tab that can be used; wraps around, skips the disabled one. */
static int next_enabled(int from, int step) {
    int index = from;
    int n;
    for (n = 0; n < KX_TAB_COUNT; ++n) {
        index = (index + step + KX_TAB_COUNT) % KX_TAB_COUNT;
        if (enabled(index)) return index;
    }
    return from;
}

static void move_to(int index) {
    char id[KX_ID_CAP];
    set_stop(index);
    tab_id(index, id, sizeof id);
    focus_by_id(id);
    if (!is_manual()) select_tab(index); /* automatic activation: selected wherever the focus goes */
}

/* A click (Enter / Space on a button is dispatched as a click by the engine too): select the tab and bring the Tab stop. */
static void on_tab_click(KuiEvent* event, void* user_data) {
    const int index = (int)(intptr_t)user_data;
    (void)event;
    if (!enabled(index)) return;
    set_stop(index);
    select_tab(index);
}

/* Arrow keys / Home / End move between the tabs that can be used; in manual mode they only move the focus. */
static void on_tablist_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    int next = -1;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "ArrowRight") == 0) next = next_enabled(g_stop, 1);
    else if (strcmp(key, "ArrowLeft") == 0) next = next_enabled(g_stop, -1);
    else if (strcmp(key, "Home") == 0) next = enabled(0) ? 0 : next_enabled(0, 1);
    else if (strcmp(key, "End") == 0) next = enabled(KX_TAB_COUNT - 1) ? KX_TAB_COUNT - 1 : next_enabled(KX_TAB_COUNT - 1, -1);
    if (next < 0) return;
    kui_event_prevent_default(event);
    move_to(next);
}

/* focusin bubbles to #tablist: write which tab has the focus. */
static void on_focus_in(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    char id[KX_ID_CAP];
    size_t length = 0;
    int i;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    id[0] = '\0';
    if (kui_element_get_attribute(target, "id", 0, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
    id[sizeof id - 1] = '\0';
    kui_element_release(target);
    for (i = 0; i < KX_TAB_COUNT; ++i) {
        char tab[KX_ID_CAP];
        tab_id(i, tab, sizeof tab);
        if (strcmp(id, tab) == 0) kuex_set_text(g_doc, "focused", k_names[i]);
    }
}

/* The focus left the list (a focusout with no new focusin after it): back to none. */
static void on_focus_out(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_text(g_doc, "focused", "none");
}

static void on_manual_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_state();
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
    show_state();
    for (i = 0; i < KX_TAB_COUNT; ++i) {
        char id[KX_ID_CAP];
        tab_id(i, id, sizeof id);
        if (kuex_on(g_doc, id, "click", on_tab_click, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "tablist", "keydown", on_tablist_key_down, NULL) ||
           kuex_on(g_doc, "tablist", "focusin", on_focus_in, NULL) ||
           kuex_on(g_doc, "tablist", "focusout", on_focus_out, NULL) ||
           kuex_on(g_doc, "manual", "change", on_manual_change, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_01_tabs",
    "KUI — Tabs",
    800, 600,
    0,
    "native/component/01_tabs/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
