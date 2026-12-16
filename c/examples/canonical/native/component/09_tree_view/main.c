/* native/component/09_tree_view (C version). Same page (examples/native/component/09_tree_view/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a tree view component (ARIA tree
 * pattern). The host holds the node data of a project file tree (14 nodes in depth-first order, each with a name, a parent and
 * whether it is a folder) and the expanded state of every folder. After every change the visible rows (the nodes whose
 * ancestors are all expanded) are drawn again as a flat list of role="treeitem": aria-level is the depth, the indent is an
 * inline padding-left, a folder carries aria-expanded and an arrow that changes with it (right-pointing = collapsed, down-
 * pointing = expanded), the selected row gets .sel and aria-selected="true", and only one row of the whole tree has
 * tabindex="0" (the selected row, or the first row when nothing is selected). A click selects a row (a folder is expanded /
 * collapsed at the same time); the keyboard follows the ARIA tree model with one keydown listener on #tree (event delegation:
 * the target's nearest .node carries the data-id): Up / Down move the selection, Right expands a collapsed folder and enters the
 * first child of an expanded one, Left collapses an expanded folder and otherwise goes back to the parent, Home / End jump to
 * the two ends, Enter or Space expand / collapse a folder and "open" a file. Expand all / Collapse all sit on the right. Drawing
 * the tree again destroys the row that was clicked or had the key pressed, so after every draw the focus is handed to the newly
 * selected row. The State card on the right reads back the path of the selected node, how many folders are expanded, the number of
 * visible rows and the last action.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_ID_CAP 16     /* a data-id value is a node index */
#define KX_KEY_CAP 32
#define KX_TEXT_CAP 256
#define KX_PATH_CAP 16   /* the tree is far shallower than this */
#define KX_HTML_CAP 8192 /* 14 rows of about 330 bytes at most */

typedef struct Node {
    const char* name;
    int parent; /* -1 = root */
    int folder;
} Node;

/* Depth-first order: a parent always comes before its children. */
static const Node k_nodes[] = {
    {"kui", -1, 1},             /* 0 */
    {"include", 0, 1},          /* 1 */
    {"kui.h", 1, 0},            /* 2 */
    {"element.h", 1, 0},        /* 3 */
    {"src", 0, 1},              /* 4 */
    {"layout", 4, 1},           /* 5 */
    {"flex_layout.cpp", 5, 0},  /* 6 */
    {"block_layout.cpp", 5, 0}, /* 7 */
    {"paint", 4, 1},            /* 8 */
    {"painter.cpp", 8, 0},      /* 9 */
    {"display_list.cpp", 8, 0}, /* 10 */
    {"tests", 0, 1},            /* 11 */
    {"test_layout.cpp", 11, 0}, /* 12 */
    {"README.md", 0, 0},        /* 13 */
};
#define KX_NODE_COUNT ((int)(sizeof k_nodes / sizeof k_nodes[0]))

static KuiDocument* g_doc;
static int g_expanded[KX_NODE_COUNT];
static int g_selected = -1;
static char g_last[KX_TEXT_CAP] = "none";

/* snprintf at an offset: appends to buf and keeps pos inside the buffer (the text is cut, never overrun). */
static void put(char* buf, size_t capacity, size_t* pos, const char* format, ...) {
    va_list args;
    int written;
    if (*pos >= capacity) return;
    va_start(args, format);
    written = vsnprintf(buf + *pos, capacity - *pos, format, args);
    va_end(args);
    if (written < 0) return;
    *pos += (size_t)written;
    if (*pos >= capacity) *pos = capacity - 1;
}

static int level_of(int node) {
    int depth = 1;
    int p;
    for (p = k_nodes[node].parent; p >= 0; p = k_nodes[p].parent) ++depth;
    return depth;
}

/* Whether every ancestor of node is expanded. */
static int is_visible(int node) {
    int p;
    for (p = k_nodes[node].parent; p >= 0; p = k_nodes[p].parent) {
        if (!g_expanded[p]) return 0;
    }
    return 1;
}

/* The visible nodes in tree order. Returns how many there are (the root is always visible, so at least one). */
static int visible_rows(int* rows) {
    int count = 0;
    int i;
    for (i = 0; i < KX_NODE_COUNT; ++i) {
        if (is_visible(i)) rows[count++] = i;
    }
    return count;
}

