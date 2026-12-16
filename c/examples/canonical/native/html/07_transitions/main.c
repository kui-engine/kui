/* native/html/07_transitions (C version). Same page (examples/native/html/07_transitions/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page has seven boxes that each
 * transition one property (the last one three) when :hover starts or ends. The controls on the right change
 * transition-duration (100..1500ms), transition-delay (0..1000ms) and transition-timing-function (ease / linear /
 * ease-in / ease-out / ease-in-out / steps / cubic-bezier); the host writes them as every box's inline style. Every box
 * listens for transitionstart and transitionend, and the "started / ended" under it (and the total up in the card
 * header) is how many of each event it has really received, so the numbers show the engine ran and finished the
 * transitions, not that a label changed. "Reset counters" clears them.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_BOXES 7
#define KX_VALUE_CAP 96

static const char* const k_box_ids[KX_BOXES] = {"box1", "box2", "box3", "box4", "box5", "box6", "box7"};
static const char* const k_count_ids[KX_BOXES] = {"count1", "count2", "count3", "count4",
                                                  "count5", "count6", "count7"};
/* user_data of the per-box listeners: the box's index (a pointer into this table). */
static const int k_box_index[KX_BOXES] = {0, 1, 2, 3, 4, 5, 6};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_started[KX_BOXES];
static int g_ended[KX_BOXES];

/* The "started / ended" under every box and the total in the card header. */
static void show_counts(void) {
    char text[64];
    int started = 0, ended = 0;
    int i;
    for (i = 0; i < KX_BOXES; ++i) {
        snprintf(text, sizeof text, "%d / %d", g_started[i], g_ended[i]);
        kuex_set_text(g_doc, k_count_ids[i], text);
        started += g_started[i];
        ended += g_ended[i];
    }
    snprintf(text, sizeof text, "%d started \xC2\xB7 %d ended", started, ended);
    kuex_set_text(g_doc, "total", text);
}

/* Writes the duration, the delay and the timing function as every box's inline style. */
static void apply_timing(void) {
    char value[32];
    char duration[48];
    char delay[48];
    char timing[KX_VALUE_CAP];
    int i;
    kuex_get_value(g_doc, "duration", value, sizeof value);
    snprintf(duration, sizeof duration, "%sms", value);
    kuex_get_value(g_doc, "delay", value, sizeof value);
    snprintf(delay, sizeof delay, "%sms", value);
    kuex_get_value(g_doc, "timing", timing, sizeof timing);
    for (i = 0; i < KX_BOXES; ++i) {
        kuex_set_style(g_doc, k_box_ids[i], "transition-duration", duration);
        kuex_set_style(g_doc, k_box_ids[i], "transition-delay", delay);
        kuex_set_style(g_doc, k_box_ids[i], "transition-timing-function", timing);
    }
    kuex_set_text(g_doc, "durationValue", duration);
    kuex_set_text(g_doc, "delayValue", delay);
}

/* Every box listens for both events; user_data is the box's index. */
static void on_transition_start(KuiEvent* event, void* user_data) {
    (void)event;
    ++g_started[*(const int*)user_data];
    show_counts();
}

static void on_transition_end(KuiEvent* event, void* user_data) {
    (void)event;
    ++g_ended[*(const int*)user_data];
    show_counts();
}

static void on_timing(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_timing();
}

static void on_reset(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_BOXES; ++i) g_started[i] = g_ended[i] = 0;
    show_counts();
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
    int i;
    g_doc = host->document;
    show_counts();
    for (i = 0; i < KX_BOXES; ++i) {
        if (kuex_on(g_doc, k_box_ids[i], "transitionstart", on_transition_start, (void*)&k_box_index[i]) ||
            kuex_on(g_doc, k_box_ids[i], "transitionend", on_transition_end, (void*)&k_box_index[i])) {
            return 1;
        }
    }
    return kuex_on(g_doc, "duration", "input", on_timing, NULL) || kuex_on(g_doc, "delay", "input", on_timing, NULL) ||
           kuex_on(g_doc, "timing", "change", on_timing, NULL) || kuex_on(g_doc, "resetBtn", "click", on_reset, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_07_transitions",
    "KUI — Transitions",
    800, 600,
    0,
    "native/html/07_transitions/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
