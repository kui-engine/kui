/* native/component/03_modal (C version). Same page (examples/native/component/03_modal/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a modal dialog - three kinds of dialog
 * (Confirm / Delete / Info) share one #overlay and one #dialog (role=dialog, swapped for alertdialog on Delete,
 * aria-modal=true). Opening one swaps the title and the text, shows / hides the text box and the Cancel button, remembers
 * the button that opened it and moves the focus to the first focusable element in the dialog; the keydown listener on the
 * root element (handled only while a dialog is open) does Esc to close, the focus trap (Tab / Shift+Tab cycle through the
 * elements in the dialog that can take focus right now; the OK button of Delete is disabled until DELETE is typed and is not
 * in the cycle) and Enter in the text box to confirm; a click on the backdrop itself (the event target is #overlay, a click
 * inside the dialog does not count) closes it too. There are four ways to close: the Confirm button, the Cancel button, Esc,
 * a click on the backdrop; the Result card writes the outcome and counts accepted / cancelled / dismissed (Esc or backdrop),
 * and the focus goes back to the button that opened the dialog. The Dialog state card reads back the dialog that is open,
 * the element that has the focus (focusin / focusout), how it was closed and who gets the focus back.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_VARIANTS 3
#define KX_ORDER_CAP 3 /* text box, Cancel, OK */
#define KX_ID_CAP 64 /* the page's ids are short; an id that does not fit is not one this host tracks */
#define KX_KEY_CAP 32
#define KX_TEXT_CAP 128

typedef struct Variant {
    const char* kind;     /* the name in the Result */
    const char* title;
    const char* message;
    const char* ok_label;
    const char* role;     /* dialog / alertdialog */
    int field;            /* has the text box (Delete: type DELETE) */
    int cancel;           /* has the Cancel button */
    int danger;           /* the OK button has the danger style */
    const char* accepted; /* what the Result says after OK */
} Variant;

static const Variant k_variants[KX_VARIANTS] = {
    {"Confirm", "Confirm action", "Are you sure you want to proceed?", "Confirm", "dialog", 0, 1, 0, "confirmed"},
    {"Delete", "Delete item", "This cannot be undone. Delete the item permanently?", "Delete", "alertdialog", 1, 1, 1,
     "item deleted"},
    {"Info", "Heads up", "Your session will expire in 5 minutes.", "Got it", "dialog", 0, 0, 0, "acknowledged"},
};

static const char* const k_openers[KX_VARIANTS] = {"openConfirm", "openDelete", "openInfo"};

static KuiDocument* g_doc;
static int g_open = -1;           /* the dialog that is open (-1 = closed) */
static char g_opener[KX_ID_CAP];  /* id of the button that opened it, the focus goes back there on close */
static char g_current[KX_ID_CAP]; /* id of the element that has the focus (focusin sets it, focusout clears it) */
static int g_accepted;
static int g_cancelled;
static int g_dismissed;

/* hasAttribute on the element with that id (0 when the element is missing). */
static int has_attr(const char* id, const char* name) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int has = 0;
    if (!element) return 0;
    if (kui_element_has_attribute(element, name, 0, &has) != KUI_OK) has = 0;
    kui_element_release(element);
    return has;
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

static void set_hidden(const char* id, int hidden) {
    if (hidden) set_attr(id, "hidden", "");
    else remove_attr(id, "hidden");
}

static void set_count(const char* id, int value) {
    char text[16];
    snprintf(text, sizeof text, "%d", value);
    kuex_set_text(g_doc, id, text);
}

static void show_state(void) {
    char state[KX_TEXT_CAP];
    if (g_open < 0) snprintf(state, sizeof state, "closed");
    else snprintf(state, sizeof state, "open: %s", k_variants[g_open].kind);
    kuex_set_text(g_doc, "dialogState", state);
    kuex_set_text(g_doc, "focused", g_current[0] ? g_current : "none");
    kuex_set_text(g_doc, "returnsTo", g_open < 0 ? "-" : g_opener);
    set_count("accepted", g_accepted);
    set_count("cancelled", g_cancelled);
    set_count("dismissed", g_dismissed);
}

/* The elements in the dialog that can take focus right now, in DOM order: the text box (Delete only), Cancel (not on Info),
 * OK (when it is not disabled). Returns how many were written to order. */
static int focusables(const char** order) {
    int count = 0;
    if (!has_attr("dlgField", "hidden")) order[count++] = "dlgInput";
    if (!has_attr("canBtn", "hidden")) order[count++] = "canBtn";
    if (!has_attr("okBtn", "disabled")) order[count++] = "okBtn";
    return count;
}

/* Delete: OK is only usable while the text box holds exactly DELETE. */
static void update_ok(void) {
    KuiElement* input;
    char* value;
    int match;
    if (g_open < 0 || !k_variants[g_open].field) return;
    input = kuex_by_id(g_doc, "dlgInput");
    value = kuex_value_dup(input);
    if (input) kui_element_release(input);
    match = value && strcmp(value, "DELETE") == 0;
    free(value);
    if (match) remove_attr("okBtn", "disabled");
    else set_attr("okBtn", "disabled", "");
}

