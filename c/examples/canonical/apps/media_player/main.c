/* apps/media_player (C version). Same page (examples/apps/media_player/page.html, shared by every language) and the same
 * host logic as the C++ master (main.cpp next to that page): a real player - the playlist holds real files, a click on a row
 * plays that track, the next one follows when a track ends, tracks can be added, removed, moved and repeated. The page has
 * one <audio> and one <video>; whichever fits the current track's type is on stage (a pure audio file never goes to the
 * <video>). The host drives them through the element's own interface (src / play / pause / currentTime / volume / muted /
 * loop), and a resident 200 ms timer reads the current element's real state (paused / ended / currentTime / duration /
 * volume / muted / error code) back into the page.
 * Rules (the C / Go / Rust entries are written the same way):
 * - the first two tracks are the samples beside the page, sample_audio.mp3 (26 s) and sample_video.mp4 (8.3 s); their src is
 *   the bare name, resolved by the engine from the page's directory. Files added later carry their absolute path. The first
 *   track is selected at start, not played;
 * - the type comes from the extension (case-insensitive): mp3 / wav / flac / ogg are audio, mp4 / webm / mkv / mov are video;
 *   any other extension is not added (the message says how many were skipped);
 * - Add files opens the system's multi-selection Open dialog (initial folder: the environment variable KUI_EXAMPLE_START_DIR,
 *   left to the system when it is not set); files dropped anywhere on the window are appended as well. When the list was
 *   empty, the first new track is selected (not played);
 * - a click on a row selects it and plays it from the start; Prev / Next move to the previous / next track and play it (with
 *   Repeat: All the ends wrap around, otherwise the button is disabled at the end); when a track ends, Repeat: All plays the
 *   next one (the first after the last), Off plays the next one if there is one and otherwise stays at Ended; Repeat: One uses
 *   the element's loop, and since a loop set in the middle of playback does not reach the player (ended still comes), an
 *   ended under Repeat: One sets the current time back to 0 and plays again;
 * - Play / Pause is one button (after the end one more click plays from the start); Stop pauses and goes back to 0; the
 *   progress bar 0..1000 maps to 0..duration; volume 0..100 (80 at start) and mute are set separately, always on both
 *   elements, and shown from the current element;
 * - Remove deletes the current track; the position moves to the track that followed it (to the new last track when the last
 *   one was removed), selected but not played; Up / Down move the current track up / down by one;
 * - a file that cannot be opened (the element fires error) is marked "Can't play" in the list and in the state; it is not
 *   skipped automatically.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS /* getenv */
#endif

#include "kui_c_example_dom.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define KX_TICK_MS 200
#define KX_PATH_CAP 32768
#define KX_DOT "\xC2\xB7"     /* U+00B7 */
#define KX_DASH "\xE2\x80\x94" /* U+2014 */
#define KX_AUDIO 0
#define KX_VIDEO 1

typedef struct {
    char* name;      /* malloc'd */
    char* src;       /* malloc'd */
    int video;
    double duration; /* unknown (-1) until the metadata is in */
    int error;       /* the element's error code, 0 = no error */
} Track;

typedef enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE } Repeat;

static KuiDocument* g_doc;
static Track* g_tracks;
static size_t g_track_count;
static size_t g_track_capacity;
static int g_current = -1;
static int g_pending_play; /* selected to play: play() once more when the metadata is in */
static Repeat g_repeat = REPEAT_OFF;

/* ---- Small helpers ------------------------------------------------------------------------------------------------- */

/* A growable string for the HTML the host builds. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} Text;

static int text_reserve(Text* text, size_t extra) {
    if (text->length + extra + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 256;
        char* grown;
        while (text->length + extra + 1 > capacity) capacity *= 2;
        grown = (char*)realloc(text->data, capacity);
        if (!grown) return 0;
        text->data = grown;
        text->capacity = capacity;
    }
    return 1;
}

static void text_put(Text* text, const char* part) {
    const size_t length = strlen(part);
    if (!text_reserve(text, length)) return;
    memcpy(text->data + text->length, part, length + 1);
    text->length += length;
}

static void text_add(Text* text, const char* format, ...) {
    va_list args;
    int needed;
    va_start(args, format);
    needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed < 0 || !text_reserve(text, (size_t)needed)) return;
    va_start(args, format);
    vsnprintf(text->data + text->length, (size_t)needed + 1, format, args);
    va_end(args);
    text->length += (size_t)needed;
}

/* Appends text with & < > " escaped. */
static void text_put_escaped(Text* text, const char* part) {
    char one[2] = {0, 0};
    for (; *part; ++part) {
        switch (*part) {
        case '&': text_put(text, "&amp;"); break;
        case '<': text_put(text, "&lt;"); break;
        case '>': text_put(text, "&gt;"); break;
        case '"': text_put(text, "&quot;"); break;
        default:
            one[0] = *part;
            text_put(text, one);
        }
    }
}

