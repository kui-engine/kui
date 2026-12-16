/* native/component/07_progress_bar (C version). Same page (examples/native/component/07_progress_bar/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): a progress bar component. Every bar
 * is role="progressbar". On the left is a download queue - three files advance at their own speed at the same time (each
 * 50 ms timer tick adds speed step x file rate percentage points, capped at 100), and the total bar is the average of the
 * three (integer division); each file's bar, percent text and aria-valuenow are written by the host together, and the file's
 * status tag goes Queued / Downloading / Paused / Done, with a finished bar switching to the success colour. Start begins from
 * the top (only clickable while Idle / Done), Pause and Resume are one button, Reset goes back to 0; the three aria-pressed
 * segmented buttons 1x / 2x / 4x can be changed at any time and take effect from the next tick. Below is an indeterminate
 * bar: something that takes an unknown time has no aria-valuenow, only aria-busy, and is drawn by a back-and-forth sweeping
 * CSS animation that the button turns on and off. On the right are the step progress (a 5 step wizard: Back / Next, the buttons
 * are disabled at the two ends, aria-valuenow / aria-valuetext follow) and State - its Overall row reads back the aria-valuenow
 * of #total, to compare with the percentage on screen.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_FILE_COUNT 3
#define KX_STEP_COUNT 5
#define KX_TICK_MS 50
#define KX_TEXT_CAP 128
#define KX_ID_CAP 16
#define KX_LABEL_CAP 32

enum { QUEUE_IDLE, QUEUE_RUNNING, QUEUE_PAUSED, QUEUE_DONE };

static const int k_rates[KX_FILE_COUNT] = {4, 3, 2}; /* percentage points per tick at 1x */
static int k_speeds[] = {1, 2, 4};                   /* not const: &k_speeds[i] is the click listener's user data */
#define KX_SPEED_COUNT ((int)(sizeof k_speeds / sizeof k_speeds[0]))
static const char* const k_step_names[KX_STEP_COUNT] = {"Account", "Profile", "Plan", "Review", "Done"};
static const char* const k_queue_names[] = {"Idle", "Running", "Paused", "Done"};

static KuiDocument* g_doc;
static int g_queue = QUEUE_IDLE;
static int g_value[KX_FILE_COUNT];
static int g_speed = 1;
static int g_step = 3;
static int g_busy;
static KuiTimerId g_timer;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* The average of the three files (integer division). */
static int overall(void) {
    int sum = 0;
    int i;
    for (i = 0; i < KX_FILE_COUNT; ++i) sum += g_value[i];
    return sum / KX_FILE_COUNT;
}

/* File i's status tag: Queued when it has not moved, Done when it is finished, Paused when it stopped midway, else Downloading. */
static void file_status(int i, const char** text, const char** tag_class) {
    if (g_value[i] >= 100) {
        *text = "Done";
        *tag_class = "kx-tag kx-tag-success";
    } else if (g_value[i] == 0 && g_queue != QUEUE_RUNNING) {
        *text = "Queued";
        *tag_class = "kx-tag";
    } else if (g_queue == QUEUE_PAUSED) {
        *text = "Paused";
        *tag_class = "kx-tag kx-tag-warning";
    } else {
        *text = "Downloading";
        *tag_class = "kx-tag kx-tag-accent";
    }
}

/* The aria-valuenow of #total, as text ("" when the attribute is not there). */
static void read_total_aria(char* buf, size_t capacity) {
    KuiElement* total = kuex_by_id(g_doc, "total");
    size_t length = 0;
    int has = 0;
    buf[0] = '\0';
    if (!total) return;
    if (kui_element_has_attribute(total, "aria-valuenow", 0, &has) == KUI_OK && has &&
        kui_element_get_attribute(total, "aria-valuenow", 0, buf, capacity, &length) != KUI_OK) {
        buf[0] = '\0';
    }
    buf[capacity - 1] = '\0';
    kui_element_release(total);
}

static void render(void) {
    char id[KX_ID_CAP];
    char value[KX_LABEL_CAP];
    char number[KX_LABEL_CAP];
    char text[KX_TEXT_CAP];
    const char* status;
    const char* tag_class;
    int done = 0;
    int total;
    int i;

    for (i = 0; i < KX_FILE_COUNT; ++i) {
        snprintf(value, sizeof value, "%d%%", g_value[i]);
        snprintf(number, sizeof number, "%d", g_value[i]);
        snprintf(id, sizeof id, "fill%d", i);
        kuex_set_style(g_doc, id, "width", value);
        snprintf(id, sizeof id, "bar%d", i);
        set_attr(id, "aria-valuenow", number);
        kuex_set_class(g_doc, id, g_value[i] >= 100 ? "meter done" : "meter");
        snprintf(id, sizeof id, "pct%d", i);
        kuex_set_text(g_doc, id, value);
        file_status(i, &status, &tag_class);
        snprintf(id, sizeof id, "st%d", i);
        kuex_set_text(g_doc, id, status);
        kuex_set_class(g_doc, id, tag_class);
        if (g_value[i] >= 100) ++done;
    }
    total = overall();
    snprintf(value, sizeof value, "%d%%", total);
    snprintf(number, sizeof number, "%d", total);
    kuex_set_style(g_doc, "totalFill", "width", value);
    set_attr("total", "aria-valuenow", number);
    kuex_set_class(g_doc, "total", total >= 100 ? "meter meter-lg done" : "meter meter-lg");
    kuex_set_text(g_doc, "totalText", value);

    kuex_set_text(g_doc, "state", k_queue_names[g_queue]);
    read_total_aria(number, sizeof number); /* read aria-valuenow back */
    snprintf(text, sizeof text, "%s%%", number);
    kuex_set_text(g_doc, "ovr", text);
    snprintf(text, sizeof text, "%d of %d", done, KX_FILE_COUNT);
    kuex_set_text(g_doc, "doneCount", text);
    snprintf(text, sizeof text, "%dx", g_speed);
    kuex_set_text(g_doc, "speedInfo", text);
    for (i = 0; i < KX_SPEED_COUNT; ++i) {
        snprintf(id, sizeof id, "speed%d", k_speeds[i]);
        set_attr(id, "aria-pressed", k_speeds[i] == g_speed ? "true" : "false");
    }
    set_disabled("startBtn", g_queue == QUEUE_RUNNING || g_queue == QUEUE_PAUSED);
    set_disabled("pauseBtn", g_queue != QUEUE_RUNNING && g_queue != QUEUE_PAUSED);
    kuex_set_text(g_doc, "pauseBtn", g_queue == QUEUE_PAUSED ? "Resume" : "Pause");
}

