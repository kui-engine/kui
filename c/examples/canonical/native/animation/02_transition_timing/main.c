/* native/animation/02_transition_timing (C version). Same page (examples/native/animation/02_transition_timing/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): seven dots travel
 * the same distance in the same duration and only the timing function differs (ease / linear / ease-in / ease-out /
 * ease-in-out / steps(5, end) and a cubic-bezier you can tune with four sliders). The duration and the start point
 * (a negative transition-delay) come from the drop-downs; Run flips every dot's left between 0% and 100%, Reset puts
 * them back at once, and every dot listens for transitionstart / transitionend, so the counter on the page is how many
 * transitions the engine really started and finished. The theme button flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_DOTS 7
#define KX_VALUE_CAP 32
#define KX_CURVE_CAP 96

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_at_end;              /* where the dots are (or are heading): 0 = start 0%, 1 = end 100% */
static int g_duration_ms = 1000;
static int g_start_at;            /* the share of one run to skip (a negative transition-delay), in percent */
static int g_started;
static int g_ended;
/* The custom curve's four numbers (x1 y1 x2 y2) as hundredths, the way the sliders give them. */
static int g_curve[4] = {65, 0, 35, 100};

static const char* const k_fixed_timing[6] = {"ease", "linear", "ease-in", "ease-out", "ease-in-out", "steps(5, end)"};
static const char* const k_slider_ids[4] = {"x1", "y1", "x2", "y2"};
static const char* const k_value_ids[4] = {"x1v", "y1v", "x2v", "y2v"};
/* user_data of the slider listeners: the slider's index (a pointer into this table). */
static const int k_slider_index[4] = {0, 1, 2, 3};

static void dot_id(int i, char* out, size_t capacity) {
    snprintf(out, capacity, "d%d", i);
}

/* 0.65 / 0 / 1 style: hundredths written with the shortest %g form. */
static void number(int hundredths, char* out, size_t capacity) {
    snprintf(out, capacity, "%g", hundredths / 100.0);
}

static void curve_text(char* out, size_t capacity) {
    char n[4][16];
    int k;
    for (k = 0; k < 4; ++k) number(g_curve[k], n[k], sizeof n[k]);
    snprintf(out, capacity, "cubic-bezier(%s, %s, %s, %s)", n[0], n[1], n[2], n[3]);
}

static void show_counts(void) {
    char text[64];
    snprintf(text, sizeof text, "Started %d \xC2\xB7 Ended %d", g_started, g_ended);
    kuex_set_text(g_doc, "counts", text);
}

static void reset_counts(void) {
    g_started = 0;
    g_ended = 0;
    show_counts();
}

/* Every dot's transition as inline style: duration, the negative delay and its own timing function. */
static void apply_timing(void) {
    char delay[32];
    char duration[32];
    char custom[KX_CURVE_CAP];
    int i;
    snprintf(delay, sizeof delay, "-%dms", g_duration_ms * g_start_at / 100);
    snprintf(duration, sizeof duration, "%dms", g_duration_ms);
    curve_text(custom, sizeof custom);
    for (i = 1; i <= KX_DOTS; ++i) {
        char id[16];
        dot_id(i, id, sizeof id);
        kuex_set_style(g_doc, id, "transition-property", "left");
        kuex_set_style(g_doc, id, "transition-duration", duration);
        kuex_set_style(g_doc, id, "transition-delay", g_start_at > 0 ? delay : "0ms");
        kuex_set_style(g_doc, id, "transition-timing-function", i <= 6 ? k_fixed_timing[i - 1] : custom);
    }
}

/* Run: the transition-* properties are written first, then left changes (that change is what starts the transitions). */
static void animate(void) {
    int i;
    g_at_end = !g_at_end;
    apply_timing();
    reset_counts();
    for (i = 1; i <= KX_DOTS; ++i) {
        char id[16];
        dot_id(i, id, sizeof id);
        kuex_set_style(g_doc, id, "left", g_at_end ? "100%" : "0%");
    }
    kuex_set_text(g_doc, "goBtn", g_at_end ? "Run back" : "Run to end");
}

/* Reset: transition-property becomes none and left goes back to 0%, so every dot is at the start at once and any running
 * transition is cancelled (setting the duration to 0 would not cancel a running one). The next Run's apply_timing()
 * writes transition-property back to left. */
static void reset(void) {
    int i;
    g_at_end = 0;
    for (i = 1; i <= KX_DOTS; ++i) {
        char id[16];
        dot_id(i, id, sizeof id);
        kuex_set_style(g_doc, id, "transition-property", "none");
        kuex_set_style(g_doc, id, "left", "0%");
    }
    reset_counts();
    kuex_set_text(g_doc, "goBtn", "Run to end");
}

static void show_curve(void) {
    char text[16];
    char custom[KX_CURVE_CAP];
    char id[16];
    int k;
    for (k = 0; k < 4; ++k) {
        number(g_curve[k], text, sizeof text);
        kuex_set_text(g_doc, k_value_ids[k], text);
    }
    curve_text(custom, sizeof custom);
    kuex_set_text(g_doc, "curveText", custom);
    /* The custom curve only affects the 7th dot's next transition. */
    dot_id(7, id, sizeof id);
    kuex_set_style(g_doc, id, "transition-timing-function", custom);
}

static void on_transition_start(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_started;
    show_counts();
}

static void on_transition_end(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_ended;
    show_counts();
}

static void on_go(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    animate();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
}

/* The two drop-downs only store the state; the next Run picks it up. */
static void on_duration(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "duration", value, sizeof value);
    g_duration_ms = atoi(value);
}

static void on_start_at(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "startAt", value, sizeof value);
    g_start_at = atoi(value);
}

static void on_curve_input(KuiEvent* event, void* user_data) {
    const int index = *(const int*)user_data;
    char value[KX_VALUE_CAP];
    (void)event;
    kuex_get_value(g_doc, k_slider_ids[index], value, sizeof value);
    g_curve[index] = (int)lround(atof(value) * 100);
    show_curve();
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
    apply_timing();
    for (i = 1; i <= KX_DOTS; ++i) {
        char id[16];
        dot_id(i, id, sizeof id);
        if (kuex_on(g_doc, id, "transitionstart", on_transition_start, NULL) ||
            kuex_on(g_doc, id, "transitionend", on_transition_end, NULL)) {
            return 1;
        }
    }
    if (kuex_on(g_doc, "goBtn", "click", on_go, NULL) || kuex_on(g_doc, "resetBtn", "click", on_reset, NULL) ||
        kuex_on(g_doc, "duration", "change", on_duration, NULL) ||
        kuex_on(g_doc, "startAt", "change", on_start_at, NULL)) {
        return 1;
    }
    for (i = 0; i < 4; ++i) {
        if (kuex_on(g_doc, k_slider_ids[i], "input", on_curve_input, (void*)&k_slider_index[i])) return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_animation_02_transition_timing",
    "KUI — Timing Functions",
    800, 600,
    0,
    "native/animation/02_transition_timing/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