/* The path from the root to node, names joined with " / " (the root included). */
static void path_of(int node, char* buf, size_t capacity) {
    int chain[KX_PATH_CAP];
    int count = 0;
    int i;
    size_t pos = 0;
    for (i = node; i >= 0 && count < KX_PATH_CAP; i = k_nodes[i].parent) chain[count++] = i;
    if (capacity == 0) return;
    buf[0] = '\0';
    for (i = count - 1; i >= 0; --i) put(buf, capacity, &pos, "%s%s", i == count - 1 ? "" : " / ", k_nodes[chain[i]].name);
}

/* Draw the whole tree again; focus_node >= 0 hands the focus to that row (the row that was just clicked / had the key pressed
 * has been drawn away). */
static void render(int focus_node) {
    int rows[KX_NODE_COUNT];
    const int row_count = visible_rows(rows);
    const int current = g_selected >= 0 && is_visible(g_selected) ? g_selected : rows[0];
    char html[KX_HTML_CAP];
    char text[KX_TEXT_CAP];
    size_t pos = 0;
    int opened = 0;
    int folders = 0;
    int r;
    int i;

    html[0] = '\0';
    for (r = 0; r < row_count; ++r) {
        const int index = rows[r];
        const Node* node = &k_nodes[index];
        const int selected = index == g_selected;
        const int depth = level_of(index);
        put(html, sizeof html, &pos, "<div class=\"node %s%s\" role=\"treeitem\" aria-level=\"%d\"",
            node->folder ? "folder" : "file", selected ? " sel" : "", depth);
        if (node->folder) put(html, sizeof html, &pos, " aria-expanded=\"%s\"", g_expanded[index] ? "true" : "false");
        put(html, sizeof html, &pos, " aria-selected=\"%s\" tabindex=\"%s\" data-id=\"%d\" style=\"padding-left: %dpx\">",
            selected ? "true" : "false", index == current ? "0" : "-1", index, 8 + (depth - 1) * 18);
        /* the arrow: U+25BC (expanded) / U+25B6 (collapsed), a file has none */
        put(html, sizeof html, &pos, "<span class=\"arr\">%s</span>",
            node->folder ? (g_expanded[index] ? "\xE2\x96\xBC" : "\xE2\x96\xB6") : "");
        put(html, sizeof html, &pos, "<span class=\"%s\"></span><span class=\"nm\">%s</span></div>",
            node->folder ? "ico-folder" : "ico-file", node->name);
    }
    kuex_set_inner_html(g_doc, "tree", html);

    for (i = 0; i < KX_NODE_COUNT; ++i) {
        if (k_nodes[i].folder) {
            ++folders;
            if (g_expanded[i]) ++opened;
        }
    }
    if (g_selected >= 0) path_of(g_selected, text, sizeof text);
    else snprintf(text, sizeof text, "none");
    kuex_set_text(g_doc, "sel", text);
    snprintf(text, sizeof text, "%d of %d folders", opened, folders);
    kuex_set_text(g_doc, "expInfo", text);
    if (row_count == 1) snprintf(text, sizeof text, "1 row");
    else snprintf(text, sizeof text, "%d rows", row_count);
    kuex_set_text(g_doc, "visInfo", text);
    kuex_set_text(g_doc, "last", g_last);

    if (focus_node >= 0) {
        KuiElement* tree = kuex_by_id(g_doc, "tree");
        if (tree) {
            KuiElement* row = NULL;
            char selector[48];
            snprintf(selector, sizeof selector, ".node[data-id=\"%d\"]", focus_node);
            if (kui_element_query_selector(tree, selector, 0, &row) == KUI_OK && row) {
                kui_element_focus(row);
                kui_element_release(row);
            }
            kui_element_release(tree);
        }
    }
}

/* Select node, write the last action and draw again (the focus goes to the selected row). */
static void select_node(int node, const char* how) {
    g_selected = node;
    snprintf(g_last, sizeof g_last, "%s", how);
    render(node);
}

/* select_node with the action "<verb><name of the node>" (select X / expand X / collapse X). */
static void select_as(int node, const char* verb, const char* name) {
    char how[KX_TEXT_CAP];
    snprintf(how, sizeof how, "%s%s", verb, name);
    select_node(node, how);
}

