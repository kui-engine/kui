/* native/animation/01_keyframes (C version). Same page (examples/native/animation/01_keyframes/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): eight @keyframes animations
 * (spin, pulse, bounce, colour shift, slide in, shake, fade, grow) run side by side. Pause adds .paused to the stage
 * (animation-play-state: paused) and a second press plays on; the slider scrubs every animation to "a percentage of its
 * own cycle" - the eight boxes are rebuilt, each written with a negative animation-delay and born paused, so the frozen
 * picture is deterministic; Replay rebuilds them the same way, so even the play-once Slide in starts over. The theme
 * button flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_BOXES 8
#define KX_VALUE_CAP 32

/* Each box's class and the length of one cycle in milliseconds (the same as the animation durations in page.html). */
typedef struct {
    const char* cls;
    int duration_ms;
} KxAnim;

static const KxAnim k_anims[KX_BOXES] = {
    {"a-spin", 2000}, {"a-pulse", 1500}, {"a-bounce", 1000}, {"a-color", 3000},
    {"a-slide", 1000}, {"a-shake", 500}, {"a-fade", 2000}, {"a-grow", 2000},
};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_paused;
static int g_frame = -1; /* scrubbed to this percentage of a cycle; -1 = never scrubbed (playing normally) */

static void set_stage_paused(int paused) {
    KuiElement* stage = kuex_by_id(g_doc, "stage");
    if (!stage) return;
    if (paused) {
        kui_element_class_list_add(stage, "paused", 0);
    } else {
        kui_element_class_list_remove(stage, "paused", 0);
    }
    kui_element_release(stage);
}

static void show_state(void) {
    char text[48];
    KuiElement* tag;
    if (g_paused) {
        if (g_frame >= 0) {
            snprintf(text, sizeof text, "Paused at %d %%", g_frame);
        } else {
            snprintf(text, sizeof text, "Paused");
        }
    } else {
        snprintf(text, sizeof text, "Playing");
    }
    kuex_set_text(g_doc, "state", text);
    kuex_set_text(g_doc, "pauseBtn", g_paused ? "Resume" : "Pause");
    tag = kuex_by_id(g_doc, "state");
    if (tag) {
        kui_element_class_list_remove(tag, g_paused ? "kx-tag-success" : "kx-tag-warning", 0);
        kui_element_class_list_add(tag, g_paused ? "kx-tag-warning" : "kx-tag-success", 0);
        kui_element_release(tag);
    }
}

static void set_paused(int paused) {
    g_paused = paused;
    g_frame = -1; /* a scrubbed position only means something right after scrubbing */
    set_stage_paused(paused);
    show_state();
}

/* Rebuilds all eight boxes: a new element is a new animation. With percent >= 0 every box carries
 * animation-delay = -(percent x one cycle); together with .paused on the stage the new animation is born paused and
 * sits at that point of its cycle, however long the old one had been running. */
static void build_boxes(int percent) {
    int i;
    for (i = 0; i < KX_BOXES; ++i) {
        char arena[16];
        char html[192];
        int length;
        snprintf(arena, sizeof arena, "arena%d", i + 1);
        length = snprintf(html, sizeof html, "<div id=\"box%d\" class=\"box %s\"", i + 1, k_anims[i].cls);
        if (percent >= 0) {
            length += snprintf(html + length, sizeof html - (size_t)length, " style=\"animation-delay: -%dms\"",
                               percent * k_anims[i].duration_ms / 100);
        }
        snprintf(html + length, sizeof html - (size_t)length, "></div>");
        kuex_set_inner_html(g_doc, arena, html);
    }
}

/* The slider: pause, and scrub every animation to percent% of its cycle. */
static void scrub_to(int percent) {
    char text[24];
    g_frame = percent;
    g_paused = 1;
    set_stage_paused(1);
    build_boxes(percent);
    snprintf(text, sizeof text, "%d %%", percent);
    kuex_set_text(g_doc, "frameValue", text);
    show_state();
}

/* Replay: rebuild the boxes, un-pause, slider back to 0; the play-once Slide in starts over too. */
static void replay(void) {
    g_frame = -1;
    g_paused = 0;
    set_stage_paused(0);
    build_boxes(-1);
    kuex_set_value(g_doc, "frame", "0");
    kuex_set_text(g_doc, "frameValue", "0 %");
    show_state();
}

static void on_pause(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    /* Pressed while paused = play on; the negative delay from scrubbing stays, so it plays on from the scrubbed point. */
    set_paused(!g_paused);
}

static void on_replay(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    replay();
}

static void on_frame_input(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "frame", value, sizeof value);
    scrub_to(atoi(value));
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
    if (kuex_on(g_doc, "pauseBtn", "click", on_pause, NULL) || kuex_on(g_doc, "replayBtn", "click", on_replay, NULL) ||
        kuex_on(g_doc, "frame", "input", on_frame_input, NULL)) {
        return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_animation_01_keyframes",
    "KUI — @keyframes Animation",
    800, 600,
    0,
    "native/animation/01_keyframes/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
