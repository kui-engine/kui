/* native/devtools/07_multi_target_discovery (C version). Same page (examples/native/devtools/07_multi_target_discovery/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): the process opens three
 * windows, each one starts its own DevTools server (kui_window_start_devtools) on its own port -- 9229 / 9230 / 9231 by default,
 * the engine moves on to a free port when one is taken. Every server puts itself into the machine-wide discovery table (a
 * kui-devtools folder in the system temp directory; the entry goes away when the window closes or the server stops), so
 * GET /json on ANY one of the ports lists every live KUI target on this machine: a browser's chrome://inspect, Playwright or
 * MCP only need to know one address.
 *   - the three windows load the same page.html: a label "App N of 3", the window's DevTools port and client count in the
 *     corner, and this window's discovery address (never the token) in the middle;
 *   - every window asks its OWN port for /json once (kui_http_client_fetch_sync, loopback, 1.5 s timeout) and lists the windows
 *     of this app it found (their target id is kui-<port>) in a table, with the summary "Found N of 3 windows of this app" and
 *     the number of other KUI targets on this machine (other apps, leftovers of exited ones);
 *   - Refresh, a 2 s timer and every window close ask again: a closed window (its DevTools server is stopped, kui_window_stop_devtools)
 *     drops out of every table;
 *   - /json also carries each target's debugger URL with its access token; the page shows the ids only (the token is a key).
 * DevTools test switch: window N (creation order) listens on KUI_EXAMPLE_DEVTOOLS_PORT + N - 1, so that is also the whole
 * group's base port; without it the group starts at 9229.
 *
 * The runner creates the second window (multi-window flag) with a placeholder page; this file gives it the same title, size,
 * position and page as the C++ master, makes the third one itself, and gives windows 2 and 3 a script engine when the test
 * switch is set. Window 1, its page and its DevTools test switch come from the shared runtime (examples/c/runtime); this file is
 * the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_ASSET "native/devtools/07_multi_target_discovery/page.html"
#define KX_APP_COUNT 3
#define KX_DEFAULT_BASE_PORT 9229u
#define KX_WINDOW_WIDTH 800
#define KX_WINDOW_HEIGHT 600
#define KX_REFRESH_MS 2000u
#define KX_CLOSE_REFRESH_MS 400u
#define KX_FETCH_TIMEOUT_SECONDS 1.5
#define KX_TEXT_CAP 160
#define KX_MIDDLE_DOT "\xC2\xB7" /* U+00B7 */
#define KX_DASH "\xE2\x80\x94"   /* U+2014 */

/* One window of this app and its page. */
typedef struct App {
    KuiWindow* window;
    KuiDocument* doc;
    KuiScriptEngine* script; /* windows 2 and 3, with KUI_EXAMPLE_DEVTOOLS_PORT; lives until the process ends */
    unsigned port;           /* the port this window's DevTools really listens on (0 = it did not start) */
    int open;
} App;

static App g_apps[KX_APP_COUNT];
static unsigned g_base_port = KX_DEFAULT_BASE_PORT;
static KuiHttpClient* g_client;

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

/* Appends text with & < > " replaced by their entities (the text of an attribute value or an element). */
static void append_escaped_html(KxText* out, const char* text) {
    const char* run = text;
    const char* p;
    for (p = text; *p; ++p) {
        const char* escape = NULL;
        switch (*p) {
            case '&': escape = "&amp;"; break;
            case '<': escape = "&lt;"; break;
            case '>': escape = "&gt;"; break;
            case '"': escape = "&quot;"; break;
            default: break;
        }
        if (escape) {
            text_append(out, run, (size_t)(p - run));
            text_append_str(out, escape);
            run = p + 1;
        }
    }
    text_append(out, run, (size_t)(p - run));
}

/* ---- Reading /json: a flat JSON array of objects whose values are strings ------------------------------------------------ */

