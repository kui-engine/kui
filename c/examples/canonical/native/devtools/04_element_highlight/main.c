/* native/devtools/04_element_highlight (C version). Same page (examples/native/devtools/04_element_highlight/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): DevTools' DOM.highlight /
 * DOM.clearHighlight make the engine paint one element's box model in the window -- orange = margin, yellow = border,
 * green = padding, blue = content, plus a size badge (width x height) and a tag badge (tag#id), drawn above the document
 * content without touching any style or triggering a layout.
 *   - The element list on the right: the mouse over a row (mouseenter) highlights that element in the window; moving away
 *     (mouseleave) falls back to the pinned element or to nothing; a click on a row pins it (again = unpin);
 *   - Pick mode: while on, moving the mouse over the sample page on the left highlights the element under it (the event
 *     target, or the nearest ancestor that has an id), like the "select element" tool of a browser's DevTools;
 *   - Clear highlight drops the pin and the highlight; the two state lines (Highlighted / Pinned) say who the host has
 *     asked the engine to highlight / pin right now;
 *   - Every command is a CDP command run in-process (kui_devtools_dispatch_command; DOM.highlight takes the element id) --
 *     the same one an external DevTools front end sends. The DevTools server is started once the window exists
 *     (kui_window_start_devtools); the corner of the page shows its port and how many clients are connected (never the
 *     token or the full address). F12 (kui_platform_set_f12_devtools_enabled) opens the full DevTools in the system browser.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_MIDDLE_DOT "\xC2\xB7" /* U+00B7 */
#define KX_DASH "\xE2\x80\x94"   /* U+2014 */

static KuiWindow* g_window;
static KuiDocument* g_doc;
static const char* g_current; /* the element highlighted right now (an entry of k_ids; NULL = none) */
static const char* g_pinned;  /* the pinned element (an entry of k_ids; NULL = none) */
static int g_pick;

/* The elements of the sample page the list shows (each row is #row-<id>), and how deep each one sits. */
static const char* const k_ids[] = {"lab", "panel", "heading", "tiles", "tileA", "tileB", "tileC", "note"};
static const int k_depth[] = {0, 1, 2, 2, 3, 3, 3, 2};
#define K_ROW_COUNT (sizeof k_ids / sizeof k_ids[0])

/* ---- Small string helpers ----------------------------------------------------------------------------------------- */

/* A malloc'd copy of text (NULL when memory runs out). */
static char* copy_text(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/* text, or an empty string when it is NULL (a malloc that failed). */
static const char* nz(const char* text) {
    return text ? text : "";
}

/* A growable NUL-terminated string; data stays NULL until something is appended (free() it). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} KxText;

/* Appends length bytes of piece; the piece is dropped when memory runs out. */
static void text_append(KxText* text, const char* piece, size_t length) {
    if (length == 0) return;
    if (text->length + length + 1 > text->capacity) {
        size_t wanted = text->capacity ? text->capacity : 64;
        char* grown;
        while (wanted < text->length + length + 1) wanted *= 2;
        grown = (char*)realloc(text->data, wanted);
        if (!grown) return;
        text->data = grown;
        text->capacity = wanted;
    }
    memcpy(text->data + text->length, piece, length);
    text->length += length;
    text->data[text->length] = '\0';
}

static void text_append_str(KxText* text, const char* piece) {
    if (piece) text_append(text, piece, strlen(piece));
}

/* Appends text as the inside of a JSON string literal: " \ and the usual control characters escaped. */
static void append_json_escaped(KxText* out, const char* text) {
    const char* run = text;
    const char* p;
    for (p = text; *p; ++p) {
        const char* escape = NULL;
        switch (*p) {
            case '"': escape = "\\\""; break;
            case '\\': escape = "\\\\"; break;
            case '\n': escape = "\\n"; break;
            case '\r': escape = "\\r"; break;
            case '\t': escape = "\\t"; break;
            default: break;
        }
        if (escape) {
            text_append(out, run, (size_t)(p - run));
            text_append_str(out, escape);
            run = p + 1;
        }
    }
    text_append(out, run, (size_t)(p - run));
}

/* The id of an element, malloc'd ("" when it has none). */
static char* element_id_dup(KuiElement* element) {
    size_t length = 0;
    char* text;
    if (kui_element_get_id(element, NULL, 0, &length) != KUI_OK) return copy_text("");
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_element_get_id(element, text, length + 1, NULL) != KUI_OK) text[0] = '\0';
    return text;
}

