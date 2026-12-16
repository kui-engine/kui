/* native/media/03_media_controls (C version). Same page (examples/native/media/03_media_controls/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page holds a <video controls
 * src="clip.mp4"> (an 8 second H.264 clip beside the page, resolved by the engine from the page's directory). The example
 * does not build its own player controls; it looks at the control bar the element draws itself (play / pause, progress
 * track, time, speaker icon and volume track) and at the events the element fires. The three check boxes on the right are
 * the element's controls / loop / muted, and a resident 200 ms timer reads the element's real state back (click the
 * speaker icon on the control bar and Muted follows). "Break source" swaps src for a file that does not exist (the element
 * fires error, code 4, networkState 3), "Restore source" swaps clip.mp4 back (a reload: durationchange / loadedmetadata /
 * loadeddata), "Reload" calls load(). The event log lists what the element fires, newest first, 12 lines (#N counts from
 * the last Clear): loadedmetadata / durationchange carry the duration, loadeddata the readyState, play / pause / ended
 * the current time, volumechange the volume and mute, error the error code; timeupdate is too dense and is only counted
 * in the top right corner.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>

#define KX_TICK_MS 200
#define KX_TEXT_CAP 192
#define KX_MAX_LINES 12
#define KX_LINE_CAP 192
#define KX_DOT " · "
#define KX_MISSING_PLUGIN "Media plugin is unavailable. Deploy kui_media_video next to the executable."

/* What the <video> element says right now (read in one go, so the page is written after the handle is released). */
typedef struct {
    double duration;
    double current;
    float volume;
    int paused;
    int ended;
    int muted;
    int loop;
    int controls;
    int ready_state;
    int network_state;
    int error_code;
} KxMediaState;

static KuiDocument* g_doc;

/* The event log: already HTML, newest first, at most KX_MAX_LINES; g_seq is the #N counter, g_timeupdates the count. */
static char g_lines[KX_MAX_LINES][KX_LINE_CAP];
static int g_line_count;
static int g_seq;
static int g_timeupdates;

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
    kui_media_get_playback_flags(media, &out->loop, NULL, &out->ended);
    kui_media_get_ready_state(media, &out->ready_state);
    kui_media_get_network_state(media, &out->network_state);
    kui_media_get_error_code(media, &out->error_code);
    kui_element_has_attribute(media, "controls", 0, &out->controls);
    kui_element_release(media);
    return 1;
}

static double safe_duration(const KxMediaState* s) {
    return isfinite(s->duration) && s->duration > 0 ? s->duration : 0.0;
}

/* Whether the check box with that id is checked right now (0 when it cannot be read). */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

static void set_control_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_checked(element, checked ? 1 : 0);
    kui_element_release(element);
}

/* Writes a check box only when it differs from the element (every tick draws, and a blind rewrite would fight a click). */
static void sync_checked(const char* id, int want) {
    want = want != 0;
    if (control_checked(id) != want) set_control_checked(id, want);
}

static void render_log(void) {
    static char html[KX_MAX_LINES * KX_LINE_CAP + 1];
    size_t used = 0;
    int i;
    for (i = 0; i < g_line_count; i++) {
        const size_t length = strlen(g_lines[i]);
        memcpy(html + used, g_lines[i], length);
        used += length;
    }
    html[used] = '\0';
    kuex_set_inner_html(g_doc, "log", html);
}

static void render_counts(void) {
    char text[KX_TEXT_CAP];
    snprintf(text, sizeof text, "timeupdate × %d", g_timeupdates);
    kuex_set_text(g_doc, "counts", text);
}

/* Logs one event: #N name . detail. Names and details are ASCII the host builds itself, nothing to escape. */
static void log_event(const char* name, const char* detail) {
    char* line;
    ++g_seq;
    memmove(g_lines[1], g_lines[0], sizeof g_lines[0] * (KX_MAX_LINES - 1));
    if (g_line_count < KX_MAX_LINES) ++g_line_count;
    line = g_lines[0];
    if (detail && *detail) {
        snprintf(line, KX_LINE_CAP, "<div class=\"kx-log-line\"><span class=\"kx-log-time\">#%d</span>%s" KX_DOT "%s</div>",
                 g_seq, name, detail);
    } else {
        snprintf(line, KX_LINE_CAP, "<div class=\"kx-log-line\"><span class=\"kx-log-time\">#%d</span>%s</div>", g_seq, name);
    }
    render_log();
}

/* Pushes the element's real state back to the page: the summary and the three check boxes. */
static void render(void) {
    KxMediaState s;
    char text[KX_TEXT_CAP];
    char current[24];
    char duration[24];
    char error[32];
    if (!read_media(&s)) return;
    format_clock(s.current, current, sizeof current);
    format_clock(safe_duration(&s), duration, sizeof duration);
    error[0] = '\0';
    if (s.error_code != 0) snprintf(error, sizeof error, KX_DOT "error %d", s.error_code);
    snprintf(text, sizeof text, "%s" KX_DOT "%s / %s" KX_DOT "volume %ld%%%s" KX_DOT "readyState %d" KX_DOT "networkState %d%s",
             s.ended ? "Ended" : (s.paused ? "Paused" : "Playing"), current, duration, lround((double)s.volume * 100.0),
             s.muted ? KX_DOT "muted" : "", s.ready_state, s.network_state, error);
    kuex_set_text(g_doc, "summary", text);
    sync_checked("optControls", s.controls);
    sync_checked("optLoop", s.loop);
    sync_checked("optMuted", s.muted);
}

