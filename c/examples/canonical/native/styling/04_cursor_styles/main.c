/* native/styling/04_cursor_styles (C version). Same page (examples/native/styling/04_cursor_styles/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): #tiles holds sixteen tiles
 * that each write one cursor value, #group holds three tiles that show inheritance (the outer group says cursor: pointer,
 * a tile that writes nothing inherits it, one that writes text uses its own, one that writes auto goes back to auto). When
 * the pointer moves onto a tile the host reads that tile's computed cursor - the value the engine uses to decide which
 * cursor to show; the cursor shape itself is drawn by the system, so neither the page nor a screenshot shows it. The
 * listeners sit on the outer #area (mouseover bubbles up from the tile just entered, so the event target is that tile); the
 * readings are cleared when the pointer leaves #area.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <ctype.h>

#define KX_LOG_LINES 5
#define KX_LINE_CAP 192
#define KX_NAME_CAP 96
#define KX_VALUE_CAP 64
#define KX_CLASS_CAP 256

/* The example's state (the page is the view): how many tiles were entered, and the last five log lines. */
static KuiDocument* g_doc;
static int g_entered = 0;
static char g_lines[KX_LOG_LINES][KX_LINE_CAP];
static int g_line_count = 0;

/* A tile has the word "tile" in its class list; gaps and the outer containers only update the readings, they are not
 * counted. */
static int is_tile(KuiElement* element) {
    char classes[KX_CLASS_CAP];
    size_t length = 0;
    int has = 0;
    const char* p;
    classes[0] = '\0';
    if (kui_element_has_attribute(element, "class", 0, &has) != KUI_OK || !has) return 0;
    if (kui_element_get_attribute(element, "class", 0, classes, sizeof classes, &length) != KUI_OK) return 0;
    classes[sizeof classes - 1] = '\0';
    p = classes;
    while (*p) {
        size_t n = 0;
        while (*p && isspace((unsigned char)*p)) ++p;
        while (p[n] && !isspace((unsigned char)p[n])) ++n;
        if (n == 4 && strncmp(p, "tile", 4) == 0) return 1;
        p += n;
    }
    return 0;
}

/* The log keeps only the last few lines. */
static void note(const char* line) {
    char text[KX_LOG_LINES * KX_LINE_CAP];
    size_t used = 0;
    int i;
    if (g_line_count == KX_LOG_LINES) {
        memmove(g_lines[0], g_lines[1], (size_t)(KX_LOG_LINES - 1) * KX_LINE_CAP);
        --g_line_count;
    }
    snprintf(g_lines[g_line_count++], KX_LINE_CAP, "%s", line);
    text[0] = '\0';
    for (i = 0; i < g_line_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_lines[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* The pointer moved onto target: read its computed cursor. */
static void entered(KuiElement* target) {
    char cursor[KX_VALUE_CAP];
    char name[KX_NAME_CAP];
    char text[KX_LINE_CAP];
    size_t length = 0;
    cursor[0] = '\0';
    if (kui_element_get_computed_style_value(target, "cursor", 0, cursor, sizeof cursor, &length) != KUI_OK) {
        cursor[0] = '\0';
    }
    cursor[sizeof cursor - 1] = '\0';
    if (is_tile(target)) {
        kuex_element_text(target, name, sizeof name);
        ++g_entered;
        kuex_set_text(g_doc, "hovName", name);
        kuex_set_text(g_doc, "rCursor", cursor);
        snprintf(text, sizeof text, "%d", g_entered);
        kuex_set_text(g_doc, "rCount", text);
        snprintf(text, sizeof text, "%s -> %s", name, cursor);
        note(text);
    } else {
        kuex_set_text(g_doc, "hovName", "(between tiles)");
        kuex_set_text(g_doc, "rCursor", cursor);
    }
}

static void on_over(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    entered(target);
    kui_element_release(target);
}

static void on_leave(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_text(g_doc, "hovName", "-");
    kuex_set_text(g_doc, "rCursor", "-");
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    dark = strcmp(current, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    return kuex_on(g_doc, "area", "mouseover", on_over, NULL) || kuex_on(g_doc, "area", "mouseleave", on_leave, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_04_cursor_styles",
    "KUI — Cursor Styles",
    800, 600,
    0,
    "native/styling/04_cursor_styles/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
