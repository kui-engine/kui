/* native/devtools/05_performance (C version). Same page (examples/native/devtools/05_performance/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): what the Performance panel of DevTools
 * reads, read once more inside the application.
 *   - Every 500 ms the host asks the engine for a snapshot (CDP Performance.snapshot: frames per second, the time of each
 *     phase of the last frame, frames drawn, DOM nodes, layout boxes) and for the recent frames (Performance.getTimeline) and
 *     draws them on the right: two big numbers, five phase bars, three counts, a bar chart of the last 30 frames (a frame
 *     over 16.7 ms is red);
 *   - On the left is a workload you can turn up: Animate (a CSS animation keeps the window drawing; Boxes picks how many
 *     boxes), extra DOM nodes (+100 each time; the DOM-node and layout-box readings rise by exactly that), a forced re-layout
 *     every 60 ms; plus a 2-second measurement (Measure 2 s): how many frames the window drew in those 2 seconds;
 *   - Every command is a CDP command run in-process (kui_devtools_dispatch_command) -- the same one an external DevTools front
 *     end sends. The DevTools server is started once the window exists (kui_window_start_devtools); the corner of the page
 *     shows its port and how many clients are connected (never the token or the full address). F12
 *     (kui_platform_set_f12_devtools_enabled) opens the full DevTools in the system browser.
 * The window only draws on demand: with no animation and no change it draws nothing, and the frame rate / phase readings stay
 * at the value of the last frame (the page says "while drawing").
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_MIDDLE_DOT "\xC2\xB7"   /* U+00B7 */
#define KX_DASH "\xE2\x80\x94"     /* U+2014 */
#define KX_ELLIPSIS "\xE2\x80\xA6" /* U+2026 */

#define K_REFRESH_MS 500
#define K_STRESS_MS 60
#define K_MEASURE_MS 2000
#define K_EXTRA_STEP 100
#define K_EXTRA_MAX 2000
#define K_TIMELINE_FRAMES ((size_t)30)

static KuiWindow* g_window;
static KuiDocument* g_doc;
static int g_extra;                /* extra DOM nodes in #pool */
static int g_measuring;
static double g_measure_start;     /* frames drawn when the running measurement began */
static int g_wide;                 /* forced layout: the pool is 92% or 100% wide */
static KuiTimerId g_stress_timer;  /* 0 = not running */
static char* g_timeline_signature; /* the timeline html drawn last */

/* ---- Small string helpers ----------------------------------------------------------------------------------------- */

