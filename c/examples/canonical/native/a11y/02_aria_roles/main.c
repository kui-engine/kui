/* native/a11y/02_aria_roles (C version). Same page (examples/native/a11y/02_aria_roles/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): four small widgets -- tabs (tablist /
 * tab / tabpanel with a roving tabindex; Left / Right / Home / End switch the tab and carry the keyboard focus over), a
 * disclosure button (aria-expanded plus a panel with the hidden attribute), a switch (role=switch + aria-checked, click /
 * Space / Enter toggle it) and a progress bar (role=progressbar + aria-valuenow with -10 / +10 buttons, plus a role=status
 * live region that reads "Upload at N%"). The host changes their aria-* attributes as you use them; after every action it
 * asks the engine for its whole accessibility tree (Accessibility.getFullAXTree, run in-process through
 * kui_devtools_dispatch_command), finds each widget's node by role + name and writes what the engine read -- the tab's
 * selected, the button's expanded, the switch's checked, the progress bar's valueNow / valueMin / valueMax, the status's
 * name (its text) -- into the Accessibility tree on the right. What it shows is not the host's own bookkeeping but the
 * accessibility information the engine worked out from the aria-* attributes.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stdint.h>

#define KX_TAB_COUNT 3
#define KX_ATTR_CAP 16

typedef struct {
    const char* id;
    const char* name;
    const char* panel;
} KxTab;

static const KxTab k_tabs[KX_TAB_COUNT] = {
    {"tabGeneral", "General", "Language, theme and start-up behaviour."},
    {"tabSecurity", "Security", "Password, two-factor sign-in and active sessions."},
    {"tabAdvanced", "Advanced", "Experimental flags and diagnostic logging."},
};

static KuiDocument* g_doc;
static int g_tab;           /* the selected tab */
static int g_progress = 40; /* the progress bar's value (0..100) */
static char g_last[48] = "none";