static void go_to(int node) {
    select_as(node, "select ", k_nodes[node].name);
}

static void toggle(int node) {
    g_expanded[node] = !g_expanded[node];
    select_as(node, g_expanded[node] ? "expand " : "collapse ", k_nodes[node].name);
}

/* The node of the event target's nearest .node (its data-id); fallback when the target is not an element, has no such
 * ancestor, or the ancestor has no usable data-id. The handles are released before the caller draws the tree again. */
static int node_of(KuiEvent* event, int fallback) {
    KuiElement* target = NULL;
    KuiElement* row = NULL;
    int node = fallback;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return fallback;
    if (kui_element_closest(target, ".node", 0, &row) == KUI_OK && row) {
        char value[KX_ID_CAP];
        size_t length = 0;
        int has = 0;
        value[0] = '\0';
        if (kui_element_has_attribute(row, "data-id", 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(row, "data-id", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0' && parsed >= 0 && parsed < KX_NODE_COUNT) node = (int)parsed;
        }
        kui_element_release(row);
    }
    kui_element_release(target);
    return node;
}

/* The ARIA tree keyboard model; a key that was handled gets preventDefault. */
static void on_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    int rows[KX_NODE_COUNT];
    const int row_count = visible_rows(rows);
    const int cur = node_of(event, g_selected >= 0 && is_visible(g_selected) ? g_selected : rows[0]);
    const Node* node = &k_nodes[cur];
    int pos = 0;
    int handled = 1;
    int i;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    for (i = 0; i < row_count; ++i) {
        if (rows[i] == cur) pos = i;
    }
    if (strcmp(key, "ArrowDown") == 0) {
        if (pos + 1 < row_count) go_to(rows[pos + 1]);
    } else if (strcmp(key, "ArrowUp") == 0) {
        if (pos > 0) go_to(rows[pos - 1]);
    } else if (strcmp(key, "Home") == 0) {
        go_to(rows[0]);
    } else if (strcmp(key, "End") == 0) {
        go_to(rows[row_count - 1]);
    } else if (strcmp(key, "ArrowRight") == 0) {
        if (node->folder && !g_expanded[cur]) toggle(cur);
        else if (node->folder && pos + 1 < row_count) go_to(rows[pos + 1]);
    } else if (strcmp(key, "ArrowLeft") == 0) {
        if (node->folder && g_expanded[cur]) toggle(cur);
        else if (node->parent >= 0) go_to(node->parent);
    } else if (strcmp(key, "Enter") == 0 || strcmp(key, " ") == 0) {
        if (node->folder) {
            toggle(cur);
        } else {
            char path[KX_TEXT_CAP];
            path_of(cur, path, sizeof path);
            select_as(cur, "open ", path);
        }
    } else {
        handled = 0;
    }
    if (handled) kui_event_prevent_default(event);
}

/* Click a row: select it, a folder is expanded / collapsed at the same time. */
static void on_tree_click(KuiEvent* event, void* user_data) {
    const int node = node_of(event, -1);
    (void)user_data;
    if (node < 0) return;
    if (k_nodes[node].folder) toggle(node);
    else go_to(node);
}

static void on_expand_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_NODE_COUNT; ++i) g_expanded[i] = k_nodes[i].folder;
    snprintf(g_last, sizeof g_last, "expand all");
    render(-1);
}

static void on_collapse_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_NODE_COUNT; ++i) g_expanded[i] = 0;
    if (g_selected >= 0) g_selected = 0; /* the selected row was hidden by the collapse: back to the root, which is still visible */
    snprintf(g_last, sizeof g_last, "collapse all");
    render(-1);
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
    g_expanded[0] = 1; /* kui */
    g_expanded[4] = 1; /* src */
    g_expanded[5] = 1; /* layout */
    render(-1);
    return kuex_on(g_doc, "tree", "click", on_tree_click, NULL) || kuex_on(g_doc, "tree", "keydown", on_key, NULL) ||
           kuex_on(g_doc, "expandAll", "click", on_expand_all, NULL) ||
           kuex_on(g_doc, "collapseAll", "click", on_collapse_all, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_09_tree_view",
    "KUI — Tree View",
    800, 600,
    0,
    "native/component/09_tree_view/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
