/* native/showcase/07_music_player (C version). Same page (examples/native/showcase/07_music_player/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): a simulated music player, no real
 * sound. The host owns the playlist (5 tracks, each with a fixed length), the current track, the number of milliseconds
 * played and the play / volume / mute / repeat state. A resident 250 ms timer advances the progress while playing; the
 * progress bar is a 0..track length (seconds) slider whose jumps (click / arrow keys / Home / End) are set silently, so they
 * do not fire their own input again. When a track ends: not the last one - the next one starts and keeps playing; the last
 * one - with repeat on it goes back to the first and keeps playing, otherwise it stops at 0:00. Previous: with 3 seconds or
 * more played (or already on the first track) it goes back to the start of the track, otherwise to the previous track; Next:
 * past the end it wraps to the first; a click on a track in the list plays it from the start. Mute and the volume slider do
 * not overwrite each other: dragging the volume cancels mute, and while muted the volume text says Muted.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_TRACK_COUNT 5
#define KX_TICK_MS 250
#define KX_TEXT_CAP 128
#define KX_LABEL_CAP 32
#define KX_ATTR_CAP 32
#define KX_HTML_CAP 4096
#define KX_NOTE "\xE2\x99\xAA"        /* U+266A, the number slot of the current track */
#define KX_PAUSE_GLYPH "\xE2\x8F\xB8" /* U+23F8 */
#define KX_PLAY_GLYPH "\xE2\x96\xB6"  /* U+25B6 */

typedef struct {
    const char* title;
    const char* artist;
    int seconds;
} KxTrack;

static const KxTrack k_tracks[KX_TRACK_COUNT] = {
    {"Midnight Dreams", "Synthwave Collective", 225},
    {"Neon Lights", "Synthwave Collective", 252},
    {"Digital Sunrise", "Pixel Harbor", 208},
    {"Retrowave", "Synthwave Collective", 301},
    {"Afterglow", "Pixel Harbor", 178},
};

static KuiDocument* g_doc;
static int g_index;
static int g_elapsed_ms;
static int g_playing;
static int g_volume = 70;
static int g_muted;
static int g_repeat;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Seconds as m:ss. */
static void format_clock(int seconds, char* buf, size_t capacity) {
    const int s = seconds % 60;
    snprintf(buf, capacity, "%d:%s%d", seconds / 60, s < 10 ? "0" : "", s);
}

static int duration_ms(void) {
    return k_tracks[g_index].seconds * 1000;
}

/* The playlist: the current track carries active and aria-current, and its number slot becomes a note. Only redrawn when the
 * track changes (not on every timer tick, so hover and focus are not lost). */
static void render_playlist(void) {
    char html[KX_HTML_CAP];
    char clock[KX_LABEL_CAP];
    char num[KX_LABEL_CAP];
    size_t used = 0;
    int i;
    html[0] = '\0';
    for (i = 0; i < KX_TRACK_COUNT; ++i) {
        const int active = i == g_index;
        int written;
        if (used >= sizeof html) break;
        if (active) snprintf(num, sizeof num, "%s", KX_NOTE);
        else snprintf(num, sizeof num, "%d", i + 1);
        format_clock(k_tracks[i].seconds, clock, sizeof clock);
        written = snprintf(html + used, sizeof html - used,
                           "<button class=\"track%s\" type=\"button\" role=\"listitem\" data-i=\"%d\" aria-current=\"%s\">"
                           "<span class=\"num\">%s</span><span class=\"tname\">%s</span><span class=\"tartist\">%s</span>"
                           "<span class=\"tdur\">%s</span></button>",
                           active ? " active" : "", i, active ? "true" : "false", num, k_tracks[i].title,
                           k_tracks[i].artist, clock);
        if (written < 0) break;
        if ((size_t)written >= sizeof html - used) used = sizeof html;
        else used += (size_t)written;
    }
    kuex_set_inner_html(g_doc, "playlist", html);
}

/* Writes the max attribute of #seek only when it differs from the wanted text (every tick draws, so no blind rewrite). */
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

