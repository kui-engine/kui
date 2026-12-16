/* native/platform/06_timer_intervals (C version). Same page (examples/native/platform/06_timer_intervals/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the three platform timer calls, one
 * each. setInterval repeats (the counter and the progress bar follow it; the period is picked from 50 / 100 / 250 / 500 ms,
 * and changing it while it runs restarts the timer); setTimeout fires only once (several can be scheduled at the same time,
 * the page shows how many are still waiting and how many have fired); clearTimer cancels any of them (Stop clears the
 * interval, Cancel pending clears every timeout that has not fired yet). The log is no longer overwritten: every action
 * appends a line with a global sequence number (`[7] Timeout #2 fired`), newest first, at most 8 lines are kept; Clear empties
 * it (the sequence does not go back to 0). The interval ticks themselves write no log line.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_LOG_MAX 8
#define KX_LINE_CAP 128
#define KX_MSG_CAP 96
#define KX_TEXT_CAP 64
#define KX_VALUE_CAP 32
#define KX_PENDING_CAP 64
#define KX_MIDDLE_DOT "\xC2\xB7" /* U+00B7 */

typedef struct {
    int seq;
    KuiTimerId timer;
} KxPending;

static KuiDocument* g_doc;
static int g_count;
static KuiTimerId g_interval_timer; /* 0 = not running */
static int g_period = 100;          /* current period in milliseconds */
static int g_log_seq;
static char g_log[KX_LOG_MAX][KX_LINE_CAP]; /* newest first */
static int g_log_count;
static int g_timeout_seq;
static int g_fired;
static KxPending g_pending[KX_PENDING_CAP]; /* in the order they were scheduled */
static int g_pending_count;

/* The live value of #id as a positive number, or `fallback` when it is not one. */
static int selected_number(const char* id, int fallback) {
    char value[KX_VALUE_CAP];
    int number;
    kuex_get_value(g_doc, id, value, sizeof value);
    number = atoi(value);
    return number > 0 ? number : fallback;
}

/* Writes the whole log (lines joined with \n) into #log. */
static void render_log(void) {
    size_t total = 1;
    char* joined;
    char* cursor;
    int i;
    for (i = 0; i < g_log_count; ++i) total += strlen(g_log[i]) + 1;
    joined = (char*)malloc(total);
    if (!joined) return;
    cursor = joined;
    for (i = 0; i < g_log_count; ++i) {
        const size_t length = strlen(g_log[i]);
        if (i) *cursor++ = '\n';
        memcpy(cursor, g_log[i], length);
        cursor += length;
    }
    *cursor = '\0';
    kuex_set_text(g_doc, "log", joined);
    free(joined);
}

/* Appends `[<seq>] message` at the top of the log (the oldest line falls off past 8) and draws it. */
static void log_line(const char* message) {
    int i;
    ++g_log_seq;
    if (g_log_count < KX_LOG_MAX) ++g_log_count;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], KX_LINE_CAP);
    snprintf(g_log[0], KX_LINE_CAP, "[%d] %s", g_log_seq, message);
    render_log();
}

static void render_interval(void) {
    char text[KX_TEXT_CAP];
    snprintf(text, sizeof text, "%d", g_count);
    kuex_set_text(g_doc, "counter", text);
    snprintf(text, sizeof text, "%d%%", g_count % 100);
    kuex_set_style(g_doc, "bar", "width", text);
    if (g_interval_timer) snprintf(text, sizeof text, "Running " KX_MIDDLE_DOT " every %d ms", g_period);
    else snprintf(text, sizeof text, "Stopped");
    kuex_set_text(g_doc, "intervalState", text);
}

static void render_pending(void) {
    char text[KX_TEXT_CAP];
    snprintf(text, sizeof text, "%d", g_pending_count);
    kuex_set_text(g_doc, "pending", text);
    snprintf(text, sizeof text, "%d", g_fired);
    kuex_set_text(g_doc, "fired", text);
}

/* Every tick only counts and draws; it writes no log line. */
static void on_tick(void* user_data) {
    (void)user_data;
    ++g_count;
    render_interval();
}

static void start_interval(void) {
    g_interval_timer = 0;
    if (kui_platform_set_interval(on_tick, NULL, (uint32_t)g_period, &g_interval_timer) != KUI_OK) g_interval_timer = 0;
}

static void stop_interval(void) {
    if (!g_interval_timer) return;
    kui_platform_clear_timer(g_interval_timer);
    g_interval_timer = 0;
}

