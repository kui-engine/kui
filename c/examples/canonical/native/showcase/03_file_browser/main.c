/* native/showcase/03_file_browser (C version). Same page (examples/native/showcase/03_file_browser/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): a file browser. The host owns a
 * virtual file tree of 49 nodes (name, parent, size in KB, -1 = folder; the index is the node number, 0 is the root shown
 * as Home, 48 is an empty folder called Trash), and the path, the favorites, the file list, the details and the status bar
 * are all worked out from "current folder x sort x filter x selection". Navigation (Back / Forward / Up / the breadcrumbs /
 * Home and the favorites in the side bar / double click or Enter on a folder / Open folder in the details) goes through one
 * history: going to a new place clears the forward stack, and arriving in a folder clears the filter box and the selection.
 * The star button adds the current folder to the favorites (or takes it out), Grid / List switch the view, the Sort drop-down
 * sorts by name / size / type (folders first, the same key falls back to the name with ASCII letters folded, then to the node
 * number) and the filter box keeps the items whose name contains the text. A click on an item only changes its class (the
 * list is not drawn again, so two clicks hit the same element and a double click can open a folder); a click on the empty part
 * of the list clears the selection; Space / Enter select the item that has the focus (Enter also opens a folder), Backspace
 * goes up one level. The details show the selected item (the current folder when nothing is selected), the status bar shows
 * the item count / the selection / the total size of the files in the current folder. Sizes: below 1024 KB "N KB", else
 * "N.N MB" in integer arithmetic.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_NODE_COUNT 49
#define KX_NAME_CAP 64  /* a node name is at most 15 bytes; also the room for the view / sort words */
#define KX_TEXT_CAP 64  /* one size / count / kind text */
#define KX_PATH_CAP 512 /* a full path */
#define KX_ATTR_CAP 32
#define KX_KEY_CAP 32
#define KX_DOT "\xC2\xB7"       /* U+00B7 middle dot, kept in its own literal so no hex digit can run into it */
#define KX_RAQUO "\xE2\x80\xBA" /* U+203A, the breadcrumb separator */

typedef struct {
    const char* name;
    int parent;
    int size; /* KB; -1 = folder */
} KxNode;

/* The index is the node number (0 is the root, shown as Home). */
static const KxNode k_nodes[KX_NODE_COUNT] = {
    {"Home", -1, -1},            /* 0 */
    {"Documents", 0, -1},        /* 1 */
    {"Downloads", 0, -1},        /* 2 */
    {"Music", 0, -1},            /* 3 */
    {"Pictures", 0, -1},         /* 4 */
    {"Projects", 0, -1},         /* 5 */
    {"readme.txt", 0, 1},        /* 6 */
    {"Reports", 1, -1},          /* 7 */
    {"notes.txt", 1, 4},         /* 8 */
    {"resume.docx", 1, 88},      /* 9 */
    {"Q1-summary.pdf", 7, 2400}, /* 10 */
    {"Q2-summary.pdf", 7, 2650}, /* 11 */
    {"kui-sdk.zip", 2, 48200},   /* 12 */
    {"setup.exe", 2, 3100},      /* 13 */
    {"invoice.pdf", 2, 220},     /* 14 */
    {"song1.mp3", 3, 4096},      /* 15 */
    {"song2.mp3", 3, 5120},      /* 16 */
    {"Holiday", 4, -1},          /* 17 */
    {"logo.png", 4, 64},         /* 18 */
    {"screenshot.png", 4, 512},  /* 19 */
    {"beach.png", 17, 2048},     /* 20 */
    {"sunset.png", 17, 1830},    /* 21 */
    {"kui", 5, -1},              /* 22 */
    {"website", 5, -1},          /* 23 */
    {"index.html", 23, 8},       /* 24 */
    {"style.css", 23, 12},       /* 25 */
    {"app.js", 23, 20},          /* 26 */
    {"src", 22, -1},             /* 27 */
    {"include", 22, -1},         /* 28 */
    {"tests", 22, -1},           /* 29 */
    {"docs", 22, -1},            /* 30 */
    {"build", 22, -1},           /* 31 */
    {"CMakeLists.txt", 22, 3},   /* 32 */
    {"LICENSE", 22, 2},          /* 33 */
    {"README.md", 22, 6},        /* 34 */
    {"main.cpp", 27, 12},        /* 35 */
    {"window.cpp", 27, 48},      /* 36 */
    {"render.cpp", 27, 96},      /* 37 */
    {"style.cpp", 27, 64},       /* 38 */
    {"kui.h", 28, 24},           /* 39 */
    {"types.h", 28, 8},          /* 40 */
    {"test_main.cpp", 29, 20},   /* 41 */
    {"test_layout.cpp", 29, 36}, /* 42 */
    {"guide.md", 30, 36},        /* 43 */
    {"api.md", 30, 52},          /* 44 */
    {"diagram.png", 30, 64},     /* 45 */
    {"kui.dll", 31, 30720},      /* 46 */
    {"kui.lib", 31, 1200},       /* 47 */
    {"Trash", 0, -1},            /* 48 (empty folder) */
};

