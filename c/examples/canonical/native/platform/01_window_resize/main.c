/* native/platform/01_window_resize (C version). Same page (examples/native/platform/01_window_resize/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): every time the window changes its
 * size (dragging an edge, maximize, a resize call - whatever the source) the platform calls the onResize callback with the
 * new client size (CSS px). In that callback the host writes the width, the height, the aspect ratio, the orientation, the
 * breakpoint name and "how many notifications arrived" into the page; the number of grid columns is decided by the page's own
 * media queries from the same viewport width (host and style share one set of breakpoints: under 640 is Compact, 640 to 959
 * is Regular, 960 and up is Wide). The three preset buttons call kui_window_resize, which really changes the native window,
 * so the whole chain is visible without dragging an edge. The aspect ratio uses integer maths rounded to two decimals, no
 * floating-point formatting.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_TEXT_CAP 64

static KuiDocument* g_doc;
static KuiWindow* g_window;
static int g_events;

/* Breakpoint name: the same boundaries as the media queries in page.html (max-width: 639px / min-width: 960px). */
static const char* breakpoint_name(uint32_t width) {
    if (width < 640) return "Compact";
    if (width >= 960) return "Wide";
    return "Regular";
}

static const char* orientation_name(uint32_t width, uint32_t height) {
    if (width > height) return "Landscape";
    if (width < height) return "Portrait";
    return "Square";
}

/* Width / height rounded to two decimals (0.00 when the height is 0: a minimized window reports 0 x 0). */
static void aspect_text(uint32_t width, uint32_t height, char* buf, size_t capacity) {
    unsigned long long hundredths;
    unsigned long long fraction;
    if (height == 0) {
        snprintf(buf, capacity, "0.00");
        return;
    }
    hundredths = ((unsigned long long)width * 100ULL + height / 2) / height;
    fraction = hundredths % 100ULL;
    snprintf(buf, capacity, "%llu.%s%llu", hundredths / 100ULL, fraction < 10 ? "0" : "", fraction);
}

static void render(uint32_t width, uint32_t height) {
    char text[KX_TEXT_CAP];
    snprintf(text, sizeof text, "%u", (unsigned)width);
    kuex_set_text(g_doc, "w", text);
    snprintf(text, sizeof text, "%u", (unsigned)height);
    kuex_set_text(g_doc, "h", text);
    aspect_text(width, height, text, sizeof text);
    kuex_set_text(g_doc, "aspect", text);
    kuex_set_text(g_doc, "orient", orientation_name(width, height));
    kuex_set_text(g_doc, "bp", breakpoint_name(width));
    snprintf(text, sizeof text, "%d", g_events);
    kuex_set_text(g_doc, "events", text);
}

/* Called by the platform on every size change, also for the ones the preset buttons cause below. */
static void on_resize(uint32_t width, uint32_t height, void* user_data) {
    (void)user_data;
    ++g_events;
    render(width, height);
}

/* The preset buttons really change the native window's client size; the onResize notification that follows refreshes the
 * numbers. */
static void on_preset_compact(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_window_resize(g_window, 520, 420);
}

static void on_preset_regular(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_window_resize(g_window, 800, 600);
}

static void on_preset_wide(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_window_resize(g_window, 1100, 700);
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
    int width = 0;
    int height = 0;
    g_doc = host->document;
    g_window = host->window;

    /* First paint with the window's current client size, then follow every resize. */
    if (kui_window_get_size(g_window, &width, &height) != KUI_OK) return 1;
    render((uint32_t)width, (uint32_t)height);
    if (kui_window_on_resize(g_window, on_resize, NULL) != KUI_OK) return 1;

    if (kuex_on(g_doc, "presetCompact", "click", on_preset_compact, NULL)) return 1;
    if (kuex_on(g_doc, "presetRegular", "click", on_preset_regular, NULL)) return 1;
    if (kuex_on(g_doc, "presetWide", "click", on_preset_wide, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_01_window_resize",
    "KUI — Window Resize",
    800, 600,
    0,
    "native/platform/01_window_resize/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