/* A malloc'd copy of text (NULL when memory runs out). */
static char* copy_text(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/* text, or an empty string when it is NULL (a malloc that failed). */
static const char* nz(const char* text) {
    return text ? text : "";
}

/* A growable NUL-terminated string; data stays NULL until something is appended (free() it). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} KxText;

/* Appends length bytes of piece; the piece is dropped when memory runs out. */
static void text_append(KxText* text, const char* piece, size_t length) {
    if (length == 0) return;
    if (text->length + length + 1 > text->capacity) {
        size_t wanted = text->capacity ? text->capacity : 64;
        char* grown;
        while (wanted < text->length + length + 1) wanted *= 2;
        grown = (char*)realloc(text->data, wanted);
        if (!grown) return;
        text->data = grown;
        text->capacity = wanted;
    }
    memcpy(text->data + text->length, piece, length);
    text->length += length;
    text->data[text->length] = '\0';
}

static void text_append_str(KxText* text, const char* piece) {
    if (piece) text_append(text, piece, strlen(piece));
}

/* piece written count times in a row (count <= 0 gives an empty string); malloc'd. */
static char* repeat_text(const char* piece, int count) {
    KxText out = {NULL, 0, 0};
    const size_t length = strlen(piece);
    int i;
    for (i = 0; i < count; ++i) text_append(&out, piece, length);
    return out.data ? out.data : copy_text("");
}

/* ---- Small DOM helpers -------------------------------------------------------------------------------------------- */

static void set_attribute(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attribute(const char* id, const char* name) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

/* The live checked state of the checkbox #id. */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* value with `digits` decimals, written into the text of #id. */
static void set_fixed(const char* id, double value, int digits) {
    char text[64];
    snprintf(text, sizeof text, "%.*f", digits, value);
    kuex_set_text(g_doc, id, text);
}

/* ---- DevTools commands, run in-process ----------------------------------------------------------------------------- */

/* The response of a CDP command run in-process, malloc'd (NULL on failure; free() it). */
static char* dispatch_command(const char* command) {
    size_t capacity = 64 * 1024;
    for (;;) {
        size_t length = 0;
        char* json = (char*)malloc(capacity);
        KuiStatus status;
        if (!json) return NULL;
        status = kui_devtools_dispatch_command(g_doc, command, json, capacity, &length);
        if (status == KUI_OK) return json;
        free(json);
        if (status != KUI_ERR_BUFFER_TOO_SMALL || length + 1 <= capacity) return NULL;
        capacity = length + 1; /* the response did not fit: length is the full size, ask again with room for it */
    }
}

/* Runs {"id":1,"method":<method>,"params":{}}; malloc'd response ("" when the command could not run). */
static char* devtools_command(const char* method) {
    KxText command = {NULL, 0, 0};
    char* response;
    text_append_str(&command, "{\"id\":1,\"method\":\"");
    text_append_str(&command, method);
    text_append_str(&command, "\",\"params\":{}}");
    response = dispatch_command(nz(command.data));
    free(command.data);
    return response ? response : copy_text("");
}

/* The part of a response {"id":1,"result":...} after "result": (so a key search cannot hit the outer "id"); the whole
 * response when there is no result. Points into response. */
static const char* result_of(const char* response) {
    const char* at = strstr(response, "\"result\":");
    return at ? at + 9 : response;
}

/* ---- Reading flat JSON --------------------------------------------------------------------------------------------- */
/* DevTools answers with objects whose values are strings, numbers and booleans, so a key is simply looked up by name: the
 * first "key": whose previous non-blank character is { or , (a key, not text inside a string). */

/* Where the value after "key": starts (blanks skipped); NULL when the key is missing. */
static const char* json_value_start(const char* object, const char* key) {
    char needle[48];
    size_t needle_length;
    const char* at = object;
    snprintf(needle, sizeof needle, "\"%s\":", key);
    needle_length = strlen(needle);
    while ((at = strstr(at, needle)) != NULL) {
        const char* before = at;
        while (before > object && before[-1] == ' ') --before;
        if (before == object || before[-1] == '{' || before[-1] == ',') {
            const char* value = at + needle_length;
            while (*value == ' ') ++value;
            return value;
        }
        at += needle_length;
    }
    return NULL;
}

static double json_number(const char* object, const char* key, double fallback) {
    const char* at = json_value_start(object, key);
    char* end = NULL;
    double value;
    if (!at) return fallback;
    value = strtod(at, &end);
    return end == at ? fallback : value;
}

/* The "total" of every object of the "frames" array of a response ({"frames":[{"frameId":...,"total":...,...},...],
 * "count":N}), oldest first; malloc'd (NULL when there is none). Braces inside strings do not count. */
static double* read_frame_totals(const char* response, size_t* out_count) {
    static const char needle[] = "\"frames\":[";
    double* totals = NULL;
    size_t count = 0;
    size_t capacity = 0;
    const char* array;
    const char* start = NULL;
    const char* p;
    int depth = 0;
    int in_string = 0;
    *out_count = 0;
    array = strstr(response, needle);
    if (!array) return NULL;
    array += sizeof needle - 2; /* the '[' */
    for (p = array; *p; ++p) {
        const char c = *p;
        if (in_string) {
            if (c == '\\') {
                if (p[1]) ++p;
            } else if (c == '"') {
                in_string = 0;
            }
            continue;
        }
        if (c == '"') {
            in_string = 1;
        } else if (c == '{') {
            if (depth == 0) start = p;
            ++depth;
        } else if (c == '}') {
            --depth;
            if (depth == 0 && start) {
                const size_t size = (size_t)(p - start) + 1;
                char* object = (char*)malloc(size + 1);
                double total;
                if (!object) break;
                memcpy(object, start, size);
                object[size] = '\0';
                total = json_number(object, "total", 0);
                free(object);
                start = NULL;
                if (count == capacity) {
                    const size_t wanted = capacity ? capacity * 2 : 64;
                    double* grown = (double*)realloc(totals, wanted * sizeof *totals);
                    if (!grown) break;
                    totals = grown;
                    capacity = wanted;
                }
                totals[count++] = total;
            }
        } else if (c == ']' && depth == 0 && p > array) {
            break;
        }
    }
    *out_count = count;
    return totals;
}

/* ---- The readings -------------------------------------------------------------------------------------------------- */

/* One phase: the time as text and the bar (its width = the share of the whole frame, 100 at most). */
static void phase(const char* value_id, const char* bar_id, double ms, double frame_ms) {
    char text[64];
    char style[64];
    double percent = 0.0;
    snprintf(text, sizeof text, "%.2f ms", ms);
    kuex_set_text(g_doc, value_id, text);
    if (frame_ms > 0.0001) {
        percent = ms * 100.0 / frame_ms;
        if (percent > 100.0) percent = 100.0;
    }
    snprintf(style, sizeof style, "width: %.0f%%", percent);
    set_attribute(bar_id, "style", style);
}

/* Always 30 bars (a position without a frame is an empty bar), so the timeline's own node count never changes and the
 * DOM-node / layout-box readings show only the workload. The same html as last time is not drawn again. */
static void render_timeline(void) {
    char* response = devtools_command("Performance.getTimeline");
    size_t count = 0;
    double* totals = read_frame_totals(response, &count);
    const size_t first = count > K_TIMELINE_FRAMES ? count - K_TIMELINE_FRAMES : 0;
    const size_t shown = count - first;
    KxText html = {NULL, 0, 0};
    char piece[96];
    size_t i;
    for (i = 0; i < K_TIMELINE_FRAMES - shown; ++i) {
        text_append_str(&html, "<div class=\"bar none\" style=\"height: 2px\"></div>");
    }
    for (i = first; i < count; ++i) {
        const double total = totals[i];
        double height = total * 3.0;
        if (height > 54.0) height = 54.0;
        if (height < 2.0) height = 2.0;
        snprintf(piece, sizeof piece, "<div class=\"bar%s\" style=\"height: %.0fpx\"></div>", total > 16.7 ? " slow" : "",
                 height);
        text_append_str(&html, piece);
    }
    free(totals);
    free(response);
    if (!html.data) return;
    if (g_timeline_signature && strcmp(g_timeline_signature, html.data) == 0) {
        free(html.data);
        return;
    }
    free(g_timeline_signature);
    g_timeline_signature = html.data;
    kuex_set_inner_html(g_doc, "timeline", g_timeline_signature);
}

static void refresh(void) {
    char* response = devtools_command("Performance.snapshot");
    const char* snapshot = result_of(response);
    const double frame_ms = json_number(snapshot, "frameMs", 0);
    set_fixed("fps", json_number(snapshot, "fps", 0), 1);
    set_fixed("frameMs", frame_ms, 1);
    phase("msStyle", "barStyle", json_number(snapshot, "styleMs", 0), frame_ms);
    phase("msLayout", "barLayout", json_number(snapshot, "layoutMs", 0), frame_ms);
    phase("msPaint", "barPaint", json_number(snapshot, "paintMs", 0), frame_ms);
    phase("msComposite", "barComposite", json_number(snapshot, "compositeMs", 0), frame_ms);
    phase("msScript", "barScript", json_number(snapshot, "scriptMs", 0), frame_ms);
    set_fixed("domNodes", json_number(snapshot, "domNodeCount", 0), 0);
    set_fixed("layoutBoxes", json_number(snapshot, "layoutBoxCount", 0), 0);
    set_fixed("frameCount", json_number(snapshot, "frameCount", 0), 0);
    free(response);
    render_timeline();
}

/* ---- The workload -------------------------------------------------------------------------------------------------- */

/* #stage holds as many boxes as the Boxes drop-down says. */
static void build_stage(void) {
    char value[32];
    char* html;
    kuex_get_value(g_doc, "boxCount", value, sizeof value);
    html = repeat_text("<i class=\"pbox\"></i>", atoi(value));
    kuex_set_inner_html(g_doc, "stage", nz(html));
    free(html);
}

/* #pool holds g_extra extra nodes. */
static void render_pool(void) {
    char* html = repeat_text("<i class=\"cell\"></i>", g_extra);
    char text[32];
    kuex_set_inner_html(g_doc, "pool", nz(html));
    free(html);
    snprintf(text, sizeof text, "%d", g_extra);
    kuex_set_text(g_doc, "extraCount", text);
}

/* Forced re-layout: every 60 ms the pool's width switches between 92% and 100%. */
static void on_stress_tick(void* user_data) {
    (void)user_data;
    g_wide = !g_wide;
    set_attribute("pool", "style", g_wide ? "width: 92%" : "width: 100%");
}

static void set_stress(int on) {
    if (on && g_stress_timer == 0) {
        KuiTimerId timer = 0;
        if (kui_platform_set_interval(on_stress_tick, NULL, K_STRESS_MS, &timer) != KUI_OK) timer = 0;
        g_stress_timer = timer;
    } else if (!on && g_stress_timer != 0) {
        kui_platform_clear_timer(g_stress_timer);
        g_stress_timer = 0;
        remove_attribute("pool", "style");
    }
}

/* ---- The 2-second measurement -------------------------------------------------------------------------------------- */
/* It notes the frames drawn so far and reads them again when the time is up; the difference is how many frames the window
 * drew in those 2 seconds (frame rate = frames / 2). (CDP also has Performance.startRecording / stopRecording, but every
 * command run in-process mounts a server on the document just for that command and takes it off afterwards, and taking it
 * off stops the recording, so a recording only works from a DevTools front end that is really connected.) */

static double frame_count_now(void) {
    char* response = devtools_command("Performance.snapshot");
    const double frames = json_number(result_of(response), "frameCount", 0);
    free(response);
    return frames;
}

static void on_measure_done(void* user_data) {
    char text[128];
    const long long frames = (long long)(frame_count_now() - g_measure_start);
    (void)user_data;
    snprintf(text, sizeof text, "Drew %lld %s in 2 s " KX_MIDDLE_DOT " %.1f fps", frames, frames == 1 ? "frame" : "frames",
             (double)frames / 2.0);
    kuex_set_text(g_doc, "measureState", text);
    g_measuring = 0;
    remove_attribute("measureBtn", "disabled");
}

static void on_measure(KuiEvent* event, void* user_data) {
    KuiTimerId timer = 0;
    (void)event;
    (void)user_data;
    if (g_measuring) return;
    g_measure_start = frame_count_now();
    if (kui_platform_set_timeout(on_measure_done, NULL, K_MEASURE_MS, &timer) != KUI_OK) return;
    g_measuring = 1;
    set_attribute("measureBtn", "disabled", "");
    kuex_set_text(g_doc, "measureState", "Measuring" KX_ELLIPSIS);
}

/* ---- The host ----------------------------------------------------------------------------------------------------- */

/* The DevTools state in the corner: port and client count (the token is never shown). */
static void render_devtools_state(void) {
    int running = 0;
    uint16_t port = 0;
    uint32_t clients = 0;
    char text[64];
    if (kui_window_get_devtools_state(g_window, &running, &port, &clients) != KUI_OK) running = 0;
    if (!running) {
        kuex_set_class(g_doc, "devState", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "devState", "DevTools is not running");
        return;
    }
    kuex_set_class(g_doc, "devState", clients > 0 ? "kx-tag kx-tag-success" : "kx-tag kx-tag-accent");
    snprintf(text, sizeof text, "DevTools :%u " KX_MIDDLE_DOT " %u %s", (unsigned)port, (unsigned)clients,
             clients == 1 ? "client" : "clients");
    kuex_set_text(g_doc, "devState", text);
}

/* Every 500 ms: the corner (the client count changes without the host being involved) and the readings. */
static void on_tick(void* user_data) {
    (void)user_data;
    render_devtools_state();
    refresh();
}

static void on_anim_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_class(g_doc, "stage", control_checked("animToggle") ? "running" : "");
}

static void on_box_count_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    build_stage();
}