static const char* text_str(const Text* text) { return text->data ? text->data : ""; }

static char* dup_text(const char* text) {
    const size_t length = strlen(text);
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length + 1);
    return copy;
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled)
        kui_element_set_attribute(element, "disabled", 0, "", 0);
    else
        kui_element_remove_attribute(element, "disabled", 0);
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

/* The last part of a path ('/' and '\\' both count as separators). */
static const char* base_name(const char* path) {
    const char* cut = path;
    const char* p;
    for (p = path; *p; ++p)
        if (*p == '/' || *p == '\\') cut = p + 1;
    return cut;
}

/* The extension (lowercased, A..Z only): 0 = not supported, 1 = audio, 2 = video. */
static int kind_of(const char* name) {
    static const char* const audio[] = {"mp3", "wav", "flac", "ogg"};
    static const char* const video[] = {"mp4", "webm", "mkv", "mov"};
    const char* dot = strrchr(name, '.');
    char ext[8];
    size_t i;
    if (!dot || strlen(dot + 1) >= sizeof ext) return 0;
    for (i = 0; dot[1 + i]; ++i) {
        const char c = dot[1 + i];
        ext[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    ext[i] = '\0';
    for (i = 0; i < 4; ++i)
        if (strcmp(ext, audio[i]) == 0) return 1;
    for (i = 0; i < 4; ++i)
        if (strcmp(ext, video[i]) == 0) return 2;
    return 0;
}

/* "<n> <one>" for 1, otherwise "<n> <many>". */
static void plural(size_t n, const char* one, const char* many, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%lu %s", (unsigned long)n, n == 1 ? one : many);
}

/* An environment variable as UTF-8 text in out (empty when it is not set). */
static void env_text(const char* name, char* out, size_t capacity) {
#ifdef _WIN32
    wchar_t wide_name[64];
    static wchar_t wide[KX_PATH_CAP];
    DWORD length;
    out[0] = '\0';
    if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, (int)(sizeof wide_name / sizeof wide_name[0]))) return;
    length = GetEnvironmentVariableW(wide_name, wide, KX_PATH_CAP);
    if (length == 0 || length >= KX_PATH_CAP) return;
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)capacity, NULL, NULL)) out[0] = '\0';
#else
    const char* value = getenv(name);
    out[0] = '\0';
    if (!value || strlen(value) >= capacity) return;
    snprintf(out, capacity, "%s", value);
#endif
}

/* ---- The two media elements ---------------------------------------------------------------------------------------- */

/* The element on stage: the <video> when the current track is a video, otherwise (also with no track) the <audio>. */
static int active_which(void) {
    return g_current >= 0 && g_tracks[g_current].video ? KX_VIDEO : KX_AUDIO;
}

/* Retained <audio> / <video> or NULL; release with kui_element_release. */
static KuiElement* media_element(int which) {
    return kuex_by_id(g_doc, which == KX_VIDEO ? "video" : "audio");
}

static void media_play(int which) {
    KuiElement* media = media_element(which);
    if (!media) return;
    kui_media_play(media);
    kui_element_release(media);
}

static void media_pause(int which) {
    KuiElement* media = media_element(which);
    if (!media) return;
    kui_media_pause(media);
    kui_element_release(media);
}

static void media_set_current_time(int which, double seconds) {
    KuiElement* media = media_element(which);
    if (!media) return;
    kui_media_set_current_time(media, seconds);
    kui_element_release(media);
}

static double safe_duration(int which) {
    KuiElement* media = media_element(which);
    double d = 0;
    if (!media) return 0.0;
    if (kui_media_get_duration(media, &d) != KUI_OK) d = 0;
    kui_element_release(media);
    return isfinite(d) && d > 0 ? d : 0.0;
}

/* What the current element says right now (read in one go). */
typedef struct {
    double current;
    double duration;
    float volume;
    int paused;
    int ended;
    int muted;
    int error_code;
} MediaState;

