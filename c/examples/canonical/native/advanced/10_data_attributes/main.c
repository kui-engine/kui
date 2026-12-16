/* native/advanced/10_data_attributes (C version). Same page (examples/native/advanced/10_data_attributes/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): the status
 * (data-status), priority (data-priority) and owner (data-owner) of three task cards live in their data-* attributes, and
 * the page's attribute selectors follow them (edge colour by status, a red badge for priority 3, a dashed badge without a
 * data-owner, an accent outline on the card with data-selected). Clicking a card selects it (the host moves data-selected
 * over) and the Inspector on the right reads its data-* attributes back with getAttribute / hasAttribute; four buttons
 * change them with setAttribute / removeAttribute: next status (todo -> doing -> done -> todo), raise priority
 * (1 -> 2 -> 3 -> 1), assign to "you", clear the owner. After every change the badges on the card are read from the
 * attributes again, and every change is logged.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_TASK_COUNT 3
#define KX_LOG_LINES 6
#define KX_LOG_LEN 80
#define KX_ATTR_CAP 64

static KuiDocument* g_doc;
static int g_selected = 2; /* the selected task (1..3); the page loads with data-selected on task2 */
static int g_seq = 1;      /* running number of the log lines (#1 start) */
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

/* "task<index>" / "<prefix><index>" (st1, pr2, ow3): the ids the page gives its elements. */
static void numbered_id(const char* prefix, int index, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%s%d", prefix, index);
}

static void set_text_n(const char* prefix, int index, const char* text) {
    char id[16];
    numbered_id(prefix, index, id, sizeof id);
    kuex_set_text(g_doc, id, text);
}

/* Task <index>'s attribute value now (empty when it is not set). */
static void task_attr(int index, const char* name, char* buf, size_t capacity) {
    char id[16];
    numbered_id("task", index, id, sizeof id);
    kuex_get_attr(g_doc, id, name, buf, capacity);
}

/* hasAttribute on task <index>. */
static int task_has_attr(int index, const char* name) {
    char id[16];
    KuiElement* element;
    int has = 0;
    numbered_id("task", index, id, sizeof id);
    element = kuex_by_id(g_doc, id);
    if (!element) return 0;
    if (kui_element_has_attribute(element, name, 0, &has) != KUI_OK) has = 0;
    kui_element_release(element);
    return has;
}

static void task_set_attr(int index, const char* name, const char* value) {
    char id[16];
    KuiElement* element;
    numbered_id("task", index, id, sizeof id);
    element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void task_remove_attr(int index, const char* name) {
    char id[16];
    KuiElement* element;
    numbered_id("task", index, id, sizeof id);
    element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

/* The badges on a task card: status, priority and owner, all read from the data-* attributes (no data-owner is written as
 * unassigned). */
static void render_task(int index) {
    char value[KX_ATTR_CAP];
    char text[KX_ATTR_CAP + 8];
    task_attr(index, "data-status", value, sizeof value);
    set_text_n("st", index, value);
    task_attr(index, "data-priority", value, sizeof value);
    snprintf(text, sizeof text, "P%s", value);
    set_text_n("pr", index, text);
    if (task_has_attr(index, "data-owner")) {
        task_attr(index, "data-owner", value, sizeof value);
        snprintf(text, sizeof text, "@%s", value);
    } else {
        snprintf(text, sizeof text, "unassigned");
    }
    set_text_n("ow", index, text);
}

/* One Inspector row: the selected task's attribute, or (not set) when hasAttribute is false. */
static void show_attr(const char* id, const char* name) {
    char value[KX_ATTR_CAP];
    if (task_has_attr(g_selected, name)) {
        task_attr(g_selected, name, value, sizeof value);
    } else {
        snprintf(value, sizeof value, "(not set)");
    }
    kuex_set_text(g_doc, id, value);
}

/* Inspector: the selected task's three data-* attributes. */
static void inspect(void) {
    char name[16];
    numbered_id("task", g_selected, name, sizeof name);
    kuex_set_text(g_doc, "selName", name);
    show_attr("inStatus", "data-status");
    show_attr("inPriority", "data-priority");
    show_attr("inOwner", "data-owner");
}

/* After an attribute changed: redraw the selected task's badges, update the Inspector and log one line. */
static void changed(const char* reason) {
    char line[96];
    render_task(g_selected);
    inspect();
    snprintf(line, sizeof line, "task%d: %s", g_selected, reason);
    push_log(line);
}

static void select_task(int index) {
    char reason[32];
    if (index == g_selected) return;
    task_remove_attr(g_selected, "data-selected");
    g_selected = index;
    task_set_attr(index, "data-selected", "true");
    inspect();
    snprintf(reason, sizeof reason, "select task%d", index);
    push_log(reason);
}

static void on_task(KuiEvent* event, void* user_data) {
    (void)event;
    select_task((int)(intptr_t)user_data);
}

/* Next status: todo -> doing -> done -> todo. */
static void on_next(KuiEvent* event, void* user_data) {
    char status[KX_ATTR_CAP];
    char reason[48];
    const char* next;
    (void)event;
    (void)user_data;
    task_attr(g_selected, "data-status", status, sizeof status);
    next = strcmp(status, "todo") == 0 ? "doing" : strcmp(status, "doing") == 0 ? "done" : "todo";
    task_set_attr(g_selected, "data-status", next);
    snprintf(reason, sizeof reason, "data-status = %s", next);
    changed(reason);
}

/* Raise priority: 1 -> 2 -> 3 -> 1. */
static void on_raise(KuiEvent* event, void* user_data) {
    char priority[KX_ATTR_CAP];
    char reason[48];
    const char* next;
    (void)event;
    (void)user_data;
    task_attr(g_selected, "data-priority", priority, sizeof priority);
    next = strcmp(priority, "1") == 0 ? "2" : strcmp(priority, "2") == 0 ? "3" : "1";
    task_set_attr(g_selected, "data-priority", next);
    snprintf(reason, sizeof reason, "data-priority = %s", next);
    changed(reason);
}

static void on_assign(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    task_set_attr(g_selected, "data-owner", "you");
    changed("data-owner = you");
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    task_remove_attr(g_selected, "data-owner");
    changed("removed data-owner");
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
    inspect();
    for (i = 1; i <= KX_TASK_COUNT; ++i) {
        char id[16];
        numbered_id("task", i, id, sizeof id);
        if (kuex_on(g_doc, id, "click", on_task, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "nextBtn", "click", on_next, NULL) ||
           kuex_on(g_doc, "raiseBtn", "click", on_raise, NULL) ||
           kuex_on(g_doc, "assignBtn", "click", on_assign, NULL) ||
           kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_10_data_attributes",
    "KUI — Data Attributes",
    800, 600,
    0,
    "native/advanced/10_data_attributes/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