/* The value of up to four hex digits at the start of text; used returns how many digits were there. */
static unsigned hex_digits(const char* text, size_t* used) {
    unsigned value = 0;
    size_t k;
    for (k = 0; k < 4 && text[k]; ++k) {
        const char c = text[k];
        value = value * 16 + (unsigned)(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
    }
    *used = k;
    return value;
}

/* Writes the UTF-8 form of code at out and returns how many bytes that is (1 to 4). */
static size_t append_utf8(char* out, unsigned code) {
    if (code < 0x80) {
        out[0] = (char)code;
        return 1;
    }
    if (code < 0x800) {
        out[0] = (char)(0xC0 | (code >> 6));
        out[1] = (char)(0x80 | (code & 0x3F));
        return 2;
    }
    if (code < 0x10000) {
        out[0] = (char)(0xE0 | (code >> 12));
        out[1] = (char)(0x80 | ((code >> 6) & 0x3F));
        out[2] = (char)(0x80 | (code & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (code >> 18));
    out[1] = (char)(0x80 | ((code >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((code >> 6) & 0x3F));
    out[3] = (char)(0x80 | (code & 0x3F));
    return 4;
}

/* The JSON string literal that starts at text[0] (the opening quote), decoded to plain UTF-8; malloc'd (NULL when memory
 * runs out). A decoded string is never longer than its literal, so the literal's length is room enough. */
static char* decode_json_string(const char* text) {
    char* out = (char*)malloc(strlen(text) + 1);
    size_t length = 0;
    size_t i = 1;
    if (!out) return NULL;
    while (text[i] && text[i] != '"') {
        if (text[i] == '\\' && text[i + 1]) {
            const char next = text[i + 1];
            i += 2;
            switch (next) {
                case 'n': out[length++] = '\n'; break;
                case 't': out[length++] = '\t'; break;
                case 'r': out[length++] = '\r'; break;
                case 'b': out[length++] = '\b'; break;
                case 'f': out[length++] = '\f'; break;
                case 'u': {
                    size_t used = 0;
                    unsigned code = hex_digits(text + i, &used);
                    i += used;
                    /* A high surrogate followed by \uXXXX is one character outside the basic plane. */
                    if (code >= 0xD800 && code < 0xDC00 && text[i] == '\\' && text[i + 1] == 'u') {
                        size_t low_used = 0;
                        const unsigned low = hex_digits(text + i + 2, &low_used);
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        i += 2 + low_used;
                    }
                    length += append_utf8(out + length, code);
                    break;
                }
                default: out[length++] = next; break; /* \" \\ \/ */
            }
        } else {
            out[length++] = text[i++];
        }
    }
    out[length] = '\0';
    return out;
}

/* Where the value after "key": starts in a flat object (spaces skipped); NULL when the key is not there. Only a key counts:
 * the text before it is { or , (spaces aside), not the inside of another string. */
static const char* json_value_start(const char* object, const char* key) {
    char needle[64];
    size_t needle_length;
    const char* at;
    snprintf(needle, sizeof needle, "\"%s\":", key);
    needle_length = strlen(needle);
    at = object;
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

/* The string value of key in a flat object, malloc'd ("" when the key is missing or its value is not a string). */
static char* json_string(const char* object, const char* key) {
    const char* value = json_value_start(object, key);
    char* decoded;
    if (!value || *value != '"') return copy_text("");
    decoded = decode_json_string(value);
    return decoded ? decoded : copy_text("");
}

/* The next {...} object of a JSON array at or after *cursor: its bytes are text[*start .. *end). Braces inside strings do not
 * count; the closing ] of the array ends it. Returns 0 when there is no further object. */
static int next_object(const char* text, size_t length, size_t* cursor, size_t* start, size_t* end) {
    int depth = 0;
    int in_string = 0;
    size_t begin = 0;
    size_t i;
    for (i = *cursor; i < length; ++i) {
        const char c = text[i];
        if (in_string) {
            if (c == '\\') ++i;
            else if (c == '"') in_string = 0;
            continue;
        }
        if (c == '"') {
            in_string = 1;
        } else if (c == '{') {
            if (depth == 0) begin = i;
            ++depth;
        } else if (c == '}') {
            if (depth > 0 && --depth == 0) {
                *start = begin;
                *end = i + 1;
                *cursor = i + 1;
                return 1;
            }
        } else if (c == ']' && depth == 0 && i > 0) {
            break;
        }
    }
    *cursor = length;
    return 0;
}

/* ---- The HTTP response --------------------------------------------------------------------------------------------- */

typedef KuiStatus (*ResponseStringFn)(KuiHttpResponse*, char*, size_t, size_t*);

/* A response string (the error text) of any length, malloc'd; NULL on failure. */
static char* response_string(ResponseStringFn read, KuiHttpResponse* response) {
    size_t length = 0;
    char* text;
    if (read(response, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (read(response, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* The response body as a NUL-terminated string, malloc'd (NULL when memory runs out). */
static char* response_body(KuiHttpResponse* response) {
    size_t length = 0;
    char* body;
    (void)kui_http_response_get_body(response, NULL, 0, &length);
    body = (char*)calloc(length + 1, 1);
    if (!body) return NULL;
    if (length > 0) (void)kui_http_response_get_body(response, (uint8_t*)body, length + 1, NULL);
    body[length] = '\0';
    return body;
}

/* ---- The windows --------------------------------------------------------------------------------------------------- */

/* The title of window `index` (0-based). */
static void window_title(char* buffer, size_t capacity, int index) {
    snprintf(buffer, capacity, "KUI " KX_DASH " Multi-Target Discovery (App %d)", index + 1);
}

/* The port window `index` is known by in /json: the one its server really listens on, or the one it asked for. */
static unsigned listening_port(int index) {
    return g_apps[index].port != 0 ? g_apps[index].port : g_base_port + (unsigned)index;
}

/* Starts the window's DevTools server on `port` (a server that is already running, the runner's with the test switch, is
 * simply returned) and gives back the port it really listens on; 0 when it is not running. */
static unsigned start_devtools(App* app, unsigned port) {
    int started = 0;
    int running = 0;
    uint16_t actual = 0;
    uint32_t clients = 0;
    (void)kui_window_start_devtools(app->window, (uint16_t)port, &started);
    if (kui_window_get_devtools_state(app->window, &running, &actual, &clients) != KUI_OK || !running) return 0;
    return (unsigned)actual;
}

/* The DevTools state in the window's corner: port and client count (the token is never shown). */
static void render_devtools_tag(int index) {
    App* app = &g_apps[index];
    int running = 0;
    uint16_t port = 0;
    uint32_t clients = 0;
    char text[64];
    if (kui_window_get_devtools_state(app->window, &running, &port, &clients) != KUI_OK) running = 0;
    if (!running) {
        kuex_set_class(app->doc, "devState", "kx-tag kx-tag-danger");
        kuex_set_text(app->doc, "devState", "DevTools is not running");
        return;
    }
    kuex_set_class(app->doc, "devState", clients > 0 ? "kx-tag kx-tag-success" : "kx-tag kx-tag-accent");
    snprintf(text, sizeof text, "DevTools :%u " KX_MIDDLE_DOT " %u %s", (unsigned)port, (unsigned)clients,
             clients == 1 ? "client" : "clients");
    kuex_set_text(app->doc, "devState", text);
}

/* Asks this window's own port for /json and draws the table and the two summary lines. */
static void refresh(int index) {
    App* app = &g_apps[index];
    KuiHttpResponse* response = NULL;
    char url[64];
    char* error = NULL;
    char* body = NULL;
    int code = 0;
    if (!app->open || app->port == 0) return;
    snprintf(url, sizeof url, "http://127.0.0.1:%u/json", app->port);
    if (g_client && kui_http_client_fetch_sync(g_client, url, 0, KX_FETCH_TIMEOUT_SECONDS, &response) == KUI_OK && response) {
        (void)kui_http_response_get_status(response, &code);
        error = response_string(kui_http_response_get_error, response);
        if (code == 200) body = response_body(response);
        kui_http_response_release(response);
    }
    if (code != 200) {
        KxText failure = {NULL, 0, 0};
        text_append_str(&failure, "Could not read /json from this window's DevTools");
        if (error && error[0]) {
            text_append_str(&failure, ": ");
            text_append_str(&failure, error);
        }
        kuex_set_text(app->doc, "status", nz(failure.data));
        free(failure.data);
        free(error);
        free(body);
        return;
    }
    free(error);

    {
        const char* json = nz(body);
        const size_t json_length = strlen(json);
        KxText rows = {NULL, 0, 0};
        size_t cursor = 0;
        size_t start = 0;
        size_t end = 0;
        int targets = 0;
        int found = 0;
        char text[KX_TEXT_CAP];
        while (next_object(json, json_length, &cursor, &start, &end)) {
            char* object = (char*)malloc(end - start + 1);
            char* id;
            int i;
            ++targets;
            if (!object) continue;
            memcpy(object, json + start, end - start);
            object[end - start] = '\0';
            id = json_string(object, "id");
            if (!id) {
                free(object);
                continue;
            }
            for (i = 0; i < KX_APP_COUNT; ++i) {
                char port[16];
                char expected[32];
                char who[48];
                snprintf(port, sizeof port, "%u", listening_port(i));
                snprintf(expected, sizeof expected, "kui-%s", port);
                if (strcmp(id, expected) != 0) continue;
                ++found;
                snprintf(who, sizeof who, "App %d%s", i + 1, i == index ? " " KX_MIDDLE_DOT " this window" : "");
                text_append_str(&rows, i == index ? "<div class=\"res here\">" : "<div class=\"res\">");
                text_append_str(&rows, "<span class=\"c-port\">");
                append_escaped_html(&rows, port);
                text_append_str(&rows, "</span><span class=\"c-id\">");
                append_escaped_html(&rows, id);
                text_append_str(&rows, "</span><span class=\"c-who\">");
                text_append_str(&rows, who);
                text_append_str(&rows, "</span></div>");
                break;
            }
            free(id);
            free(object);
        }
        kuex_set_inner_html(app->doc, "rows", rows.data ? rows.data : "<div class=\"none\">No window of this app answered.</div>");
        free(rows.data);
        snprintf(text, sizeof text, "Found %d of %d windows of this app", found, KX_APP_COUNT);
        kuex_set_text(app->doc, "found", text);
        snprintf(text, sizeof text, "Other KUI targets on this machine: %d", targets - found);
        kuex_set_text(app->doc, "others", text);
        kuex_set_text(app->doc, "status", "");
    }
    free(body);
}

static void refresh_all(void) {
    int i;
    for (i = 0; i < KX_APP_COUNT; ++i) refresh(i);
}

/* ---- Events -------------------------------------------------------------------------------------------------------- */

/* The tag's client count changes without the host being involved, and windows come and go: every open window redraws its
 * corner and asks its port again. */
static void on_tick(void* user_data) {
    int i;
    (void)user_data;
    for (i = 0; i < KX_APP_COUNT; ++i) {
        if (!g_apps[i].open) continue;
        render_devtools_tag(i);
        refresh(i);
    }
}

static void on_refresh_later(void* user_data) {
    (void)user_data;
    refresh_all();
}

/* user_data of every listener is the index of the window in g_apps. */
static void on_refresh_click(KuiEvent* event, void* user_data) {
    (void)event;
    refresh((int)(intptr_t)user_data);
}

/* A window closes: it is not touched any more; its DevTools server is stopped (the window object is still there, and a server
 * that keeps listening would keep its target in the discovery table); a moment later every other window asks again. */
static void on_window_close(KuiEvent* event, void* user_data) {
    const int i = (int)(intptr_t)user_data;
    KuiTimerId timer = 0;
    (void)event;
    g_apps[i].open = 0;
    (void)kui_window_stop_devtools(g_apps[i].window);
    (void)kui_platform_set_timeout(on_refresh_later, NULL, KX_CLOSE_REFRESH_MS, &timer);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. Each window
 * switches its own page. */
static void on_theme(KuiEvent* event, void* user_data) {
    App* app = &g_apps[(int)(intptr_t)user_data];
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    if (!app->open) return;
    if (kui_document_root(app->doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(app->doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

/* ---- The host ------------------------------------------------------------------------------------------------------ */

/* Test switch: the window gets a script engine (the verifier reads its page with Lua). */
static void bind_script(App* app) {
    if (kui_script_engine_create(&app->script) != KUI_OK || !app->script) {
        app->script = NULL;
        return;
    }
    (void)kui_script_engine_bind_document(app->script, app->doc);
    (void)kui_window_set_script_engine(app->window, app->script);
}

static int ready(const KuiCExampleHost* host) {
    KuiCMonitorInfo monitor;
    KuiWindowProps props;
    KuiTimerId timer = 0;
    char page[4096];
    char title[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    const char* env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
    const int test_switch = env_port && *env_port;
    int left;
    int top;
    int i;
    if (!host->second_window || !host->second_document) return 1;
    if (test_switch) g_base_port = (unsigned)atoi(env_port);

    /* F12 starts the DevTools server and opens it in the system browser. */
    kui_platform_set_f12_devtools_enabled(1);

    /* The three windows are staggered near the top left corner of the primary monitor's work area (48 right, 40 down each). */
    memset(&monitor, 0, sizeof monitor);
    (void)kui_platform_get_primary_monitor(&monitor);
    left = (int)monitor.work_x + 40;
    top = (int)monitor.work_y + 40;
    if (!kui_c_example_find_asset(KX_ASSET, page, sizeof page)) return 1;

    /* Window 1 is the runner's window, with its page; it only needs its place. */
    g_apps[0].window = host->window;
    g_apps[0].doc = host->document;
    g_apps[0].open = 1;
    (void)kui_window_set_position(g_apps[0].window, left, top);

    /* Window 2 is the runner's second window: title, size, position, then the same page as window 1. */
    g_apps[1].window = host->second_window;
    g_apps[1].doc = host->second_document;
    g_apps[1].open = 1;
    window_title(title, sizeof title, 1);
    (void)kui_window_set_title(g_apps[1].window, title, 0);
    (void)kui_window_resize(g_apps[1].window, KX_WINDOW_WIDTH, KX_WINDOW_HEIGHT);
    (void)kui_window_set_position(g_apps[1].window, left + 48, top + 40);
    if (kui_document_load_html_file(g_apps[1].doc, page, 0) != KUI_OK) return 1;
    if (test_switch) bind_script(&g_apps[1]);

    /* Window 3 is made here. */
    memset(&props, 0, sizeof props);
    window_title(title, sizeof title, 2);
    props.title = title;
    props.width = KX_WINDOW_WIDTH;
    props.height = KX_WINDOW_HEIGHT;
    if (kui_window_create(&props, &g_apps[2].window) != KUI_OK || !g_apps[2].window) return 1;
    if (kui_window_get_document(g_apps[2].window, &g_apps[2].doc) != KUI_OK || !g_apps[2].doc) return 1;
    g_apps[2].open = 1;
    (void)kui_window_set_position(g_apps[2].window, left + 96, top + 80);
    if (test_switch) bind_script(&g_apps[2]);
    if (kui_document_load_html_file(g_apps[2].doc, page, 0) != KUI_OK) return 1;

    if (kui_http_client_create(&g_client) != KUI_OK) g_client = NULL;

    for (i = 0; i < KX_APP_COUNT; ++i) {
        App* app = &g_apps[i];
        /* The window asked for base + i; the engine may have moved on to a free port. A server the runner already started
         * (windows 1 and 2 with the test switch) is simply returned. */
        app->port = start_devtools(app, g_base_port + (unsigned)i);
        snprintf(text, sizeof text, "App %d of %d", i + 1, KX_APP_COUNT);
        kuex_set_text(app->doc, "who", text);
        if (app->port != 0) {
            snprintf(text, sizeof text, "http://127.0.0.1:%u/json", app->port);
            kuex_set_text(app->doc, "address", text);
        } else {
            kuex_set_text(app->doc, "address", "DevTools did not start");
        }
        snprintf(text, sizeof text, "Any of the ports %u to %u answers with the same list.", g_base_port,
                 g_base_port + KX_APP_COUNT - 1);
        kuex_set_text(app->doc, "range", text);
        render_devtools_tag(i);

        if (kuex_on(app->doc, "refreshBtn", "click", on_refresh_click, (void*)(intptr_t)i) ||
            kuex_on(app->doc, "themeBtn", "click", on_theme, (void*)(intptr_t)i)) {
            return 1;
        }
        if (kui_window_add_event_listener(app->window, "close", 0, on_window_close, (void*)(intptr_t)i, 0, NULL) != KUI_OK) {
            return 1;
        }
    }
    refresh_all();

    return kui_platform_set_interval(on_tick, NULL, KX_REFRESH_MS, &timer) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_devtools_07_multi_target_discovery",
    "KUI " KX_DASH " Multi-Target Discovery (App 1)",
    KX_WINDOW_WIDTH, KX_WINDOW_HEIGHT,
    KUI_C_EXAMPLE_MULTIWINDOW,
    KX_ASSET,
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
