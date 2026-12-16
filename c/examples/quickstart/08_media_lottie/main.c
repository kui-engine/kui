/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/08_media_lottie/main.c; edit that file, not this copy. */
/* KUI Quick Start - Media & Lottie (C version of examples/quickstart/08_media_lottie/main.cpp).
 *
 * Open a window with the page that ships beside the program (assets/quickstart/08_media_lottie/page.html), open the
 * controls of the page's <audio> element, set its volume and read its state back, give the <lottie-player> the
 * animation beside the page (pulse.json) and play it, write what was read into the page, then run the event loop
 * until the window is closed. Give a number of seconds on the command line (for example 1) to quit on its own after
 * that long, so it can run unattended.
 *   No sound card needed: only state is read, nothing is played (whether media can be decoded depends on a kui_media_*
 *   backend beside the program; the "Media backend" row says so).
 *   "Pause" / "Play": pauses and resumes the animation.
 *   Theme button:     only flips data-theme on the root element; every colour comes from the shared style.
 * The render backend decodes Lottie: a window's document has one, so this example opens a window.
 * Standard output: "window opened: 800x600", "audio volume: 0.50", "audio readyState: 0",
 * "media backend available: yes|no", "lottie loaded: yes, 200 x 200, playing: yes", "auto quit after N s" (with a
 * number of seconds), and "event loop returned <code>" before exiting. Exit code 1 when the volume does not read back
 * as 0.50 or the animation does not load and play, 2 when the page is missing. Behaviour and output are the same in
 * the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; the source is pure ASCII so it compiles under any code page. */
#include <kui_c.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The page ships beside the program: <exe dir>/assets/quickstart/08_media_lottie/page.html (pulse.json beside it). */
static const char* kPage = "assets/quickstart/08_media_lottie/page.html";

static KuiDocument* g_doc;
static KuiElement* g_lottie;

static void set_text(const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
}

static const char* yes_no(int value) { return value ? "yes" : "no"; }

static int lottie_playing(void) {
    KuiCLottieState state;
    memset(&state, 0, sizeof state);
    return kui_lottie_get_state(g_lottie, &state) == KUI_OK && state.playing;
}

/* Listeners and timers are plain functions; the KuiEvent* is only valid during the call. */
static void on_pause(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (lottie_playing()) kui_lottie_pause(g_lottie);
    else kui_lottie_play(g_lottie);
    set_text("playing", yes_no(lottie_playing()));
    set_text("pauseBtn", lottie_playing() ? "Pause" : "Play");
}

/* Light / dark themes differ only in data-theme on the root element. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char theme[16] = "";
    size_t len = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK) return;
    if (kui_element_get_attribute(root, "data-theme", 0, theme, sizeof theme, &len) != KUI_OK) theme[0] = '\0';
    dark = strcmp(theme, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    set_text("themeBtn", dark ? "Dark theme" : "Light theme");
}

static void on_quit(void* user_data) {
    (void)user_data;
    kui_platform_quit(0);
}

/* <audio>: open the controls, set the volume to a half and read it back (0-1, printed with two decimals); with no src
 * the readyState is 0 (HAVE_NOTHING). <lottie-player>: a relative source resolves against the page's directory
 * (pulse.json sits beside page.html) and loads right away; then start playing. Returns 1 when everything read back
 * as expected. */
static int drive_media(void) {
    KuiElement* audio = NULL;
    float volume_value = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    int ready = -1;
    int backend = 0;
    int loaded = 0;
    char volume[16];
    char text[64];

    if (kui_document_get_element_by_id(g_doc, "audio", 0, &audio) != KUI_OK ||
        kui_document_get_element_by_id(g_doc, "lottie", 0, &g_lottie) != KUI_OK) {
        fprintf(stderr, "FAILED: page.html has no #audio / #lottie\n");
        return 0;
    }
    kui_media_set_controls(audio, 1);
    kui_media_set_volume(audio, 0.5f);
    kui_media_get_volume(audio, &volume_value);
    kui_media_get_ready_state(audio, &ready);
    kui_media_is_available(audio, &backend);
    kui_element_release(audio);
    snprintf(volume, sizeof volume, "%.2f", (double)volume_value);
    snprintf(text, sizeof text, "%d", ready);
    set_text("volume", volume);
    set_text("ready", text);
    set_text("backend", backend ? "available" : "not available");
    printf("audio volume: %s\n", volume);
    printf("audio readyState: %d\n", ready);
    printf("media backend available: %s\n", yes_no(backend));

    kui_lottie_set_src(g_lottie, "pulse.json", 0);
    kui_lottie_play(g_lottie);
    kui_lottie_get_complete(g_lottie, &loaded);
    kui_lottie_get_natural_size(g_lottie, &width, &height);
    snprintf(text, sizeof text, "%.0f x %.0f", (double)width, (double)height);
    set_text("loaded", yes_no(loaded));
    set_text("size", text);
    set_text("playing", yes_no(lottie_playing()));
    printf("lottie loaded: %s, %s, playing: %s\n", yes_no(loaded), text, yes_no(lottie_playing()));
    return strcmp(volume, "0.50") == 0 && loaded && lottie_playing();
}

