/* native/platform/08_file_drag_drop (C version). Same page (examples/native/platform/08_file_drag_drop/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): files or folders dragged in from
 * the operating system. The whole window is the drop target (the listeners sit on the root element); while a drag is over the
 * window the drop zone at the top left is highlighted, and after the drop the event carries a list of UTF-8 paths. The table
 * on the right splits each path into a name, a type (sorted by extension) and the folder it lives in; the same path is only
 * taken once. As in standard HTML drag and drop, dragenter / dragover must call preventDefault to allow the drop, and a drop
 * that was accepted calls it as well; after a successful drop there is no dragleave, so the highlight is removed in drop. The
 * four counters at the bottom left count how often each of the four events came. The draggable text chip in the page uses the
 * same events but carries no files, and the page says "That drop carried no files.". Without a file manager at hand (remote
 * desktop, headless) a path can be typed into the field and added with Add or Enter: it goes through the same add function.
 * Paths are always written to the page as text (the table is built element by element; set_inner_html only clears it). Paths
 * are split on / and \ only, as plain string work, without touching the file system.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_ITEM_MAX 256 /* the list holds at most this many paths; new ones are ignored when it is full */
#define KX_KEY_CAP 32
#define KX_LABEL_CAP 32
#define KX_TEXT_CAP 160

static KuiDocument* g_doc;
static char* g_items[KX_ITEM_MAX]; /* the paths received so far, in order (heap strings) */
static size_t g_item_count;
static int g_enter;
static int g_over;
static int g_leave;
static int g_drop;

