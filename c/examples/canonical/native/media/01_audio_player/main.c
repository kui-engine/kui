/* native/media/01_audio_player (C version). Same page (examples/native/media/01_audio_player/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page holds a real
 * <audio src="clip.mp3"> (a 26 second MP3 beside the page, resolved by the engine from the page's directory) and every
 * control is built by the host from that element's own interface. Play / Pause is one button (after the clip has ended one
 * more click plays it from the start); -10s / +10s move the current time (not below 0, not past the duration); Mute and the
 * volume slider do not overwrite each other (dragging the volume cancels mute); the Loop button toggles loop; the progress
 * bar counts in tenths of a second, and dragging / clicking / arrow keys all set the current time. A resident 200 ms timer
 * reads the element's real state (paused / ended / currentTime / duration / volume / muted / loop / readyState /
 * networkState / error code) back into the page - what the page shows is the player's state right now, not something the
 * host keeps itself.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>

#define KX_TICK_MS 200
#define KX_TEXT_CAP 128
#define KX_ATTR_CAP 32
#define KX_BACKEND_READY "Media backend ready: the audio plugin decodes clip.mp3 beside this page."
#define KX_BACKEND_MISSING "Media plugin is unavailable. Deploy kui_media_audio next to the executable."

/* What the <audio> element says right now (read in one go, so the page is written after the handle is released). */
typedef struct {
    double duration;
    double current;
    float volume;
    int paused;
    int ended;
    int muted;
    int loop;
    int ready_state;
    int network_state;
    int error_code;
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

static void set_pressed(const char* id, int on) {
    set_attr(id, "aria-pressed", on ? "true" : "false");
    kuex_set_class(g_doc, id, on ? "kx-btn kx-btn-sm on" : "kx-btn kx-btn-sm");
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
    kui_media_get_playback_flags(media, &out->loop, NULL, &out->ended);
    kui_media_get_ready_state(media, &out->ready_state);
    kui_media_get_network_state(media, &out->network_state);
    kui_media_get_error_code(media, &out->error_code);
    kui_element_release(media);
    return 1;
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
    double duration;
    int playing;
    if (!read_media(&s)) return;
    duration = isfinite(s.duration) && s.duration > 0 ? s.duration : 0.0;
    playing = !s.paused && !s.ended;

    kuex_set_text(g_doc, "stState", s.ended ? "Ended" : (s.paused ? "Paused" : "Playing"));
    snprintf(text, sizeof text, "%.1f s", s.current);
    kuex_set_text(g_doc, "stPos", text);
    snprintf(text, sizeof text, "%.1f s", duration);
    kuex_set_text(g_doc, "stDur", text);
    snprintf(text, sizeof text, "%.2f", (double)s.volume);
    kuex_set_text(g_doc, "stVol", text);
    kuex_set_text(g_doc, "stMuted", s.muted ? "yes" : "no");
    kuex_set_text(g_doc, "stLoop", s.loop ? "on" : "off");
    snprintf(text, sizeof text, "%d", s.ready_state);
    kuex_set_text(g_doc, "stReady", text);
    snprintf(text, sizeof text, "%d", s.network_state);
    kuex_set_text(g_doc, "stNet", text);
    if (s.error_code == 0) snprintf(text, sizeof text, "none");
    else snprintf(text, sizeof text, "code %d", s.error_code);
    kuex_set_text(g_doc, "stError", text);

    kuex_set_text(g_doc, "playBtn", playing ? "Pause" : "Play");
    set_attr("playBtn", "aria-label", playing ? "Pause" : "Play");
    kuex_set_text(g_doc, "muteBtn", s.muted ? "Unmute" : "Mute");
    set_pressed("muteBtn", s.muted);
    set_pressed("loopBtn", s.loop);

    /* The progress bar: 0..duration in tenths of a second; it only has a range once the metadata is there. */
    snprintf(number, sizeof number, "%ld", lround(duration * 10.0));
    sync_seek_max(number);
    snprintf(number, sizeof number, "%ld", lround(s.current * 10.0));
    kuex_set_value(g_doc, "seek", number);
    format_clock(s.current, text, sizeof text);
    kuex_set_text(g_doc, "curTime", text);
    format_clock(duration, text, sizeof text);
    kuex_set_text(g_doc, "durTime", text);

    snprintf(number, sizeof number, "%ld", lround((double)s.volume * 100.0));
    kuex_set_value(g_doc, "volume", number);
    snprintf(text, sizeof text, "%ld%%", lround((double)s.volume * 100.0));
    kuex_set_text(g_doc, "volumeVal", text);
}

static void on_tick(void* user_data) {
    (void)user_data;
    render();
}

/* Play / Pause is one button: not paused and not ended pauses; otherwise (after the end, from the start) it plays. */
static void on_play(KuiEvent* event, void* user_data) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    int paused = 1;
    int ended = 0;
    (void)event;
    (void)user_data;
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

static void on_back(KuiEvent* event, void* user_data) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    double current = 0;
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_get_current_time(media, &current);
        kui_media_set_current_time(media, fmax(0.0, current - 10.0));
        kui_element_release(media);
    }
    render();
}

/* +10 s, but once the duration is known and smaller than the target, the duration itself. */
static void on_fwd(KuiEvent* event, void* user_data) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    double current = 0;
    double duration = 0;
    double target;
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_get_current_time(media, &current);
        kui_media_get_duration(media, &duration);
        target = current + 10.0;
        kui_media_set_current_time(media, duration > 0 && duration < target ? duration : target);
        kui_element_release(media);
    }
    render();
}

static void on_mute(KuiEvent* event, void* user_data) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    int muted = 0;
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_get_muted(media, &muted);
        kui_media_set_muted(media, !muted);
        kui_element_release(media);
    }
    render();
}

static void on_loop(KuiEvent* event, void* user_data) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    int loop = 0;
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_get_playback_flags(media, &loop, NULL, NULL);
        kui_media_set_loop(media, !loop);
        kui_element_release(media);
    }
    render();
}

/* The volume slider is a percentage: set the volume first, then cancel mute. */
static void on_volume_input(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    KuiElement* media;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "volume", value, sizeof value);
    media = kuex_by_id(g_doc, "media");
    if (media) {
        kui_media_set_volume(media, (float)(atof(value) / 100.0));
        kui_media_set_muted(media, 0);
        kui_element_release(media);
    }
    render();
}

/* The progress bar is in tenths of a second. */
static void on_seek_input(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    KuiElement* media;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "seek", value, sizeof value);
    media = kuex_by_id(g_doc, "media");
    if (media) {
        kui_media_set_current_time(media, atof(value) / 10.0);
        kui_element_release(media);
    }
    render();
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
    kuex_set_text(g_doc, "backend", available ? KX_BACKEND_READY : KX_BACKEND_MISSING);
    render();

    if (kuex_on(g_doc, "playBtn", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "backBtn", "click", on_back, NULL)) return 1;
    if (kuex_on(g_doc, "fwdBtn", "click", on_fwd, NULL)) return 1;
    if (kuex_on(g_doc, "muteBtn", "click", on_mute, NULL)) return 1;
    if (kuex_on(g_doc, "loopBtn", "click", on_loop, NULL)) return 1;
    if (kuex_on(g_doc, "volume", "input", on_volume_input, NULL)) return 1;
    if (kuex_on(g_doc, "seek", "input", on_seek_input, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    /* The timer stays for the whole run and draws the element's state on every tick. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_media_01_audio_player",
    "KUI — Audio Player",
    800, 600,
    0,
    "native/media/01_audio_player/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
