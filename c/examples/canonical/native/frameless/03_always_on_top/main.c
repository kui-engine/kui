/* native/frameless/03_always_on_top (C version). Same page (examples/native/frameless/03_always_on_top/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): kui_window_set_always_on_top
 * switches the window's always-on-top flag at run time. The example is a small focus timer (presets 10 s / 5 min / 25 min,
 * Start / Pause / Reset) - a timer only makes sense on top of other programs, so the window is created always on top; the Pin
 * button on the title bar toggles it at any time: pinned, the window stays above every ordinary window, unpinned it behaves
 * like any other. The window is frameless (the whole title bar is a drag region, the buttons are no-drag) and the close
 * button calls kui_window_request_close.
 * The timer ticks once a second with kui_platform_set_interval and exists only while it runs (Pause, Reset, a new preset
 * and reaching zero all clear it); the remaining seconds are the state, the page is its view.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_TEXT_CAP 16

static const int k_preset_seconds[3] = {10, 5 * 60, 25 * 60};
static const char* const k_preset_ids[3] = {"preset10s", "preset5m", "preset25m"};

static KuiDocument* g_doc;
static KuiWindow* g_window;
static int g_pinned = 1;
static int g_preset = 2; /* index of the current preset */
static int g_remaining = 25 * 60;
static int g_running;
static KuiTimerId g_timer; /* the interval's handle, only valid while running */

/* "MM:SS": minutes are not clamped to 59. */
static void clock_text(int seconds, char* buffer, size_t capacity) {
    snprintf(buffer, capacity, "%02d:%02d", seconds / 60, seconds % 60);
}

/* Draws the remaining seconds, the state text, the Start / Pause label and the preset highlight into the page at once. */
static void render(const char* state) {
    char text[KX_TEXT_CAP];
    int i;
    clock_text(g_remaining, text, sizeof text);
    kuex_set_text(g_doc, "clock", text);
    kuex_set_class(g_doc, "clock", g_remaining == 0 ? "clock done" : "clock");
    kuex_set_text(g_doc, "timerState", state);
    kuex_set_text(g_doc, "startBtn", g_running ? "Pause" : "Start");
    for (i = 0; i < 3; ++i) {
        kuex_set_class(g_doc, k_preset_ids[i], i == g_preset ? "kx-btn kx-btn-sm on" : "kx-btn kx-btn-sm");
    }
}

static void stop_timer(void) {
    if (g_running && g_timer) (void)kui_platform_clear_timer(g_timer);
    g_timer = 0;
    g_running = 0;
}

static void on_tick(void* user_data) {
    (void)user_data;
    if (!g_running) return;
    if (g_remaining > 0) --g_remaining;
    if (g_remaining == 0) {
        stop_timer();
        render("Done");
    } else {
        render("Running");
    }
}

static void start_or_pause(void) {
    if (g_running) {
        stop_timer();
        render("Paused");
        return;
    }
    if (g_remaining == 0) g_remaining = k_preset_seconds[g_preset]; /* after it ran out, Start begins again */
    g_running = 1;
    g_timer = 0;
    if (kui_platform_set_interval(on_tick, NULL, 1000, &g_timer) != KUI_OK) g_timer = 0;
    render("Running");
}

static void choose_preset(int index) {
    stop_timer();
    g_preset = index;
    g_remaining = k_preset_seconds[index];
    render("Ready");
}

/* Switches the always-on-top flag now: the title bar button and the two read-back lines follow. */
static void apply_pin(int pinned) {
    KuiElement* button;
    g_pinned = pinned;
    (void)kui_window_set_always_on_top(g_window, pinned);
    button = kuex_by_id(g_doc, "pinBtn");
    if (button) {
        (void)kui_element_set_class_name(button, pinned ? "win-btn wide pinned" : "win-btn wide", 0);
        (void)kui_element_set_attribute(button, "aria-pressed", 0, pinned ? "true" : "false", 0);
        (void)kui_element_set_text_content(button, pinned ? "Pinned" : "Pin", 0);
        kui_element_release(button);
    }
    kuex_set_text(g_doc, "pinFact", pinned ? "On" : "Off");
    kuex_set_text(g_doc, "pinNote",
                  pinned ? "Pinned: this window stays above every other window, even while you work in them."
                         : "Not pinned: this window behaves like any other and can be covered.");
}

static void on_pin(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_pin(!g_pinned);
}

static void on_start(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    start_or_pause();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    stop_timer();
    g_remaining = k_preset_seconds[g_preset];
    render("Ready");
}

/* user_data carries the preset's index. */
static void on_preset(KuiEvent* event, void* user_data) {
    (void)event;
    choose_preset((int)(intptr_t)user_data);
}

/* The close request: the "close" event listener (if any) decides whether the window really closes. */
static void on_close_button(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)user_data;
    (void)kui_window_request_close(g_window, &closed);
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
    int i;
    g_doc = host->document;
    g_window = host->window;

    /* The window is created always on top (KUI_C_EXAMPLE_ALWAYS_ON_TOP -> props.always_on_top takes effect at creation); the
     * page markup already shows the pinned state and g_pinned starts as 1, so there is no kui_window_set_always_on_top here. */
    render("Ready");

    if (kuex_on(g_doc, "pinBtn", "click", on_pin, NULL)) return 1;
    if (kuex_on(g_doc, "startBtn", "click", on_start, NULL)) return 1;
    if (kuex_on(g_doc, "resetBtn", "click", on_reset, NULL)) return 1;
    for (i = 0; i < 3; ++i) {
        if (kuex_on(g_doc, k_preset_ids[i], "click", on_preset, (void*)(intptr_t)i)) return 1;
    }

    if (kuex_on(g_doc, "btn-close", "click", on_close_button, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_frameless_03_always_on_top",
    "KUI — Always On Top",
    480, 400,
    KUI_C_EXAMPLE_FRAMELESS | KUI_C_EXAMPLE_FRAMELESS_SHADOW | KUI_C_EXAMPLE_ALWAYS_ON_TOP,
    "native/frameless/03_always_on_top/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
