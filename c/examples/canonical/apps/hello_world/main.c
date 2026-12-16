/* apps/hello_world (C version). Same page (examples/apps/hello_world/page.html, shared by every language) and the same host
 * logic as the C++ master (main.cpp next to that page): the starting point of a KUI window application - one HTML page plus a
 * few lines of host code. Every click on "Click me" (a real <button>, so Tab + Enter / Space work too) adds one to the counter;
 * from 5 clicks the counter turns warm, from 10 it turns to the "done" colour. The host only switches the counter's class
 * (warm / done); the colours come from the shared style's theme tokens, so a theme switch recolours it without the host.
 * The status line says how many clicks so far, the hint line where the next colour change is; Reset goes back to 0.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define WARM_AT 5
#define DONE_AT 10

static KuiDocument* g_doc;
static int g_count;

static void render(void) {
    char text[64];
    snprintf(text, sizeof text, "%d", g_count);
    kuex_set_text(g_doc, "counter", text);

    if (g_count == 0)
        snprintf(text, sizeof text, "Not clicked yet");
    else if (g_count == 1)
        snprintf(text, sizeof text, "Clicked 1 time");
    else
        snprintf(text, sizeof text, "Clicked %d times", g_count);
    kuex_set_text(g_doc, "status", text);

    if (g_count >= DONE_AT)
        snprintf(text, sizeof text, "All colors reached");
    else
        snprintf(text, sizeof text, "Next color at %d clicks", g_count >= WARM_AT ? DONE_AT : WARM_AT);
    kuex_set_text(g_doc, "next", text);

    kuex_set_class(g_doc, "counter",
                   g_count >= DONE_AT ? "counter done" : g_count >= WARM_AT ? "counter warm" : "counter");
}

static void on_click(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_count;
    render();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_count = 0;
    render();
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
    if (kuex_on(g_doc, "clickBtn", "click", on_click, NULL)) return 1;
    if (kuex_on(g_doc, "resetBtn", "click", on_reset, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_hello_world",
    "KUI — Hello World",
    800, 600,
    0,
    "apps/hello_world/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
