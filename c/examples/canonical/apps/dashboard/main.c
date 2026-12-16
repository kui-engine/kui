/* apps/dashboard (C version). Same page (examples/apps/dashboard/page.html, shared by every language) and the same host
 * logic as the C++ master (main.cpp next to that page): a live monitoring dashboard - one data stream bound to the
 * cards, two charts, the services table and the alerts list.
 *
 * Every tick (kui_platform_set_interval, 1 s by default) a seeded linear congruential generator gives each of four
 * services a latency, a requests-per-second figure and an error count; the host keeps the last 30 ticks of total
 * requests and average latency. Overview: four cards (with the change since the last tick) and two inline SVG line
 * charts (the host rewrites the points attribute of a <polyline> / <polygon>; the colour is currentColor, so it follows
 * the theme). Services: a table sorted by name / latency / requests, optionally only the services with a problem
 * (latency >= 160 ms is Warning, >= 200 ms Critical). Alerts: one entry whenever a service reaches 200 ms (the last 8
 * are kept), acknowledged one by one or all at once; the sidebar badge counts the open ones. Toolbar: pause / resume,
 * step while paused, reset (re-seed and pre-run 30 ticks), refresh interval 0.5 / 1 / 2 s.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stdint.h>

#define SEED 20261210u
#define HISTORY 30 /* ticks kept on the charts, and ticks pre-run by a reset */
#define MAX_ALERTS 8
#define WARN_MS 160
#define CRITICAL_MS 200
#define SERVICE_COUNT 4

typedef struct {
    const char* name;
    int base_latency;
    int base_rps;
    int latency;
    int rps;
    int errors;
} Service;

typedef struct {
    int id;
    int tick;
    const char* service;
    int latency;
    int acked;
} Alert;

typedef enum { SORT_NAME, SORT_LATENCY, SORT_RPS } SortKey;

static KuiDocument* g_doc;
static Service g_services[SERVICE_COUNT];
static uint32_t g_state = SEED;
static int g_tick;
static int g_rps_history[HISTORY];
static int g_latency_history[HISTORY];
static int g_history_count;
static Alert g_alerts[MAX_ALERTS];
static int g_alert_count;
static int g_next_alert_id = 1;
static int g_running = 1;
static KuiTimerId g_timer;
static uint32_t g_interval_ms = 1000;
static SortKey g_sort = SORT_NAME;

/* A growable string for the HTML the host builds. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} Text;

static void text_add(Text* text, const char* format, ...) {
    va_list args;
    int needed;
    va_start(args, format);
    needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed < 0) return;
    if (text->length + (size_t)needed + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 256;
        char* grown;
        while (text->length + (size_t)needed + 1 > capacity) capacity *= 2;
        grown = (char*)realloc(text->data, capacity);
        if (!grown) return;
        text->data = grown;
        text->capacity = capacity;
    }
    va_start(args, format);
    vsnprintf(text->data + text->length, (size_t)needed + 1, format, args);
    va_end(args);
    text->length += (size_t)needed;
}

static const char* text_str(const Text* text) { return text->data ? text->data : ""; }

/* Linear congruential generator (mod 2^31), high bits then modulo: every language gets the same sequence. */
static int rnd(int n) {
    g_state = (g_state * 1103515245u + 12345u) & 0x7fffffffu;
    return (int)((g_state >> 16) % (uint32_t)n);
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled)
        kui_element_set_attribute(element, "disabled", 0, "", 0);
    else
        kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static const char* status_of(int latency) {
    return latency >= CRITICAL_MS ? "Critical" : latency >= WARN_MS ? "Warning" : "OK";
}

static const char* tag_of(int latency) {
    return latency >= CRITICAL_MS ? "kx-tag kx-tag-danger" : latency >= WARN_MS ? "kx-tag kx-tag-warning" : "kx-tag kx-tag-success";
}

static void push_history(int* history, int value) {
    if (g_history_count < HISTORY) {
        history[g_history_count] = value;
    } else {
        memmove(history, history + 1, sizeof(int) * (HISTORY - 1));
        history[HISTORY - 1] = value;
    }
}

/* One tick: latency = base +/- 30 with a 7% chance of a 110 ms spike (and 6 more errors); requests = base +/- 40;
 * errors 0..3. */