/* A malloc'd copy of text (NULL when memory runs out). */
static char* copy_text(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/* A growable NUL-terminated string; data stays NULL until something is appended (free() it). */
typedef struct {
    char* data;
    size_t length;
} KxText;

/* Appends length bytes of piece; the piece is dropped when memory runs out. */
static void text_append(KxText* text, const char* piece, size_t length) {
    char* grown = (char*)realloc(text->data, text->length + length + 1);
    if (!grown) return;
    memcpy(grown + text->length, piece, length);
    text->length += length;
    grown[text->length] = '\0';
    text->data = grown;
}

static void text_append_str(KxText* text, const char* piece) {
    text_append(text, piece, strlen(piece));
}

static int str_is(const char* value, const char* expected) {
    return value && strcmp(value, expected) == 0;
}

/* ---- The engine's accessibility tree ------------------------------------------------------------------------------ */
/* The CDP command Accessibility.getFullAXTree, run in-process (no DevTools server). The response holds a flat array
 * nodes in document order (depth first): nodeId counts up from 1, parentId points at the parent element (0 = none) and
 * every object has only string / number / boolean values, no nesting, so the parsing below only finds a key and reads its
 * value. The role none means no accessibility role (a plain div / span). Only the fields this example reads are kept. */
typedef struct {
    char* role;
    char* name;
    int selected;
    int checked;
    int expanded;
    double value_now;
    double value_min;
    double value_max;
} KxAxNode;

/* The response of Accessibility.getFullAXTree, malloc'd (NULL on failure; free() it). */
static char* accessibility_tree_json(void) {
    static const char command[] = "{\"id\":1,\"method\":\"Accessibility.getFullAXTree\",\"params\":{}}";
    size_t capacity = 64 * 1024;
    for (;;) {
        size_t length = 0;
        char* json = (char*)malloc(capacity);
        KuiStatus status;
        if (!json) return NULL;
        status = kui_devtools_dispatch_command(g_doc, command, json, capacity, &length);
        if (status == KUI_OK) return json;
        free(json);
        if (status != KUI_ERR_BUFFER_TOO_SMALL || length + 1 <= capacity) return NULL;
        capacity = length + 1; /* the response did not fit: length is the full size, ask again with room for it */
    }
}

/* Where the raw value after "key": starts in one {...} object's text (NULL when the key is missing). */
static const char* ax_value_start(const char* object, const char* key) {
    char needle[32];
    const char* at;
    snprintf(needle, sizeof needle, "\"%s\":", key);
    at = strstr(object, needle);
    return at ? at + strlen(needle) : NULL;
}

/* A string value, malloc'd and unescaped (\n, \t and \<c>); empty when the key is missing or not a string. */
static char* ax_string(const char* object, const char* key) {
    const char* p = ax_value_start(object, key);
    KxText out = {NULL, 0};
    if (!p || *p != '"') return copy_text("");
    for (++p; *p && *p != '"'; ++p) {
        char c = *p;
        if (c == '\\' && p[1]) {
            ++p;
            c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p;
        }
        text_append(&out, &c, 1);
    }
    return out.data ? out.data : copy_text("");
}

static double ax_number(const char* object, const char* key) {
    const char* p = ax_value_start(object, key);
    return p ? atof(p) : 0.0;
}

static int ax_bool(const char* object, const char* key) {
    const char* p = ax_value_start(object, key);
    return p && strncmp(p, "true", 4) == 0;
}

static void free_nodes(KxAxNode* nodes, size_t count) {
    size_t i;
    for (i = 0; i < count; ++i) {
        free(nodes[i].role);
        free(nodes[i].name);
    }
    free(nodes);
}

/* The whole accessibility tree in nodeId order (document order); free with free_nodes. */
static KxAxNode* read_accessibility_tree(size_t* out_count) {
    static const char marker[] = "{\"nodeId\":";
    char* json = accessibility_tree_json();
    KxAxNode* nodes = NULL;
    size_t count = 0;
    char* at;
    *out_count = 0;
    if (!json) return NULL;
    at = strstr(json, marker);
    while (at) {
        char* next = strstr(at + 1, marker);
        const char saved = next ? *next : '\0';
        KxAxNode node;
        KxAxNode* grown;
        if (next) *next = '\0'; /* the object is [at, next): end it there while it is read */
        node.role = ax_string(at, "role");
        node.name = ax_string(at, "name");
        node.selected = ax_bool(at, "selected");
        node.checked = ax_bool(at, "checked");
        node.expanded = ax_bool(at, "expanded");
        node.value_now = ax_number(at, "valueNow");
        node.value_min = ax_number(at, "valueMin");
        node.value_max = ax_number(at, "valueMax");
        if (next) *next = saved;
        grown = (KxAxNode*)realloc(nodes, (count + 1) * sizeof *nodes);
        if (!grown) {
            free(node.role);
            free(node.name);
            break;
        }
        nodes = grown;
        nodes[count++] = node;
        at = next;
    }
    free(json);
    *out_count = count;
    return nodes;
}

/* ---- The host ----------------------------------------------------------------------------------------------------- */

/* The first node with that role and name (NULL when the tree has none). */
static const KxAxNode* find_node(const KxAxNode* nodes, size_t count, const char* role, const char* name) {
    size_t i;
    for (i = 0; i < count; ++i) {
        if (str_is(nodes[i].role, role) && str_is(nodes[i].name, name)) return &nodes[i];
    }
    return NULL;
}

static void add_line(KxText* text, const char* line) {
    if (text->length) text_append_str(text, "\n");
    text_append_str(text, line);
}

/* The widgets as the engine sees them: one `<role> "<name>": <state>` line each. */
static void render(void) {
    size_t count = 0;
    KxAxNode* nodes = read_accessibility_tree(&count);
    KxText text = {NULL, 0};
    const KxAxNode* node;
    char line[160];
    char live[32];
    char last[64];
    int i;
    for (i = 0; i < KX_TAB_COUNT; ++i) {
        node = find_node(nodes, count, "tab", k_tabs[i].name);
        snprintf(line, sizeof line, "tab \"%s\": %s", k_tabs[i].name,
                 !node ? "(not in the tree)" : node->selected ? "selected" : "not selected");
        add_line(&text, line);
    }
    node = find_node(nodes, count, "button", "Details");
    snprintf(line, sizeof line, "button \"Details\": %s",
             !node ? "(not in the tree)" : node->expanded ? "expanded" : "collapsed");
    add_line(&text, line);
    node = find_node(nodes, count, "switch", "Notifications");
    snprintf(line, sizeof line, "switch \"Notifications\": %s", !node ? "(not in the tree)" : node->checked ? "on" : "off");
    add_line(&text, line);
    node = find_node(nodes, count, "progressbar", "Upload");
    if (node) {
        snprintf(line, sizeof line, "progressbar \"Upload\": %ld of %ld-%ld", lround(node->value_now),
                 lround(node->value_min), lround(node->value_max));
    } else {
        snprintf(line, sizeof line, "progressbar \"Upload\": (not in the tree)");
    }
    add_line(&text, line);
    snprintf(live, sizeof live, "Upload at %d%%", g_progress);
    node = find_node(nodes, count, "status", live);
    if (node) {
        snprintf(line, sizeof line, "status \"%s\"", node->name);
    } else {
        snprintf(line, sizeof line, "status: (not in the tree)");
    }
    add_line(&text, line);
    kuex_set_text(g_doc, "axTree", text.data ? text.data : "");
    snprintf(last, sizeof last, "last: %s", g_last);
    kuex_set_text(g_doc, "last", last);
    free(text.data);
    free_nodes(nodes, count);
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Whether #id's attribute reads "true" now. */
static int attr_is_true(const char* id, const char* name) {
    char value[KX_ATTR_CAP];
    kuex_get_attr(g_doc, id, name, value, sizeof value);
    return strcmp(value, "true") == 0;
}

/* #id gets the hidden attribute (an empty value) or loses it. */
static void set_hidden(const char* id, int hide) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (hide) {
        kui_element_set_attribute(element, "hidden", 0, "", 0);
    } else {
        kui_element_remove_attribute(element, "hidden", 0);
    }
    kui_element_release(element);
}

static void focus_id(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_focus(element);
    kui_element_release(element);
}

/* Selects tab <index>: aria-selected, the roving tabindex, the panel text and its aria-labelledby change together; with
 * focus set the keyboard focus moves to the new tab. */
static void select_tab(int index, int focus) {
    int i;
    g_tab = index;
    for (i = 0; i < KX_TAB_COUNT; ++i) {
        set_attr(k_tabs[i].id, "aria-selected", i == index ? "true" : "false");
        set_attr(k_tabs[i].id, "tabindex", i == index ? "0" : "-1");
    }
    kuex_set_text(g_doc, "tabpanel", k_tabs[index].panel);
    set_attr("tabpanel", "aria-labelledby", k_tabs[index].id);
    if (focus) focus_id(k_tabs[index].id);
    snprintf(g_last, sizeof g_last, "selected tab %s", k_tabs[index].name);
    render();
}

static void toggle_details(void) {
    const int open = !attr_is_true("discBtn", "aria-expanded");
    set_attr("discBtn", "aria-expanded", open ? "true" : "false");
    set_hidden("discPanel", !open);
    snprintf(g_last, sizeof g_last, "%s", open ? "details expanded" : "details collapsed");
    render();
}

static void toggle_switch(void) {
    const int on = !attr_is_true("sw", "aria-checked");
    set_attr("sw", "aria-checked", on ? "true" : "false");
    kuex_set_text(g_doc, "swLabel", on ? "Notifications: on" : "Notifications: off");
    snprintf(g_last, sizeof g_last, "%s", on ? "notifications on" : "notifications off");
    render();
}

static void change_progress(int delta) {
    char value[16];
    char width[16];
    char live[32];
    const int next = g_progress + delta < 0 ? 0 : g_progress + delta > 100 ? 100 : g_progress + delta;
    g_progress = next;
    snprintf(value, sizeof value, "%d", next);
    snprintf(width, sizeof width, "%d%%", next);
    snprintf(live, sizeof live, "Upload at %d%%", next);
    set_attr("bar", "aria-valuenow", value);
    kuex_set_style(g_doc, "barFill", "width", width);
    kuex_set_text(g_doc, "live", live);
    snprintf(g_last, sizeof g_last, "upload %d%%", next);
    render();
}

static void on_tab(KuiEvent* event, void* user_data) {
    (void)event;
    select_tab((int)(intptr_t)user_data, 0);
}

/* Tabs by keyboard: Left / Right cycle, Home / End jump to the ends, and the focus goes to the new tab (roving tabindex:
 * only the selected one is in the Tab order). */
static void on_tablist_key(KuiEvent* event, void* user_data) {
    char key[32];
    size_t length = 0;
    int next = -1;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    if (strcmp(key, "ArrowRight") == 0) {
        next = (g_tab + 1) % KX_TAB_COUNT;
    } else if (strcmp(key, "ArrowLeft") == 0) {
        next = (g_tab + KX_TAB_COUNT - 1) % KX_TAB_COUNT;
    } else if (strcmp(key, "Home") == 0) {
        next = 0;
    } else if (strcmp(key, "End") == 0) {
        next = KX_TAB_COUNT - 1;
    }
    if (next < 0) return;
    kui_event_prevent_default(event);
    select_tab(next, 1);
}

static void on_details(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggle_details();
}

static void on_switch(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggle_switch();
}

static void on_switch_key(KuiEvent* event, void* user_data) {
    char key[32];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    if (strcmp(key, " ") == 0 || strcmp(key, "Enter") == 0) {
        kui_event_prevent_default(event);
        toggle_switch();
    }
}

static void on_dec(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    change_progress(-10);
}

static void on_inc(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    change_progress(10);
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
    render();
    for (i = 0; i < KX_TAB_COUNT; ++i) {
        if (kuex_on(g_doc, k_tabs[i].id, "click", on_tab, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "tablist", "keydown", on_tablist_key, NULL) ||
           kuex_on(g_doc, "discBtn", "click", on_details, NULL) ||
           kuex_on(g_doc, "sw", "click", on_switch, NULL) ||
           kuex_on(g_doc, "sw", "keydown", on_switch_key, NULL) ||
           kuex_on(g_doc, "decBtn", "click", on_dec, NULL) ||
           kuex_on(g_doc, "incBtn", "click", on_inc, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_a11y_02_aria_roles",
    "KUI — ARIA Roles",
    800, 600,
    0,
    "native/a11y/02_aria_roles/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