static void on_start(KuiEvent* event, void* user_data) {
    char message[KX_MSG_CAP];
    (void)event;
    (void)user_data;
    if (g_interval_timer) return;
    g_period = selected_number("interval", 100);
    start_interval();
    snprintf(message, sizeof message, "Interval started (%d ms)", g_period);
    log_line(message);
    render_interval();
}

static void on_stop(KuiEvent* event, void* user_data) {
    char message[KX_MSG_CAP];
    (void)event;
    (void)user_data;
    if (!g_interval_timer) return;
    stop_interval();
    snprintf(message, sizeof message, "Interval stopped at %d", g_count);
    log_line(message);
    render_interval();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    stop_interval();
    g_count = 0;
    log_line("Interval reset");
    render_interval();
}

/* A new period: only remembered while stopped, restarts the running timer (and logs it) otherwise. */
static void on_interval_changed(KuiEvent* event, void* user_data) {
    char message[KX_MSG_CAP];
    (void)event;
    (void)user_data;
    g_period = selected_number("interval", 100);
    if (g_interval_timer) {
        stop_interval();
        start_interval();
        snprintf(message, sizeof message, "Interval changed to %d ms", g_period);
        log_line(message);
    }
    render_interval();
}

/* The one-shot timer's callback; user_data carries the timeout's number. */
static void on_timeout(void* user_data) {
    char message[KX_MSG_CAP];
    const int seq = (int)(intptr_t)user_data;
    int i;
    for (i = 0; i < g_pending_count; ++i) {
        if (g_pending[i].seq == seq) {
            memmove(&g_pending[i], &g_pending[i + 1], (size_t)(g_pending_count - i - 1) * sizeof g_pending[0]);
            --g_pending_count;
            break;
        }
    }
    ++g_fired;
    snprintf(message, sizeof message, "Timeout #%d fired", seq);
    log_line(message);
    render_pending();
}

static void on_schedule(KuiEvent* event, void* user_data) {
    char message[KX_MSG_CAP];
    KuiTimerId timer = 0;
    int delay;
    int seq;
    (void)event;
    (void)user_data;
    if (g_pending_count >= KX_PENDING_CAP) return; /* far more than a page of buttons can queue */
    delay = selected_number("delay", 500);
    seq = ++g_timeout_seq;
    if (kui_platform_set_timeout(on_timeout, (void*)(intptr_t)seq, (uint32_t)delay, &timer) != KUI_OK) timer = 0;
    g_pending[g_pending_count].seq = seq;
    g_pending[g_pending_count].timer = timer;
    ++g_pending_count;
    snprintf(message, sizeof message, "Timeout #%d scheduled (%d ms)", seq, delay);
    log_line(message);
    render_pending();
}

/* Cancel pending: the list is copied and emptied first, then every timer in the copy is cleared in the order it was
 * scheduled (one log line each). */
static void on_cancel(KuiEvent* event, void* user_data) {
    char message[KX_MSG_CAP];
    KxPending cancelled[KX_PENDING_CAP];
    int cancelled_count;
    int i;
    (void)event;
    (void)user_data;
    if (g_pending_count == 0) {
        log_line("No pending timeouts to cancel");
        return;
    }
    cancelled_count = g_pending_count;
    memcpy(cancelled, g_pending, (size_t)cancelled_count * sizeof cancelled[0]);
    g_pending_count = 0;
    for (i = 0; i < cancelled_count; ++i) {
        if (cancelled[i].timer) kui_platform_clear_timer(cancelled[i].timer);
        snprintf(message, sizeof message, "Timeout #%d cancelled", cancelled[i].seq);
        log_line(message);
    }
    render_pending();
}

static void on_clear_log(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_log_count = 0;
    render_log();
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
    g_period = selected_number("interval", 100);
    render_interval();
    render_pending();

    if (kuex_on(g_doc, "startBtn", "click", on_start, NULL)) return 1;
    if (kuex_on(g_doc, "stopBtn", "click", on_stop, NULL)) return 1;
    if (kuex_on(g_doc, "resetBtn", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "interval", "change", on_interval_changed, NULL)) return 1;
    if (kuex_on(g_doc, "scheduleBtn", "click", on_schedule, NULL)) return 1;
    if (kuex_on(g_doc, "cancelBtn", "click", on_cancel, NULL)) return 1;
    if (kuex_on(g_doc, "clearLogBtn", "click", on_clear_log, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_06_timer_intervals",
    "KUI — Timer & Intervals",
    800, 600,
    0,
    "native/platform/06_timer_intervals/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
