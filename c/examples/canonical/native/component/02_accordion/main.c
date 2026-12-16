/* native/component/02_accordion (C version). Same page (examples/native/component/02_accordion/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): an accordion - four header buttons
 * (aria-expanded, aria-controls) each managing a role=region panel; a panel opens with the .open class and a max-height
 * transition, the arrow turns with aria-expanded. By default only one panel can be open (clicking it again closes it, so all
 * of them may be closed); tick Allow multiple open and the panels are independent, and only then is Expand all enabled
 * (in single mode it is disabled); going back from multiple to single keeps only the topmost open panel. Keyboard: on a
 * header ArrowDown / ArrowUp (wrapping) and Home / End move the focus to another header, Enter / Space is the button's own
 * activation (the engine dispatches a click). The State card reads back the mode, how many panels are open and which ones
 * (from aria-expanded in the DOM) and which header has the focus (focusin / focusout).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_COUNT 4
#define KX_ID_CAP 64 /* the page's ids are short; an id that does not fit is not one of the headers */
#define KX_KEY_CAP 32
#define KX_ATTR_CAP 16
#define KX_LIST_CAP 128 /* "About, Rendering, Scripting, Platforms" with room to spare */

static const char* const k_keys[KX_COUNT] = {"About", "Rendering", "Scripting", "Platforms"};

static KuiDocument* g_doc;

static void header_id(int index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "h%d", index);
}

static void body_id(int index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "b%d", index);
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

/* Whether the Allow multiple open check box is ticked right now. */
static int multi(void) {
    KuiElement* element = kuex_by_id(g_doc, "multi");
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* Whether panel <index> is open: read back from aria-expanded on its header. */
static int is_open(int index) {
    char id[KX_ID_CAP];
    char value[KX_ATTR_CAP];
    header_id(index, id, sizeof id);
    kuex_get_attr(g_doc, id, "aria-expanded", value, sizeof value);
    return strcmp(value, "true") == 0;
}

/* Open / close panel <index>: aria-expanded and the panel's .open class change together (the arrow and the height follow
 * from the style). */
static void set_open(int index, int open) {
    char head[KX_ID_CAP];
    char panel[KX_ID_CAP];
    KuiElement* element;
    header_id(index, head, sizeof head);
    body_id(index, panel, sizeof panel);
    set_attr(head, "aria-expanded", open ? "true" : "false");
    element = kuex_by_id(g_doc, panel);
    if (!element) return;
    if (open) kui_element_class_list_add(element, "open", 0);
    else kui_element_class_list_remove(element, "open", 0);
    kui_element_release(element);
}

/* The read-back card on the right: everything is read from the DOM again. */
static void refresh(void) {
    char names[KX_LIST_CAP];
    char count[KX_ATTR_CAP];
    size_t used = 0;
    int open = 0;
    int i;
    const int multiple = multi();
    names[0] = '\0';
    for (i = 0; i < KX_COUNT; ++i) {
        if (!is_open(i)) continue;
        ++open;
        used += (size_t)snprintf(names + used, sizeof names - used, "%s%s", used ? ", " : "", k_keys[i]);
    }
    snprintf(count, sizeof count, "%d of %d", open, KX_COUNT);
    kuex_set_text(g_doc, "mode", multiple ? "Multiple" : "Single");
    kuex_set_text(g_doc, "count", count);
    kuex_set_text(g_doc, "open", names[0] == '\0' ? "none" : names);
    if (multiple) remove_attr("expandAll", "disabled");
    else set_attr("expandAll", "disabled", "");
}

static void toggle(int index) {
    const int open = !is_open(index);
    int k;
    if (open && !multi()) {
        for (k = 0; k < KX_COUNT; ++k) {
            if (k != index) set_open(k, 0); /* single mode: close the others first */
        }
    }
    set_open(index, open);
    refresh();
}

/* Which header an element id names (h0..h3), or -1. */
static int index_of_header(const char* id) {
    int i;
    for (i = 0; i < KX_COUNT; ++i) {
        char head[KX_ID_CAP];
        header_id(i, head, sizeof head);
        if (strcmp(id, head) == 0) return i;
    }
    return -1;
}

/* The id of the event's target element ("" when it has none). */
static void target_id(KuiEvent* event, char* buf, size_t capacity) {
    KuiElement* target = NULL;
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_get_attribute(target, "id", 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(target);
}

static void on_header_click(KuiEvent* event, void* user_data) {
    (void)event;
    toggle((int)(intptr_t)user_data);
}

/* Keyboard: with the focus on a header, the arrow keys / Home / End move it to another header (the open state is not
 * touched). */
static void on_acc_key_down(KuiEvent* event, void* user_data) {
    char id[KX_ID_CAP];
    char key[KX_KEY_CAP];
    size_t length = 0;
    int from;
    int next = -1;
    (void)user_data;
    target_id(event, id, sizeof id);
    from = index_of_header(id);
    if (from < 0) return;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "ArrowDown") == 0) next = (from + 1) % KX_COUNT;
    else if (strcmp(key, "ArrowUp") == 0) next = (from + KX_COUNT - 1) % KX_COUNT;
    else if (strcmp(key, "Home") == 0) next = 0;
    else if (strcmp(key, "End") == 0) next = KX_COUNT - 1;
    if (next < 0) return;
    kui_event_prevent_default(event);
    header_id(next, id, sizeof id);
    focus_by_id(id);
}

/* focusin bubbles to #acc: write which header has the focus. */
static void on_focus_in(KuiEvent* event, void* user_data) {
    char id[KX_ID_CAP];
    int i;
    (void)user_data;
    target_id(event, id, sizeof id);
    i = index_of_header(id);
    if (i >= 0) kuex_set_text(g_doc, "focused", k_keys[i]);
}

/* The focus left the accordion (a focusout with no new focusin after it): back to none. */
static void on_focus_out(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_text(g_doc, "focused", "none");
}

/* Multiple / single: going back to single keeps only the topmost open panel. */
static void on_multi_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (!multi()) {
        int kept = 0;
        int i;
        for (i = 0; i < KX_COUNT; ++i) {
            if (!is_open(i)) continue;
            if (kept) set_open(i, 0);
            kept = 1;
        }
    }
    refresh();
}

static void on_expand_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    if (!multi()) return;
    for (i = 0; i < KX_COUNT; ++i) set_open(i, 1);
    refresh();
}

static void on_collapse_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_COUNT; ++i) set_open(i, 0);
    refresh();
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
    refresh();
    for (i = 0; i < KX_COUNT; ++i) {
        char id[KX_ID_CAP];
        header_id(i, id, sizeof id);
        if (kuex_on(g_doc, id, "click", on_header_click, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "acc", "keydown", on_acc_key_down, NULL) ||
           kuex_on(g_doc, "acc", "focusin", on_focus_in, NULL) ||
           kuex_on(g_doc, "acc", "focusout", on_focus_out, NULL) ||
           kuex_on(g_doc, "multi", "change", on_multi_change, NULL) ||
           kuex_on(g_doc, "expandAll", "click", on_expand_all, NULL) ||
           kuex_on(g_doc, "collapseAll", "click", on_collapse_all, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_02_accordion",
    "KUI — Accordion",
    800, 600,
    0,
    "native/component/02_accordion/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