static void stop_timer(void) {
    if (g_timer) {
        kui_platform_clear_timer(g_timer);
        g_timer = 0;
    }
}

static void on_tick(void* user_data) {
    int all = 1;
    int i;
    (void)user_data;
    for (i = 0; i < KX_FILE_COUNT; ++i) {
        g_value[i] += k_rates[i] * g_speed;
        if (g_value[i] > 100) g_value[i] = 100;
        if (g_value[i] < 100) all = 0;
    }
    if (all) {
        g_queue = QUEUE_DONE;
        stop_timer();
    }
    render();
}

static void start_timer(void) {
    stop_timer();
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, &g_timer) != KUI_OK) g_timer = 0;
}

static void render_steps(void) {
    char id[KX_ID_CAP];
    char number[KX_LABEL_CAP];
    char label[KX_TEXT_CAP];
    int i;
    for (i = 0; i < KX_STEP_COUNT; ++i) {
        const char* cls = i < g_step - 1 ? "seg-step done" : i == g_step - 1 ? "seg-step cur" : "seg-step";
        snprintf(id, sizeof id, "seg%d", i);
        kuex_set_class(g_doc, id, cls);
    }
    snprintf(label, sizeof label, "Step %d of %d: %s", g_step, KX_STEP_COUNT, k_step_names[g_step - 1]);
    snprintf(number, sizeof number, "%d", g_step);
    set_attr("stepsBar", "aria-valuenow", number);
    set_attr("stepsBar", "aria-valuetext", label);
    kuex_set_text(g_doc, "stepLabel", label);
    set_disabled("backBtn", g_step <= 1);
    set_disabled("nextBtn", g_step >= KX_STEP_COUNT);
}

static void on_start(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    if (g_queue == QUEUE_RUNNING || g_queue == QUEUE_PAUSED) return;
    for (i = 0; i < KX_FILE_COUNT; ++i) g_value[i] = 0;
    g_queue = QUEUE_RUNNING;
    render();
    start_timer();
}

static void on_pause(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_queue == QUEUE_RUNNING) {
        g_queue = QUEUE_PAUSED;
        stop_timer();
    } else if (g_queue == QUEUE_PAUSED) {
        g_queue = QUEUE_RUNNING;
        start_timer();
    } else {
        return;
    }
    render();
}

static void on_reset(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    stop_timer();
    g_queue = QUEUE_IDLE;
    for (i = 0; i < KX_FILE_COUNT; ++i) g_value[i] = 0;
    render();
}

static void on_speed(KuiEvent* event, void* user_data) {
    (void)event;
    g_speed = *(const int*)user_data;
    render();
}

static void on_busy(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_busy = !g_busy;
    kuex_set_class(g_doc, "busyBar", g_busy ? "meter busy" : "meter");
    set_attr("busyBar", "aria-busy", g_busy ? "true" : "false");
    kuex_set_text(g_doc, "busyBtn", g_busy ? "Stop syncing" : "Start syncing");
}

static void on_back(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_step > 1) --g_step;
    render_steps();
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_step < KX_STEP_COUNT) ++g_step;
    render_steps();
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
    char id[KX_ID_CAP];
    int i;
    g_doc = host->document;
    render();
    render_steps();

    if (kuex_on(g_doc, "startBtn", "click", on_start, NULL)) return 1;
    if (kuex_on(g_doc, "pauseBtn", "click", on_pause, NULL)) return 1;
    if (kuex_on(g_doc, "resetBtn", "click", on_reset, NULL)) return 1;
    for (i = 0; i < KX_SPEED_COUNT; ++i) {
        snprintf(id, sizeof id, "speed%d", k_speeds[i]);
        if (kuex_on(g_doc, id, "click", on_speed, &k_speeds[i])) return 1;
    }
    if (kuex_on(g_doc, "busyBtn", "click", on_busy, NULL)) return 1;
    if (kuex_on(g_doc, "backBtn", "click", on_back, NULL)) return 1;
    if (kuex_on(g_doc, "nextBtn", "click", on_next, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_07_progress_bar",
    "KUI — Progress Bar",
    800, 600,
    0,
    "native/component/07_progress_bar/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
