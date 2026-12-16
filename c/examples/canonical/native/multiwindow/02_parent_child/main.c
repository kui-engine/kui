/* native/multiwindow/02_parent_child (C version). Same page (examples/native/multiwindow/02_parent_child/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): a coordinator window (Parent) opens
 * child windows at run time - tool windows (not modal, at most 3) and the rename dialog (modal).
 * KUI's window API has no "owner" handle, so the parent / child relation is kept by the application, and this example makes it real:
 *   - the parent remembers the child windows it opened; the page lists them one by one (name, position, own Close button), and
 *     how many are open and how many were opened so far are counted, not guessed;
 *   - with "Follow this window when it moves" checked, the parent's move event takes the tool windows along (each child
 *     remembers its offset from the parent, and updates it when it is dragged itself);
 *   - closing the parent closes every child first (a child never outlives the parent); the theme button broadcasts the theme;
 *   - "Rename..." opens a modal dialog: while it is open the parent takes no input - on Windows the parent is disabled with
 *     kui_window_set_enabled (IsWindowEnabled is false in the operating system) and the page covers it with a scrim at the same
 *     time; other platforms have no equivalent, only the scrim. OK hands the new name back to the parent (the parent shows it, and
 *     so does every tool window), Cancel / the dialog's close button change nothing. The parent is restored before the dialog is
 *     destroyed, so that the system gives the activation back to the parent.
 * Every child is closed through kui_window_request_close (the same road as the system's close request); the parent's close
 * event then closes the children that are still open with kui_window_close (the forced close: the decision is made).
 * One page.html is loaded into three kinds of windows, the host sets data-role on the root (parent / tool / dialog); names
 * and other text are always written with textContent, never parsed as markup.
 * DevTools test switch: window N (creation order) listens on KUI_EXAMPLE_DEVTOOLS_PORT + N - 1; the child windows are created
 * here, so each one gets a script engine and its own DevTools server when the switch is set.
 *
 * The parent window, its page and its DevTools test switch come from the shared runtime (examples/c/runtime); this file is
 * the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_ASSET "native/multiwindow/02_parent_child/page.html"
#define KX_MAX_TOOLS 3
#define KX_TEXT_CAP 128
#define KX_EMDASH "\xE2\x80\x94"   /* U+2014 */
#define KX_ELLIPSIS "\xE2\x80\xA6" /* U+2026 */
#define KX_LQUOTE "\xE2\x80\x9C"   /* U+201C */
#define KX_RQUOTE "\xE2\x80\x9D"   /* U+201D */

/* One child window and what the example keeps about it (malloc'd, used until the process ends). */
typedef struct Child {
    KuiWindow* window;
    KuiDocument* doc;
    KuiScriptEngine* script; /* only with KUI_EXAMPLE_DEVTOOLS_PORT; lives until the process ends */
    int dialog;              /* the rename dialog (otherwise a tool window) */
    int number;              /* the tool window's number, 1 up (0 for the dialog) */
    int open;
    int dx;                  /* offset from the parent's top left corner */
    int dy;
} Child;

static KuiDocument* g_doc;  /* the parent's page */
static KuiWindow* g_parent;
static Child** g_children;  /* creation order */
static size_t g_child_count;
static size_t g_child_cap;
static Child* g_dialog;     /* the dialog that is open now, NULL when there is none */
static char* g_doc_name;
static int g_follow = 1;
static int g_spawned;       /* how many tool windows were opened so far */
static int g_window_count = 1; /* windows created so far, the parent included: window N listens on port + N - 1 */

