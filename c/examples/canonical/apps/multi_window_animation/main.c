/* apps/multi_window_animation (C version). Same page (examples/apps/multi_window_animation/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): one process, three windows, one event
 * loop, and the animations in each window run on their own. The page is loaded into all three windows; data-view on the root
 * picks the section a window shows:
 *   - window 1 (transitions): "Next card" selects the next card (1 -> 2 -> 3 -> 1), "Fill / Empty" moves the progress bar to
 *     100% / 0%; the state line reads "Card N · progress 100%" / "0%";
 *   - window 2 (keyframes): "Pause / Play" puts the paused class on #kfStage; the state line reads "6 paused" / "6 running";
 *   - window 3 (composited): the same with #compStage; "8 paused" / "8 running".
 * Every window's tool bar shows its own number, client size and position ("Window N of 3 · W × H · at X, Y", read again on
 * its own resize / move events); "Focus next" focuses window (N mod 3) + 1, "Close all" sends this window a close request,
 * and when any window closes (the close event) the other two are force-closed. Each window's theme button only changes
 * data-theme on its own root. The three windows sit side by side, centred in the primary monitor's work area.
 * DevTools test switch: window N listens on KUI_EXAMPLE_DEVTOOLS_PORT + N - 1.
 *
 * The first window, its page and its DevTools test switch come from the shared runtime (examples/c/runtime); the second and
 * third windows are created here (with a script engine and their own DevTools server when the test switch is set). This file
 * is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_ASSET "apps/multi_window_animation/page.html"
#define KX_PANE_COUNT 3
#define KX_WIDTH 440
#define KX_HEIGHT 560
#define KX_GAP 20
#define KX_TEXT_CAP 128
#define KX_TIMES "\xC3\x97"      /* U+00D7 */
#define KX_DOT "\xC2\xB7"        /* U+00B7 */
#define KX_EMDASH "\xE2\x80\x94" /* U+2014 */

/* One window and what the example keeps about it. */
typedef struct Pane {
    KuiWindow* window;
    KuiDocument* doc;
    KuiScriptEngine* script; /* windows 2 and 3 only, with KUI_EXAMPLE_DEVTOOLS_PORT; lives until the process ends */
    int paused;              /* keyframes / composited: the animations are paused */
    int card;                /* transitions: the selected card */
    int full;                /* transitions: the progress bar's target is 100% */
} Pane;

static Pane g_panes[KX_PANE_COUNT];
static int g_closing_all = 0;

static const char* const k_titles[KX_PANE_COUNT] = {
    "KUI " KX_EMDASH " Multi Window Animation",
    "KUI " KX_EMDASH " Multi Window Animation " KX_DOT " Keyframes",
    "KUI " KX_EMDASH " Multi Window Animation " KX_DOT " Composited"
};
static const char* const k_views[KX_PANE_COUNT] = {"transitions", "keyframes", "composited"};

static int index_of(void* user_data) {
    return (int)(intptr_t)user_data;
}

/* data-view / data-theme on the root of a page. */
static int set_root_attr(KuiDocument* doc, const char* name, const char* value) {
    KuiElement* root = NULL;
    if (kui_document_root(doc, &root) != KUI_OK || !root) return 1;
    (void)kui_element_set_attribute(root, name, 0, value, 0);
    kui_element_release(root);
    return 0;
}

/* This window's own number, size and position (read again on resize and move). */
static void read_window(int i) {
    Pane* pane = &g_panes[i];
    char text[KX_TEXT_CAP];
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    (void)kui_window_get_size(pane->window, &width, &height);
    (void)kui_window_get_position(pane->window, &x, &y);
    snprintf(text, sizeof text, "Window %d of 3 " KX_DOT " %d " KX_TIMES " %d " KX_DOT " at %d, %d", i + 1, width, height,
             x, y);
    kuex_set_text(pane->doc, "facts", text);
}

