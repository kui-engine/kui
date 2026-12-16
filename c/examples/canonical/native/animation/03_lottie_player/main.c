/* native/animation/03_lottie_player (C version). Same page (examples/native/animation/03_lottie_player/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): a <lottie-player>
 * plays pulse.json (it is shipped next to the page and the engine loads it from src="pulse.json") and is driven through
 * the player's own API: Play / Pause, Stop (back to the first frame), Loop, the speed (the speed attribute) and a
 * slider that pauses and then seeks. A 100 ms timer reads the player's real state (playing or not, how far in percent)
 * back into the page; without Loop the animation stops on the last frame (Finished) and Play starts it again from the
 * beginning. The theme button flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_POLL_MS 100

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static KuiTimerId g_timer;
static int g_stopped;       /* Stop was pressed and nothing played or seeked since */
static int g_loop = 1;
static char g_shown_state[32]; /* the state label last written: it decides whether the tag's look has to change */
/* The text last written into each readout: when nothing changed it is not written again, so the 100 ms timer does not
 * keep the page dirty while the player is paused. */
static char g_text_state[32];
static char g_text_play[16];
static char g_text_position[32];
static char g_text_seek[16];
static char g_text_status[96];

typedef enum LottieOp { KX_OP_PLAY, KX_OP_PAUSE, KX_OP_STOP } LottieOp;

/* Writes text into #id unless the page already shows it (`shown` holds the text written last time). */
static void set_text_cached(const char* id, char* shown, size_t capacity, const char* text) {
    if (strcmp(shown, text) == 0) return;
    snprintf(shown, capacity, "%s", text);
    kuex_set_text(g_doc, id, text);
}

/* play / pause / stop on #lottie. */
static void lottie_op(LottieOp op) {
    KuiElement* lottie = kuex_by_id(g_doc, "lottie");
    if (!lottie) return;
    switch (op) {
    case KX_OP_PLAY: kui_lottie_play(lottie); break;
    case KX_OP_PAUSE: kui_lottie_pause(lottie); break;
    case KX_OP_STOP: kui_lottie_stop(lottie); break;
    }
    kui_element_release(lottie);
}

/* position is 0-1 through the animation. */
static void lottie_seek(double position) {
    KuiElement* lottie = kuex_by_id(g_doc, "lottie");
    if (!lottie) return;
    kui_lottie_seek(lottie, position);
    kui_element_release(lottie);
}

/* The player's real state; all zero when it cannot be read. */
static KuiCLottieState lottie_state(void) {
    KuiCLottieState state;
    KuiElement* lottie = kuex_by_id(g_doc, "lottie");
    memset(&state, 0, sizeof state);
    if (!lottie) return state;
    if (kui_lottie_get_state(lottie, &state) != KUI_OK) memset(&state, 0, sizeof state);
    kui_element_release(lottie);
    return state;
}

static int percent_of(const KuiCLottieState* state) {
    return (int)lround(state->position * 100.0);
}

/* Writes the player's real state back into the page: the state tag, the Play / Pause button text, the position readout
 * and the slider. */
static void refresh(void) {
    const KuiCLottieState player = lottie_state();
    const int playing = player.playing != 0;
    const int pct = percent_of(&player);
    const char* label = "Playing";
    char text[48];
    char want[16];
    char current[32];
    if (!playing) label = g_stopped ? "Stopped" : (!g_loop && pct >= 100 ? "Finished" : "Paused");
    if (strcmp(label, g_shown_state) != 0) {
        KuiElement* tag;
        snprintf(g_shown_state, sizeof g_shown_state, "%s", label);
        set_text_cached("state", g_text_state, sizeof g_text_state, label);
        tag = kuex_by_id(g_doc, "state");
        if (tag) {
            kui_element_class_list_remove(tag, "kx-tag-success", 0);
            kui_element_class_list_remove(tag, "kx-tag-warning", 0);
            kui_element_class_list_add(tag, playing ? "kx-tag-success" : "kx-tag-warning", 0);
            kui_element_release(tag);
        }
    }
    set_text_cached("playBtn", g_text_play, sizeof g_text_play, playing ? "Pause" : "Play");
    snprintf(text, sizeof text, "Position %d %%", pct);
    set_text_cached("position", g_text_position, sizeof g_text_position, text);
    snprintf(text, sizeof text, "%d %%", pct);
    set_text_cached("seekValue", g_text_seek, sizeof g_text_seek, text);
    /* The slider follows the playback (set silently, no input event); only written when its value differs, so a hand
     * that is dragging it is not interrupted. */
    snprintf(want, sizeof want, "%d", (pct / 5) * 5);
    kuex_get_value(g_doc, "seek", current, sizeof current);
    if (strcmp(current, want) != 0) kuex_set_value(g_doc, "seek", want);
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh();
}

