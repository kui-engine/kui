/* native/component/05_breadcrumb (C version). Same page (examples/native/component/05_breadcrumb/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a breadcrumb navigation component. The
 * host holds a small site tree (15 nodes, each with a name and a parent) and one variable, the node the page is on. The path
 * (from the root to the current page) and the sub-categories of the current page are worked out from the tree again after
 * every move and drawn again: the same path is drawn in three styles (slash / arrow / pill) - every segment except the
 * current page is a <button class="crumb" data-node="index"> (click it to go back to that level), and the current page is
 * plain text with aria-current="page". Clicks use event delegation: the three <nav> elements and the sub-category container
 * each carry one click listener, the target's nearest .crumb / .child is looked up and its data-node is the node to go to
 * (the event target is checked before it is used). The page area below shows the title of the current page, the number of
 * sub-categories and the sub-category buttons (a leaf says "Nothing below this level."); Up one level goes back to the parent
 * (disabled on the root). After every move the focus goes to the page title (tabindex=-1), because the button that was just
 * clicked has been drawn away. The State card on the right reads back the path, the current page, the depth (the root is 0)
 * and the last move (`crumb: X` / `child: X` / `up: X`).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_PATH_CAP 16 /* the tree is far shallower than this */
#define KX_ID_CAP 16   /* a data-node value is a node index */
#define KX_TEXT_CAP 256
#define KX_HTML_CAP 2048

typedef struct Node {
    const char* name;
    int parent; /* -1 = root */
} Node;

/* The site tree: Home has three parts (Products / Support / About), Products has one more level, Headphones has the leaves. */
static const Node k_tree[] = {
    {"Home", -1},       /* 0 */
    {"Products", 0},    /* 1 */
    {"Electronics", 1}, /* 2 */
    {"Headphones", 2},  /* 3 */
    {"Wireless", 3},    /* 4 */
    {"Wired", 3},       /* 5 */
    {"Studio", 3},      /* 6 */
    {"Cameras", 2},     /* 7 */
    {"Laptops", 2},     /* 8 */
    {"Books", 1},       /* 9 */
    {"Garden", 1},      /* 10 */
    {"Support", 0},     /* 11 */
    {"Docs", 11},       /* 12 */
    {"Contact", 11},    /* 13 */
    {"About", 0},       /* 14 */
};
#define KX_NODE_COUNT ((int)(sizeof k_tree / sizeof k_tree[0]))

/* What one delegated click listener looks for, and what the Last move says when it finds it. */
typedef struct Delegate {
    const char* selector;
    const char* how;
} Delegate;

static Delegate g_crumb = {".crumb", "crumb"};
static Delegate g_child = {".child", "child"};

static KuiDocument* g_doc;
static int g_current = 3; /* the node the page is on (start: Home / Products / Electronics / Headphones) */
static char g_last[KX_TEXT_CAP] = "none";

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

/* The path from the root to node, root first. Returns how many nodes it holds. */
static int path_to(int node, int* path) {
    int count = 0;
    int i;
    int j;
    for (i = node; i >= 0 && count < KX_PATH_CAP; i = k_tree[i].parent) path[count++] = i;
    for (i = 0, j = count - 1; i < j; ++i, --j) {
        const int swap = path[i];
        path[i] = path[j];
        path[j] = swap;
    }
    return count;
}

/* The children of node, in tree order. Returns how many there are. */
static int children_of(int node, int* kids) {
    int count = 0;
    int i;
    for (i = 0; i < KX_NODE_COUNT; ++i) {
        if (k_tree[i].parent == node) kids[count++] = i;
    }
    return count;
}

/* The markup of one path: every segment but the last is a clickable .crumb button followed by the separator, the last one is
 * the .cur text with aria-current="page". */
static void crumbs_html(char* html, size_t capacity, const int* path, int count, const char* separator) {
    size_t pos = 0;
    int i;
    html[0] = '\0';
    for (i = 0; i < count; ++i) {
        const char* name = k_tree[path[i]].name;
        if (i + 1 < count) {
            put(html, capacity, &pos, "<button class=\"crumb\" type=\"button\" data-node=\"%d\">%s</button>", path[i], name);
            put(html, capacity, &pos, "<span class=\"sep\" aria-hidden=\"true\">%s</span>", separator);
        } else {
            put(html, capacity, &pos, "<span class=\"cur\" aria-current=\"page\">%s</span>", name);
        }
    }
}