static void show_transitions(Pane* pane) {
    char id[16];
    char text[KX_TEXT_CAP];
    int i;
    for (i = 1; i <= 3; ++i) {
        snprintf(id, sizeof id, "card%d", i);
        kuex_set_class(pane->doc, id, i == pane->card ? "tcard selected" : "tcard");
    }
    kuex_set_class(pane->doc, "progressFill", pane->full ? "full" : "");
    kuex_set_text(pane->doc, "progressBtn", pane->full ? "Empty" : "Fill");
    snprintf(text, sizeof text, "Card %d " KX_DOT " progress %s", pane->card, pane->full ? "100%" : "0%");
    kuex_set_text(pane->doc, "transitionState", text);
}

/* keyframes / composited: pausing puts the paused class on the animations' container (the style sheet sets
 * animation-play-state: paused there). */
static void show_paused(Pane* pane, const char* container_id, const char* button_id, const char* state_id, int animations) {
    char text[KX_TEXT_CAP];
    kuex_set_class(pane->doc, container_id, pane->paused ? "paused" : "");
    kuex_set_text(pane->doc, button_id, pane->paused ? "Play" : "Pause");
    snprintf(text, sizeof text, "%d%s", animations, pane->paused ? " paused" : " running");
    kuex_set_text(pane->doc, state_id, text);
}

static void on_window_changed(KuiEvent* event, void* user_data) {
    (void)event;
    read_window(index_of(user_data));
}

/* Any window closes ("Close all"'s close request, the title bar's close button, the system's close request): the other two
 * are closed with it. */
static void on_close_event(KuiEvent* event, void* user_data) {
    const int i = index_of(user_data);
    int k;
    (void)event;
    if (g_closing_all) return;
    g_closing_all = 1;
    for (k = 0; k < KX_PANE_COUNT; ++k) {
        if (k != i) (void)kui_window_close(g_panes[k].window);
    }
}

static void on_focus_next(KuiEvent* event, void* user_data) {
    const int i = index_of(user_data);
    const int next = (i + 1) % KX_PANE_COUNT;
    char text[KX_TEXT_CAP];
    (void)event;
    (void)kui_window_focus(g_panes[next].window);
    snprintf(text, sizeof text, "Asked window %d to take the focus.", next + 1);
    kuex_set_text(g_panes[i].doc, "hint", text);
}

static void on_close_all(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)kui_window_request_close(g_panes[index_of(user_data)].window, &closed);
}