static void open_dialog(int variant, const char* opener) {
    const Variant* v = &k_variants[variant];
    const char* order[KX_ORDER_CAP];
    g_open = variant;
    snprintf(g_opener, sizeof g_opener, "%s", opener);
    kuex_set_text(g_doc, "dlgTitle", v->title);
    kuex_set_text(g_doc, "dlgMsg", v->message);
    kuex_set_text(g_doc, "okBtn", v->ok_label);
    kuex_set_class(g_doc, "okBtn", v->danger ? "kx-btn kx-btn-danger kx-btn-sm" : "kx-btn kx-btn-primary kx-btn-sm");
    set_attr("dialog", "role", v->role);
    set_hidden("dlgField", !v->field);
    set_hidden("canBtn", !v->cancel);
    kuex_set_value(g_doc, "dlgInput", "");
    if (v->field) set_attr("okBtn", "disabled", "");
    else remove_attr("okBtn", "disabled");
    set_hidden("overlay", 0);
    show_state();
    if (focusables(order) > 0) focus_by_id(order[0]); /* the first focusable element */
}

/* reason: Confirm button / Cancel button / Esc key / Backdrop click. */
static void close_dialog(const char* reason) {
    const Variant* v;
    const char* outcome;
    char status[KX_TEXT_CAP];
    char opener[KX_ID_CAP];
    if (g_open < 0) return;
    v = &k_variants[g_open];
    if (strcmp(reason, "Confirm button") == 0) {
        outcome = v->accepted;
        ++g_accepted;
    } else if (strcmp(reason, "Cancel button") == 0) {
        outcome = "cancelled";
        ++g_cancelled;
    } else {
        outcome = "dismissed";
        ++g_dismissed;
    }
    snprintf(status, sizeof status, "%s dialog: %s", v->kind, outcome);
    kuex_set_text(g_doc, "status", status);
    kuex_set_text(g_doc, "closedBy", reason);
    snprintf(opener, sizeof opener, "%s", g_opener); /* copy it out first: focus() runs the focus handlers */
    g_open = -1;
    set_hidden("overlay", 1);
    show_state();
    focus_by_id(opener); /* the focus goes back to the button that opened the dialog */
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

/* Focus trap: Tab at either end of the cycle wraps to the other end, so the focus never reaches the background. */
static void on_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    const char* order[KX_ORDER_CAP];
    int count;
    int last;
    int index = -1;
    int shift = 0;
    int i;
    (void)user_data;
    if (g_open < 0) return; /* nothing to do while the dialog is closed */
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Escape") == 0) {
        kui_event_prevent_default(event);
        close_dialog("Esc key");
        return;
    }
    if (strcmp(key, "Enter") == 0) {
        /* Enter in the text box: when OK is usable it is a confirm (the way a plain form behaves). */
        if (strcmp(g_current, "dlgInput") == 0 && !has_attr("okBtn", "disabled")) {
            kui_event_prevent_default(event);
            close_dialog("Confirm button");
        }
        return;
    }
    if (strcmp(key, "Tab") != 0) return;
    count = focusables(order);
    if (count == 0) return;
    for (i = 0; i < count; ++i) {
        if (strcmp(g_current, order[i]) == 0) index = i;
    }
    last = count - 1;
    if (kui_event_key_get_modifiers(event, NULL, &shift, NULL, NULL) != KUI_OK) shift = 0;
    if (shift && index <= 0) {
        kui_event_prevent_default(event);
        focus_by_id(order[last]);
    } else if (!shift && (index < 0 || index == last)) {
        kui_event_prevent_default(event);
        focus_by_id(order[0]);
    }
}

/* focusin bubbles to #app / #overlay: remember which element has the focus and show it. */
static void on_focus_in(KuiEvent* event, void* user_data) {
    (void)user_data;
    target_id(event, g_current, sizeof g_current);
    kuex_set_text(g_doc, "focused", g_current[0] ? g_current : "none");
}

/* The focus left: back to none (a focusin right after it, when the focus moves on, writes the new element). */
static void on_focus_out(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_current[0] = '\0';
    kuex_set_text(g_doc, "focused", "none");
}

static void on_open(KuiEvent* event, void* user_data) {
    const int variant = (int)(intptr_t)user_data;
    (void)event;
    open_dialog(variant, k_openers[variant]);
}

static void on_cancel(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    close_dialog("Cancel button");
}

static void on_ok(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    close_dialog("Confirm button");
}

static void on_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    update_ok();
}

/* Click on the backdrop closes the dialog: only when the event target is #overlay itself (a click inside the dialog has
 * an element inside as its target). */
static void on_overlay_click(KuiEvent* event, void* user_data) {
    char id[KX_ID_CAP];
    (void)user_data;
    target_id(event, id, sizeof id);
    if (strcmp(id, "overlay") == 0) close_dialog("Backdrop click");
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

/* The keyboard listener sits on the root element: Esc and Tab are still heard when a click inside the dialog on something
 * that cannot take focus leaves the focus on the page. */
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
    show_state();
    if (kuex_on(g_doc, "app", "focusin", on_focus_in, NULL) || kuex_on(g_doc, "app", "focusout", on_focus_out, NULL) ||
        kuex_on(g_doc, "overlay", "focusin", on_focus_in, NULL) ||
        kuex_on(g_doc, "overlay", "focusout", on_focus_out, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_VARIANTS; ++i) {
        if (kuex_on(g_doc, k_openers[i], "click", on_open, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "canBtn", "click", on_cancel, NULL) || kuex_on(g_doc, "okBtn", "click", on_ok, NULL) ||
           kuex_on(g_doc, "dlgInput", "input", on_input, NULL) || listen_on_root() ||
           kuex_on(g_doc, "overlay", "click", on_overlay_click, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_03_modal",
    "KUI — Modal Dialog",
    800, 600,
    0,
    "native/component/03_modal/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