static void on_tick(void* user_data) {
    (void)user_data;
    render();
}

/* Element events: every listener is on the <video>; what it reads is the element's state at the moment of the event. */
static void log_duration(const char* name) {
    KxMediaState s;
    char detail[48];
    if (!read_media(&s)) return;
    snprintf(detail, sizeof detail, "duration %.1f s", safe_duration(&s));
    log_event(name, detail);
}

static void log_current(const char* name) {
    KxMediaState s;
    char detail[48];
    if (!read_media(&s)) return;
    snprintf(detail, sizeof detail, "at %.1f s", s.current);
    log_event(name, detail);
}

static void on_duration_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_duration("durationchange");
}

static void on_loaded_metadata(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_duration("loadedmetadata");
}

static void on_loaded_data(KuiEvent* event, void* user_data) {
    KxMediaState s;
    char detail[48];
    (void)event;
    (void)user_data;
    if (!read_media(&s)) return;
    snprintf(detail, sizeof detail, "readyState %d", s.ready_state);
    log_event("loadeddata", detail);
}

static void on_play_event(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_current("play");
}

static void on_pause_event(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_current("pause");
}

static void on_ended_event(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_current("ended");
}

static void on_volume_change(KuiEvent* event, void* user_data) {
    KxMediaState s;
    char detail[64];
    (void)event;
    (void)user_data;
    if (!read_media(&s)) return;
    snprintf(detail, sizeof detail, "volume %.2f" KX_DOT "muted %s", (double)s.volume, s.muted ? "yes" : "no");
    log_event("volumechange", detail);
}

static void on_error_event(KuiEvent* event, void* user_data) {
    KxMediaState s;
    char detail[48];
    (void)event;
    (void)user_data;
    if (!read_media(&s)) return;
    snprintf(detail, sizeof detail, "code %d", s.error_code);
    log_event("error", detail);
}

static void on_time_update(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_timeupdates;
    render_counts();
}

/* The three check boxes drive the element, then the page is redrawn from the element. */
static void on_controls_change(KuiEvent* event, void* user_data) {
    const int checked = control_checked("optControls");
    KuiElement* media = kuex_by_id(g_doc, "media");
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_set_controls(media, checked);
        kui_element_release(media);
    }
    render();
}

static void on_loop_change(KuiEvent* event, void* user_data) {
    const int checked = control_checked("optLoop");
    KuiElement* media = kuex_by_id(g_doc, "media");
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_set_loop(media, checked);
        kui_element_release(media);
    }
    render();
}

static void on_muted_change(KuiEvent* event, void* user_data) {
    const int checked = control_checked("optMuted");
    KuiElement* media = kuex_by_id(g_doc, "media");
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_set_muted(media, checked);
        kui_element_release(media);
    }
    render();
}

/* A relative src is resolved by the engine from the page's directory. */
static void set_source(const char* src) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    if (media) {
        kui_media_set_src(media, src, 0);
        kui_element_release(media);
    }
    render();
}

static void on_break(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_source("missing.mp4");
}

static void on_restore(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_source("clip.mp4");
}

static void on_reload(KuiEvent* event, void* user_data) {
    KuiElement* media = kuex_by_id(g_doc, "media");
    (void)event;
    (void)user_data;
    if (media) {
        kui_media_load(media);
        kui_element_release(media);
    }
    render();
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_line_count = 0;
    g_seq = 0;
    g_timeupdates = 0;
    render_log();
    render_counts();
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
    if (kui_media_is_available(media, &available) != KUI_OK) {
        kui_element_release(media);
        return 1;
    }
    kui_element_release(media);

    /* Element events: all on the <video>, one callback per event name. */
    if (kuex_on(g_doc, "media", "durationchange", on_duration_change, NULL)) return 1;
    if (kuex_on(g_doc, "media", "loadedmetadata", on_loaded_metadata, NULL)) return 1;
    if (kuex_on(g_doc, "media", "loadeddata", on_loaded_data, NULL)) return 1;
    if (kuex_on(g_doc, "media", "play", on_play_event, NULL)) return 1;
    if (kuex_on(g_doc, "media", "pause", on_pause_event, NULL)) return 1;
    if (kuex_on(g_doc, "media", "ended", on_ended_event, NULL)) return 1;
    if (kuex_on(g_doc, "media", "volumechange", on_volume_change, NULL)) return 1;
    if (kuex_on(g_doc, "media", "error", on_error_event, NULL)) return 1;
    if (kuex_on(g_doc, "media", "timeupdate", on_time_update, NULL)) return 1;

    if (!available) kuex_set_text(g_doc, "summary", KX_MISSING_PLUGIN);
    else render();

    if (kuex_on(g_doc, "optControls", "change", on_controls_change, NULL)) return 1;
    if (kuex_on(g_doc, "optLoop", "change", on_loop_change, NULL)) return 1;
    if (kuex_on(g_doc, "optMuted", "change", on_muted_change, NULL)) return 1;
    if (kuex_on(g_doc, "breakBtn", "click", on_break, NULL)) return 1;
    if (kuex_on(g_doc, "restoreBtn", "click", on_restore, NULL)) return 1;
    if (kuex_on(g_doc, "reloadBtn", "click", on_reload, NULL)) return 1;
    if (kuex_on(g_doc, "clearBtn", "click", on_clear, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    /* The timer stays for the whole run and draws the element's state on every tick. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_media_03_media_controls",
    "KUI — Media Controls",
    800, 600,
    0,
    "native/media/03_media_controls/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