/* Load the page: beside the program first (dir comes from argv[0]); when argv[0] was a relative path and the working
 * directory is no longer the one the program was started from, try the current directory too. KUI_ERR_IO: the file
 * cannot be opened (the document is left as it was). */
static KuiStatus load_page(KuiDocument* doc, const char* dir) {
    char page[4096 + 64];
    KuiStatus status;
    snprintf(page, sizeof page, "%s%s", dir, kPage);
    status = kui_document_load_html_file(doc, page, 0);
    if (status == KUI_ERR_IO && dir[0] != '\0') status = kui_document_load_html_file(doc, kPage, 0);
    return status;
}

static int listen_click(const char* id, KuiEventListenerFn fn) {
    KuiElement* element = NULL;
    KuiStatus status = kui_document_get_element_by_id(g_doc, id, 0, &element);
    if (status == KUI_OK) {
        status = kui_element_add_event_listener(element, "click", 0, fn, NULL, NULL);
        kui_element_release(element);
    }
    if (status != KUI_OK) fprintf(stderr, "FAILED: listen #%s -> %s\n", id, kui_status_message(status));
    return status == KUI_OK;
}

/* Directory of the running program, taken from argv[0] (the path it was started with). */
static void program_dir(const char* argv0, char* out, size_t capacity) {
    const char* slash = strrchr(argv0, '/');
    const char* backslash = strrchr(argv0, '\\');
    size_t n;
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    n = slash ? (size_t)(slash - argv0 + 1) : 0;
    if (n >= capacity) n = 0;
    memcpy(out, argv0, n);
    out[n] = '\0';
}

int main(int argc, char** argv) {
    KuiWindowProps props;
    KuiWindow* window = NULL;
    const char* port;
    char dir[4096];
    int seconds = argc > 1 ? atoi(argv[1]) : 0;
    int exit_code = 1;

    program_dir(argv[0], dir, sizeof dir);
    if (kui_platform_init() != KUI_OK) return 1;

    memset(&props, 0, sizeof props); /* 0 = library default for every field */
    props.title = "KUI Quick Start \xE2\x80\x94 Media & Lottie"; /* UTF-8; the escape keeps this file ASCII */
    props.width = 800;
    props.height = 600;
    if (kui_window_create(&props, &window) != KUI_OK) return 1;
    /* Test switch: with KUI_EXAMPLE_DEVTOOLS_PORT=<port> set (scripts/verify_example_ports.py sets it), serve DevTools
     * on that port so an automated case can click buttons and read the DOM back. Unset: nothing happens. */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* getenv: reading one variable */
#endif
    port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (port && *port) {
        int started = 0; /* out_started is required */
        kui_window_start_devtools(window, (uint16_t)atoi(port), &started);
    }

    kui_window_get_document(window, &g_doc); /* the window owns it; this is a counted reference */
    if (load_page(g_doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        exit_code = 2;
    } else {
        printf("window opened: 800x600\n");
        if (!drive_media()) {
            fprintf(stderr, "FAILED: the volume did not read back as 0.50, or the animation did not load and play\n");
        } else if (listen_click("pauseBtn", on_pause) && listen_click("themeBtn", on_theme)) {
            if (seconds > 0) {
                printf("auto quit after %d s\n", seconds);
                kui_platform_set_timeout(on_quit, NULL, (uint32_t)seconds * 1000u, NULL);
            }
            fflush(stdout);
            kui_platform_run(&exit_code); /* blocks until quit or the window is closed */
            printf("event loop returned %d\n", exit_code);
        }
    }

    if (g_lottie) kui_element_release(g_lottie);
    kui_document_release(g_doc);
    kui_window_release(window); /* destroys the window */
    kui_platform_shutdown();
    return exit_code;
}