static void tick(void) {
    int total_rps = 0;
    int total_latency = 0;
    int i;
    ++g_tick;
    for (i = 0; i < SERVICE_COUNT; ++i) {
        Service* service = &g_services[i];
        int spike;
        service->latency = service->base_latency + rnd(61) - 30;
        spike = rnd(100) < 7;
        if (spike) service->latency += 110;
        service->rps = service->base_rps + rnd(81) - 40;
        service->errors = rnd(4) + (spike ? 6 : 0);
        total_rps += service->rps;
        total_latency += service->latency;
        if (service->latency >= CRITICAL_MS) {
            Alert alert;
            alert.id = g_next_alert_id++;
            alert.tick = g_tick;
            alert.service = service->name;
            alert.latency = service->latency;
            alert.acked = 0;
            if (g_alert_count == MAX_ALERTS) {
                memmove(g_alerts, g_alerts + 1, sizeof(Alert) * (MAX_ALERTS - 1));
                --g_alert_count;
            }
            g_alerts[g_alert_count++] = alert;
        }
    }
    push_history(g_rps_history, total_rps);
    push_history(g_latency_history, total_latency / SERVICE_COUNT);
    if (g_history_count < HISTORY) ++g_history_count;
}

static void reset(void) {
    static const Service initial[SERVICE_COUNT] = {
        {"API Gateway", 120, 420, 0, 0, 0}, {"Auth Service", 80, 160, 0, 0, 0},
        {"Search", 150, 240, 0, 0, 0},      {"Database", 60, 300, 0, 0, 0}};
    int i;
    memcpy(g_services, initial, sizeof initial);
    g_state = SEED;
    g_tick = 0;
    g_history_count = 0;
    g_alert_count = 0;
    g_next_alert_id = 1;
    for (i = 0; i < HISTORY; ++i) tick();
}

static void delta_text(const int* history, const char* unit, char* out, size_t capacity) {
    int delta;
    if (g_history_count < 2) {
        snprintf(out, capacity, "no change");
        return;
    }
    delta = history[g_history_count - 1] - history[g_history_count - 2];
    if (delta == 0)
        snprintf(out, capacity, "no change");
    else
        snprintf(out, capacity, "%s%d%s vs last tick", delta > 0 ? "+" : "", delta, unit);
}

/* Charts: 10 units per tick across (30 ticks = 0..290), 0..100 top to bottom; the value is clamped to [lo, hi] and
 * scaled, all in integers. */
static void render_chart(const char* line_id, const char* area_id, const char* range_id, const int* history,
                         int lo, int hi, const char* unit) {
    Text points = {0};
    Text area = {0};
    char range[128];
    int i;
    int low;
    int high;
    for (i = 0; i < g_history_count; ++i) {
        int value = history[i] < lo ? lo : history[i] > hi ? hi : history[i];
        int y = 100 - (value - lo) * 100 / (hi - lo);
        text_add(&points, "%s%d,%d", i ? " " : "", i * 10, y);
    }
    set_attr(line_id, "points", text_str(&points));
    text_add(&area, "0,100 %s %d,100", text_str(&points), g_history_count ? (g_history_count - 1) * 10 : 0);
    set_attr(area_id, "points", text_str(&area));
    free(points.data);
    free(area.data);
    if (g_history_count == 0) {
        kuex_set_text(g_doc, range_id, "no data");
        return;
    }
    low = high = history[0];
    for (i = 1; i < g_history_count; ++i) {
        if (history[i] < low) low = history[i];
        if (history[i] > high) high = history[i];
    }
    snprintf(range, sizeof range, "min %d%s \xC2\xB7 max %d%s \xC2\xB7 last %d ticks", low, unit, high, unit, g_history_count);
    kuex_set_text(g_doc, range_id, range);
}

static int open_alerts(void) {
    int open = 0;
    int i;
    for (i = 0; i < g_alert_count; ++i)
        if (!g_alerts[i].acked) ++open;
    return open;
}

/* Does service a come before service b in the current sort? (Ties keep the table's original order.) */
static int comes_before(const Service* a, const Service* b) {
    if (g_sort == SORT_LATENCY) return a->latency > b->latency;
    if (g_sort == SORT_RPS) return a->rps > b->rps;
    return strcmp(a->name, b->name) < 0;
}

static int only_problems(void) {
    KuiElement* box = kuex_by_id(g_doc, "onlyProblems");
    int checked = 0;
    if (!box) return 0;
    if (kui_element_get_checked(box, &checked) != KUI_OK) checked = 0;
    kui_element_release(box);
    return checked;
}