/* Each window's theme only changes data-theme on its own document's root. */
static void on_theme(KuiEvent* event, void* user_data) {
    Pane* pane = &g_panes[index_of(user_data)];
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    if (kui_document_root(pane->doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        (void)kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(pane->doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

/* Window 1: transitions. */
static void on_next_card(KuiEvent* event, void* user_data) {
    Pane* pane = &g_panes[0];
    (void)event;
    (void)user_data;
    pane->card = pane->card % 3 + 1;
    show_transitions(pane);
}

static void on_progress(KuiEvent* event, void* user_data) {
    Pane* pane = &g_panes[0];
    (void)event;
    (void)user_data;
    pane->full = !pane->full;
    show_transitions(pane);
}

/* Window 2: keyframes; window 3: composited. */
static void on_kf_pause(KuiEvent* event, void* user_data) {
    Pane* pane = &g_panes[1];
    (void)event;
    (void)user_data;
    pane->paused = !pane->paused;
    show_paused(pane, "kfStage", "kfPause", "keyframeState", 6);
}

static void on_comp_pause(KuiEvent* event, void* user_data) {
    Pane* pane = &g_panes[2];
    (void)event;
    (void)user_data;
    pane->paused = !pane->paused;
    show_paused(pane, "compStage", "compPause", "compositeState", 8);
}

/* Creates window i + 1 (i = 1, 2): a script engine when the test switch is set, the shared page; its DevTools server is
 * started once the page is loaded. Returns 0 on success. */
static int create_pane(int i, const char* page, const char* env_port) {
    Pane* pane = &g_panes[i];
    KuiWindowProps props;
    memset(&props, 0, sizeof props);
    props.title = k_titles[i];
    props.width = KX_WIDTH;
    props.height = KX_HEIGHT;
    if (kui_window_create(&props, &pane->window) != KUI_OK || !pane->window) return 1;
    if (kui_window_get_document(pane->window, &pane->doc) != KUI_OK || !pane->doc) return 1;

    /* Test switch: the window gets a script engine (the verifier reads its page with Lua). */
    if (env_port && *env_port) {
        if (kui_script_engine_create(&pane->script) == KUI_OK && pane->script) {
            (void)kui_script_engine_bind_document(pane->script, pane->doc);
            (void)kui_window_set_script_engine(pane->window, pane->script);
        }
    }
    if (kui_document_load_html_file(pane->doc, page, 0) != KUI_OK) return 1;
    return 0;
}

static int ready(const KuiCExampleHost* host) {
    static const char* const k_changed_events[] = {"resize", "move"};
    KuiCMonitorInfo monitor;
    char page[4096];
    const char* env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
    const int total = KX_WIDTH * KX_PANE_COUNT + KX_GAP * (KX_PANE_COUNT - 1);
    int left;
    int top;
    int i;
    size_t k;

    g_panes[0].window = host->window;
    g_panes[0].doc = host->document;
    if (!kui_c_example_find_asset(KX_ASSET, page, sizeof page)) return 1;
    for (i = 1; i < KX_PANE_COUNT; ++i) {
        if (create_pane(i, page, env_port)) return 1;
    }

    /* The three windows sit side by side, centred in the primary monitor's work area. */
    memset(&monitor, 0, sizeof monitor);
    (void)kui_platform_get_primary_monitor(&monitor);
    left = (int)monitor.work_x + ((int)monitor.work_width - total) / 2;
    top = (int)monitor.work_y + ((int)monitor.work_height - KX_HEIGHT) / 2;
    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        pane->paused = 0;
        pane->card = 1;
        pane->full = 0;
        (void)kui_window_set_position(pane->window, left + (KX_WIDTH + KX_GAP) * i, top);
        if (set_root_attr(pane->doc, "data-view", k_views[i])) return 1;
    }

    /* Test switch: window N (N = 2, 3) listens on port + N - 1 (the runner already started window 1's server). */
    if (env_port && *env_port) {
        for (i = 1; i < KX_PANE_COUNT; ++i) {
            int started = 0;
            (void)kui_window_start_devtools(g_panes[i].window, (unsigned short)(atoi(env_port) + (i + 1) - 1), &started);
        }
    }

    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        void* tag = (void*)(intptr_t)i;
        read_window(i);
        for (k = 0; k < sizeof k_changed_events / sizeof k_changed_events[0]; ++k) {
            if (kui_window_add_event_listener(pane->window, k_changed_events[k], 0, on_window_changed, tag, 0, NULL) !=
                KUI_OK) {
                return 1;
            }
        }
        if (kui_window_add_event_listener(pane->window, "close", 0, on_close_event, tag, 0, NULL) != KUI_OK) return 1;
        if (kuex_on(pane->doc, "focusNext", "click", on_focus_next, tag)) return 1;
        if (kuex_on(pane->doc, "closeAll", "click", on_close_all, tag)) return 1;
        if (kuex_on(pane->doc, "themeBtn", "click", on_theme, tag)) return 1;
    }

    if (kuex_on(g_panes[0].doc, "nextCard", "click", on_next_card, NULL)) return 1;
    if (kuex_on(g_panes[0].doc, "progressBtn", "click", on_progress, NULL)) return 1;
    show_transitions(&g_panes[0]);

    if (kuex_on(g_panes[1].doc, "kfPause", "click", on_kf_pause, NULL)) return 1;
    return kuex_on(g_panes[2].doc, "compPause", "click", on_comp_pause, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_multi_window_animation",
    "KUI — Multi Window Animation",
    KX_WIDTH, KX_HEIGHT,
    0,
    "apps/multi_window_animation/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