/* ---- DevTools commands, run in-process ----------------------------------------------------------------------------- */

/* The response of a CDP command run in-process, malloc'd (NULL on failure; free() it). */
static char* dispatch_command(const char* command) {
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

/* Runs {"id":1,"method":<method>,"params":<params>}; malloc'd response ("" when the command could not run). */
static char* devtools_command(const char* method, const char* params) {
    KxText command = {NULL, 0, 0};
    char* response;
    text_append_str(&command, "{\"id\":1,\"method\":\"");
    text_append_str(&command, method);
    text_append_str(&command, "\",\"params\":");
    text_append_str(&command, params ? params : "{}");
    text_append_str(&command, "}");
    response = dispatch_command(nz(command.data));
    free(command.data);
    return response ? response : copy_text("");
}

/* {"id":"<id>"} with the id escaped; malloc'd. */
static char* id_params(const char* id) {
    KxText params = {NULL, 0, 0};
    text_append_str(&params, "{\"id\":\"");
    append_json_escaped(&params, id);
    text_append_str(&params, "\"}");
    return params.data ? params.data : copy_text("{}");
}

/* ---- The element list ---------------------------------------------------------------------------------------------- */

static int same_id(const char* a, const char* b) {
    return a && b && strcmp(a, b) == 0;
}

/* The entry of k_ids that equals id; NULL when id is not one of the listed elements. */
static const char* known_id(const char* id) {
    size_t i;
    for (i = 0; i < K_ROW_COUNT; ++i) {
        if (strcmp(id, k_ids[i]) == 0) return k_ids[i];
    }
    return NULL;
}

/* The text of this element's row in the list (tag#id); the id itself when the row is missing. */
static void describe(const char* id, char* out, size_t capacity) {
    char row_id[64];
    KuiElement* row;
    snprintf(row_id, sizeof row_id, "row-%s", id);
    row = kuex_by_id(g_doc, row_id);
    if (row) {
        kuex_element_text(row, out, capacity);
        kui_element_release(row);
    } else {
        snprintf(out, capacity, "%s", id);
    }
}

/* The style of every row (the highlighted one and the pinned one each have a class), then the two state lines. */
static void render_rows(void) {
    char row_id[64];
    char classes[64];
    char name[128];
    char text[192];
    size_t i;
    for (i = 0; i < K_ROW_COUNT; ++i) {
        snprintf(row_id, sizeof row_id, "row-%s", k_ids[i]);
        snprintf(classes, sizeof classes, "row d%d%s%s", k_depth[i], same_id(g_current, k_ids[i]) ? " is-on" : "",
                 same_id(g_pinned, k_ids[i]) ? " is-pinned" : "");
        kuex_set_class(g_doc, row_id, classes);
    }
    if (g_current) {
        describe(g_current, name, sizeof name);
        snprintf(text, sizeof text, "Highlighted: %s", name);
        kuex_set_text(g_doc, "hlState", text);
    } else {
        kuex_set_text(g_doc, "hlState", "Nothing highlighted");
    }
    if (g_pinned) {
        describe(g_pinned, name, sizeof name);
        snprintf(text, sizeof text, "Pinned: %s", name);
        kuex_set_text(g_doc, "pinState", text);
    } else {
        kuex_set_text(g_doc, "pinState", "Nothing pinned: click a row to pin it");
    }
}

/* DOM.highlight: id must be an entry of k_ids. The highlight only counts when the engine answers "ok":true. */
static void highlight(const char* id) {
    char* params = id_params(id);
    char* response = devtools_command("DOM.highlight", params);
    g_current = strstr(response, "\"ok\":true") ? id : NULL;
    free(params);
    free(response);
    render_rows();
}

static void clear_highlight(void) {
    char* response = devtools_command("DOM.clearHighlight", "{}");
    free(response);
    g_current = NULL;
    render_rows();
}

/* After the mouse has left: back to the pinned element, or nothing when nothing is pinned. */
static void restore(void) {
    if (!g_pinned) clear_highlight();
    else highlight(g_pinned);
}

/* ---- The host ----------------------------------------------------------------------------------------------------- */

/* The DevTools state in the corner: port and client count (the token is never shown). */
static void render_devtools_state(void) {
    int running = 0;
    uint16_t port = 0;
    uint32_t clients = 0;
    char text[64];
    if (kui_window_get_devtools_state(g_window, &running, &port, &clients) != KUI_OK) running = 0;
    if (!running) {
        kuex_set_class(g_doc, "devState", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "devState", "DevTools is not running");
        return;
    }
    kuex_set_class(g_doc, "devState", clients > 0 ? "kx-tag kx-tag-success" : "kx-tag kx-tag-accent");
    snprintf(text, sizeof text, "DevTools :%u " KX_MIDDLE_DOT " %u %s", (unsigned)port, (unsigned)clients,
             clients == 1 ? "client" : "clients");
    kuex_set_text(g_doc, "devState", text);
}

/* The client count changes without the host being involved, so the corner is refreshed on a timer. */
static void on_tick(void* user_data) {
    (void)user_data;
    render_devtools_state();
}

/* user_data of the row listeners is the index of the row in k_ids. */
static const char* row_id_of(void* user_data) {
    return k_ids[(size_t)(uintptr_t)user_data];
}

static void on_row_enter(KuiEvent* event, void* user_data) {
    (void)event;
    highlight(row_id_of(user_data));
}

static void on_row_leave(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    restore();
}

/* A click pins the row (a second click on the pinned row unpins it), then highlights it. */
static void on_row_click(KuiEvent* event, void* user_data) {
    const char* target = row_id_of(user_data);
    (void)event;
    g_pinned = same_id(g_pinned, target) ? NULL : target;
    highlight(target);
}

/* Pick mode: the mouse moves over the sample page; the element under it (the target, or the nearest ancestor that has an
 * id and is in the list) gets highlighted unless it already is. */
static void on_lab_move(KuiEvent* event, void* user_data) {
    KuiElement* current = NULL;
    (void)user_data;
    if (!g_pick) return;
    if (kui_event_get_target(event, &current) != KUI_OK) return;
    while (current) {
        char* id = element_id_dup(current);
        const char* hit = (id && id[0]) ? known_id(id) : NULL;
        KuiElement* parent = NULL;
        free(id);
        if (hit) {
            kui_element_release(current);
            if (!same_id(hit, g_current)) highlight(hit);
            return;
        }
        if (kui_element_parent(current, &parent) != KUI_OK) parent = NULL;
        kui_element_release(current);
        current = parent;
    }
}

static void on_lab_leave(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_pick) restore();
}