static void on_add_nodes(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_extra += K_EXTRA_STEP;
    if (g_extra > K_EXTRA_MAX) g_extra = K_EXTRA_MAX;
    render_pool();
}

static void on_clear_nodes(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_extra = 0;
    render_pool();
}

static void on_stress_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_stress(control_checked("stressToggle"));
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
    int started = 0;
    KuiTimerId timer = 0;
    g_window = host->window;
    g_doc = host->document;

    /* F12 starts the DevTools server and opens it in the system browser. */
    kui_platform_set_f12_devtools_enabled(1);
    /* Port 0 = pick a free one; a server the runner already started (KUI_EXAMPLE_DEVTOOLS_PORT) is simply returned. */
    kui_window_start_devtools(g_window, 0, &started);
    render_devtools_state();
    build_stage();
    render_pool();
    refresh();
    if (kui_platform_set_interval(on_tick, NULL, K_REFRESH_MS, &timer) != KUI_OK) return 1;

    return kuex_on(g_doc, "animToggle", "change", on_anim_change, NULL) ||
           kuex_on(g_doc, "boxCount", "change", on_box_count_change, NULL) ||
           kuex_on(g_doc, "addNodes", "click", on_add_nodes, NULL) ||
           kuex_on(g_doc, "clearNodes", "click", on_clear_nodes, NULL) ||
           kuex_on(g_doc, "stressToggle", "change", on_stress_change, NULL) ||
           kuex_on(g_doc, "measureBtn", "click", on_measure, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_devtools_05_performance",
    "KUI " KX_DASH " Performance Monitor",
    800, 600,
    0,
    "native/devtools/05_performance/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
