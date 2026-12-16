/* native/animation/07_animation_iteration (C version). Same page (examples/native/animation/07_animation_iteration/
 * page.html, shared by every language) and the same host logic as the C++ master (main.cpp next to that page): five
 * lanes with one dot each, animation-iteration-count 1 / 2 / 3 / infinite and a lane whose count comes from the slider
 * (a multiple of 0.5; a fractional count stops part-way through its last pass), one second per pass. The host listens to
 * animationiteration / animationend and shows how many whole passes every lane has made (finite lanes add "(done)").
 * The direction comes from the drop-down (normal / alternate); a new count, a new direction and Replay all restart the
 * animation (the stage switches between two identical @keyframes with different names) and are logged; the theme button
 * flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdint.h>

#define KX_LANES 5
#define KX_LOG_LINES 6

static KuiDocument* g_doc;
static int g_plays = 1;      /* the page plays once as soon as it loads */
static int g_seq = 1;        /* running number of the log lines (#1 start) */
static int g_use_a = 1;      /* sweep-a or sweep-b: switching the name restarts the animation */
static char g_direction[32] = "normal";
static char g_custom[32] = "2.5";   /* the last lane's count, the slider's own text */
static int g_passes[KX_LANES];
static int g_done[KX_LANES];
static char g_log[KX_LOG_LINES][64];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * 64 + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* Total passes of lane N as it is written in the lane label: 1 / 2 / 3 / infinite / the slider's text. */
static const char* total_text(int lane) {
    switch (lane) {
        case 1: return "1";
        case 2: return "2";
        case 3: return "3";
        case 4: return "infinite";
        default: return g_custom;
    }
}

/* Only a whole count makes its last pass a whole pass. */
static int whole_count(int lane) {
    double count;
    if (lane == 4) return 0;
    count = atof(total_text(lane));
    return count == (double)(long)count;
}

/* Lane label: passes: whole passes so far / total, finite lanes add (done) when they are over. */
static void show_passes(int lane) {
    char id[16];
    char text[64];
    snprintf(id, sizeof id, "passes%d", lane);
    snprintf(text, sizeof text, "passes: %d / %s%s", g_passes[lane - 1], total_text(lane),
             g_done[lane - 1] ? " (done)" : "");
    kuex_set_text(g_doc, id, text);
}

static void apply_direction(void) {
    int lane;
    for (lane = 1; lane <= KX_LANES; ++lane) {
        char id[16];
        snprintf(id, sizeof id, "dot%d", lane);
        kuex_set_style(g_doc, id, "animation-direction", g_direction);
    }
}

/* Replay: #stage switches between run-a and run-b (identical @keyframes, different names); the pass counts start over. */
static void replay(const char* reason) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    char text[64];
    int lane;
    if (!stage) return;
    kui_element_class_list_remove(stage, g_use_a ? "run-a" : "run-b", 0);
    g_use_a = !g_use_a;
    kui_element_class_list_add(stage, g_use_a ? "run-a" : "run-b", 0);
    kui_element_release(stage);
    ++g_plays;
    snprintf(text, sizeof text, "Plays: %d", g_plays);
    kuex_set_text(g_doc, "plays", text);
    for (lane = 1; lane <= KX_LANES; ++lane) {
        g_passes[lane - 1] = 0;
        g_done[lane - 1] = 0;
        show_passes(lane);
    }
    push_log(reason);
}

/* animationiteration: a whole pass is over and the next one starts. */
static void on_iteration(KuiEvent* event, void* user_data) {
    const int lane = (int)(intptr_t)user_data;
    (void)event;
    ++g_passes[lane - 1];
    show_passes(lane);
}

/* animationend: the last pass is over; the last pass of a whole count is a whole pass, the last half pass is not. */
static void on_end(KuiEvent* event, void* user_data) {
    const int lane = (int)(intptr_t)user_data;
    (void)event;
    if (whole_count(lane)) ++g_passes[lane - 1];
    g_done[lane - 1] = 1;
    show_passes(lane);
}

static void on_replay(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    replay("replay");
}

static void on_direction(KuiEvent* event, void* user_data) {
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "direction", g_direction, sizeof g_direction);
    apply_direction();
    snprintf(reason, sizeof reason, "direction: %s", g_direction);
    replay(reason);
}

static void on_count(KuiEvent* event, void* user_data) {
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "count", g_custom, sizeof g_custom);
    kuex_set_text(g_doc, "countValue", g_custom);
    kuex_set_text(g_doc, "count5", g_custom);
    kuex_set_style(g_doc, "dot5", "animation-iteration-count", g_custom);
    snprintf(reason, sizeof reason, "count: %s", g_custom);
    replay(reason);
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
    int lane;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    /* Every dot: animationiteration after each whole pass but the last, animationend when the last pass is over. */
    for (lane = 1; lane <= KX_LANES; ++lane) {
        char id[16];
        snprintf(id, sizeof id, "dot%d", lane);
        if (kuex_on(g_doc, id, "animationiteration", on_iteration, (void*)(intptr_t)lane) ||
            kuex_on(g_doc, id, "animationend", on_end, (void*)(intptr_t)lane)) {
            return 1;
        }
    }
    return kuex_on(g_doc, "replayBtn", "click", on_replay, NULL) ||
           kuex_on(g_doc, "direction", "change", on_direction, NULL) ||
           kuex_on(g_doc, "count", "input", on_count, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_animation_07_animation_iteration",
    "KUI — Animation Iteration Count",
    800, 600,
    0,
    "native/animation/07_animation_iteration/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
