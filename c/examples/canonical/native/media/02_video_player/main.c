/* native/media/02_video_player (C version). Same page (examples/native/media/02_video_player/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page holds a real
 * <video src="clip.mp4"> (a 13 second H.264 clip beside the page, resolved by the engine from the page's directory) and
 * every control is built by the host from that element's own interface. Unlike the audio player it has a picture and a
 * keyboard: a click on the picture (or on the big centred button) plays / pauses and hands the focus to the player; while
 * the focus is on the player (not inside a button / slider) Space plays / pauses, Left / Right go back / forward 10
 * seconds, Up / Down change the volume by 10%, M mutes and Home goes back to the start. -10s / +10s do not go below 0 or
 * past the duration; Mute and the volume slider do not overwrite each other (dragging the volume cancels mute); the
 * progress bar counts in tenths of a second. After the clip has ended one more play starts it from the beginning. A
 * resident 200 ms timer reads the element's real state (paused / ended / currentTime / duration / volume / muted /
 * readyState / networkState) back into the page - what the page shows is the player's state right now, not something the
 * host keeps itself.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>

#define KX_TICK_MS 200
#define KX_TEXT_CAP 192
#define KX_ATTR_CAP 32
#define KX_KEY_CAP 64
#define KX_BACKEND_MISSING "Media plugin is unavailable. Deploy kui_media_video next to the executable."

/* What the <video> element says right now (read in one go, so the page is written after the handle is released). */
typedef struct {
    double duration;
    double current;
    float volume;
    int paused;
    int ended;
    int muted;
    int ready_state;
    int network_state;
} KxMediaState;

static KuiDocument* g_doc;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Seconds as m:ss (whole seconds); not finite or negative counts as 0. */
static void format_clock(double seconds, char* buf, size_t capacity) {
    int total;
    int s;
    if (!isfinite(seconds) || seconds < 0) seconds = 0;
    total = (int)seconds;
    s = total % 60;
    snprintf(buf, capacity, "%d:%s%d", total / 60, s < 10 ? "0" : "", s);
}

/* Reads the element's whole state. Returns 0 when the page has no #media. */
static int read_media(KxMediaState* out) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    memset(out, 0, sizeof *out);
    out->paused = 1;
    if (!media) return 0;
    kui_media_get_duration(media, &out->duration);
    kui_media_get_current_time(media, &out->current);
    kui_media_get_volume(media, &out->volume);
    kui_media_get_paused(media, &out->paused);
    kui_media_get_muted(media, &out->muted);
    kui_media_get_playback_flags(media, NULL, NULL, &out->ended);
    kui_media_get_ready_state(media, &out->ready_state);
    kui_media_get_network_state(media, &out->network_state);
    kui_element_release(media);
    return 1;
}

/* The volume as a whole percentage (what the element says right now). */
static long volume_percent(void) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    float volume = 0.0f;
    if (media) {
        kui_media_get_volume(media, &volume);
        kui_element_release(media);
    }
    return lround((double)volume * 100.0);
}

/* The max attribute of #seek is only written when it differs (every tick draws, so no blind rewrite). */
static void sync_seek_max(const char* max_text) {
    KuiElement* seek = kuex_by_id(g_doc, "seek");
    char current[KX_ATTR_CAP];
    size_t length = 0;
    int has = 0;
    if (!seek) return;
    current[0] = '\0';
    if (kui_element_has_attribute(seek, "max", 0, &has) != KUI_OK || !has ||
        kui_element_get_attribute(seek, "max", 0, current, sizeof current, &length) != KUI_OK) {
        current[0] = '\0';
    }
    current[sizeof current - 1] = '\0';
    if (strcmp(current, max_text) != 0) kui_element_set_attribute(seek, "max", 0, max_text, 0);
    kui_element_release(seek);
}

