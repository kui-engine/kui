/* native/component/04_tooltip_comp (C version). Same page (examples/native/component/04_tooltip_comp/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): a tooltip built from DOM and CSS
 * (no title attribute, nothing from the engine): each of the eight triggers has a role=tooltip element (id tip<Name>) and
 * points at it with aria-describedby; the four placements (top / right / bottom / left) come from data-placement, the arrow
 * is a pseudo element, and showing / hiding is only adding / removing the .on class on the outer wrapper (the tooltip fades
 * with an opacity transition). The host
 * decides what shows: the mouse entering the trigger's wrapper (mouseenter / mouseleave) or the focus entering it
 * (focusin / focusout) shows it, and the two check boxes on the right switch the hover trigger and the focus trigger on and
 * off; Esc (keydown on the root element) hides the tooltip that is showing until the same trigger is entered again. The
 * last trigger's button is disabled and a disabled button gets no mouse events, so its tooltip hangs on the wrapper
 * #wrapDisabled (it has tabindex=0 so the keyboard can focus it too).
 * The state is three numbers (who the mouse is on / who has the focus / who Esc hid); after every change one render() works
 * out who should show, and the Tooltip state card reads back who shows, what opened it and the trigger's aria-describedby.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_COUNT 8
#define KX_ID_CAP 64 /* "wrap" / "btn" + a name */
#define KX_ATTR_CAP 64
#define KX_KEY_CAP 32

static const char* const k_names[KX_COUNT] = {"Top", "Right", "Bottom", "Left", "Short", "Long", "Rich", "Disabled"};

static KuiDocument* g_doc;
static int g_hover = -1;     /* which trigger's wrapper the mouse is on (-1 = none) */
static int g_focus = -1;     /* which trigger's wrapper has the focus inside */
static int g_dismissed = -1; /* the one Esc hid */

/* "<prefix><Name>" for trigger <index> (wrapTop, btnTop ...). */
static void trigger_id(const char* prefix, int index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%s%s", prefix, k_names[index]);
}

/* Whether the check box with that id is ticked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* Whether wrapper <index> has the .on class (0 when the wrapper is missing). */
static int wrap_has_on(int index) {
    char id[KX_ID_CAP];
    KuiElement* element;
    int has = 0;
    trigger_id("wrap", index, id, sizeof id);
    element = kuex_by_id(g_doc, id);
    if (!element) return 0;
    if (kui_element_class_list_contains(element, "on", 0, &has) != KUI_OK) has = 0;
    kui_element_release(element);
    return has;
}

static void wrap_set_on(int index, int on) {
    char id[KX_ID_CAP];
    KuiElement* element;
    trigger_id("wrap", index, id, sizeof id);
    element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (on) kui_element_class_list_add(element, "on", 0);
    else kui_element_class_list_remove(element, "on", 0);
    kui_element_release(element);
}

/* Recompute in one place: which tooltip shows and why, then bring the read-back card and the wrappers' .on classes in line.
 * Hover wins over focus. */
static void render(void) {
    int visible = -1;
    const char* by = "-";
    char described[KX_ATTR_CAP];
    int i;
    if (is_checked("onHover") && g_hover >= 0) {
        visible = g_hover;
        by = "hover";
    } else if (is_checked("onFocus") && g_focus >= 0) {
        visible = g_focus;
        by = "focus";
    }
    if (visible >= 0 && visible == g_dismissed) {
        visible = -1;
        by = "-";
    }
    for (i = 0; i < KX_COUNT; ++i) wrap_set_on(i, i == visible);
    kuex_set_text(g_doc, "visible", visible >= 0 ? k_names[visible] : "none");
    kuex_set_text(g_doc, "openedBy", by);
    if (visible >= 0) {
        char button[KX_ID_CAP];
        trigger_id("btn", visible, button, sizeof button);
        kuex_get_attr(g_doc, button, "aria-describedby", described, sizeof described);
    } else {
        snprintf(described, sizeof described, "-");
    }
    kuex_set_text(g_doc, "describedBy", described);
    kuex_set_text(g_doc, "dismissed", g_dismissed >= 0 ? k_names[g_dismissed] : "-");
}

static void on_mouse_enter(KuiEvent* event, void* user_data) {
    const int index = (int)(intptr_t)user_data;
    (void)event;
    g_hover = index;
    if (g_dismissed == index) g_dismissed = -1; /* entered again: the Esc hide no longer counts */
    render();
}

static void on_mouse_leave(KuiEvent* event, void* user_data) {
    const int index = (int)(intptr_t)user_data;
    (void)event;
    if (g_hover == index) g_hover = -1;
    render();
}

static void on_focus_in(KuiEvent* event, void* user_data) {
    const int index = (int)(intptr_t)user_data;
    (void)event;
    g_focus = index;
    if (g_dismissed == index) g_dismissed = -1;
    render();
}

static void on_focus_out(KuiEvent* event, void* user_data) {
    const int index = (int)(intptr_t)user_data;
    (void)event;
    if (g_focus == index) g_focus = -1;
    render();
}

/* Esc hides the tooltip that is showing (keydown on the root element: heard wherever the focus is, or when there is none). */
static void on_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    int visible = -1;
    int i;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Escape") != 0) return;
    for (i = 0; i < KX_COUNT; ++i) {
        if (wrap_has_on(i)) visible = i;
    }
    if (visible < 0) return;
    g_dismissed = visible;
    render();
}

static void on_trigger_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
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

/* The Esc listener sits on the root element. */
static int listen_on_root(void) {
    KuiElement* root = NULL;
    KuiStatus status;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 1;
    status = kui_element_add_event_listener(root, "keydown", 0, on_key_down, NULL, NULL);
    kui_element_release(root);
    return status == KUI_OK ? 0 : 1;
}

static int ready(const KuiCExampleHost* host) {
    int i;
    g_doc = host->document;
    render();

    /* Four listeners on each wrapper; the wrapper's index travels in user_data. */
    for (i = 0; i < KX_COUNT; ++i) {
        char id[KX_ID_CAP];
        void* index = (void*)(intptr_t)i;
        trigger_id("wrap", i, id, sizeof id);
        if (kuex_on(g_doc, id, "mouseenter", on_mouse_enter, index) ||
            kuex_on(g_doc, id, "mouseleave", on_mouse_leave, index) ||
            kuex_on(g_doc, id, "focusin", on_focus_in, index) || kuex_on(g_doc, id, "focusout", on_focus_out, index)) {
            return 1;
        }
    }
    return listen_on_root() || kuex_on(g_doc, "onHover", "change", on_trigger_change, NULL) ||
           kuex_on(g_doc, "onFocus", "change", on_trigger_change, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_04_tooltip_comp",
    "KUI — Tooltip Component",
    800, 600,
    0,
    "native/component/04_tooltip_comp/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
