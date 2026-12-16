/* native/a11y/01_semantic_html (C version). Same page (examples/native/a11y/01_semantic_html/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #stage (role=region,
 * aria-label="Sample page") holds the same sample page twice -- #semantic is written with header / nav / main / article /
 * section / aside / footer / h1..h3 / a / ul / li, #plain with plain div / span only, both with the same style and the same
 * layout. The two buttons switch which version is visible with the hidden attribute (a hidden subtree is not in the
 * accessibility tree). After every switch the host asks the engine for its whole accessibility tree
 * (Accessibility.getFullAXTree, run in-process through kui_devtools_dispatch_command), takes the visible nodes with a role
 * below #stage and lists them, indented by depth, as `role "name"` (a heading also gets its level, e.g. (h1)), plus a
 * summary of the node, landmark, heading and link counts: the semantic version has a whole tree, the div version only
 * #stage itself. The name is shown only for the roles that have one (landmarks, headings, links, list items).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

static KuiDocument* g_doc;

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

/* The value is one of the NULL-terminated options. */
static int is_one_of(const char* value, const char* const* options) {
    for (; *options; ++options) {
        if (str_is(value, *options)) return 1;
    }
    return 0;
}

/* ---- The engine's accessibility tree ------------------------------------------------------------------------------ */
/* The CDP command Accessibility.getFullAXTree, run in-process (no DevTools server). The response holds a flat array
 * nodes in document order (depth first): nodeId counts up from 1, parentId points at the parent element (0 = none) and
 * every object has only string / number / boolean values, no nesting, so the parsing below only finds a key and reads its
 * value. The role none means no accessibility role (a plain div / span). Only the fields this example reads are kept. */
typedef struct {
    int id;
    int parent;
    char* role;
    char* name;
    int hidden;
    int level;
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
        node.id = (int)ax_number(at, "nodeId");
        node.parent = (int)ax_number(at, "parentId");
        node.role = ax_string(at, "role");
        node.name = ax_string(at, "name");
        node.hidden = ax_bool(at, "hidden");
        node.level = (int)ax_number(at, "level");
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

/* Roles that show a name: the author's aria-label (landmarks) or the content (headings, links, list items) is their name;
 * the "name" of a list is only all its text joined, which tells nothing. */
static const char* const k_named_roles[] = {"banner", "navigation", "main", "article", "region", "complementary",
                                            "contentinfo", "heading", "link", "listitem", NULL};
static const char* const k_landmark_roles[] = {"banner", "navigation", "main", "region", "complementary",
                                               "contentinfo", NULL};

/* The name, cut to its first 25 characters plus ... when it is longer than 28. */
static void append_short_name(KxText* text, const char* name) {
    const size_t length = strlen(name);
    if (length > 28) {
        text_append(text, name, 25);
        text_append_str(text, "...");
    } else {
        text_append(text, name, length);
    }
}

/* Reads the accessibility tree and lists the visible nodes with a role below #stage on the right. */
static void render(void) {
    size_t count = 0;
    KxAxNode* nodes = read_accessibility_tree(&count);
    const int n = (int)count;
    const size_t slots = count + 2;
    int* slot_of = (int*)malloc(slots * sizeof *slot_of); /* nodeId -> position in nodes */
    char* inside = (char*)calloc(count + 1, 1);
    char* hidden = (char*)calloc(count + 1, 1);
    char* shown = (char*)calloc(count + 1, 1);
    int* level = (int*)calloc(count + 1, sizeof *level);
    KxText tree = {NULL, 0};
    char summary[128];
    int root = -1;
    int total = 0, landmarks = 0, headings = 0, links = 0;
    int i;
    if (!slot_of || !inside || !hidden || !shown || !level) goto done;
    for (i = 0; i < (int)slots; ++i) slot_of[i] = -1;
    for (i = 0; i < n; ++i) {
        if (nodes[i].id >= 0 && (size_t)nodes[i].id < slots) slot_of[nodes[i].id] = i;
    }
    for (i = 0; i < n; ++i) {
        if (str_is(nodes[i].role, "region") && str_is(nodes[i].name, "Sample page")) root = i;
    }
    if (root >= 0) {
        inside[root] = 1;
        shown[root] = 1;
        for (i = root + 1; i < n; ++i) {
            const int parent = nodes[i].parent >= 0 && (size_t)nodes[i].parent < slots ? slot_of[nodes[i].parent] : -1;
            if (parent < 0 || !inside[parent]) continue;
            inside[i] = 1;
            hidden[i] = nodes[i].hidden || hidden[parent];
            level[i] = level[parent] + (shown[parent] ? 1 : 0);
            shown[i] = !hidden[i] && !str_is(nodes[i].role, "none") && !str_is(nodes[i].role, "paragraph");
        }
        for (i = root; i < n; ++i) {
            const KxAxNode* node = &nodes[i];
            int pad;
            if (!inside[i] || !shown[i]) continue;
            if (tree.length) text_append_str(&tree, "\n");
            for (pad = level[i] * 2; pad > 0; --pad) text_append_str(&tree, " ");
            text_append_str(&tree, node->role ? node->role : "");
            if (is_one_of(node->role, k_named_roles)) {
                text_append_str(&tree, " \"");
                append_short_name(&tree, node->name ? node->name : "");
                text_append_str(&tree, "\"");
            }
            if (str_is(node->role, "heading")) {
                char heading[24];
                snprintf(heading, sizeof heading, " (h%d)", node->level);
                text_append_str(&tree, heading);
            }
            ++total;
            if (i != root && is_one_of(node->role, k_landmark_roles)) ++landmarks;
            if (str_is(node->role, "heading")) ++headings;
            if (str_is(node->role, "link")) ++links;
        }
    }
done:
    kuex_set_text(g_doc, "axTree", tree.data ? tree.data : "");
    snprintf(summary, sizeof summary, "%d %s, %d landmarks, %d headings, %d links", total, total == 1 ? "node" : "nodes",
             landmarks, headings, links);
    kuex_set_text(g_doc, "axSummary", summary);
    free(tree.data);
    free(slot_of);
    free(inside);
    free(hidden);
    free(shown);
    free(level);
    free_nodes(nodes, count);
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

/* #id gets the emphasis style of the version that is showing, or loses it. */
static void set_primary(const char* id, int primary) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (primary) {
        kui_element_class_list_add(element, "kx-btn-primary", 0);
    } else {
        kui_element_class_list_remove(element, "kx-btn-primary", 0);
    }
    kui_element_release(element);
}

/* Switches which version is visible: the hidden attribute plus the buttons' emphasis style; then reads the tree again. */
static void show(int semantic) {
    if (semantic) {
        set_hidden("semantic", 0);
        set_hidden("plain", 1);
        set_primary("semanticBtn", 1);
        set_primary("plainBtn", 0);
        kuex_set_text(g_doc, "axNote", "Landmarks, headings and links are exposed: a screen reader can jump between them.");
    } else {
        set_hidden("plain", 0);
        set_hidden("semantic", 1);
        set_primary("plainBtn", 1);
        set_primary("semanticBtn", 0);
        kuex_set_text(g_doc, "axNote", "Same layout, but every node is a generic container: there is nothing to navigate by.");
    }
    render();
}

static void on_semantic(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show(1);
}

static void on_plain(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show(0);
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
    show(1);
    return kuex_on(g_doc, "semanticBtn", "click", on_semantic, NULL) ||
           kuex_on(g_doc, "plainBtn", "click", on_plain, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_a11y_01_semantic_html",
    "KUI — Semantic HTML",
    800, 600,
    0,
    "native/a11y/01_semantic_html/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