/* Pushes the element's real state back to the page (the timer draws here on every tick, and so does every handler). */
static void render(void) {
    KxMediaState s;
    char text[KX_TEXT_CAP];
    char number[KX_ATTR_CAP];
    char clock_current[KX_ATTR_CAP];
    char clock_duration[KX_ATTR_CAP];
    double duration;
    long percent;
    int playing;
    if (!read_media(&s)) return;
    duration = isfinite(s.duration) && s.duration > 0 ? s.duration : 0.0;
    playing = !s.ended && !s.paused;
    percent = lround((double)s.volume * 100.0);

    kuex_set_text(g_doc, "playBtn", playing ? "Pause" : "Play");
    set_attr("playBtn", "aria-label", playing ? "Pause" : "Play");
    kuex_set_class(g_doc, "bigPlay", playing ? "big-play hidden" : "big-play");
    kuex_set_text(g_doc, "muteBtn", s.muted ? "Unmute" : "Mute");
    set_attr("muteBtn", "aria-pressed", s.muted ? "true" : "false");
    kuex_set_class(g_doc, "muteBtn", s.muted ? "kx-btn kx-btn-sm on" : "kx-btn kx-btn-sm");

    /* The progress bar: 0..duration in tenths of a second; it only has a range once the metadata is there. */
    snprintf(number, sizeof number, "%ld", lround(duration * 10.0));
    sync_seek_max(number);
    snprintf(number, sizeof number, "%ld", lround(s.current * 10.0));
    kuex_set_value(g_doc, "seek", number);
    format_clock(s.current, clock_current, sizeof clock_current);
    format_clock(duration, clock_duration, sizeof clock_duration);
    kuex_set_text(g_doc, "curTime", clock_current);
    kuex_set_text(g_doc, "durTime", clock_duration);
    snprintf(number, sizeof number, "%ld", percent);
    kuex_set_value(g_doc, "volume", number);
    snprintf(text, sizeof text, "%ld%%", percent);
    kuex_set_text(g_doc, "volumeVal", text);

    snprintf(text, sizeof text, "%s · %s / %s · volume %ld%%%s · readyState %d · networkState %d",
             s.ended ? "Ended" : (s.paused ? "Paused" : "Playing"), clock_current, clock_duration, percent,
             s.muted ? " · muted" : "", s.ready_state, s.network_state);
    kuex_set_text(g_doc, "status", text);
}

static void on_tick(void* user_data) {
    (void)user_data;
    render();
}

/* Play / Pause is one button: not paused and not ended pauses; otherwise (after the end, from the start) it plays. */
static void toggle_play(void) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    int paused = 1;
    int ended = 0;
    if (media) {
        kui_media_get_paused(media, &paused);
        kui_media_get_playback_flags(media, NULL, NULL, &ended);
        if (!paused && !ended) {
            kui_media_pause(media);
        } else {
            if (ended) kui_media_set_current_time(media, 0.0);
            kui_media_play(media);
        }
        kui_element_release(media);
    }
    render();
}

/* Moves the current time by <seconds>: backwards it stops at 0, forwards it stops at the duration once that is known and
 * smaller than the target. */
static void skip(double seconds) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    double current = 0;
    double duration = 0;
    double target;
    if (media) {
        kui_media_get_current_time(media, &current);
        kui_media_get_duration(media, &duration);
        target = current + seconds;
        if (seconds < 0) kui_media_set_current_time(media, fmax(0.0, target));
        else kui_media_set_current_time(media, duration > 0 && duration < target ? duration : target);
        kui_element_release(media);
    }
    render();
}

static void toggle_mute(void) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    int muted = 0;
    if (media) {
        kui_media_get_muted(media, &muted);
        kui_media_set_muted(media, !muted);
        kui_element_release(media);
    }
    render();
}

/* The volume is a percentage (clamped to 0..100): set the volume first, then cancel mute. */
static void set_volume_percent(long percent) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    if (media) {
        kui_media_set_volume(media, (float)((double)percent / 100.0));
        kui_media_set_muted(media, 0);
        kui_element_release(media);
    }
    render();
}

static void seek_to(double seconds) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    if (media) {
        kui_media_set_current_time(media, seconds);
        kui_element_release(media);
    }
    render();
}