static void on_play_pause(KuiEvent* event, void* user_data) {
    const KuiCLottieState player = lottie_state();
    (void)event;
    (void)user_data;
    if (player.playing) {
        lottie_op(KX_OP_PAUSE);
    } else {
        g_stopped = 0;
        /* Play pressed after a non-looping run reached the end: start again from the beginning. */
        if (player.position >= 0.999) lottie_seek(0.0);
        lottie_op(KX_OP_PLAY);
    }
    refresh();
}

static void on_stop(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    lottie_op(KX_OP_STOP);
    g_stopped = 1;
    refresh();
}

static void on_seek(KuiEvent* event, void* user_data) {
    char value[32];
    int position;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "seek", value, sizeof value);
    position = atoi(value);
    lottie_op(KX_OP_PAUSE);
    g_stopped = 0;
    lottie_seek(position / 100.0);
    refresh();
}

static void on_loop(KuiEvent* event, void* user_data) {
    KuiElement* box = kuex_by_id(g_doc, "loop");
    KuiElement* lottie;
    int checked = 0;
    (void)event;
    (void)user_data;
    if (box) {
        if (kui_element_get_checked(box, &checked) != KUI_OK) checked = 0;
        kui_element_release(box);
    }
    g_loop = checked != 0;
    lottie = kuex_by_id(g_doc, "lottie");
    if (lottie) {
        if (g_loop) kui_element_set_attribute(lottie, "loop", 0, "", 0);
        else kui_element_remove_attribute(lottie, "loop", 0);
        kui_element_release(lottie);
    }
    refresh();
}

static void on_speed(KuiEvent* event, void* user_data) {
    char value[32];
    KuiElement* lottie;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "speed", value, sizeof value);
    lottie = kuex_by_id(g_doc, "lottie");
    if (!lottie) return;
    kui_element_set_attribute(lottie, "speed", 0, value, 0);
    kui_element_release(lottie);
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
    KuiElement* lottie;
    int complete = 0;
    float width = 0.0f;
    float height = 0.0f;
    g_doc = host->document;

    /* pulse.json is loaded by the engine from the page's own directory; when it decoded, show its size and start. */
    lottie = kuex_by_id(g_doc, "lottie");
    if (lottie && kui_lottie_get_complete(lottie, &complete) == KUI_OK && complete) {
        char text[96];
        if (kui_lottie_get_natural_size(lottie, &width, &height) != KUI_OK) {
            width = 0.0f;
            height = 0.0f;
        }
        snprintf(text, sizeof text, "pulse.json \xC2\xB7 %u \xC3\x97 %u px", (unsigned)width, (unsigned)height);
        set_text_cached("status", g_text_status, sizeof g_text_status, text);
        kui_lottie_play(lottie);
    } else {
        set_text_cached("status", g_text_status, sizeof g_text_status, "Lottie decoder rejected pulse.json");
    }
    if (lottie) kui_element_release(lottie);
    refresh();

    if (kuex_on(g_doc, "playBtn", "click", on_play_pause, NULL) || kuex_on(g_doc, "stopBtn", "click", on_stop, NULL) ||
        kuex_on(g_doc, "seek", "input", on_seek, NULL) || kuex_on(g_doc, "loop", "change", on_loop, NULL) ||
        kuex_on(g_doc, "speed", "change", on_speed, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) {
        return 1;
    }
    /* The timer starts after every listener is registered. */
    if (kui_platform_set_interval(on_tick, NULL, KX_POLL_MS, &g_timer) != KUI_OK) {
        g_timer = 0;
        return 1;
    }
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_animation_03_lottie_player",
    "KUI — Lottie Player",
    800, 600,
    0,
    "native/animation/03_lottie_player/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