static void render_services(void) {
    const Service* rows[SERVICE_COUNT];
    const int problems_only = only_problems();
    int warnings = 0;
    int critical = 0;
    int shown = 0;
    int i;
    int j;
    char summary[160];
    Text html = {0};
    /* Insertion sort: stable, so equal keys keep the original order. */
    for (i = 0; i < SERVICE_COUNT; ++i) {
        const Service* service = &g_services[i];
        for (j = i; j > 0 && comes_before(service, rows[j - 1]); --j) rows[j] = rows[j - 1];
        rows[j] = service;
    }
    for (i = 0; i < SERVICE_COUNT; ++i) {
        const Service* service = rows[i];
        if (service->latency >= CRITICAL_MS)
            ++critical;
        else if (service->latency >= WARN_MS)
            ++warnings;
        if (problems_only && service->latency < WARN_MS) continue;
        ++shown;
        text_add(&html,
                 "<tr><td>%s</td><td><span class=\"%s\">%s</span></td><td class=\"num\">%d ms</td>"
                 "<td class=\"num\">%d</td><td class=\"num\">%d</td></tr>",
                 service->name, tag_of(service->latency), status_of(service->latency), service->latency,
                 service->rps, service->errors);
    }
    if (shown == 0) {
        html.length = 0;
        text_add(&html, "<tr><td class=\"empty\" colspan=\"5\">All services are OK</td></tr>");
    }
    kuex_set_inner_html(g_doc, "serviceRows", text_str(&html));
    free(html.data);
    if (problems_only)
        snprintf(summary, sizeof summary, "Showing %d of %d \xC2\xB7 %d warning \xC2\xB7 %d critical", shown,
                 SERVICE_COUNT, warnings, critical);
    else
        snprintf(summary, sizeof summary, "%d services \xC2\xB7 %d warning \xC2\xB7 %d critical", SERVICE_COUNT,
                 warnings, critical);
    kuex_set_text(g_doc, "summary", summary);
    set_attr("sortName", "class", g_sort == SORT_NAME ? "kx-btn kx-btn-sm active" : "kx-btn kx-btn-sm");
    set_attr("sortLatency", "class", g_sort == SORT_LATENCY ? "kx-btn kx-btn-sm active" : "kx-btn kx-btn-sm");
    set_attr("sortRps", "class", g_sort == SORT_RPS ? "kx-btn kx-btn-sm active" : "kx-btn kx-btn-sm");
}

/* Newest alert first; open ones carry an Ack button (data-alert = the alert's number, one click listener on the list). */
static void render_alerts(void) {
    const int open = open_alerts();
    char text[64];
    Text html = {0};
    int i;
    for (i = g_alert_count - 1; i >= 0; --i) {
        const Alert* alert = &g_alerts[i];
        if (alert->acked)
            text_add(&html,
                     "<li class=\"acked\"><span class=\"what\">#%d \xC2\xB7 tick %d \xC2\xB7 %s latency %d ms</span>"
                     "<span class=\"kx-tag\">Acknowledged</span></li>",
                     alert->id, alert->tick, alert->service, alert->latency);
        else
            text_add(&html,
                     "<li class=\"open\"><span class=\"what\">#%d \xC2\xB7 tick %d \xC2\xB7 %s latency %d ms</span>"
                     "<button class=\"kx-btn kx-btn-sm\" type=\"button\" data-alert=\"%d\">Ack</button></li>",
                     alert->id, alert->tick, alert->service, alert->latency, alert->id);
    }
    if (g_alert_count == 0) text_add(&html, "<li class=\"empty\">No alerts yet</li>");
    kuex_set_inner_html(g_doc, "alertList", text_str(&html));
    free(html.data);
    if (g_alert_count == 0)
        snprintf(text, sizeof text, "No alerts yet");
    else
        snprintf(text, sizeof text, "%d open \xC2\xB7 %d shown", open, g_alert_count);
    kuex_set_text(g_doc, "alertSummary", text);
    set_disabled("ackAll", open == 0);
    snprintf(text, sizeof text, "%d", open);
    kuex_set_text(g_doc, "alertBadge", text);
    set_attr("alertBadge", "class", open ? "badge" : "badge kx-hidden");
    kuex_set_text(g_doc, "kpiAlerts", text);
}

static void render(void) {
    const int rps = g_history_count ? g_rps_history[g_history_count - 1] : 0;
    const int latency = g_history_count ? g_latency_history[g_history_count - 1] : 0;
    int errors = 0;
    int tenths;
    int i;
    char text[96];
    for (i = 0; i < SERVICE_COUNT; ++i) errors += g_services[i].errors;
    tenths = rps ? errors * 1000 / rps : 0;
    snprintf(text, sizeof text, "%d", rps);
    kuex_set_text(g_doc, "kpiRps", text);
    delta_text(g_rps_history, "", text, sizeof text);
    kuex_set_text(g_doc, "kpiRpsDelta", text);
    snprintf(text, sizeof text, "%d ms", latency);
    kuex_set_text(g_doc, "kpiLatency", text);
    delta_text(g_latency_history, " ms", text, sizeof text);
    kuex_set_text(g_doc, "kpiLatencyDelta", text);
    snprintf(text, sizeof text, "%d.%d%%", tenths / 10, tenths % 10);
    kuex_set_text(g_doc, "kpiErrors", text);
    render_chart("reqLine", "reqArea", "reqRange", g_rps_history, 950, 1300, "");
    render_chart("latLine", "latArea", "latRange", g_latency_history, 0, 250, " ms");
    render_services();
    render_alerts();
    snprintf(text, sizeof text, "Tick %d", g_tick);
    kuex_set_text(g_doc, "tick", text);
}