/* A stack of node numbers that grows as it is pushed to (the history has no fixed depth). */
typedef struct {
    int* data;
    size_t length;
    size_t capacity;
} KxStack;

static KuiDocument* g_doc;
static int g_cwd = 22; /* one starts in /Projects/kui */
static KxStack g_back;
static KxStack g_forward;
static int g_favs[KX_NODE_COUNT] = {1, 2, 4, 5}; /* in insertion order; every entry is a distinct folder but the root */
static int g_fav_count = 4;
static char g_view[KX_NAME_CAP] = "grid"; /* grid / list */
static char g_sort[KX_NAME_CAP] = "name"; /* name / size / type */
static int g_selected = -1;               /* -1 = nothing */

static void stack_push(KxStack* stack, int value) {
    if (stack->length == stack->capacity) {
        const size_t capacity = stack->capacity ? stack->capacity * 2 : 16;
        int* grown = (int*)realloc(stack->data, capacity * sizeof *grown);
        if (!grown) return;
        stack->data = grown;
        stack->capacity = capacity;
    }
    stack->data[stack->length++] = value;
}

/* The caller has checked that the stack is not empty. */
static int stack_pop(KxStack* stack) {
    return stack->data[--stack->length];
}

/* A string that grows as it is written to (every piece is measured first, so nothing is ever cut); when memory runs out the
 * buffer is marked failed and the rest of the writes are dropped. data is NULL until something has been written. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxBuf;

static void buf_free(KxBuf* buf) {
    free(buf->data);
    buf->data = NULL;
    buf->length = 0;
    buf->capacity = 0;
}

/* Makes room for `extra` more bytes and the NUL. */
static int buf_reserve(KxBuf* buf, size_t extra) {
    const size_t needed = buf->length + extra + 1;
    if (buf->failed) return 0;
    if (needed > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 1024;
        char* grown;
        while (capacity < needed) capacity *= 2;
        grown = (char*)realloc(buf->data, capacity);
        if (!grown) {
            buf->failed = 1;
            return 0;
        }
        buf->data = grown;
        buf->capacity = capacity;
    }
    return 1;
}

static void add(KxBuf* buf, const char* text) {
    const size_t length = strlen(text);
    if (!buf_reserve(buf, length)) return;
    memcpy(buf->data + buf->length, text, length + 1);
    buf->length += length;
}

/* printf at the end of the buffer. */
static void addf(KxBuf* buf, const char* format, ...) {
    va_list args;
    va_list measure;
    int needed;
    va_start(args, format);
    va_copy(measure, args);
    needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed > 0 && buf_reserve(buf, (size_t)needed)) {
        vsnprintf(buf->data + buf->length, buf->capacity - buf->length, format, args);
        buf->length += (size_t)needed;
    }
    va_end(args);
}

