/* native/animation/06_animation_fill (C version). Same page (examples/native/animation/06_animation_fill/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): four lanes with
 * one dot each, animation-fill-mode none / forwards / backwards / both; the delay comes from the slider and the
 * duration from the drop-down. Replay, a new delay and a new duration all restart the animation (the stage switches
 * between two identical @keyframes with different names), every restart is logged and counted, and the theme button
 * flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_LANES 4
#define KX_LOG_LINES 6

static KuiDocument* g_doc;
static int g_plays = 1;      /* the page plays once as soon as it loads */
static int g_use_a = 1;      /* fill-a or fill-b: switching the name restarts the animation */
static int g_delay_ms = 1500;
static int g_duration_ms = 1200;
static char g_log[KX_LOG_LINES][64];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* line) {
    char text[KX_LOG_LINES * 64 + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "%s", line);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* All four dots share one delay and one duration: write them into each dot's inline style. */
static void apply_timing(void) {
    int lane;
    for (lane = 1; lane <= KX_LANES; ++lane) {
        char id[16];
        char value[32];
        snprintf(id, sizeof id, "dot%d", lane);
        snprintf(value, sizeof value, "%dms", g_delay_ms);
        kuex_set_style(g_doc, id, "animation-delay", value);
        snprintf(value, sizeof value, "%dms", g_duration_ms);
        kuex_set_style(g_doc, id, "animation-duration", value);
    }
}

/* Replay: #stage switches between run-a and run-b (identical @keyframes, different names). */
static void replay(const char* reason) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    char text[64];
    if (!stage) return;
    kui_element_class_list_remove(stage, g_use_a ? "run-a" : "run-b", 0);
    g_use_a = !g_use_a;
    kui_element_class_list_add(stage, g_use_a ? "run-a" : "run-b", 0);
    kui_element_release(stage);
    ++g_plays;
    snprintf(text, sizeof text, "Plays: %d", g_plays);
    kuex_set_text(g_doc, "plays", text);
    snprintf(text, sizeof text, "#%d %s", g_plays, reason);
    push_log(text);
}

static void on_replay(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    replay("replay");
}

static void on_delay(KuiEvent* event, void* user_data) {
    char value[32];
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "delay", value, sizeof value);
    g_delay_ms = atoi(value);
    snprintf(value, sizeof value, "%d ms", g_delay_ms);
    kuex_set_text(g_doc, "delayValue", value);
    apply_timing();
    snprintf(reason, sizeof reason, "delay: %d ms", g_delay_ms);
    replay(reason);
}

static void on_duration(KuiEvent* event, void* user_data) {
    char value[32];
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "duration", value, sizeof value);
    g_duration_ms = atoi(value);
    apply_timing();
    snprintf(reason, sizeof reason, "duration: %d ms", g_duration_ms);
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
    g_doc = host->document;
    g_log_count = 0;
    push_log("#1 start");
    return kuex_on(g_doc, "replayBtn", "click", on_replay, NULL) ||
           kuex_on(g_doc, "delay", "input", on_delay, NULL) ||
           kuex_on(g_doc, "duration", "change", on_duration, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_animation_06_animation_fill",
    "KUI — Animation Fill Mode",
    800, 600,
    0,
    "native/animation/06_animation_fill/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