static void render_run_state(void) {
    kuex_set_text(g_doc, "pauseBtn", g_running ? "Pause" : "Resume");
    kuex_set_text(g_doc, "state", g_running ? "Live" : "Paused");
    set_attr("state", "class", g_running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("stepBtn", g_running);
}

static void stop_timer(void) {
    if (g_timer) kui_platform_clear_timer(g_timer);
    g_timer = 0;
}

static void on_timer(void* user_data) {
    (void)user_data;
    tick();
    render();
}

static void start_timer(void) {
    stop_timer();
    kui_platform_set_interval(on_timer, NULL, g_interval_ms, &g_timer);
}

static void on_pause(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_running = !g_running;
    if (g_running)
        start_timer();
    else
        stop_timer();
    render_run_state();
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_running) return;
    tick();
    render();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
    render();
    if (g_running) start_timer(); /* count whole ticks again from now */
}

static void on_rate(KuiEvent* event, void* user_data) {
    char value[16];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "rate", value, sizeof value);
    g_interval_ms = strcmp(value, "500") == 0 ? 500u : strcmp(value, "2000") == 0 ? 2000u : 1000u;
    if (g_running) start_timer();
}

static const char* const k_panels[3] = {"Overview", "Services", "Alerts"};

static void on_nav(KuiEvent* event, void* user_data) {
    const char* name = (const char*)user_data;
    int i;
    (void)event;
    for (i = 0; i < 3; ++i) {
        const int active = strcmp(name, k_panels[i]) == 0;
        char id[32];
        snprintf(id, sizeof id, "nav%s", k_panels[i]);
        set_attr(id, "class", active ? "nav-item active" : "nav-item");
        snprintf(id, sizeof id, "panel%s", k_panels[i]);
        set_attr(id, "class", active ? "panel" : "panel kx-hidden");
    }
}

static void on_sort(KuiEvent* event, void* user_data) {
    (void)event;
    g_sort = (SortKey)(intptr_t)user_data;
    render_services();
}

static void on_filter(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render_services();
}

/* One alert acknowledged: the click hit one of the list's Ack buttons (data-alert is the alert's number). */
static void on_alert_list(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    char id[16];
    size_t length = 0;
    int i;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    id[0] = '\0';
    if (kui_element_get_attribute(target, "data-alert", 0, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
    kui_element_release(target);
    if (!id[0]) return;
    for (i = 0; i < g_alert_count; ++i)
        if (g_alerts[i].id == atoi(id)) g_alerts[i].acked = 1;
    render_alerts();
}

static void on_ack_all(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < g_alert_count; ++i) g_alerts[i].acked = 1;
    render_alerts();
}

/* The two themes differ only by data-theme on <html>; the charts take the theme colour through the svg's color
 * (currentColor). */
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
    reset();
    render();
    render_run_state();
    start_timer();
    if (kuex_on(g_doc, "pauseBtn", "click", on_pause, NULL)) return 1;
    if (kuex_on(g_doc, "stepBtn", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "resetBtn", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "rate", "change", on_rate, NULL)) return 1;
    if (kuex_on(g_doc, "navOverview", "click", on_nav, (void*)k_panels[0])) return 1;
    if (kuex_on(g_doc, "navServices", "click", on_nav, (void*)k_panels[1])) return 1;
    if (kuex_on(g_doc, "navAlerts", "click", on_nav, (void*)k_panels[2])) return 1;
    if (kuex_on(g_doc, "sortName", "click", on_sort, (void*)(intptr_t)SORT_NAME)) return 1;
    if (kuex_on(g_doc, "sortLatency", "click", on_sort, (void*)(intptr_t)SORT_LATENCY)) return 1;
    if (kuex_on(g_doc, "sortRps", "click", on_sort, (void*)(intptr_t)SORT_RPS)) return 1;
    if (kuex_on(g_doc, "onlyProblems", "change", on_filter, NULL)) return 1;
    if (kuex_on(g_doc, "alertList", "click", on_alert_list, NULL)) return 1;
    if (kuex_on(g_doc, "ackAll", "click", on_ack_all, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_dashboard",
    "KUI — Analytics Dashboard",
    800, 600,
    0,
    "apps/dashboard/page.html",
    ready
};

int main(int argc, char** argv) {
    int code = kui_c_example_run(&k_example, argc, argv);
    stop_timer();
    return code;
}