static void set_attr(KuiDocument* doc, const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(KuiDocument* doc, const char* id, const char* name) {
    KuiElement* element = kuex_by_id(doc, id);
    if (!element) return;
    (void)kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

/* data-role / data-theme on the root of a page. */
static int set_root_attr(KuiDocument* doc, const char* name, const char* value) {
    KuiElement* root = NULL;
    if (kui_document_root(doc, &root) != KUI_OK || !root) return 1;
    (void)kui_element_set_attribute(root, name, 0, value, 0);
    kui_element_release(root);
    return 0;
}

static char* copy_text(const char* text) {
    size_t length = strlen(text);
    char* copy = (char*)malloc(length + 1);
    if (copy) memcpy(copy, text, length + 1);
    return copy;
}

/* The text without leading and trailing space / tab / CR / LF, malloc'd (free() it); NULL only when memory runs out. */
static char* trim_copy(const char* text) {
    const char* first = text;
    size_t length;
    char* copy;
    while (*first == ' ' || *first == '\t' || *first == '\r' || *first == '\n') ++first;
    length = strlen(first);
    while (length > 0 && (first[length - 1] == ' ' || first[length - 1] == '\t' || first[length - 1] == '\r' ||
                          first[length - 1] == '\n')) {
        --length;
    }
    copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, first, length);
    copy[length] = '\0';
    return copy;
}

/* What the user typed into a text box, trimmed (malloc'd; NULL when the element has no value or memory runs out). */
static char* trimmed_input(KuiDocument* doc, const char* id) {
    KuiElement* element = kuex_by_id(doc, id);
    char* raw = kuex_value_dup(element);
    char* trimmed;
    if (element) kui_element_release(element);
    if (!raw) return NULL;
    trimmed = trim_copy(raw);
    free(raw);
    return trimmed;
}

static void point_text(char* buffer, size_t capacity, int x, int y) {
    snprintf(buffer, capacity, "%d, %d", x, y);
}

static void window_position(KuiWindow* window, int* x, int* y) {
    *x = 0;
    *y = 0;
    (void)kui_window_get_position(window, x, y);
}

static int open_tools(void) {
    int count = 0;
    size_t i;
    for (i = 0; i < g_child_count; ++i) count += (g_children[i]->open && !g_children[i]->dialog) ? 1 : 0;
    return count;
}

static void log_line(const char* text) {
    kuex_set_text(g_doc, "parentLog", text);
}

/* The theme the parent shows now: only "light" counts as light. */
static const char* current_theme(void) {
    KuiElement* root = NULL;
    char theme[16];
    size_t length = 0;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return "dark";
    theme[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, theme, sizeof theme, &length) != KUI_OK) theme[0] = '\0';
    kui_element_release(root);
    return strcmp(theme, "light") == 0 ? "light" : "dark";
}

/* A Close button (the parent's row, or the tool window's own): asks that tool window to close, if it is still open. */
static void on_close_click(KuiEvent* event, void* user_data) {
    Child* target = (Child*)user_data;
    int closed = 0;
    (void)event;
    if (target->open) (void)kui_window_request_close(target->window, &closed);
}