static void read_media(int which, MediaState* out) {
    KuiElement* media = media_element(which);
    memset(out, 0, sizeof *out);
    out->paused = 1;
    if (!media) return;
    kui_media_get_current_time(media, &out->current);
    kui_media_get_duration(media, &out->duration);
    kui_media_get_volume(media, &out->volume);
    kui_media_get_paused(media, &out->paused);
    kui_media_get_muted(media, &out->muted);
    kui_media_get_playback_flags(media, NULL, NULL, &out->ended);
    kui_media_get_error_code(media, &out->error_code);
    kui_element_release(media);
}

/* ---- Rendering ----------------------------------------------------------------------------------------------------- */

static void render_playlist(void) {
    Text html = {NULL, 0, 0};
    char text[64];
    const int n = (int)g_track_count;
    const int wrap = g_repeat == REPEAT_ALL;
    size_t i;
    for (i = 0; i < g_track_count; ++i) {
        const Track* track = &g_tracks[i];
        char duration[32];
        if (track->error)
            snprintf(duration, sizeof duration, "Can't play");
        else if (track->duration < 0)
            snprintf(duration, sizeof duration, "--:--");
        else
            format_clock(track->duration, duration, sizeof duration);
        text_add(&html, "<div class=\"track%s%s\" data-index=\"%lu\" role=\"listitem\"><span class=\"t-no\">%lu</span>"
                        "<span class=\"t-name\">",
                 (int)i == g_current ? " current" : "", track->error ? " broken" : "", (unsigned long)i,
                 (unsigned long)(i + 1));
        text_put_escaped(&html, track->name);
        text_add(&html, "</span><span class=\"t-kind\">%s</span><span class=\"t-dur\">%s</span></div>",
                 track->video ? "Video" : "Audio", duration);
    }
    if (g_track_count == 0) text_put(&html, "<div class=\"empty-list\">No tracks. Add files or drop them here.</div>");
    kuex_set_inner_html(g_doc, "tracks", text_str(&html));
    free(html.data);
    plural(g_track_count, "track", "tracks", text, sizeof text);
    kuex_set_text(g_doc, "count", text);

    set_disabled("prevBtn", n == 0 || (!wrap && g_current <= 0));
    set_disabled("nextBtn", n == 0 || (!wrap && g_current >= n - 1));
    set_disabled("playBtn", g_current < 0);
    set_disabled("stopBtn", g_current < 0);
    set_disabled("removeBtn", g_current < 0);
    set_disabled("upBtn", g_current <= 0);
    set_disabled("downBtn", g_current < 0 || g_current >= n - 1);

    if (g_current < 0) {
        set_attr("screen", "class", "screen empty");
        kuex_set_text(g_doc, "screenText", "Add files to start");
        kuex_set_text(g_doc, "nowName", "No track");
        kuex_set_text(g_doc, "nowKind", KX_DASH);
    } else {
        const Track* track = &g_tracks[g_current];
        set_attr("screen", "class", track->video ? "screen video" : "screen audio");
        kuex_set_text(g_doc, "screenText", track->name);
        kuex_set_text(g_doc, "nowName", track->name);
        kuex_set_text(g_doc, "nowKind", track->video ? "Video" : "Audio");
    }
}

/* The transport readings: all read from the current element (not from state the host keeps itself). */
static void render_transport(void) {
    MediaState s;
    const char* state = "No track";
    char position_text[32];
    char duration_text[32];
    char text[96];
    double duration = 0.0;
    double position = 0.0;
    long seek = 0;
    read_media(active_which(), &s);
    if (g_current >= 0) {
        if (g_tracks[g_current].error)
            state = "Can't play";
        else if (s.ended)
            state = "Ended";
        else
            state = s.paused ? "Paused" : "Playing";
    }
    kuex_set_text(g_doc, "state", state);
    set_attr("state", "class",
             strcmp(state, "Playing") == 0      ? "kx-tag kx-tag-success"
             : strcmp(state, "Can't play") == 0 ? "kx-tag kx-tag-danger"
                                                : "kx-tag");
    kuex_set_text(g_doc, "playBtn", strcmp(state, "Playing") == 0 ? "Pause" : "Play");
    if (g_current >= 0) {
        duration = isfinite(s.duration) && s.duration > 0 ? s.duration : 0.0;
        position = s.current;
    }
    format_clock(position, position_text, sizeof position_text);
    format_clock(duration, duration_text, sizeof duration_text);
    snprintf(text, sizeof text, "%s / %s", position_text, duration_text);
    kuex_set_text(g_doc, "time", text);
    if (duration > 0) seek = lround(fmin(position / duration, 1.0) * 1000.0);
    snprintf(text, sizeof text, "%ld", seek);
    kuex_set_value(g_doc, "seek", text);
    snprintf(text, sizeof text, "%ld%%", lround((double)s.volume * 100.0));
    kuex_set_text(g_doc, "volumeText", text);
    kuex_set_text(g_doc, "muteBtn", s.muted ? "Unmute" : "Mute");
    kuex_set_text(g_doc, "repeatBtn",
                  g_repeat == REPEAT_OFF ? "Repeat: Off" : g_repeat == REPEAT_ALL ? "Repeat: All" : "Repeat: One");
}