/* & < > " become &amp; &lt; &gt; &quot;. */
static void add_escaped(KxBuf* buf, const char* text) {
    char single[2] = {0, 0};
    for (; *text; ++text) {
        switch (*text) {
            case '&': add(buf, "&amp;"); break;
            case '<': add(buf, "&lt;"); break;
            case '>': add(buf, "&gt;"); break;
            case '"': add(buf, "&quot;"); break;
            default:
                single[0] = *text;
                add(buf, single);
        }
    }
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* Only the ASCII letters are folded. */
static void fold_in_place(char* text) {
    for (; *text; ++text) {
        if (*text >= 'A' && *text <= 'Z') *text = (char)(*text - 'A' + 'a');
    }
}

/* Writes the ASCII-folded name of the node into out. */
static void folded_name(int id, char* out, size_t capacity) {
    snprintf(out, capacity, "%s", k_nodes[id].name);
    fold_in_place(out);
}

static int is_folder(int id) {
    return k_nodes[id].size < 0;
}

/* How many nodes have `id` as their parent. */
static int child_count(int id) {
    int count = 0;
    int i;
    for (i = 1; i < KX_NODE_COUNT; ++i) {
        if (k_nodes[i].parent == id) ++count;
    }
    return count;
}

/* The nodes whose parent is `id`, by node number from small to large; returns how many. */
static int children_of(int id, int* out) {
    int count = 0;
    int i;
    for (i = 1; i < KX_NODE_COUNT; ++i) {
        if (k_nodes[i].parent == id) out[count++] = i;
    }
    return count;
}

/* The lower-case extension (the text after the last '.'; empty when there is no dot). */
static void ext_of(int id, char* out, size_t capacity) {
    const char* dot = strrchr(k_nodes[id].name, '.');
    if (capacity == 0) return;
    out[0] = '\0';
    if (!dot) return;
    snprintf(out, capacity, "%s", dot + 1);
    fold_in_place(out);
}

static const char* kind_of(int id) {
    char ext[KX_NAME_CAP];
    if (is_folder(id)) return "Folder";
    ext_of(id, ext, sizeof ext);
    if (strcmp(ext, "cpp") == 0 || strcmp(ext, "h") == 0 || strcmp(ext, "html") == 0 || strcmp(ext, "css") == 0 ||
        strcmp(ext, "js") == 0) {
        return "Source";
    }
    if (strcmp(ext, "png") == 0) return "Image";
    if (strcmp(ext, "zip") == 0) return "Archive";
    if (strcmp(ext, "pdf") == 0 || strcmp(ext, "docx") == 0) return "Document";
    if (strcmp(ext, "mp3") == 0) return "Audio";
    if (strcmp(ext, "exe") == 0 || strcmp(ext, "dll") == 0 || strcmp(ext, "lib") == 0) return "Binary";
    return "Text"; /* txt / md / no extension */
}

/* The small text on the icon: the upper-case extension (TXT when there is none); a folder has none. */
static void badge_of(int id, char* out, size_t capacity) {
    size_t i;
    if (capacity == 0) return;
    out[0] = '\0';
    if (is_folder(id)) return;
    ext_of(id, out, capacity);
    if (out[0] == '\0') {
        snprintf(out, capacity, "TXT");
        return;
    }
    for (i = 0; out[i]; ++i) {
        if (out[i] >= 'a' && out[i] <= 'z') out[i] = (char)(out[i] - 'a' + 'A');
    }
}

static void size_text(int kb, char* out, size_t capacity) {
    if (kb < 1024) {
        snprintf(out, capacity, "%d KB", kb);
    } else {
        const int tenths = kb * 10 / 1024;
        snprintf(out, capacity, "%d.%d MB", tenths / 10, tenths % 10);
    }
}

static void items_text(int n, char* out, size_t capacity) {
    snprintf(out, capacity, "%d item%s", n, n == 1 ? "" : "s");
}

/* The item count for a folder, the size for a file. */
static void meta_text(int id, char* out, size_t capacity) {
    if (is_folder(id)) items_text(child_count(id), out, capacity);
    else size_text(k_nodes[id].size, out, capacity);
}

/* "/" for the root, else "/Projects/kui/src" (a "/" before every level). */
static void path_of(int id, char* out, size_t capacity) {
    int chain[KX_NODE_COUNT];
    int length = 0;
    size_t pos = 0;
    int n;
    int i;
    if (capacity == 0) return;
    out[0] = '\0';
    if (id == 0) {
        snprintf(out, capacity, "/");
        return;
    }
    for (n = id; n > 0; n = k_nodes[n].parent) chain[length++] = n;
    for (i = length - 1; i >= 0; --i) {
        const int written = snprintf(out + pos, capacity - pos, "/%s", k_nodes[chain[i]].name);
        if (written < 0 || (size_t)written >= capacity - pos) break;
        pos += (size_t)written;
    }
}

static int is_favorite(int id) {
    int i;
    for (i = 0; i < g_fav_count; ++i) {
        if (g_favs[i] == id) return 1;
    }
    return 0;
}

/* Folders first; the same key (folders among themselves, or the name sort) falls back to the name with ASCII letters folded,
 * then to the node number, so the order is total. Only files are compared by size / type. */
static int compare_items(const void* left, const void* right) {
    const int a = *(const int*)left;
    const int b = *(const int*)right;
    const int folder_a = is_folder(a);
    const int folder_b = is_folder(b);
    char name_a[KX_NAME_CAP];
    char name_b[KX_NAME_CAP];
    int cmp = 0;
    if (folder_a != folder_b) return folder_a ? -1 : 1;
    if (!folder_a && strcmp(g_sort, "size") == 0) cmp = k_nodes[a].size - k_nodes[b].size;
    else if (!folder_a && strcmp(g_sort, "type") == 0) cmp = strcmp(kind_of(a), kind_of(b));
    if (cmp == 0) {
        folded_name(a, name_a, sizeof name_a);
        folded_name(b, name_b, sizeof name_b);
        cmp = strcmp(name_a, name_b);
    }
    if (cmp == 0) return (a > b) - (a < b);
    return cmp < 0 ? -1 : 1;
}

/* The filter box's text as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* filter_dup(void) {
    KuiElement* input = kuex_by_id(g_doc, "filter");
    char* text = kuex_value_dup(input);
    if (input) kui_element_release(input);
    if (text) return text;
    text = (char*)malloc(1);
    if (text) text[0] = '\0';
    return text;
}

/* Fills out with the items of the current folder that pass the filter (the name contains the text, ASCII letters folded,
 * the text is not trimmed; an empty text matches all), sorted; returns how many. */
static int shown_items(int* out) {
    int children[KX_NODE_COUNT];
    char name[KX_NAME_CAP];
    char* typed = filter_dup();
    const int child_total = children_of(g_cwd, children);
    int count = 0;
    int n;
    if (typed) fold_in_place(typed);
    for (n = 0; n < child_total; ++n) {
        folded_name(children[n], name, sizeof name);
        if (!typed || typed[0] == '\0' || strstr(name, typed) != NULL) out[count++] = children[n];
    }
    free(typed);
    qsort(out, (size_t)count, sizeof out[0], compare_items);
    return count;
}

static void render_nav(void) {
    int chain[KX_NODE_COUNT];
    int length = 0;
    KxBuf html = {0};
    const int fav = is_favorite(g_cwd);
    int n;
    int i;

    set_disabled("backBtn", g_back.length == 0);
    set_disabled("fwdBtn", g_forward.length == 0);
    set_disabled("upBtn", g_cwd == 0);
    for (n = g_cwd;; n = k_nodes[n].parent) {
        chain[length++] = n;
        if (n == 0) break;
    }
    /* chain runs from the current folder up to the root; the breadcrumbs go from the root down. */
    for (i = length - 1; i >= 0; --i) {
        if (i < length - 1) add(&html, "<span class=\"sep\">" KX_RAQUO "</span>");
        addf(&html, "<button class=\"crumb\" type=\"button\" data-id=\"%d\" aria-current=\"%s\">%s</button>", chain[i],
             chain[i] == g_cwd ? "page" : "false", k_nodes[chain[i]].name);
    }
    kuex_set_inner_html(g_doc, "crumbs", html.data ? html.data : "");
    buf_free(&html);
    kuex_set_text(g_doc, "favBtn", fav ? "Unfavorite" : "Favorite");
    set_attr("favBtn", "aria-pressed", fav ? "true" : "false");
    set_disabled("favBtn", g_cwd == 0);
    set_attr("home", "aria-current", g_cwd == 0 ? "true" : "false");
}

static void render_favs(void) {
    KxBuf html = {0};
    int i;
    for (i = 0; i < g_fav_count; ++i) {
        addf(&html, "<button class=\"fav\" type=\"button\" data-id=\"%d\" aria-current=\"%s\">%s</button>", g_favs[i],
             g_favs[i] == g_cwd ? "true" : "false", k_nodes[g_favs[i]].name);
    }
    if (g_fav_count == 0) add(&html, "<div class=\"nofav\">No favorites yet</div>");
    kuex_set_inner_html(g_doc, "favs", html.data ? html.data : "");
    buf_free(&html);
}

static void render_files(void) {
    int items[KX_NODE_COUNT];
    KxBuf html = {0};
    char kind_class[KX_TEXT_CAP];
    char badge[KX_TEXT_CAP];
    char meta[KX_TEXT_CAP];
    char class_name[KX_NAME_CAP + 16];
    const int count = shown_items(items);
    KuiElement* files;
    int n;

    for (n = 0; n < count; ++n) {
        const int id = items[n];
        const int sel = id == g_selected;
        const char* kind = kind_of(id);
        snprintf(kind_class, sizeof kind_class, "%s", kind);
        fold_in_place(kind_class);
        badge_of(id, badge, sizeof badge);
        meta_text(id, meta, sizeof meta);
        addf(&html,
             "<div class=\"item%s\" role=\"option\" aria-selected=\"%s\" tabindex=\"0\" data-id=\"%d\">"
             "<span class=\"ico k-%s\">%s</span><span class=\"nm\">%s</span><span class=\"meta\">%s</span>"
             "<span class=\"typ\">%s</span></div>",
             sel ? " sel" : "", sel ? "true" : "false", id, kind_class, badge, k_nodes[id].name, meta, kind);
    }
    if (count == 0) {
        if (child_count(g_cwd) == 0) {
            add(&html, "<div class=\"empty\">This folder is empty</div>");
        } else {
            char* typed = filter_dup();
            add(&html, "<div class=\"empty\">No items match \"");
            add_escaped(&html, typed ? typed : "");
            add(&html, "\"</div>");
            free(typed);
        }
    }
    files = kuex_by_id(g_doc, "files");
    if (files) {
        snprintf(class_name, sizeof class_name, "files %s", g_view);
        kui_element_set_class_name(files, class_name, 0);
        kui_element_set_inner_html(files, html.data ? html.data : "", 0);
        kui_element_release(files);
    }
    buf_free(&html);
    set_attr("viewGrid", "aria-pressed", strcmp(g_view, "grid") == 0 ? "true" : "false");
    set_attr("viewList", "aria-pressed", strcmp(g_view, "list") == 0 ? "true" : "false");
}

static void render_details(void) {
    const int has = g_selected >= 0;
    const int id = has ? g_selected : g_cwd;
    char text[KX_TEXT_CAP];
    char path[KX_PATH_CAP];

    kuex_set_text(g_doc, "dTitle", has ? "Selected" : "Current folder");
    kuex_set_text(g_doc, "dName", k_nodes[id].name);
    kuex_set_text(g_doc, "dKind", kind_of(id));
    meta_text(id, text, sizeof text);
    kuex_set_text(g_doc, "dSize", text);
    path_of(id, path, sizeof path);
    kuex_set_text(g_doc, "dPath", path);
    set_disabled("openBtn", !(has && is_folder(id)));
}

static void render_status(void) {
    int items[KX_NODE_COUNT];
    char all_text[KX_TEXT_CAP];
    char meta[KX_TEXT_CAP];
    char line[KX_TEXT_CAP * 2];
    const int all = child_count(g_cwd);
    const int shown = shown_items(items);
    int total = 0;
    int id;

    items_text(all, all_text, sizeof all_text);
    if (shown == all) snprintf(line, sizeof line, "%s", all_text);
    else snprintf(line, sizeof line, "%d of %s", shown, all_text);
    kuex_set_text(g_doc, "count", line);
    if (g_selected < 0) {
        kuex_set_text(g_doc, "selInfo", "No selection");
    } else {
        meta_text(g_selected, meta, sizeof meta);
        snprintf(line, sizeof line, "1 selected " KX_DOT " %s", meta);
        kuex_set_text(g_doc, "selInfo", line);
    }
    for (id = 1; id < KX_NODE_COUNT; ++id) {
        if (k_nodes[id].parent == g_cwd && !is_folder(id)) total += k_nodes[id].size;
    }
    size_text(total, meta, sizeof meta);
    snprintf(line, sizeof line, "Files: %s", meta);
    kuex_set_text(g_doc, "total", line);
}

static void render_all(void) {
    render_nav();
    render_favs();
    render_files();
    render_details();
    render_status();
}

/* Arrives in another folder: the selection is cleared and so is the filter box (setting the value fires no input event). */
static void arrive(int id) {
    g_cwd = id;
    g_selected = -1;
    kuex_set_value(g_doc, "filter", "");
    render_all();
}

/* Goes to a new place: it goes into the history and the forward stack is cleared. */
static void go(int id) {
    if (id == g_cwd || !is_folder(id)) return;
    stack_push(&g_back, g_cwd);
    g_forward.length = 0;
    arrive(id);
}

static void go_back(void) {
    int id;
    if (g_back.length == 0) return;
    stack_push(&g_forward, g_cwd);
    id = stack_pop(&g_back);
    arrive(id);
}

static void go_forward(void) {
    int id;
    if (g_forward.length == 0) return;
    stack_push(&g_back, g_cwd);
    id = stack_pop(&g_forward);
    arrive(id);
}

static void go_up(void) {
    if (g_cwd == 0) return;
    go(k_nodes[g_cwd].parent);
}

/* Sets the class and aria-selected of the list item of node `id` (when the item is on the page). */
static void mark_item(int id, const char* class_name, const char* aria_selected) {
    char selector[KX_NAME_CAP];
    KuiElement* files = kuex_by_id(g_doc, "files");
    KuiElement* item = NULL;
    if (!files) return;
    snprintf(selector, sizeof selector, ".item[data-id=\"%d\"]", id);
    if (kui_element_query_selector(files, selector, 0, &item) == KUI_OK && item) {
        kui_element_set_attribute(item, "class", 0, class_name, 0);
        kui_element_set_attribute(item, "aria-selected", 0, aria_selected, 0);
        kui_element_release(item);
    }
    kui_element_release(files);
}

/* Selects an item (only its class and the details change, the list is not drawn again); id < 0 clears the selection. */
static void select_item(int id) {
    if (id == g_selected) return;
    if (g_selected >= 0) mark_item(g_selected, "item", "false");
    g_selected = id;
    if (id >= 0) mark_item(id, "item sel", "true");
    render_details();
    render_status();
}

/* Event delegation: the data-id of the target's nearest ancestor (or itself) that matches `selector`; -1 when there is none
 * or it has no usable data-id. The handles are released before the caller draws again. */
static int closest_id(KuiEvent* event, const char* selector) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    int result = -1;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return -1;
    if (kui_element_closest(target, selector, 0, &hit) == KUI_OK && hit) {
        char value[KX_ATTR_CAP];
        size_t length = 0;
        int has = 0;
        value[0] = '\0';
        if (kui_element_has_attribute(hit, "data-id", 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit, "data-id", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0' && parsed >= 0 && parsed < KX_NODE_COUNT) result = (int)parsed;
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return result;
}

static void on_back(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    go_back();
}

static void on_forward(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    go_forward();
}

static void on_up(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    go_up();
}

/* A click on the breadcrumbs: the nearest .crumb says which folder to go to. */
static void on_crumbs_click(KuiEvent* event, void* user_data) {
    const int id = closest_id(event, ".crumb");
    (void)user_data;
    if (id >= 0) go(id);
}

static void on_home(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    go(0);
}

/* A click on the favorites: the nearest .fav says which folder to go to. */
static void on_favs_click(KuiEvent* event, void* user_data) {
    const int id = closest_id(event, ".fav");
    (void)user_data;
    if (id >= 0) go(id);
}

/* The star button: the current folder goes into the favorites (at the end) or comes out of them; the root does nothing. */
static void on_fav_toggle(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    if (g_cwd == 0) return;
    for (i = 0; i < g_fav_count; ++i) {
        if (g_favs[i] == g_cwd) break;
    }
    if (i == g_fav_count) {
        g_favs[g_fav_count++] = g_cwd;
    } else {
        memmove(g_favs + i, g_favs + i + 1, (size_t)(g_fav_count - i - 1) * sizeof g_favs[0]);
        --g_fav_count;
    }
    render_nav();
    render_favs();
}

/* The filter text changed: a selected item that is filtered away is deselected first. */
static void on_filter_input(KuiEvent* event, void* user_data) {
    int items[KX_NODE_COUNT];
    const int count = shown_items(items);
    int n;
    (void)event;
    (void)user_data;
    if (g_selected >= 0) {
        int still_shown = 0;
        for (n = 0; n < count; ++n) {
            if (items[n] == g_selected) still_shown = 1;
        }
        if (!still_shown) g_selected = -1;
    }
    render_files();
    render_details();
    render_status();
}

static void on_sort_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "sort", g_sort, sizeof g_sort);
    render_files();
}

static void on_view_grid(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    snprintf(g_view, sizeof g_view, "grid");
    render_files();
}

static void on_view_list(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    snprintf(g_view, sizeof g_view, "list");
    render_files();
}

/* A click on the list: the nearest .item is selected; a click on the empty part (no item) clears the selection. */
static void on_files_click(KuiEvent* event, void* user_data) {
    const int id = closest_id(event, ".item");
    (void)user_data;
    select_item(id);
}

/* A double click on an item opens it when it is a folder. */
static void on_files_dblclick(KuiEvent* event, void* user_data) {
    const int id = closest_id(event, ".item");
    (void)user_data;
    if (id >= 0) go(id);
}

/* Space / Enter select the item that has the focus (Enter also opens a folder), Backspace goes up one level; the keys that
 * were handled get preventDefault. */
static void on_files_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") == 0 || strcmp(key, " ") == 0) {
        const int id = closest_id(event, ".item");
        if (id < 0) return;
        kui_event_prevent_default(event);
        select_item(id);
        if (strcmp(key, "Enter") == 0) go(id);
    } else if (strcmp(key, "Backspace") == 0) {
        kui_event_prevent_default(event);
        go_up();
    }
}

