/* native/html/08_timer_animation (C version). Same page (examples/native/html/08_timer_animation/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the host starts a timer with
 * kui_platform_set_interval; on every tick it writes the machine's local time into #clock (%H:%M:%S) and #date
 * (%Y-%m-%d %A), sets #progress's width to seconds * 100 / 59 percent (the width change has a 0.3s transition) and counts
 * one more tick in #counter (Ticks: N). The controls on the right: the drop-down changes the tick interval (250 / 500 /
 * 1000 / 2000 ms: the old timer is cleared and a new one started), Pause / Resume clears the timer / starts a new one, and
 * Reset ticks clears the count. While paused the clock does not update - it reads the local time only on a tick.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>
#include <time.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static KuiTimerId g_timer; /* the interval's handle, 0 = no timer */
static int g_running = 1;
static int g_interval = 1000;
static int g_ticks = 0;

/* The machine's local time goes into the clock, the date and the progress bar. */
static void show_time(void) {
    const time_t seconds = time(NULL);
    struct tm local;
    char clock_text[16], date_text[32], width[16];
#if defined(_WIN32)
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif
    strftime(clock_text, sizeof clock_text, "%H:%M:%S", &local);
    strftime(date_text, sizeof date_text, "%Y-%m-%d %A", &local);
    kuex_set_text(g_doc, "clock", clock_text);
    kuex_set_text(g_doc, "date", date_text);
    snprintf(width, sizeof width, "%d%%", local.tm_sec * 100 / 59);
    kuex_set_style(g_doc, "progress", "width", width);
    kuex_set_text(g_doc, "progressText", width);
}

static void tick(void) {
    char text[KX_VALUE_CAP];
    show_time();
    ++g_ticks;
    snprintf(text, sizeof text, "Ticks: %d", g_ticks);
    kuex_set_text(g_doc, "counter", text);
}

static void on_tick(void* user_data) {
    (void)user_data;
    tick();
}

static void stop_timer(void) {
    if (g_timer != 0) (void)kui_platform_clear_timer(g_timer);
    g_timer = 0;
}

static void start_timer(void) {
    stop_timer();
    if (kui_platform_set_interval(on_tick, NULL, (uint32_t)g_interval, &g_timer) != KUI_OK) g_timer = 0;
}

/* The interval's readout: milliseconds and ticks per second. */
static void show_interval(void) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d ms", g_interval);
    kuex_set_text(g_doc, "intervalText", text);
    kuex_set_text(g_doc, "rate", g_interval == 250 ? "4" : g_interval == 500 ? "2" : g_interval == 1000 ? "1" : "0.5");
}

/* The running / paused look: the state tag and the button label. */
static void show_state(void) {
    kuex_set_class(g_doc, "stateTag", g_running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    kuex_set_text(g_doc, "stateTag", g_running ? "Running" : "Paused");
    kuex_set_text(g_doc, "pauseBtn", g_running ? "Pause" : "Resume");
}

static void on_interval(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "interval", value, sizeof value);
    g_interval = atoi(value);
    show_interval();
    if (g_running) start_timer(); /* while paused only the new interval is remembered; Resume uses it */
}

static void on_pause(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_running = !g_running;
    if (g_running) start_timer();
    else stop_timer();
    show_state();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_ticks = 0;
    kuex_set_text(g_doc, "counter", "Ticks: 0");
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
    show_time();
    show_interval();
    start_timer();
    if (kuex_on(g_doc, "interval", "change", on_interval, NULL)) return 1;
    if (kuex_on(g_doc, "pauseBtn", "click", on_pause, NULL)) return 1;
    if (kuex_on(g_doc, "resetBtn", "click", on_reset, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_08_timer_animation",
    "KUI — Timer Animation",
    800, 600,
    0,
    "native/html/08_timer_animation/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
