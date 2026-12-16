/* native/platform/04_file_dialog (C version). Same page (examples/native/platform/04_file_dialog/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the four native (modal) dialogs through
 * kui_platform_open_file_dialog / kui_platform_open_files_dialog / kui_platform_save_file_dialog /
 * kui_platform_select_folder_dialog. A chosen path comes back, a cancelled dialog comes back as KUI_ERR_NOT_FOUND. The page
 * shows what each of the four returned on the right: the state (Chosen. / Cancelled.), the full path (one per line after a
 * multi-selection), and the file name and extension worked out of the path (for a folder: its name and its parent); History
 * lists the last 6 results, newest first.
 * Options: "Start in folder" is the default path of the open and save dialogs (an existing folder: the dialog opens there,
 * which wins over the system's memory of "the folder this program used last"); "File type filter" goes to the open and the
 * save dialog alike (one drop-down entry per pattern); the Save dialog's default file name travels in the same default path
 * ("<start folder> / <file name>" opens the dialog in that folder with the name pre-filled; an empty start folder pre-fills
 * the name only); with "Open: select several files" ticked, Open shows the multi-selection dialog
 * (kui_platform_open_files_dialog; allow_multiple is read by no other dialog, which always selects a single path). The
 * folder dialog has neither an initial folder nor filters. The path split only does string work on the two separators / and
 * \, it never touches the file system.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_HISTORY_MAX 6
#define KX_PATH_CAP 32768 /* covers the Windows path namespace (see kui_platform_open_file_dialog) */
#define KX_ID_CAP 48
#define KX_LINE_CAP 128

typedef struct {
    char* parent; /* malloc'd */
    char* name;   /* malloc'd */
} KxPathParts;

/* A growing NUL-terminated text (data is NULL until something is appended). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} KxText;

static KuiDocument* g_doc;
static char g_path[KX_PATH_CAP];         /* the dialogs write the chosen path here (static, not on the stack) */
static char* g_history[KX_HISTORY_MAX]; /* malloc'd lines, newest first */
static int g_history_count;