static void render(void) {
    render_playlist();
    render_transport();
}

/* ---- Playlist operations ------------------------------------------------------------------------------------------- */

/* Selects track `index`: the other element pauses, the current element gets the new src (the same track selected again
 * loads from the start too); with play set it plays. */
static void select_track(int index, int play) {
    media_pause(KX_AUDIO);
    media_pause(KX_VIDEO);
    g_current = index;
    g_pending_play = 0;
    if (index >= 0) {
        KuiElement* media;
        g_tracks[index].error = 0;
        media = media_element(active_which());
        if (media) {
            kui_media_set_src(media, g_tracks[index].src, 0);
            kui_media_set_current_time(media, 0.0); /* same src again: setSrc does not reload, so rewind */
            if (play) {
                g_pending_play = 1;
                kui_media_play(media);
            }
            kui_element_release(media);
        }
    }
    render();
}

static void step(int delta) {
    const int n = (int)g_track_count;
    int next;
    if (n == 0) return;
    next = g_current + delta;
    if (g_repeat == REPEAT_ALL)
        next = (next % n + n) % n;
    else if (next < 0 || next >= n)
        return;
    select_track(next, 1);
}

static int push_track(const char* name, const char* src, int video) {
    Track* track;
    if (g_track_count == g_track_capacity) {
        const size_t capacity = g_track_capacity ? g_track_capacity * 2 : 8;
        Track* grown = (Track*)realloc(g_tracks, capacity * sizeof *grown);
        if (!grown) return 0;
        g_tracks = grown;
        g_track_capacity = capacity;
    }
    track = &g_tracks[g_track_count];
    track->name = dup_text(name);
    track->src = dup_text(src);
    if (!track->name || !track->src) {
        free(track->name);
        free(track->src);
        return 0;
    }
    track->video = video;
    track->duration = -1;
    track->error = 0;
    ++g_track_count;
    return 1;
}

static void free_tracks(void) {
    size_t i;
    for (i = 0; i < g_track_count; ++i) {
        free(g_tracks[i].name);
        free(g_tracks[i].src);
    }
    free(g_tracks);
    g_tracks = NULL;
    g_track_count = 0;
    g_track_capacity = 0;
}

/* Appends files: only audio / video extensions are taken; when the list was empty the first new track is selected. */
static void add_files(char* const* paths, size_t count) {
    const int was_empty = g_track_count == 0;
    size_t added = 0;
    size_t i;
    char message[96];
    if (count == 0) return;
    for (i = 0; i < count; ++i) {
        const char* name = base_name(paths[i]);
        const int kind = kind_of(name);
        if (kind == 0) continue;
        if (push_track(name, paths[i], kind == 2)) ++added;
    }
    if (added) {
        char files[48];
        plural(added, "file", "files", files, sizeof files);
        snprintf(message, sizeof message, "Added %s", files);
        if (added < count) {
            const size_t used = strlen(message);
            snprintf(message + used, sizeof message - used, " " KX_DOT " skipped %lu", (unsigned long)(count - added));
        }
    } else {
        snprintf(message, sizeof message, "No audio or video files");
    }
    kuex_set_text(g_doc, "message", message);
    if (was_empty && added)
        select_track(0, 0);
    else
        render();
}

static void free_paths(char** paths, size_t count) {
    size_t i;
    if (!paths) return;
    for (i = 0; i < count; ++i) free(paths[i]);
    free(paths);
}

/* ---- Element events: only the element on stage counts ------------------------------------------------------------- */