static void render(void) {
    int path[KX_PATH_CAP];
    int kids[KX_NODE_COUNT];
    const int path_len = path_to(g_current, path);
    const int kid_count = children_of(g_current, kids);
    char html[KX_HTML_CAP];
    char location[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    size_t pos = 0;
    int i;

    crumbs_html(html, sizeof html, path, path_len, "/");
    kuex_set_inner_html(g_doc, "bcStandard", html);
    crumbs_html(html, sizeof html, path, path_len, "\xE2\x80\xBA"); /* the arrow separator, U+203A */
    kuex_set_inner_html(g_doc, "bcArrow", html);
    crumbs_html(html, sizeof html, path, path_len, "\xE2\x80\xBA");
    kuex_set_inner_html(g_doc, "bcPill", html);

    location[0] = '\0';
    for (i = 0; i < path_len; ++i) put(location, sizeof location, &pos, "%s%s", i ? " / " : "", k_tree[path[i]].name);
    kuex_set_text(g_doc, "pageTitle", k_tree[g_current].name);
    if (kid_count == 0) snprintf(text, sizeof text, "No sub-categories");
    else snprintf(text, sizeof text, "%d %s", kid_count, kid_count == 1 ? "sub-category" : "sub-categories");
    kuex_set_text(g_doc, "pageText", text);

    if (kid_count == 0) {
        snprintf(html, sizeof html, "<span class=\"empty\">Nothing below this level.</span>");
    } else {
        pos = 0;
        html[0] = '\0';
        for (i = 0; i < kid_count; ++i) {
            put(html, sizeof html, &pos, "<button class=\"kx-btn kx-btn-sm child\" type=\"button\" data-node=\"%d\">%s</button>",
                kids[i], k_tree[kids[i]].name);
        }
    }
    kuex_set_inner_html(g_doc, "children", html);

    if (k_tree[g_current].parent < 0) set_attr("upBtn", "disabled", "");
    else remove_attr("upBtn", "disabled");

    kuex_set_text(g_doc, "location", location);
    kuex_set_text(g_doc, "current", k_tree[g_current].name);
    snprintf(text, sizeof text, "%d", path_len - 1);
    kuex_set_text(g_doc, "depth", text);
    kuex_set_text(g_doc, "last", g_last);
}

static void navigate(int node, const char* how) {
    if (node < 0 || node >= KX_NODE_COUNT) return;
    g_current = node;
    snprintf(g_last, sizeof g_last, "%s: %s", how, k_tree[node].name);
    render();
    focus_by_id("pageTitle"); /* the button that was just clicked has been drawn away: the focus goes to the new page's title */
}

/* Event delegation: the target's nearest selector match (.crumb / .child) carries the data-node to go to. Returns -1 when
 * the target has no such ancestor, or the ancestor has no usable data-node. */
static int delegated_node(KuiEvent* event, const char* selector) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    char value[KX_ID_CAP];
    size_t length = 0;
    int has = 0;
    int node = -1;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return -1;
    if (kui_element_closest(target, selector, 0, &hit) == KUI_OK && hit) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit, "data-node", 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit, "data-node", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0') node = (int)parsed;
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return node;
}

static void on_delegated_click(KuiEvent* event, void* user_data) {
    const Delegate* delegate = (const Delegate*)user_data;
    const int node = delegated_node(event, delegate->selector); /* the handles are released before the page is drawn again */
    if (node >= 0) navigate(node, delegate->how);
}

static void on_up(KuiEvent* event, void* user_data) {
    const int parent = k_tree[g_current].parent;
    (void)event;
    (void)user_data;
    if (parent >= 0) navigate(parent, "up");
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
    render();
    return kuex_on(g_doc, "bcStandard", "click", on_delegated_click, &g_crumb) ||
           kuex_on(g_doc, "bcArrow", "click", on_delegated_click, &g_crumb) ||
           kuex_on(g_doc, "bcPill", "click", on_delegated_click, &g_crumb) ||
           kuex_on(g_doc, "children", "click", on_delegated_click, &g_child) ||
           kuex_on(g_doc, "upBtn", "click", on_up, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_05_breadcrumb",
    "KUI — Breadcrumb",
    800, 600,
    0,
    "native/component/05_breadcrumb/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