/* Open folder in the details: enters the selected folder. */
static void on_open(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_selected >= 0) go(g_selected);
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
    render_all();
    return kuex_on(g_doc, "backBtn", "click", on_back, NULL) || kuex_on(g_doc, "fwdBtn", "click", on_forward, NULL) ||
           kuex_on(g_doc, "upBtn", "click", on_up, NULL) || kuex_on(g_doc, "crumbs", "click", on_crumbs_click, NULL) ||
           kuex_on(g_doc, "home", "click", on_home, NULL) || kuex_on(g_doc, "favs", "click", on_favs_click, NULL) ||
           kuex_on(g_doc, "favBtn", "click", on_fav_toggle, NULL) ||
           kuex_on(g_doc, "filter", "input", on_filter_input, NULL) ||
           kuex_on(g_doc, "sort", "change", on_sort_change, NULL) ||
           kuex_on(g_doc, "viewGrid", "click", on_view_grid, NULL) ||
           kuex_on(g_doc, "viewList", "click", on_view_list, NULL) ||
           kuex_on(g_doc, "files", "click", on_files_click, NULL) ||
           kuex_on(g_doc, "files", "dblclick", on_files_dblclick, NULL) ||
           kuex_on(g_doc, "files", "keydown", on_files_key, NULL) || kuex_on(g_doc, "openBtn", "click", on_open, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_showcase_03_file_browser",
    "KUI — File Browser",
    900, 600,
    0,
    "native/showcase/03_file_browser/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