static int is_active(void* user_data) {
    return (int)(intptr_t)user_data == active_which() && g_current >= 0;
}

static void on_loaded_metadata(KuiEvent* event, void* user_data) {
    const int which = (int)(intptr_t)user_data;
    (void)event;
    if (!is_active(user_data)) return;
    g_tracks[g_current].duration = safe_duration(which);
    if (g_pending_play) media_play(which);
    g_pending_play = 0;
    render();
}

static void on_media_error(KuiEvent* event, void* user_data) {
    KuiElement* media;
    int code = 0;
    (void)event;
    if (!is_active(user_data)) return;
    media = media_element((int)(intptr_t)user_data);
    if (media) {
        if (kui_media_get_error_code(media, &code) != KUI_OK) code = 0;
        kui_element_release(media);
    }
    g_tracks[g_current].error = code;
    g_pending_play = 0;
    render();
}

static void on_media_ended(KuiEvent* event, void* user_data) {
    const int n = (int)g_track_count;
    (void)event;
    if (!is_active(user_data)) return;
    if (g_repeat == REPEAT_ONE) {
        /* loop set in the middle of playback is not passed on to the player, so ended still comes: start over by hand */
        const int which = (int)(intptr_t)user_data;
        media_set_current_time(which, 0);
        media_play(which);
    } else if (g_repeat == REPEAT_ALL)
        select_track((g_current + 1) % n, 1);
    else if (g_current + 1 < n)
        select_track(g_current + 1, 1);
    else
        render_transport();
}

static void on_media_play_pause(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render_transport();
}

static int listen(int which) {
    static const char* const ids[2] = {"audio", "video"};
    void* tag = (void*)(intptr_t)which;
    if (kuex_on(g_doc, ids[which], "loadedmetadata", on_loaded_metadata, tag)) return 1;
    if (kuex_on(g_doc, ids[which], "error", on_media_error, tag)) return 1;
    if (kuex_on(g_doc, ids[which], "ended", on_media_ended, tag)) return 1;
    if (kuex_on(g_doc, ids[which], "play", on_media_play_pause, tag)) return 1;
    return kuex_on(g_doc, ids[which], "pause", on_media_play_pause, tag);
}

/* ---- Controls ------------------------------------------------------------------------------------------------------ */

/* A click in the list: the target is always the row itself (the page turns pointer events off for the row's children). */
static void on_tracks_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    char index[24];
    size_t length = 0;
    int i;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    index[0] = '\0';
    if (kui_element_get_attribute(target, "data-index", 0, index, sizeof index, &length) != KUI_OK) index[0] = '\0';
    index[sizeof index - 1] = '\0';
    kui_element_release(target);
    if (!index[0]) return;
    i = atoi(index);
    if (i < 0 || (size_t)i >= g_track_count) return;
    select_track(i, 1);
}

static void on_play(KuiEvent* event, void* user_data) {
    MediaState s;
    const int which = active_which();
    (void)event;
    (void)user_data;
    if (g_current < 0) return;
    read_media(which, &s);
    if (s.ended) {
        media_set_current_time(which, 0);
        media_play(which);
    } else if (s.paused) {
        media_play(which);
    } else {
        media_pause(which);
    }
    render_transport();
}

static void on_stop(KuiEvent* event, void* user_data) {
    const int which = active_which();
    (void)event;
    (void)user_data;
    if (g_current < 0) return;
    media_pause(which);
    media_set_current_time(which, 0);
    render_transport();
}

static void on_prev(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    step(-1);
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    step(1);
}

static void on_seek_input(KuiEvent* event, void* user_data) {
    const int which = active_which();
    const double duration = safe_duration(which);
    char value[32];
    (void)event;
    (void)user_data;
    if (g_current < 0 || duration <= 0) return;
    kuex_get_value(g_doc, "seek", value, sizeof value);
    media_set_current_time(which, atof(value) / 1000.0 * duration);
    render_transport();
}

static void on_volume_input(KuiEvent* event, void* user_data) {
    char value[32];
    float volume;
    int which;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "volume", value, sizeof value);
    volume = (float)(atof(value) / 100.0);
    for (which = KX_AUDIO; which <= KX_VIDEO; ++which) {
        KuiElement* media = media_element(which);
        if (!media) continue;
        kui_media_set_volume(media, volume);
        kui_element_release(media);
    }
    render_transport();
}

