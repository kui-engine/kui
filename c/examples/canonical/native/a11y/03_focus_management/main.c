/* native/a11y/03_focus_management (C version). Same page (examples/native/a11y/03_focus_management/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): the form on the left
 * (Name / Email text boxes, Open dialog / Focus Email buttons) and three Tab stops (tabindex 0 / -1 / 0); the Focus tracker
 * on the right is updated by focusin events (they bubble): the element that has the focus (its id), the last 6 focus stops
 * joined into a path, the dialog state, and whether the background #app carries aria-hidden. Focus Email moves the focus
 * from code with focus(); the tabindex=-1 stop takes focus on a click or from a script and Tab skips it. Open dialog shows
 * the modal dialog (#overlay loses hidden, #app gets aria-hidden="true", the focus moves to the first text box inside and
 * the element that had it before is remembered as "restore to"); the keydown listener on #overlay is the focus trap: Tab on
 * the last focusable element goes back to the first, Shift+Tab on the first goes to the last (both preventDefault); Esc /
 * Cancel / Save close the dialog, take aria-hidden off and give the focus back to the element that opened it (Save first
 * writes the name from the dialog into the Name text box). While the focus moves by keyboard the page draws a
 * :focus-visible ring, a mouse click does not.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_PATH_LENGTH 6
#define KX_DIALOG_COUNT 3
#define KX_ID_CAP 64 /* the page's ids are short; an id that does not fit is not a focus stop this host tracks */

static const char* const k_dialog_order[KX_DIALOG_COUNT] = {"dlgName", "dlgCancel", "dlgSave"}; /* Tab order in the dialog */

static KuiDocument* g_doc;
static char g_current[KX_ID_CAP];              /* id of the element focusin saw last ("" before any) */
static char g_path[KX_PATH_LENGTH][KX_ID_CAP]; /* the most recent focus stops */
static int g_path_count;
static char g_restore[KX_ID_CAP]; /* who gets the focus back when the dialog closes */
static int g_open;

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

static void show_state(void) {
    char text[32];
    kuex_set_text(g_doc, "dialogState", g_open ? "open (Tab is trapped)" : "closed");
    snprintf(text, sizeof text, "aria-hidden: %s", has_attr("app", "aria-hidden") ? "yes" : "no");
    kuex_set_text(g_doc, "bgState", text);
    kuex_set_text(g_doc, "restore", g_restore[0] ? g_restore : "-");
}

/* focusin: remember the focus, append it to the path (the same element focused twice in a row counts once, only the most
 * recent KX_PATH_LENGTH stops stay). */
static void on_focus_in(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    char id[KX_ID_CAP];
    char joined[KX_PATH_LENGTH * (KX_ID_CAP + 3) + 1];
    size_t length = 0;
    size_t used = 0;
    int i;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    id[0] = '\0';
    if (kui_element_get_attribute(target, "id", 0, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
    id[sizeof id - 1] = '\0';
    kui_element_release(target);
    if (!id[0]) return;
    snprintf(g_current, sizeof g_current, "%s", id);
    kuex_set_text(g_doc, "focusNow", id);
    if (g_path_count == 0 || strcmp(g_path[g_path_count - 1], id) != 0) {
        if (g_path_count == KX_PATH_LENGTH) {
            for (i = 1; i < KX_PATH_LENGTH; ++i) memcpy(g_path[i - 1], g_path[i], sizeof g_path[i]);
            g_path_count--;
        }
        snprintf(g_path[g_path_count], sizeof g_path[g_path_count], "%s", id);
        g_path_count++;
    }
    joined[0] = '\0';
    for (i = 0; i < g_path_count; ++i) {
        used += (size_t)snprintf(joined + used, sizeof joined - used, "%s%s", i ? " > " : "", g_path[i]);
    }
    kuex_set_text(g_doc, "path", joined);
}

static void open_dialog(void) {
    snprintf(g_restore, sizeof g_restore, "%s", g_current[0] ? g_current : "openBtn");
    g_open = 1;
    remove_attr("overlay", "hidden");
    set_attr("app", "aria-hidden", "true");
    focus_by_id("dlgName");
    show_state();
}

static void close_dialog(void) {
    g_open = 0;
    set_attr("overlay", "hidden", "");
    remove_attr("app", "aria-hidden");
    focus_by_id(g_restore);
    show_state();
}

/* Focus trap: Tab at either end of the dialog's order wraps to the other end, so the focus never reaches the background. */
static void on_dialog_key_down(KuiEvent* event, void* user_data) {
    char name[32];
    size_t length = 0;
    int shift = 0;
    int index = -1;
    int i;
    (void)user_data;
    name[0] = '\0';
    if (kui_event_key_get_key(event, name, sizeof name, &length) != KUI_OK) name[0] = '\0';
    if (strcmp(name, "Escape") == 0) {
        kui_event_prevent_default(event);
        close_dialog();
        return;
    }
    if (strcmp(name, "Tab") != 0) return;
    for (i = 0; i < KX_DIALOG_COUNT; ++i) {
        if (strcmp(g_current, k_dialog_order[i]) == 0) index = i;
    }
    if (kui_event_key_get_modifiers(event, NULL, &shift, NULL, NULL) != KUI_OK) shift = 0;
    if (shift && index <= 0) {
        kui_event_prevent_default(event);
        focus_by_id(k_dialog_order[KX_DIALOG_COUNT - 1]);
    } else if (!shift && index == KX_DIALOG_COUNT - 1) {
        kui_event_prevent_default(event);
        focus_by_id(k_dialog_order[0]);
    }
}

static void on_focus_email(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    focus_by_id("email");
}

static void on_open(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    open_dialog();
}

static void on_cancel(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    close_dialog();
}

/* Save: the name typed in the dialog goes into the Name text box, then the dialog closes. */
static void on_save(KuiEvent* event, void* user_data) {
    KuiElement* source = kuex_by_id(g_doc, "dlgName");
    char* value = kuex_value_dup(source);
    (void)event;
    (void)user_data;
    if (source) kui_element_release(source);
    kuex_set_value(g_doc, "name", value ? value : "");
    free(value);
    close_dialog();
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
    show_state();
    /* focusin bubbles: one listener on #app and one on #overlay hear the focus changes of everything inside. */
    return kuex_on(g_doc, "app", "focusin", on_focus_in, NULL) ||
           kuex_on(g_doc, "overlay", "focusin", on_focus_in, NULL) ||
           kuex_on(g_doc, "overlay", "keydown", on_dialog_key_down, NULL) ||
           kuex_on(g_doc, "focusEmailBtn", "click", on_focus_email, NULL) ||
           kuex_on(g_doc, "openBtn", "click", on_open, NULL) ||
           kuex_on(g_doc, "dlgCancel", "click", on_cancel, NULL) ||
           kuex_on(g_doc, "dlgSave", "click", on_save, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_a11y_03_focus_management",
    "KUI — Focus Management",
    800, 600,
    0,
    "native/a11y/03_focus_management/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
