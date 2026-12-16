/* native/animation/04_transition_all (C version). Same page (examples/native/animation/04_transition_all/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): four boxes declare
 * a different transition-property (all / only transform / the list opacity + background-color / none), and the same
 * change (transform, border-radius, opacity, background-color and box-shadow, five at once) hits all four of them -
 * hover any box, or press Apply changes to add .on to the stage. The properties named in transition-property fade, the
 * rest jump to the end value in one step. Every box listens for transitionstart / transitionend, so the counters on the
 * page are how many transitions the engine really started and finished. The duration comes from the drop-down and is
 * written as every box's inline style. The theme button flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_BOXES 4
#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_on;
static int g_duration_ms = 500;
static int g_started[KX_BOXES];
static int g_ended[KX_BOXES];

/* user_data of the transition listeners: the box's index (a pointer into this table). */
static const int k_box_index[KX_BOXES] = {0, 1, 2, 3};

static void element_id(const char* prefix, int number, char* out, size_t capacity) {
    snprintf(out, capacity, "%s%d", prefix, number);
}

static void show_count(int index) {
    char id[16];
    char text[64];
    element_id("cnt", index + 1, id, sizeof id);
    snprintf(text, sizeof text, "Started %d \xC2\xB7 Ended %d", g_started[index], g_ended[index]);
    kuex_set_text(g_doc, id, text);
}

static void reset_counts(void) {
    int i;
    for (i = 0; i < KX_BOXES; ++i) {
        g_started[i] = 0;
        g_ended[i] = 0;
        show_count(i);
    }
}

/* The drop-down's duration, written as every box's inline style. */
static void apply_duration(void) {
    char duration[32];
    int i;
    snprintf(duration, sizeof duration, "%dms", g_duration_ms);
    for (i = 1; i <= KX_BOXES; ++i) {
        char id[16];
        element_id("box", i, id, sizeof id);
        kuex_set_style(g_doc, id, "transition-duration", duration);
    }
}

/* Apply changes: .on is added to / removed from the stage (hover writes the same declarations). The counts start over. */
static void toggle_changes(void) {
    KuiElement* stage;
    g_on = !g_on;
    reset_counts();
    stage = kuex_by_id(g_doc, "stage");
    if (stage) {
        if (g_on) {
            kui_element_class_list_add(stage, "on", 0);
        } else {
            kui_element_class_list_remove(stage, "on", 0);
        }
        kui_element_release(stage);
    }
    kuex_set_text(g_doc, "applyBtn", g_on ? "Revert changes" : "Apply changes");
    kuex_set_text(g_doc, "state", g_on ? "Changed" : "Original");
}

static void on_transition_start(KuiEvent* event, void* user_data) {
    const int index = *(const int*)user_data;
    (void)event;
    ++g_started[index];
    show_count(index);
}

static void on_transition_end(KuiEvent* event, void* user_data) {
    const int index = *(const int*)user_data;
    (void)event;
    ++g_ended[index];
    show_count(index);
}

static void on_apply(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggle_changes();
}

static void on_duration(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "duration", value, sizeof value);
    g_duration_ms = atoi(value);
    apply_duration();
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
    apply_duration();
    for (i = 0; i < KX_BOXES; ++i) {
        char id[16];
        element_id("box", i + 1, id, sizeof id);
        if (kuex_on(g_doc, id, "transitionstart", on_transition_start, (void*)&k_box_index[i]) ||
            kuex_on(g_doc, id, "transitionend", on_transition_end, (void*)&k_box_index[i])) {
            return 1;
        }
    }
    if (kuex_on(g_doc, "applyBtn", "click", on_apply, NULL) ||
        kuex_on(g_doc, "duration", "change", on_duration, NULL)) {
        return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_animation_04_transition_all",
    "KUI — Transition All Properties",
    800, 600,
    0,
    "native/animation/04_transition_all/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