static void on_mute(KuiEvent* event, void* user_data) {
    MediaState s;
    int which;
    (void)event;
    (void)user_data;
    read_media(active_which(), &s);
    for (which = KX_AUDIO; which <= KX_VIDEO; ++which) {
        KuiElement* media = media_element(which);
        if (!media) continue;
        kui_media_set_muted(media, !s.muted);
        kui_element_release(media);
    }
    render_transport();
}

static void on_repeat(KuiEvent* event, void* user_data) {
    int which;
    (void)event;
    (void)user_data;
    g_repeat = g_repeat == REPEAT_OFF ? REPEAT_ALL : g_repeat == REPEAT_ALL ? REPEAT_ONE : REPEAT_OFF;
    for (which = KX_AUDIO; which <= KX_VIDEO; ++which) {
        KuiElement* media = media_element(which);
        if (!media) continue;
        kui_media_set_loop(media, g_repeat == REPEAT_ONE);
        kui_element_release(media);
    }
    render();
}

/* The index-th path of the last multi-selection dialog as a malloc'd string (length first, then the text); NULL on failure. */
static char* open_files_path_dup(size_t index) {
    size_t length = 0;
    char* text;
    KuiStatus status = kui_platform_open_files_dialog_get_path(index, NULL, 0, &length);
    if (status != KUI_OK && status != KUI_ERR_BUFFER_TOO_SMALL) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_platform_open_files_dialog_get_path(index, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

static void on_add(KuiEvent* event, void* user_data) {
    static const char* const filters[] = {"*.mp3;*.wav;*.flac;*.ogg;*.mp4;*.webm;*.mkv;*.mov"};
    static char start_dir[KX_PATH_CAP];
    KuiCFileDialogOptions options;
    size_t count = 0;
    char** paths;
    size_t i;
    (void)event;
    (void)user_data;
    env_text("KUI_EXAMPLE_START_DIR", start_dir, sizeof start_dir);
    memset(&options, 0, sizeof options);
    options.title = "Add audio or video files";
    options.default_path = start_dir;
    options.filters = filters;
    options.filter_count = 1;
    options.allow_multiple = 1;
    if (kui_platform_open_files_dialog(&options, &count) != KUI_OK || count == 0) return; /* cancelled */
    paths = (char**)calloc(count, sizeof *paths);
    if (!paths) return;
    for (i = 0; i < count; ++i) {
        paths[i] = open_files_path_dup(i);
        if (!paths[i]) break;
    }
    if (i == count) add_files(paths, count);
    free_paths(paths, count);
}

static void on_remove(KuiEvent* event, void* user_data) {
    int n;
    (void)event;
    (void)user_data;
    if (g_current < 0) return;
    free(g_tracks[g_current].name);
    free(g_tracks[g_current].src);
    memmove(&g_tracks[g_current], &g_tracks[g_current + 1], (g_track_count - (size_t)g_current - 1) * sizeof *g_tracks);
    --g_track_count;
    n = (int)g_track_count;
    select_track(n == 0 ? -1 : (g_current < n ? g_current : n - 1), 0);
}

static void swap_tracks(int a, int b) {
    const Track t = g_tracks[a];
    g_tracks[a] = g_tracks[b];
    g_tracks[b] = t;
}

static void on_up(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_current <= 0) return;
    swap_tracks(g_current, g_current - 1);
    --g_current;
    render();
}

static void on_down(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_current < 0 || g_current + 1 >= (int)g_track_count) return;
    swap_tracks(g_current, g_current + 1);
    ++g_current;
    render();
}

/* ---- Dropping files anywhere on the window ------------------------------------------------------------------------- */

/* The external file paths of a drop (malloc'd, free with free_paths). 0 when the event carries no files or a path cannot be
 * read. */
static int read_drop_files(KuiEvent* event, char*** out_files, size_t* out_count) {
    size_t count = 0;
    size_t i;
    char** files;
    *out_files = NULL;
    *out_count = 0;
    if (kui_event_drag_get_file_count(event, &count) != KUI_OK || count == 0) return 0;
    files = (char**)calloc(count, sizeof(char*));
    if (!files) return 0;
    for (i = 0; i < count; ++i) {
        size_t length = 0;
        KuiStatus status = kui_event_drag_get_file(event, i, NULL, 0, &length); /* ask for the length first */
        if (status != KUI_OK && status != KUI_ERR_BUFFER_TOO_SMALL) break;
        files[i] = (char*)malloc(length + 1);
        if (!files[i]) break;
        files[i][0] = '\0';
        if (kui_event_drag_get_file(event, i, files[i], length + 1, &length) != KUI_OK) break;
    }
    if (i < count) {
        free_paths(files, count);
        return 0;
    }
    *out_files = files;
    *out_count = count;
    return 1;
}