/* A click on the picture: the player takes the focus (so the keyboard shortcuts work), then play / pause. */
static void on_screen_click(KuiEvent* event, void* user_data) {
    KuiElement* player = kuex_by_id(g_doc, "player");
    (void)event;
    (void)user_data;
    if (player) {
        kui_element_focus(player);
        kui_element_release(player);
    }
    toggle_play();
}

static void on_play(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggle_play();
}

static void on_back(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    skip(-10.0);
}

static void on_fwd(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    skip(10.0);
}

static void on_mute(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggle_mute();
}

static void on_volume_input(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "volume", value, sizeof value);
    set_volume_percent(lround(atof(value)));
}

/* The progress bar is in tenths of a second. */
static void on_seek_input(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "seek", value, sizeof value);
    seek_to(atof(value) / 10.0);
}

/* Whether the event's target is (inside) a button or a slider: those handle the keys themselves. */
static int target_in_control(KuiEvent* event) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    int inside = 0;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return 0;
    if (kui_element_closest(target, "button, input", 0, &hit) == KUI_OK && hit) {
        inside = 1;
        kui_element_release(hit);
    }
    kui_element_release(target);
    return inside;
}

/* Keyboard shortcuts on the player container. When the focus is in a button / slider they handle the key themselves
 * (otherwise Space would both press the button and trigger this, flipping the playback state twice). Only a key that was
 * handled is prevented. */
static void on_key_down(KuiEvent* event, void* user_data) {
    char name[KX_KEY_CAP];
    size_t length = 0;
    int ctrl = 0;
    int shift = 0;
    int alt = 0;
    int meta = 0;
    (void)user_data;
    if (kui_event_key_get_modifiers(event, &ctrl, &shift, &alt, &meta) != KUI_OK) ctrl = alt = meta = 0;
    if (ctrl || alt || meta) return;
    if (target_in_control(event)) return;
    name[0] = '\0';
    if (kui_event_key_get_key(event, name, sizeof name, &length) != KUI_OK) name[0] = '\0';
    name[sizeof name - 1] = '\0';

    if (strcmp(name, " ") == 0) toggle_play();
    else if (strcmp(name, "ArrowLeft") == 0) skip(-10.0);
    else if (strcmp(name, "ArrowRight") == 0) skip(10.0);
    else if (strcmp(name, "ArrowUp") == 0) set_volume_percent(volume_percent() + 10);
    else if (strcmp(name, "ArrowDown") == 0) set_volume_percent(volume_percent() - 10);
    else if (strcmp(name, "m") == 0 || strcmp(name, "M") == 0) toggle_mute();
    else if (strcmp(name, "Home") == 0) seek_to(0.0);
    else return;
    kui_event_prevent_default(event);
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
    KuiElement* media;
    int available = 0;
    g_doc = host->document;

    media = kuex_by_id(g_doc, "media");
    if (!media) return 1;
    if (kui_media_set_volume(media, 0.75f) != KUI_OK) {
        kui_element_release(media);
        return 1;
    }
    kui_media_is_available(media, &available);
    kui_element_release(media);
    render();
    if (!available) kuex_set_text(g_doc, "status", KX_BACKEND_MISSING);

    if (kuex_on(g_doc, "screen", "click", on_screen_click, NULL)) return 1;
    if (kuex_on(g_doc, "playBtn", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "backBtn", "click", on_back, NULL)) return 1;
    if (kuex_on(g_doc, "fwdBtn", "click", on_fwd, NULL)) return 1;
    if (kuex_on(g_doc, "muteBtn", "click", on_mute, NULL)) return 1;
    if (kuex_on(g_doc, "volume", "input", on_volume_input, NULL)) return 1;
    if (kuex_on(g_doc, "seek", "input", on_seek_input, NULL)) return 1;
    if (kuex_on(g_doc, "player", "keydown", on_key_down, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    /* The timer stays for the whole run and draws the element's state on every tick. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_media_02_video_player",
    "KUI — Video Player",
    800, 600,
    0,
    "native/media/02_video_player/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