/* Pushes the whole state back to the page (the timer draws here on every tick as well). */
static void render(void) {
    const KxTrack* track = &k_tracks[g_index];
    char text[KX_TEXT_CAP];
    char number[KX_LABEL_CAP];

    kuex_set_text(g_doc, "title", track->title);
    kuex_set_text(g_doc, "artist", track->artist);
    snprintf(text, sizeof text, "Track %d of %d", g_index + 1, KX_TRACK_COUNT);
    kuex_set_text(g_doc, "trackNo", text);
    snprintf(text, sizeof text, "art art%d", g_index);
    kuex_set_class(g_doc, "art", text);

    snprintf(number, sizeof number, "%d", track->seconds);
    sync_seek_max(number);
    snprintf(number, sizeof number, "%d", g_elapsed_ms / 1000);
    kuex_set_value(g_doc, "seek", number);
    format_clock(g_elapsed_ms / 1000, text, sizeof text);
    kuex_set_text(g_doc, "curTime", text);
    format_clock(track->seconds, text, sizeof text);
    kuex_set_text(g_doc, "durTime", text);

    kuex_set_text(g_doc, "playBtn", g_playing ? KX_PAUSE_GLYPH : KX_PLAY_GLYPH);
    set_attr("playBtn", "aria-label", g_playing ? "Pause" : "Play");
    set_attr("repeatBtn", "aria-pressed", g_repeat ? "true" : "false");
    kuex_set_class(g_doc, "repeatBtn", g_repeat ? "kx-btn kx-btn-sm on" : "kx-btn kx-btn-sm");
    kuex_set_text(g_doc, "muteBtn", g_muted ? "Unmute" : "Mute");
    set_attr("muteBtn", "aria-pressed", g_muted ? "true" : "false");
    kuex_set_class(g_doc, "muteBtn", g_muted ? "kx-btn kx-btn-sm on" : "kx-btn kx-btn-sm");
    snprintf(number, sizeof number, "%d", g_volume);
    kuex_set_value(g_doc, "volume", number);
    if (g_muted) snprintf(text, sizeof text, "Muted");
    else snprintf(text, sizeof text, "%d%%", g_volume);
    kuex_set_text(g_doc, "volumeVal", text);
}

/* A track is over (the timer ran past its end, or the slider was dragged to the end while playing). */
static void track_ended(void) {
    if (g_index + 1 < KX_TRACK_COUNT) {
        ++g_index;
        g_elapsed_ms = 0;
        render_playlist();
    } else if (g_repeat) {
        g_index = 0;
        g_elapsed_ms = 0;
        render_playlist();
    } else {
        g_playing = 0;
        g_elapsed_ms = 0;
    }
    render();
}

static void on_tick(void* user_data) {
    (void)user_data;
    if (!g_playing) return;
    g_elapsed_ms += KX_TICK_MS;
    if (g_elapsed_ms >= duration_ms()) track_ended();
    else render();
}

/* Event delegation: copies the attribute `name` of the target's nearest ancestor (or itself) that matches `selector`.
 * Returns 0 when there is none or it has no such attribute. The handles are released before the caller draws again. */
static int closest_attr(KuiEvent* event, const char* selector, const char* name, char* value, size_t capacity) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    size_t length = 0;
    int has = 0;
    int found = 0;
    if (capacity == 0 || kui_event_get_target(event, &target) != KUI_OK || !target) return 0;
    if (kui_element_closest(target, selector, 0, &hit) == KUI_OK && hit) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit, name, 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit, name, 0, value, capacity, &length) == KUI_OK) {
            value[capacity - 1] = '\0';
            found = 1;
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return found;
}

static void on_play(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_playing = !g_playing;
    render();
}

static void on_prev(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_elapsed_ms >= 3000 || g_index == 0) {
        g_elapsed_ms = 0;
    } else {
        --g_index;
        g_elapsed_ms = 0;
        render_playlist();
    }
    render();
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_index = (g_index + 1) % KX_TRACK_COUNT;
    g_elapsed_ms = 0;
    render_playlist();
    render();
}

/* A click on the playlist (event delegation): the nearest button.track carries the track number in data-i. */
static void on_playlist_click(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)user_data;
    if (!closest_attr(event, "button.track", "data-i", value, sizeof value)) return;
    g_index = atoi(value);
    g_elapsed_ms = 0;
    g_playing = 1;
    render_playlist();
    render();
}

static void on_seek_input(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "seek", value, sizeof value);
    g_elapsed_ms = atoi(value) * 1000;
    if (g_playing && g_elapsed_ms >= duration_ms()) track_ended();
    else render();
}

static void on_volume_input(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "volume", value, sizeof value);
    g_volume = atoi(value);
    g_muted = 0;
    render();
}

static void on_mute(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_muted = !g_muted;
    render();
}

static void on_repeat(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_repeat = !g_repeat;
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
    g_doc = host->document;
    render_playlist();
    render();

    if (kuex_on(g_doc, "playBtn", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "prevBtn", "click", on_prev, NULL)) return 1;
    if (kuex_on(g_doc, "nextBtn", "click", on_next, NULL)) return 1;
    if (kuex_on(g_doc, "playlist", "click", on_playlist_click, NULL)) return 1;
    if (kuex_on(g_doc, "seek", "input", on_seek_input, NULL)) return 1;
    if (kuex_on(g_doc, "volume", "input", on_volume_input, NULL)) return 1;
    if (kuex_on(g_doc, "muteBtn", "click", on_mute, NULL)) return 1;
    if (kuex_on(g_doc, "repeatBtn", "click", on_repeat, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    /* The timer stays for the whole run: while nothing plays, a tick does nothing. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_showcase_07_music_player",
    "KUI — Music Player",
    800, 600,
    0,
    "native/showcase/07_music_player/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