/* One row of the child list: name, the child's position now, and its own Close button. */
static void append_row(KuiElement* list, Child* child) {
    char number[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    char label[KX_TEXT_CAP];
    int x;
    int y;
    KuiElement* row = kuex_make_element(g_doc, "div", NULL, NULL);
    KuiElement* name;
    KuiElement* where;
    KuiElement* button;
    snprintf(number, sizeof number, "%d", child->number);
    snprintf(label, sizeof label, "Tool window %s", number);
    name = kuex_make_element(g_doc, "span", label, NULL);
    window_position(child->window, &x, &y);
    point_text(text, sizeof text, x, y);
    where = kuex_make_element(g_doc, "span", text, NULL);
    button = kuex_make_element(g_doc, "button", "Close", NULL);
    if (row && name && where && button) {
        snprintf(label, sizeof label, "child-%s", number);
        (void)kui_element_set_class_name(row, "child", 0);
        (void)kui_element_set_attribute(row, "id", 0, label, 0);
        (void)kui_element_set_class_name(name, "cname", 0);
        (void)kui_element_set_class_name(where, "cpos", 0);
        snprintf(label, sizeof label, "cpos-%s", number);
        (void)kui_element_set_attribute(where, "id", 0, label, 0);
        (void)kui_element_set_class_name(button, "kx-btn kx-btn-sm", 0);
        snprintf(label, sizeof label, "close-%s", number);
        (void)kui_element_set_attribute(button, "id", 0, label, 0);
        (void)kui_element_set_attribute(button, "type", 0, "button", 0);
        /* The listener carries this child's record: the button closes that window, if it is still open. */
        (void)kui_element_add_event_listener(button, "click", 0, on_close_click, child, NULL);
        kuex_append_release(row, name);
        kuex_append_release(row, where);
        kuex_append_release(row, button);
        kuex_append_release(list, row);
        return;
    }
    if (row) kui_element_release(row);
    if (name) kui_element_release(name);
    if (where) kui_element_release(where);
    if (button) kui_element_release(button);
}

/* The parent's "open now / opened so far", whether "Open tool window" can still be pressed, and the child list (one row per
 * tool window, in creation order). */
static void render_children(void) {
    char text[KX_TEXT_CAP];
    const int open = open_tools();
    KuiElement* list;
    size_t i;
    snprintf(text, sizeof text, "%d", open);
    kuex_set_text(g_doc, "openCount", text);
    snprintf(text, sizeof text, "%d", g_spawned);
    kuex_set_text(g_doc, "spawnCount", text);
    if (open >= KX_MAX_TOOLS) set_attr(g_doc, "openTool", "disabled", "");
    else remove_attr(g_doc, "openTool", "disabled");
    kuex_set_class(g_doc, "emptyNote", open == 0 ? "empty" : "empty kx-hidden");

    list = kuex_by_id(g_doc, "childList");
    if (!list) return;
    (void)kui_element_set_inner_html(list, "", 0); /* drop the old rows (nothing from run time goes into markup) */
    for (i = 0; i < g_child_count; ++i) {
        if (!g_children[i]->open || g_children[i]->dialog) continue;
        append_row(list, g_children[i]);
    }
    kui_element_release(list);
}

/* Disable / restore the parent and show / hide the scrim in the page: while the dialog is open the parent takes no input.
 * Only Windows can disable the window; the other platforms answer "not supported" and only the scrim covers the page. */
static void set_parent_blocked(int blocked) {
    (void)kui_window_set_enabled(g_parent, blocked ? 0 : 1);
    kuex_set_class(g_doc, "scrim", blocked ? "scrim" : "scrim kx-hidden");
    kuex_set_text(g_doc, "docState", blocked ? "Waiting for the dialog" KX_ELLIPSIS : "");
}

/* The document's name on the parent, and in every tool window that is still open. */
static void show_doc_name(void) {
    size_t i;
    kuex_set_text(g_doc, "docName", g_doc_name);
    for (i = 0; i < g_child_count; ++i) {
        if (g_children[i]->open && !g_children[i]->dialog) kuex_set_text(g_children[i]->doc, "toolDoc", g_doc_name);
    }
}

static void show_follow(Child* child) {
    kuex_set_text(child->doc, "toolFollow", g_follow ? "Yes" : "No");
}

/* The offset from the parent (remembered when a child opens and when it is dragged itself). */
static void remember_offset(Child* child) {
    int parent_x;
    int parent_y;
    int x;
    int y;
    window_position(g_parent, &parent_x, &parent_y);
    window_position(child->window, &x, &y);
    child->dx = x - parent_x;
    child->dy = y - parent_y;
}

/* The dialog is going away (its close event): restore the parent before the dialog is destroyed, so that the system gives the
 * activation back to the parent. */
static void finish_dialog(Child* child) {
    child->open = 0;
    if (g_dialog == child) g_dialog = NULL;
    set_parent_blocked(0);
    (void)kui_window_focus(g_parent);
}

/* Opens a child window: a tool window goes to the right of the parent (32 px lower for every one already open), the dialog is
 * centred on the parent. NULL when the window could not be made. */
static Child* spawn_child(int dialog) {
    KuiWindowProps props;
    Child* child;
    char title[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    char page[4096];
    const char* env_port;
    int number = dialog ? 0 : g_spawned + 1;
    int order = g_window_count + 1; /* this window's place in the creation order */
    int parent_x;
    int parent_y;
    int parent_width = 0;
    int parent_height = 0;
    int x;
    int y;

    child = (Child*)calloc(1, sizeof *child);
    if (!child) return NULL;
    child->dialog = dialog;
    child->number = number;
    child->open = 1;
    if (dialog) snprintf(title, sizeof title, "KUI " KX_EMDASH " Rename Document");
    else snprintf(title, sizeof title, "KUI " KX_EMDASH " Tool Window %d", number);
    memset(&props, 0, sizeof props);
    props.title = title;
    props.width = dialog ? 380 : 340;
    props.height = dialog ? 260 : 280;
    props.no_resize = dialog; /* the dialog keeps its size */
    props.centered = 1;
    if (kui_window_create(&props, &child->window) != KUI_OK || !child->window) {
        free(child);
        return NULL;
    }
    if (!dialog) g_spawned = number;
    g_window_count = order;
    if (kui_window_get_document(child->window, &child->doc) != KUI_OK || !child->doc) {
        (void)kui_window_release(child->window);
        free(child);
        return NULL;
    }

    /* Test switch: every window gets a script engine (the verifier reads the page with Lua) and, once its page is loaded, its
     * own DevTools server on port + N - 1. */
    env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
    if (env_port && *env_port) {
        if (kui_script_engine_create(&child->script) == KUI_OK && child->script) {
            (void)kui_script_engine_bind_document(child->script, child->doc);
            (void)kui_window_set_script_engine(child->window, child->script);
        }
    }

    window_position(g_parent, &parent_x, &parent_y);
    (void)kui_window_get_size(g_parent, &parent_width, &parent_height);
    if (dialog) {
        (void)kui_window_set_position(child->window, parent_x + (parent_width - 380) / 2, parent_y + (parent_height - 260) / 2);
    } else {
        (void)kui_window_set_position(child->window, parent_x + parent_width + 24, parent_y + 40 + 32 * open_tools());
    }
    remember_offset(child);

    if (!kui_c_example_find_asset(KX_ASSET, page, sizeof page) ||
        kui_document_load_html_file(child->doc, page, 0) != KUI_OK) {
        (void)kui_window_release(child->window);
        (void)kui_document_release(child->doc);
        free(child);
        return NULL;
    }
    (void)set_root_attr(child->doc, "data-role", dialog ? "dialog" : "tool");
    (void)set_root_attr(child->doc, "data-theme", current_theme());
    if (env_port && *env_port) {
        int started = 0;
        (void)kui_window_start_devtools(child->window, (unsigned short)(atoi(env_port) + order - 1), &started);
    }

    if (g_child_count == g_child_cap) {
        size_t capacity = g_child_cap ? g_child_cap * 2 : 8;
        Child** grown = (Child**)realloc(g_children, capacity * sizeof *grown);
        if (!grown) {
            (void)kui_window_close(child->window);
            return NULL;
        }
        g_children = grown;
        g_child_cap = capacity;
    }
    g_children[g_child_count++] = child;

    if (dialog) {
        kuex_set_text(child->doc, "dlgError", "");
    } else {
        snprintf(text, sizeof text, "Tool window %d", number);
        kuex_set_text(child->doc, "toolTitle", text);
        kuex_set_text(child->doc, "toolDoc", g_doc_name);
        show_follow(child);
        window_position(child->window, &x, &y);
        point_text(text, sizeof text, x, y);
        kuex_set_text(child->doc, "toolPos", text);
    }
    return child;
}

/* A tool window was dragged: remember the new offset, show the position in the window and in the parent's list. */
static void on_tool_move(KuiEvent* event, void* user_data) {
    Child* target = (Child*)user_data;
    char text[KX_TEXT_CAP];
    char id[KX_TEXT_CAP];
    int x;
    int y;
    (void)event;
    if (!target->open) return;
    remember_offset(target);
    window_position(target->window, &x, &y);
    point_text(text, sizeof text, x, y);
    kuex_set_text(target->doc, "toolPos", text);
    snprintf(id, sizeof id, "cpos-%d", target->number);
    kuex_set_text(g_doc, id, text);
}

/* A tool window closes (its Close button, the parent's row button, the system's close request): the list follows. */
static void on_tool_closed(KuiEvent* event, void* user_data) {
    Child* target = (Child*)user_data;
    char text[KX_TEXT_CAP];
    (void)event;
    target->open = 0;
    render_children();
    snprintf(text, sizeof text, "Closed tool window %d", target->number);
    log_line(text);
}

static void open_tool(void) {
    Child* tool;
    char text[KX_TEXT_CAP];
    if (open_tools() >= KX_MAX_TOOLS) return;
    tool = spawn_child(0);
    if (!tool) return;
    (void)kui_window_add_event_listener(tool->window, "move", 0, on_tool_move, tool, 0, NULL);
    (void)kui_window_add_event_listener(tool->window, "close", 0, on_tool_closed, tool, 0, NULL);
    (void)kuex_on(tool->doc, "toolClose", "click", on_close_click, tool);
    render_children();
    snprintf(text, sizeof text, "Opened tool window %d", tool->number);
    log_line(text);
}

/* Is the name in the dialog valid: not empty once the spaces around it are cut off; when not, OK is greyed out and the reason
 * is written. */
static void validate_dialog(Child* dialog) {
    char* name = trimmed_input(dialog->doc, "dlgInput");
    const int valid = name && name[0] != '\0';
    free(name);
    kuex_set_text(dialog->doc, "dlgError", valid ? "" : "The name cannot be empty.");
    if (valid) remove_attr(dialog->doc, "dlgOk", "disabled");
    else set_attr(dialog->doc, "dlgOk", "disabled", "");
}

static void on_dialog_closed(KuiEvent* event, void* user_data) {
    (void)event;
    finish_dialog((Child*)user_data);
}

static void on_dialog_input(KuiEvent* event, void* user_data) {
    (void)event;
    validate_dialog((Child*)user_data);
}

static void on_dialog_cancel(KuiEvent* event, void* user_data) {
    Child* target = (Child*)user_data;
    int closed = 0;
    (void)event;
    if (!target->open) return;
    log_line("Rename cancelled");
    (void)kui_window_request_close(target->window, &closed);
}

static void on_dialog_ok(KuiEvent* event, void* user_data) {
    Child* target = (Child*)user_data;
    char* name;
    char* message;
    size_t capacity;
    int closed = 0;
    (void)event;
    if (!target->open) return;
    name = trimmed_input(target->doc, "dlgInput");
    if (!name || name[0] == '\0') {
        free(name);
        return;
    }
    free(g_doc_name);
    g_doc_name = name;
    show_doc_name();
    capacity = strlen(name) + 64;
    message = (char*)malloc(capacity);
    if (message) {
        snprintf(message, capacity, "Renamed the document to " KX_LQUOTE "%s" KX_RQUOTE, name);
        log_line(message);
        free(message);
    }
    (void)kui_window_request_close(target->window, &closed);
}

static void open_dialog(void) {
    Child* dialog;
    KuiElement* input;
    if (g_dialog) { /* one is open already: give it the focus, do not open a second one */
        (void)kui_window_focus(g_dialog->window);
        return;
    }
    dialog = spawn_child(1);
    if (!dialog) return;
    g_dialog = dialog;
    input = kuex_by_id(dialog->doc, "dlgInput");
    if (input) {
        (void)kui_element_set_value(input, g_doc_name, 0); /* no input event */
        kui_element_release(input);
    }
    validate_dialog(dialog);
    set_parent_blocked(1);
    (void)kui_window_add_event_listener(dialog->window, "close", 0, on_dialog_closed, dialog, 0, NULL);
    (void)kuex_on(dialog->doc, "dlgInput", "input", on_dialog_input, dialog);
    (void)kuex_on(dialog->doc, "dlgCancel", "click", on_dialog_cancel, dialog);
    (void)kuex_on(dialog->doc, "dlgOk", "click", on_dialog_ok, dialog);
    (void)kui_window_focus(dialog->window);
}

static void on_open_tool(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    open_tool();
}

static void on_rename(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    open_dialog();
}

static void on_follow_change(KuiEvent* event, void* user_data) {
    KuiElement* box = kuex_by_id(g_doc, "follow");
    int checked = 0;
    size_t i;
    (void)event;
    (void)user_data;
    if (box) {
        (void)kui_element_get_checked(box, &checked);
        kui_element_release(box);
    }
    g_follow = checked != 0;
    for (i = 0; i < g_child_count; ++i) {
        Child* child = g_children[i];
        if (!child->open || child->dialog) continue;
        if (g_follow) remember_offset(child); /* checked again: follow from where it is now */
        show_follow(child);
    }
}

/* The parent moves: with Follow checked, the tool windows go along (by the offset each one remembers). */
static void on_parent_move(KuiEvent* event, void* user_data) {
    int parent_x;
    int parent_y;
    size_t i;
    (void)event;
    (void)user_data;
    if (!g_follow) return;
    window_position(g_parent, &parent_x, &parent_y);
    for (i = 0; i < g_child_count; ++i) {
        Child* child = g_children[i];
        if (!child->open || child->dialog) continue;
        (void)kui_window_set_position(child->window, parent_x + child->dx, parent_y + child->dy);
    }
}

/* The parent closes (nobody vetoes it): the children that are still open are closed for good first - a child never outlives
 * the parent. */
static void on_parent_close(KuiEvent* event, void* user_data) {
    size_t i;
    (void)event;
    (void)user_data;
    for (i = 0; i < g_child_count; ++i) {
        Child* child = g_children[i];
        if (!child->open) continue;
        child->open = 0;
        (void)kui_window_close(child->window);
    }
    g_dialog = NULL;
}

/* The theme goes to every child that is still open. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    size_t i;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        const char* next = dark ? "light" : "dark";
        (void)kui_element_set_attribute(root, "data-theme", 0, next, 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
        for (i = 0; i < g_child_count; ++i) {
            if (g_children[i]->open) (void)set_root_attr(g_children[i]->doc, "data-theme", next);
        }
    }
    kui_element_release(root);
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    g_parent = host->window;
    g_doc_name = copy_text("Untitled");
    if (!g_doc_name) return 1;

    if (set_root_attr(g_doc, "data-role", "parent")) return 1;
    render_children();

    if (kuex_on(g_doc, "openTool", "click", on_open_tool, NULL)) return 1;
    if (kuex_on(g_doc, "renameBtn", "click", on_rename, NULL)) return 1;
    if (kuex_on(g_doc, "follow", "change", on_follow_change, NULL)) return 1;
    if (kui_window_add_event_listener(g_parent, "move", 0, on_parent_move, NULL, 0, NULL) != KUI_OK) return 1;
    if (kui_window_add_event_listener(g_parent, "close", 0, on_parent_close, NULL, 0, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_multiwindow_02_parent_child",
    "KUI — Parent Window",
    640, 480,
    0,
    "native/multiwindow/02_parent_child/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