/* A heap copy of the first `length` bytes of `text` (NUL-terminated); NULL when memory runs out. */
static char* dup_bytes(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

/* "<n> item" for 1, otherwise "<n> items". */
static void format_items(int n, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%d item%s", n, n == 1 ? "" : "s");
}

static int is_separator(char c) {
    return c == '/' || c == '\\';
}

typedef struct {
    char* parent;
    char* name;
} KxPathParts;

/* Drops trailing separators (keeping at least one character), then splits at the last / or \ into the parent and the name.
 * An empty parent ("/home") or one ending in a colon ("C:\x") gets the separator put back ("/", "C:\"). Both strings are heap
 * copies for the caller to free; returns 0 (both NULL) when memory runs out. */
static int split_path(const char* path, KxPathParts* parts) {
    size_t length = strlen(path);
    size_t at = 0;
    size_t i;
    int found = 0;
    parts->parent = NULL;
    parts->name = NULL;
    while (length > 1 && is_separator(path[length - 1])) --length;
    for (i = length; i > 0; --i) {
        if (is_separator(path[i - 1])) {
            at = i - 1;
            found = 1;
            break;
        }
    }
    if (!found) {
        parts->parent = dup_bytes("", 0);
        parts->name = dup_bytes(path, length);
    } else {
        const size_t keep_separator = (at == 0 || path[at - 1] == ':') ? 1 : 0;
        parts->parent = (char*)malloc(at + keep_separator + 1);
        if (parts->parent) {
            memcpy(parts->parent, path, at);
            if (keep_separator) parts->parent[at] = path[at];
            parts->parent[at + keep_separator] = '\0';
        }
        parts->name = dup_bytes(path + at + 1, length - at - 1);
    }
    if (!parts->parent || !parts->name) {
        free(parts->parent);
        free(parts->name);
        parts->parent = NULL;
        parts->name = NULL;
        return 0;
    }
    return 1;
}

/* The extension lowercased (ASCII letters only) as a heap string; empty when there is none (no dot, a leading dot, a trailing
 * dot). NULL when memory runs out. */
static char* extension_of(const char* name) {
    const char* dot = strrchr(name, '.');
    const size_t length = strlen(name);
    char* ext;
    size_t i;
    if (!dot || dot == name || (size_t)(dot - name) + 1 == length) return dup_bytes("", 0);
    ext = dup_bytes(dot + 1, strlen(dot + 1));
    if (!ext) return NULL;
    for (i = 0; ext[i]; ++i) {
        if (ext[i] >= 'A' && ext[i] <= 'Z') ext[i] = (char)(ext[i] - 'A' + 'a');
    }
    return ext;
}

static int one_of(const char* ext, const char* const* list) {
    for (; *list; ++list) {
        if (strcmp(*list, ext) == 0) return 1;
    }
    return 0;
}

/* Sorted by extension (the same table, in the same order, in all three languages). */
static const char* category_of(const char* ext) {
    static const char* const images[] = {"png", "jpg", "jpeg", "gif", "bmp", "webp", "svg", "ico", NULL};
    static const char* const documents[] = {"txt", "md", "pdf", "doc", "docx", "rtf", "odt", NULL};
    static const char* const code[] = {"c",  "h",   "cpp",  "hpp", "cc",   "rs",  "go",  "py", "js",
                                       "ts", "html", "css", "json", "xml", "yml", "yaml", "toml", "sh", NULL};
    static const char* const archives[] = {"zip", "7z", "rar", "tar", "gz", "bz2", "xz", NULL};
    static const char* const media[] = {"mp3", "wav", "flac", "ogg", "mp4", "mkv", "avi", "mov", "webm", NULL};
    if (!ext[0]) return "No extension";
    if (one_of(ext, images)) return "Image";
    if (one_of(ext, documents)) return "Document";
    if (one_of(ext, code)) return "Code";
    if (one_of(ext, archives)) return "Archive";
    if (one_of(ext, media)) return "Media";
    return "Other";
}

static void render_counters(void) {
    char text[KX_LABEL_CAP];
    snprintf(text, sizeof text, "%d", g_enter);
    kuex_set_text(g_doc, "evEnter", text);
    snprintf(text, sizeof text, "%d", g_over);
    kuex_set_text(g_doc, "evOver", text);
    snprintf(text, sizeof text, "%d", g_leave);
    kuex_set_text(g_doc, "evLeave", text);
    snprintf(text, sizeof text, "%d", g_drop);
    kuex_set_text(g_doc, "evDrop", text);
}

static KuiElement* make_element(const char* tag) {
    return kuex_make_element(g_doc, tag, NULL, NULL);
}

static void append_cell(KuiElement* row, const char* text, const char* class_name) {
    KuiElement* cell = make_element("td");
    if (!cell) return;
    if (class_name[0]) kui_element_set_class_name(cell, class_name, 0);
    kui_element_set_text_content(cell, text, 0);
    kuex_append_release(row, cell);
}

/* One table row: name, type, folder ("-" when there is none); every cell is plain text. */
static void append_row(KuiElement* body, const char* path) {
    KxPathParts parts;
    KuiElement* row;
    if (!split_path(path, &parts)) return;
    row = make_element("tr");
    if (row) {
        char* ext = extension_of(parts.name);
        append_cell(row, parts.name, "");
        append_cell(row, category_of(ext ? ext : ""), "");
        append_cell(row, parts.parent[0] ? parts.parent : "-", "dir");
        free(ext);
        kuex_append_release(body, row);
    }
    free(parts.parent);
    free(parts.name);
}

/* Redraws the table on the right: a hint when the list is empty, otherwise a three-column table (name, type, folder). */
static void render_items(void) {
    static const char* const titles[] = {"Name", "Type", "Folder"};
    KuiElement* box = kuex_by_id(g_doc, "items");
    char summary[KX_LABEL_CAP];
    KuiElement* table;
    KuiElement* head;
    KuiElement* head_row;
    KuiElement* body;
    size_t i;
    if (!box) return;
    kui_element_set_inner_html(box, "", 0);
    if (g_item_count == 0) summary[0] = '\0';
    else snprintf(summary, sizeof summary, "(%u)", (unsigned)g_item_count);
    kuex_set_text(g_doc, "summary", summary);
    if (g_item_count == 0) {
        KuiElement* empty = make_element("div");
        if (empty) {
            kui_element_set_class_name(empty, "empty", 0);
            kui_element_set_text_content(empty, "No items yet. Drop files here or type a path.", 0);
            kuex_append_release(box, empty);
        }
        kui_element_release(box);
        return;
    }
    table = make_element("table");
    head = make_element("thead");
    head_row = make_element("tr");
    body = make_element("tbody");
    if (table && head && head_row && body) {
        kui_element_set_class_name(table, "tbl", 0);
        for (i = 0; i < 3; ++i) {
            KuiElement* th = make_element("th");
            if (!th) continue;
            kui_element_set_text_content(th, titles[i], 0);
            kuex_append_release(head_row, th);
        }
        kui_element_append_child(head, head_row);
        kui_element_append_child(table, head);
        for (i = 0; i < g_item_count; ++i) append_row(body, g_items[i]);
        kui_element_append_child(table, body);
        kui_element_append_child(box, table);
    }
    if (head_row) kui_element_release(head_row);
    if (head) kui_element_release(head);
    if (body) kui_element_release(body);
    if (table) kui_element_release(table);
    kui_element_release(box);
}

static int is_listed(const char* path) {
    size_t i;
    for (i = 0; i < g_item_count; ++i) {
        if (strcmp(g_items[i], path) == 0) return 1;
    }
    return 0;
}

/* Adds a batch of paths to the list (the ones already there are not taken again); verb is Dropped (system drop) or Added
 * (typed by hand). */
static void add_paths(char* const* paths, size_t count, const char* verb) {
    int added = 0;
    int already = 0;
    char plural[KX_LABEL_CAP];
    char message[KX_TEXT_CAP];
    size_t used;
    size_t i;
    for (i = 0; i < count; ++i) {
        const char* path = paths[i];
        if (!path[0]) continue;
        if (is_listed(path)) {
            ++already;
        } else if (g_item_count < KX_ITEM_MAX) {
            char* copy = dup_bytes(path, strlen(path));
            if (!copy) continue;
            g_items[g_item_count++] = copy;
            ++added;
        }
    }
    if (added > 0) {
        format_items(added, plural, sizeof plural);
        snprintf(message, sizeof message, "%s %s", verb, plural);
    } else {
        snprintf(message, sizeof message, "Nothing new");
    }
    used = strlen(message);
    if (already > 0 && used < sizeof message) {
        snprintf(message + used, sizeof message - used, " \xC2\xB7 %d already listed", already); /* U+00B7 */
    }
    kuex_set_text(g_doc, "status", message);
    render_items();
}

/* A heap copy of `text` without the leading and trailing spaces and tabs. */
static char* trimmed_copy(const char* text) {
    size_t from = 0;
    size_t to = strlen(text);
    while (from < to && (text[from] == ' ' || text[from] == '\t')) ++from;
    while (to > from && (text[to - 1] == ' ' || text[to - 1] == '\t')) --to;
    return dup_bytes(text + from, to - from);
}

static void add_typed(void) {
    KuiElement* input = kuex_by_id(g_doc, "pathInput");
    char* raw;
    char* path;
    if (!input) return;
    raw = kuex_value_dup(input);
    path = trimmed_copy(raw ? raw : "");
    free(raw);
    if (!path) {
        kui_element_release(input);
        return;
    }
    if (!path[0]) {
        kuex_set_text(g_doc, "status", "Type a path first.");
    } else {
        add_paths(&path, 1, "Added");
        kui_element_set_value(input, "", 0); /* silent: no input event */
    }
    free(path);
    kui_element_release(input);
}

static void free_files(char** files, size_t count) {
    size_t i;
    if (!files) return;
    for (i = 0; i < count; ++i) free(files[i]);
    free(files);
}

/* The external file paths of a drop (heap strings, free with free_files). 0 when the event is not a drag event, carries no
 * files, or a path cannot be read (the in-page text drag takes this way out). */
static int read_drop_files(KuiEvent* event, char*** out_files, size_t* out_count) {
    size_t count = 0;
    size_t i;
    char** files;
    *out_files = NULL;
    *out_count = 0;
    if (kui_event_drag_get_file_count(event, &count) != KUI_OK || count == 0) return 0;
    files = (char**)calloc(count, sizeof(char*));
    if (!files) return 0;
    for (i = 0; i < count; ++i) {
        size_t length = 0;
        KuiStatus status = kui_event_drag_get_file(event, i, NULL, 0, &length); /* ask for the length first */
        if (status != KUI_OK && status != KUI_ERR_BUFFER_TOO_SMALL) break;
        files[i] = (char*)malloc(length + 1);
        if (!files[i]) break;
        files[i][0] = '\0';
        if (kui_event_drag_get_file(event, i, files[i], length + 1, &length) != KUI_OK) break;
    }
    if (i < count) {
        free_files(files, count);
        return 0;
    }
    *out_files = files;
    *out_count = count;
    return 1;
}

static void on_drag_enter(KuiEvent* event, void* user_data) {
    (void)user_data;
    ++g_enter;
    kui_event_prevent_default(event); /* allows the drop */
    kuex_set_class(g_doc, "zone", "zone over");
    render_counters();
}

static void on_drag_over(KuiEvent* event, void* user_data) {
    (void)user_data;
    ++g_over;
    kui_event_prevent_default(event);
    kuex_set_class(g_doc, "zone", "zone over");
    render_counters();
}

static void on_drag_leave(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_leave;
    kuex_set_class(g_doc, "zone", "zone");
    render_counters();
}

/* After a successful drop there is no dragleave, so the highlight is removed here; only a drop that really carried files calls
 * preventDefault (meaning it was taken). */
static void on_drop(KuiEvent* event, void* user_data) {
    char** files = NULL;
    size_t count = 0;
    (void)user_data;
    ++g_drop;
    kuex_set_class(g_doc, "zone", "zone");
    if (!read_drop_files(event, &files, &count)) {
        kuex_set_text(g_doc, "status", "That drop carried no files.");
    } else {
        kui_event_prevent_default(event);
        add_paths(files, count, "Dropped");
        free_files(files, count);
    }
    render_counters();
}

/* The draggable text in the page: dragging it up uses the same events, but carries no files. */
static void on_chip_dragstart(KuiEvent* event, void* user_data) {
    (void)user_data;
    kui_event_drag_set_data(event, "text/plain", 0, "A text snippet, not a file", 0);
}

static void on_add(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    add_typed();
}

static void on_path_keydown(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") == 0) add_typed();
}

static void on_clear(KuiEvent* event, void* user_data) {
    size_t i;
    (void)event;
    (void)user_data;
    for (i = 0; i < g_item_count; ++i) {
        free(g_items[i]);
        g_items[i] = NULL;
    }
    g_item_count = 0;
    kuex_set_text(g_doc, "status", "List cleared.");
    render_items();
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
    KuiElement* root = NULL;
    int failed = 0;
    g_doc = host->document;
    render_items();
    render_counters();

    /* The whole window is the drop target: the listeners sit on the root element. */
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 1;
    failed |= kui_element_add_event_listener(root, "dragenter", 0, on_drag_enter, NULL, NULL) != KUI_OK;
    failed |= kui_element_add_event_listener(root, "dragover", 0, on_drag_over, NULL, NULL) != KUI_OK;
    failed |= kui_element_add_event_listener(root, "dragleave", 0, on_drag_leave, NULL, NULL) != KUI_OK;
    failed |= kui_element_add_event_listener(root, "drop", 0, on_drop, NULL, NULL) != KUI_OK;
    kui_element_release(root);
    if (failed) return 1;

    if (kuex_on(g_doc, "textChip", "dragstart", on_chip_dragstart, NULL)) return 1;
    if (kuex_on(g_doc, "addBtn", "click", on_add, NULL)) return 1;
    if (kuex_on(g_doc, "pathInput", "keydown", on_path_keydown, NULL)) return 1;
    if (kuex_on(g_doc, "clearBtn", "click", on_clear, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_08_file_drag_drop",
    "KUI — External File Drag & Drop",
    800, 600,
    0,
    "native/platform/08_file_drag_drop/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
