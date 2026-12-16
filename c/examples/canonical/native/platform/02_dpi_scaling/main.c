/* native/platform/02_dpi_scaling (C version). Same page (examples/native/platform/02_dpi_scaling/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the window's device pixel ratio (DPR)
 * says how many device pixels one CSS pixel covers. The page shows the DPR, the percentage, the primary monitor's scale, the
 * window's CSS size and device-pixel size, the closest standard scale step, and what three fixed CSS widths cover right now -
 * these numbers are not read once at start-up. KUI has no separate "DPI changed" event: on Windows, when the window moves to
 * another monitor or the system scale changes (WM_DPICHANGED), the engine resizes the window to the size the system suggests
 * (so the window's resize notification arrives) and hands the new DPR to the render backend in the same handler - after the
 * resize. So after a resize, the end of a move (moveend) or getting focus (focus) the host does not read inside the callback:
 * it waits with a 0 ms one-shot timer until the current message is done, then reads the DPR and the size, and merges a burst
 * of notifications into one refresh. The page shows how many refreshes ran and who triggered the last one. Every rounding
 * goes through a double and rounds half up, so the three languages print the same digits.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_TEXT_CAP 96
#define KX_LABEL_CAP 32
#define KX_SOURCE_CAP 32
#define KX_PRESET_COUNT 7
#define KX_TIMES "\xC3\x97" /* U+00D7 */

/* The standard Windows scale steps, in percent. */
static const int k_presets[KX_PRESET_COUNT] = {100, 125, 150, 175, 200, 250, 300};

static KuiDocument* g_doc;
static KuiWindow* g_window;
static int g_updates;
static int g_pending;
static char g_source[KX_SOURCE_CAP] = "startup";

/* Rounds half up: value * factor + 0.5, truncated (a float DPR of 1.25 is still 1.25 as a double). */
static int round_scaled(double value, double factor) {
    const double scaled = value * factor;
    return (int)(scaled + 0.5);
}

/* Two decimals (DPR 1.25 -> "1.25", 2 -> "2.00"). */
static void two_decimals(float value, char* buf, size_t capacity) {
    const int hundredths = round_scaled((double)value, 100.0);
    const int fraction = hundredths % 100;
    snprintf(buf, capacity, "%d.%s%d", hundredths / 100, fraction < 10 ? "0" : "", fraction);
}

/* The standard step closest to `percent`; on a tie the smaller one wins. */
static int nearest_preset(int percent) {
    int best = k_presets[0];
    int i;
    for (i = 0; i < KX_PRESET_COUNT; ++i) {
        const int preset = k_presets[i];
        const int diff = preset > percent ? preset - percent : percent - preset;
        const int best_diff = best > percent ? best - percent : percent - best;
        if (diff < best_diff) best = preset;
    }
    return best;
}

/* CSS pixels as device pixels, rounded. */
static void device_text(int css, float dpr, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%d", round_scaled((double)css, (double)dpr));
}

/* Reads the DPR and the window size now and pushes everything back to the page. */
static void refresh(const char* source) {
    float dpr = 1.0f;
    int width = 0;
    int height = 0;
    KuiCMonitorInfo monitor;
    char text[KX_TEXT_CAP];
    char scale_text[KX_LABEL_CAP];
    char device_width[KX_LABEL_CAP];
    char device_height[KX_LABEL_CAP];
    char id[KX_LABEL_CAP];
    int percent;
    int nearest;
    int i;

    if (kui_window_get_device_pixel_ratio(g_window, &dpr) != KUI_OK) dpr = 1.0f;
    if (kui_window_get_size(g_window, &width, &height) != KUI_OK) {
        width = 0;
        height = 0;
    }
    ++g_updates;
    snprintf(g_source, sizeof g_source, "%s", source);

    two_decimals(dpr, text, sizeof text);
    kuex_set_text(g_doc, "dpr", text);
    percent = round_scaled((double)dpr, 100.0);
    snprintf(text, sizeof text, "%d%%", percent);
    kuex_set_text(g_doc, "scale", text);
    memset(&monitor, 0, sizeof monitor);
    if (kui_platform_get_primary_monitor(&monitor) != KUI_OK) monitor.scale = 1.0f;
    two_decimals(monitor.scale, scale_text, sizeof scale_text);
    snprintf(text, sizeof text, "%s" KX_TIMES, scale_text);
    kuex_set_text(g_doc, "monScale", text);
    snprintf(text, sizeof text, "%d " KX_TIMES " %d", width, height);
    kuex_set_text(g_doc, "cssSize", text);
    device_text(width, dpr, device_width, sizeof device_width);
    device_text(height, dpr, device_height, sizeof device_height);
    snprintf(text, sizeof text, "%s " KX_TIMES " %s", device_width, device_height);
    kuex_set_text(g_doc, "devSize", text);
    snprintf(text, sizeof text, "%d", g_updates);
    kuex_set_text(g_doc, "updates", text);
    kuex_set_text(g_doc, "source", g_source);

    nearest = nearest_preset(percent);
    for (i = 0; i < KX_PRESET_COUNT; ++i) {
        snprintf(id, sizeof id, "chip%d", k_presets[i]);
        kuex_set_class(g_doc, id, k_presets[i] == nearest ? "chip on" : "chip");
    }
    for (i = 1; i <= 3; ++i) {
        const int css = i * 100;
        snprintf(id, sizeof id, "rule%d", i);
        device_text(css, dpr, device_width, sizeof device_width);
        snprintf(text, sizeof text, "%d CSS px = %s device px", css, device_width);
        kuex_set_text(g_doc, id, text);
    }
}

/* The 0 ms timer: the message that asked for the refresh is done, so the DPR the engine hands over is the new one. The last
 * source wins. */
static void on_timer(void* user_data) {
    char source[KX_SOURCE_CAP];
    (void)user_data;
    g_pending = 0;
    snprintf(source, sizeof source, "%s", g_source);
    refresh(source);
}

/* Merges a burst of notifications into one refresh: read after this message (0 ms timer), the last source wins. */
static void request(const char* source) {
    snprintf(g_source, sizeof g_source, "%s", source);
    if (g_pending) return;
    g_pending = 1;
    kui_platform_set_timeout(on_timer, NULL, 0, NULL);
}

static void on_resize(uint32_t width, uint32_t height, void* user_data) {
    (void)width;
    (void)height;
    (void)user_data;
    request("resize");
}

static void on_moveend(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    request("moved");
}

static void on_focus(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    request("focus");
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
    g_window = host->window;
    refresh("startup");

    if (kui_window_on_resize(g_window, on_resize, NULL) != KUI_OK) return 1;
    if (kui_window_add_event_listener(g_window, "moveend", 0, on_moveend, NULL, 0, NULL) != KUI_OK) return 1;
    if (kui_window_add_event_listener(g_window, "focus", 0, on_focus, NULL, 0, NULL) != KUI_OK) return 1;

    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_02_dpi_scaling",
    "KUI — DPI Scaling",
    800, 600,
    0,
    "native/platform/02_dpi_scaling/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