static void on_pick_change(KuiEvent* event, void* user_data) {
    KuiElement* toggle = kuex_by_id(g_doc, "pickToggle");
    int checked = 0;
    (void)event;
    (void)user_data;
    if (toggle) {
        if (kui_element_get_checked(toggle, &checked) != KUI_OK) checked = 0;
        kui_element_release(toggle);
    }
    g_pick = checked != 0;
    if (!g_pick) restore();
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_pinned = NULL;
    clear_highlight();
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
    int started = 0;
    KuiTimerId timer = 0;
    char row_id[64];
    size_t i;
    g_window = host->window;
    g_doc = host->document;

    /* F12 starts the DevTools server and opens it in the system browser. */
    kui_platform_set_f12_devtools_enabled(1);
    /* Port 0 = pick a free one; a server the runner already started (KUI_EXAMPLE_DEVTOOLS_PORT) is simply returned. */
    kui_window_start_devtools(g_window, 0, &started);
    render_devtools_state();
    if (kui_platform_set_interval(on_tick, NULL, 500, &timer) != KUI_OK) return 1;
    render_rows();

    /* Every row: the mouse over it highlights its element, leaving restores, a click pins. */
    for (i = 0; i < K_ROW_COUNT; ++i) {
        void* index = (void*)(uintptr_t)i;
        snprintf(row_id, sizeof row_id, "row-%s", k_ids[i]);
        if (kuex_on(g_doc, row_id, "mouseenter", on_row_enter, index) ||
            kuex_on(g_doc, row_id, "mouseleave", on_row_leave, NULL) ||
            kuex_on(g_doc, row_id, "click", on_row_click, index)) {
            return 1;
        }
    }

    return kuex_on(g_doc, "lab", "mousemove", on_lab_move, NULL) ||
           kuex_on(g_doc, "lab", "mouseleave", on_lab_leave, NULL) ||
           kuex_on(g_doc, "pickToggle", "change", on_pick_change, NULL) ||
           kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_devtools_04_element_highlight",
    "KUI " KX_DASH " Element Highlight",
    800, 600,
    0,
    "native/devtools/04_element_highlight/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