/* dragenter / dragover must call preventDefault to allow the drop. */
static void on_drag_over(KuiEvent* event, void* user_data) {
    (void)user_data;
    kui_event_prevent_default(event);
    set_attr("playlist", "class", "kx-card playlist over");
}

static void on_drag_leave(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_attr("playlist", "class", "kx-card playlist");
}

/* After a successful drop there is no dragleave, so the highlight goes here; only a drop that carried files is taken. */
static void on_drop(KuiEvent* event, void* user_data) {
    char** files = NULL;
    size_t count = 0;
    (void)user_data;
    set_attr("playlist", "class", "kx-card playlist");
    if (!read_drop_files(event, &files, &count)) return;
    kui_event_prevent_default(event);
    add_files(files, count);
    free_paths(files, count);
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

static void on_tick(void* user_data) {
    (void)user_data;
    render_transport();
}

static int ready(const KuiCExampleHost* host) {
    KuiElement* root = NULL;
    int failed = 0;
    int which;
    g_doc = host->document;

    for (which = KX_AUDIO; which <= KX_VIDEO; ++which) {
        KuiElement* media = media_element(which);
        if (!media) return 1;
        kui_element_release(media);
    }
    if (listen(KX_AUDIO) || listen(KX_VIDEO)) return 1;
    for (which = KX_AUDIO; which <= KX_VIDEO; ++which) {
        KuiElement* media = media_element(which);
        kui_media_set_volume(media, 0.8f);
        kui_element_release(media);
    }

    /* The two samples beside the page: a bare name, resolved by the engine from the page's directory. */
    if (!push_track("sample_audio.mp3", "sample_audio.mp3", 0)) return 1;
    if (!push_track("sample_video.mp4", "sample_video.mp4", 1)) return 1;
    select_track(0, 0);

    if (kuex_on(g_doc, "tracks", "click", on_tracks_click, NULL)) return 1;
    if (kuex_on(g_doc, "playBtn", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "stopBtn", "click", on_stop, NULL)) return 1;
    if (kuex_on(g_doc, "prevBtn", "click", on_prev, NULL)) return 1;
    if (kuex_on(g_doc, "nextBtn", "click", on_next, NULL)) return 1;
    if (kuex_on(g_doc, "seek", "input", on_seek_input, NULL)) return 1;
    if (kuex_on(g_doc, "volume", "input", on_volume_input, NULL)) return 1;
    if (kuex_on(g_doc, "muteBtn", "click", on_mute, NULL)) return 1;
    if (kuex_on(g_doc, "repeatBtn", "click", on_repeat, NULL)) return 1;
    if (kuex_on(g_doc, "addBtn", "click", on_add, NULL)) return 1;
    if (kuex_on(g_doc, "removeBtn", "click", on_remove, NULL)) return 1;
    if (kuex_on(g_doc, "upBtn", "click", on_up, NULL)) return 1;
    if (kuex_on(g_doc, "downBtn", "click", on_down, NULL)) return 1;

    /* Files dropped anywhere on the window: the listeners sit on the root element. */
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 1;
    failed |= kui_element_add_event_listener(root, "dragenter", 0, on_drag_over, NULL, NULL) != KUI_OK;
    failed |= kui_element_add_event_listener(root, "dragover", 0, on_drag_over, NULL, NULL) != KUI_OK;
    failed |= kui_element_add_event_listener(root, "dragleave", 0, on_drag_leave, NULL, NULL) != KUI_OK;
    failed |= kui_element_add_event_listener(root, "drop", 0, on_drop, NULL, NULL) != KUI_OK;
    kui_element_release(root);
    if (failed) return 1;

    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    /* The timer stays for the whole run and reads the current element's state on every tick. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "kui_media_player",
    "KUI — Media Player",
    800, 600,
    0,
    "apps/media_player/page.html",
    ready
};

int main(int argc, char** argv) {
    const int code = kui_c_example_run(&k_example, argc, argv);
    free_tracks();
    return code;
}