/* A malloc'd copy of the first `length` bytes of text (NUL-terminated); NULL when memory runs out. */
static char* dup_range(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

/* Live value of a form control as a malloc'd string (empty when there is none); free() it. NULL only when memory runs out. */
static char* control_value_dup(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* value = kuex_value_dup(element);
    if (element) kui_element_release(element);
    if (!value) value = dup_range("", 0);
    return value;
}

/* Whether a checkbox is ticked (0 when there is no such element or it has no checked state). */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* Appends part to text; returns 0 when memory runs out. Free text->data with free(). */
static int text_append(KxText* text, const char* part) {
    const size_t part_length = strlen(part);
    if (text->length + part_length + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 64;
        char* grown;
        while (text->length + part_length + 1 > capacity) capacity *= 2;
        grown = (char*)realloc(text->data, capacity);
        if (!grown) return 0;
        text->data = grown;
        text->capacity = capacity;
    }
    memcpy(text->data + text->length, part, part_length + 1);
    text->length += part_length;
    return 1;
}

/* The element is <kind><suffix> (openState, savePath, folderName, ...). */
static void set_kind_text(const char* kind, const char* suffix, const char* text) {
    char id[KX_ID_CAP];
    snprintf(id, sizeof id, "%s%s", kind, suffix);
    kuex_set_text(g_doc, id, text);
}

/* The filter drop-down's value -> the patterns handed to the open and the save dialog (text is the default). */
static size_t filters_for(const char* choice, const char* const** out) {
    static const char* const k_web[] = {"*.html", "*.css"};
    static const char* const k_all[] = {"*.*"};
    static const char* const k_text[] = {"*.txt", "*.md"};
    if (strcmp(choice, "web") == 0) {
        *out = k_web;
        return sizeof k_web / sizeof k_web[0];
    }
    if (strcmp(choice, "all") == 0) {
        *out = k_all;
        return sizeof k_all / sizeof k_all[0];
    }
    *out = k_text;
    return sizeof k_text / sizeof k_text[0];
}

/* "Filters: *.txt, *.md" */
static void filter_line(const char* choice, char* buf, size_t capacity) {
    const char* const* filters = NULL;
    const size_t count = filters_for(choice, &filters);
    size_t i;
    snprintf(buf, capacity, "Filters: ");
    for (i = 0; i < count; ++i) {
        const size_t used = strlen(buf);
        snprintf(buf + used, capacity - used, "%s%s", i ? ", " : "", filters[i]);
    }
}

/* The Save dialog's default path: "<folder> / <name>"; when one of the two is empty only the other is left (both empty: empty).
 * The separator is the one the folder itself uses (a backslash if it has one, else a slash): on Windows a backslash folder +
 * slash + name written mixed did not open the dialog in that folder. A malloc'd string (NULL when memory runs out). */
static char* join_path(const char* folder, const char* name) {
    const size_t folder_length = strlen(folder);
    const size_t name_length = strlen(name);
    char* joined;
    size_t used;
    if (folder_length == 0) return dup_range(name, name_length);
    if (name_length == 0) return dup_range(folder, folder_length);
    joined = (char*)malloc(folder_length + 1 + name_length + 1);
    if (!joined) return NULL;
    memcpy(joined, folder, folder_length);
    used = folder_length;
    if (folder[folder_length - 1] != '/' && folder[folder_length - 1] != '\\') {
        joined[used++] = strchr(folder, '\\') ? '\\' : '/';
    }
    memcpy(joined + used, name, name_length + 1);
    return joined;
}

/* join_path(#startDir, #saveAs), malloc'd (NULL when memory runs out). */
static char* default_save_path(void) {
    char* folder = control_value_dup("startDir");
    char* name = control_value_dup("saveAs");
    char* path = join_path(folder ? folder : "", name ? name : "");
    free(folder);
    free(name);
    return path;
}

/* The filter line and the "path the Save dialog will suggest" line: both are values about to be handed to a dialog, so they are
 * recalculated whenever an input changes. */
static void update_filter_line(void) {
    static const char k_prefix[] = "Save suggests: ";
    char line[KX_LINE_CAP];
    char* choice = control_value_dup("filter");
    char* suggested;
    const char* shown;
    char* hint;
    size_t hint_capacity;
    filter_line(choice ? choice : "", line, sizeof line);
    free(choice);
    kuex_set_text(g_doc, "filterText", line);
    suggested = default_save_path();
    if (!suggested) return;
    shown = suggested[0] ? suggested : "(nothing)";
    hint_capacity = sizeof k_prefix + strlen(shown);
    hint = (char*)malloc(hint_capacity);
    if (hint) {
        snprintf(hint, hint_capacity, "%s%s", k_prefix, shown);
        kuex_set_text(g_doc, "saveHint", hint);
        free(hint);
    }
    free(suggested);
}

/* Drops the trailing separators (keeping at least one character), then splits at the last / or \ into the parent and the name;
 * a parent that is empty ("/home") or ends with a colon ("C:\x") gets that separator back ("/", "C:\"). Returns 0 when memory
 * runs out. Free both parts with free_parts. */
static int split_path(const char* path, KxPathParts* parts) {
    size_t length = strlen(path);
    size_t at = 0;
    size_t i;
    int found = 0;
    parts->parent = NULL;
    parts->name = NULL;
    while (length > 1 && (path[length - 1] == '/' || path[length - 1] == '\\')) --length;
    for (i = length; i > 0; --i) {
        if (path[i - 1] == '/' || path[i - 1] == '\\') {
            at = i - 1;
            found = 1;
            break;
        }
    }
    if (!found) {
        parts->parent = dup_range("", 0);
        parts->name = dup_range(path, length);
    } else {
        const int add_separator = at == 0 || path[at - 1] == ':';
        parts->parent = (char*)malloc(at + 2);
        if (parts->parent) {
            size_t used = at;
            memcpy(parts->parent, path, at);
            if (add_separator) parts->parent[used++] = path[at];
            parts->parent[used] = '\0';
        }
        parts->name = dup_range(path + at + 1, length - at - 1);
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

static void free_parts(KxPathParts* parts) {
    free(parts->parent);
    free(parts->name);
    parts->parent = NULL;
    parts->name = NULL;
}

/* The extension: from the last dot of the name on (not for ".gitignore", not for "a."); (none) when there is no such dot. */
static const char* extension_of(const char* name) {
    const char* dot = strrchr(name, '.');
    if (!dot || dot == name || dot[1] == '\0') return "(none)";
    return dot;
}

/* Puts the line first, keeps at most KX_HISTORY_MAX lines and writes them all, joined by line feeds, into #history. */
static void push_history(const char* line) {
    char* copy = dup_range(line, strlen(line));
    char* joined;
    size_t total = 1;
    size_t used = 0;
    int i;
    if (!copy) return;
    if (g_history_count == KX_HISTORY_MAX) free(g_history[--g_history_count]);
    for (i = g_history_count; i > 0; --i) g_history[i] = g_history[i - 1];
    g_history[0] = copy;
    ++g_history_count;
    for (i = 0; i < g_history_count; ++i) total += strlen(g_history[i]) + 1;
    joined = (char*)malloc(total);
    if (!joined) return;
    for (i = 0; i < g_history_count; ++i) {
        const size_t length = strlen(g_history[i]);
        if (i) joined[used++] = '\n';
        memcpy(joined + used, g_history[i], length);
        used += length;
    }
    joined[used] = '\0';
    kuex_set_text(g_doc, "history", joined);
    free(joined);
}

/* "<label>: <tail>" into the history. */
static void push_history_for(const char* label, const char* tail) {
    const size_t label_length = strlen(label);
    const size_t tail_length = strlen(tail);
    char* line = (char*)malloc(label_length + 2 + tail_length + 1);
    if (!line) return;
    memcpy(line, label, label_length);
    memcpy(line + label_length, ": ", 2);
    memcpy(line + label_length + 2, tail, tail_length + 1);
    push_history(line);
    free(line);
}

/* kind: open / save / folder; a NULL or empty path means the user cancelled the dialog. */
static void show(const char* kind, const char* label, const char* path) {
    const int folder = strcmp(kind, "folder") == 0;
    const char* second = folder ? "Parent" : "Ext"; /* folderParent / openExt / saveExt */
    KxPathParts parts;
    if (!path || !path[0]) {
        set_kind_text(kind, "State", "Cancelled.");
        set_kind_text(kind, "Path", "");
        set_kind_text(kind, "Name", "-");
        set_kind_text(kind, second, "-");
        push_history_for(label, "cancelled");
        return;
    }
    if (!split_path(path, &parts)) return;
    set_kind_text(kind, "State", "Chosen.");
    set_kind_text(kind, "Path", path);
    set_kind_text(kind, "Name", parts.name);
    if (folder) set_kind_text(kind, second, parts.parent[0] ? parts.parent : "-");
    else set_kind_text(kind, second, extension_of(parts.name));
    free_parts(&parts);
    push_history_for(label, path);
}

/* The chosen path in g_path, or NULL when the dialog was cancelled (or failed). */
static const char* dialog_path(KuiStatus status, size_t length) {
    if (status != KUI_OK) return NULL;
    if (length >= sizeof g_path) length = sizeof g_path - 1;
    g_path[length] = '\0';
    return g_path;
}

/* The index-th path of the last multi-selection dialog as a malloc'd string (length query first, then the text);
 * NULL on failure. */
static char* open_files_path_dup(size_t index) {
    size_t length = 0;
    char* text;
    if (kui_platform_open_files_dialog_get_path(index, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_platform_open_files_dialog_get_path(index, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* The result of the multi-selection Open dialog (count paths waiting in the dialog layer): the state says how many, the paths go
 * one per line, the names and the extensions are each joined by ", " (an extension is listed once, in order of first
 * appearance); count 0 is a cancel, shown exactly as the single dialog's cancel. */
static void show_many(size_t count) {
    char** paths = NULL;
    KxPathParts* parts = NULL;
    KxText joined_paths = {NULL, 0, 0};
    KxText names = {NULL, 0, 0};
    KxText extensions = {NULL, 0, 0};
    KxText history_line = {NULL, 0, 0};
    char count_text[48];
    char state[64];
    size_t i;
    size_t j;
    int ok = 1;
    if (count == 0) {
        show("open", "Open", NULL);
        return;
    }
    paths = (char**)calloc(count, sizeof *paths);
    parts = (KxPathParts*)calloc(count, sizeof *parts);
    if (!paths || !parts) ok = 0;
    for (i = 0; ok && i < count; ++i) {
        paths[i] = open_files_path_dup(i);
        if (!paths[i] || !split_path(paths[i], &parts[i])) ok = 0;
    }
    for (i = 0; ok && i < count; ++i) {
        const char* ext = extension_of(parts[i].name);
        int known = 0;
        for (j = 0; j < i; ++j) known = known || strcmp(extension_of(parts[j].name), ext) == 0;
        if (i) ok = text_append(&joined_paths, "\n") && text_append(&names, ", ");
        ok = ok && text_append(&joined_paths, paths[i]) && text_append(&names, parts[i].name);
        if (ok && !known) {
            ok = (extensions.length == 0 || text_append(&extensions, ", ")) && text_append(&extensions, ext);
        }
    }
    snprintf(count_text, sizeof count_text, "%llu %s", (unsigned long long)count, count == 1 ? "file" : "files");
    snprintf(state, sizeof state, "Chosen %s.", count_text);
    ok = ok && text_append(&history_line, "Open: ") && text_append(&history_line, count_text) &&
         text_append(&history_line, " (") && text_append(&history_line, names.data ? names.data : "") &&
         text_append(&history_line, ")");
    if (ok) {
        set_kind_text("open", "State", state);
        set_kind_text("open", "Path", joined_paths.data);
        set_kind_text("open", "Name", names.data ? names.data : "");
        set_kind_text("open", "Ext", extensions.data ? extensions.data : "");
        push_history(history_line.data);
    }
    if (paths && parts) {
        for (i = 0; i < count; ++i) {
            free(paths[i]);
            free_parts(&parts[i]);
        }
    }
    free(paths);
    free(parts);
    free(joined_paths.data);
    free(names.data);
    free(extensions.data);
    free(history_line.data);
}

static void on_open(KuiEvent* event, void* user_data) {
    KuiCFileDialogOptions options;
    const char* const* filters = NULL;
    char* choice;
    char* dir;
    size_t length = 0;
    KuiStatus status;
    (void)event;
    (void)user_data;
    choice = control_value_dup("filter");
    dir = control_value_dup("startDir");
    memset(&options, 0, sizeof options);
    options.default_path = dir ? dir : "";
    options.filter_count = filters_for(choice ? choice : "", &filters);
    options.filters = filters;
    if (control_checked("multi")) {
        /* The multi-selection dialog: the chosen paths stay in the dialog layer until the next call;
         * a cancel (or a failure) is count 0. */
        size_t count = 0;
        options.title = "Open documents";
        options.allow_multiple = 1;
        status = kui_platform_open_files_dialog(&options, &count);
        free(choice);
        free(dir);
        show_many(status == KUI_OK ? count : 0);
        return;
    }
    options.title = "Open a document";
    status = kui_platform_open_file_dialog(&options, g_path, sizeof g_path, &length);
    free(choice);
    free(dir);
    show("open", "Open", dialog_path(status, length));
}

static void on_save(KuiEvent* event, void* user_data) {
    KuiCFileDialogOptions options;
    const char* const* filters = NULL;
    char* choice;
    char* suggested;
    size_t length = 0;
    KuiStatus status;
    (void)event;
    (void)user_data;
    choice = control_value_dup("filter");
    suggested = default_save_path();
    memset(&options, 0, sizeof options);
    options.title = "Save a document";
    options.default_path = suggested ? suggested : "";
    options.filter_count = filters_for(choice ? choice : "", &filters);
    options.filters = filters;
    status = kui_platform_save_file_dialog(&options, g_path, sizeof g_path, &length);
    free(choice);
    free(suggested);
    show("save", "Save", dialog_path(status, length));
}

static void on_folder(KuiEvent* event, void* user_data) {
    size_t length = 0;
    KuiStatus status;
    (void)event;
    (void)user_data;
    status = kui_platform_select_folder_dialog("Select a folder", 0, g_path, sizeof g_path, &length);
    show("folder", "Folder", dialog_path(status, length));
}

/* The filter drop-down's change and the input of "Start in folder" and "Default file name" all recalculate the same two lines. */
static void on_option_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    update_filter_line();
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
    update_filter_line();

    if (kuex_on(g_doc, "openBtn", "click", on_open, NULL)) return 1;
    if (kuex_on(g_doc, "saveBtn", "click", on_save, NULL)) return 1;
    if (kuex_on(g_doc, "folderBtn", "click", on_folder, NULL)) return 1;
    if (kuex_on(g_doc, "filter", "change", on_option_change, NULL)) return 1;
    if (kuex_on(g_doc, "startDir", "input", on_option_change, NULL)) return 1;
    if (kuex_on(g_doc, "saveAs", "input", on_option_change, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_04_file_dialog",
    "KUI — File Dialog",
    800, 600,
    0,
    "native/platform/04_file_dialog/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
