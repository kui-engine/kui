/* native/devtools/01_console_log (C version). Same page (examples/native/devtools/01_console_log/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): KUI has one in-process console
 * buffer, and the DevTools Console panel shows exactly that buffer.
 *   - Two sources write into it: the page script (Lua console.debug / info / warn / error, the buttons on the left of the
 *     page) and the engine itself (a picture that loaded or failed, a script error, an illegal DOM move ...).
 *   - The host does three things: it switches the console on and decides how far down it records (kui_console_set_min_level:
 *     a message below that level is dropped by the engine before it reaches the buffer), reads the buffer back and draws it
 *     on the page (the CDP command Console.getMessages, run in-process through kui_devtools_dispatch_command -- the same
 *     command the DevTools panel sends), and empties it (Console.clear).
 *   - "Print to stderr" is kui_console_set_stderr_output: every message is also printed to this program's standard error.
 *   - The DevTools server is started once the window exists (kui_window_start_devtools); the corner of the page shows its
 *     port and how many clients are connected. F12 (kui_platform_set_f12_devtools_enabled) opens it in the system browser,
 *     whose Console panel shows the same messages. The page never shows the full address (it carries the access token).
 * The buffer is process-wide, so the engine's own log lines (render backend, pictures ...) show up in the list too. The page
 * script runs through the runner's script engine; nothing but the host logic is in this file.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_SHOWN_MAX 100
#define KX_MIDDLE_DOT "\xC2\xB7" /* U+00B7 */

static const char k_get_messages[] = "{\"id\":1,\"method\":\"Console.getMessages\",\"params\":{}}";
static const char k_clear_messages[] = "{\"id\":1,\"method\":\"Console.clear\",\"params\":{}}";

static KuiWindow* g_window;
static KuiDocument* g_doc;
static char* g_signature; /* what the list was last drawn from: unchanged content is not redrawn */
static KuiScriptEngine* g_script;

/* ---- Small string helpers ----------------------------------------------------------------------------------------- */

/* A malloc'd copy of text (NULL when memory runs out). */
static char* copy_text(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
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

static int str_is(const char* value, const char* expected) {
    return value && strcmp(value, expected) == 0;
}

/* Appends text with & < > " replaced by their entities (the only four the page's HTML needs). */
static void append_escaped(KxText* out, const char* text) {
    const char* run = text;
    const char* p;
    if (!text) return;
    for (p = text; *p; ++p) {
        const char* entity = NULL;
        switch (*p) {
            case '&': entity = "&amp;"; break;
            case '<': entity = "&lt;"; break;
            case '>': entity = "&gt;"; break;
            case '"': entity = "&quot;"; break;
            default: break;
        }
        if (entity) {
            text_append(out, run, (size_t)(p - run));
            text_append_str(out, entity);
            run = p + 1;
        }
    }
    text_append(out, run, (size_t)(p - run));
}

/* A multi-line message (a script error carries its call stack) shows only its first line in the list, followed by
 * "(+N lines)"; the full text is in the DevTools Console panel. Malloc'd (NULL when memory runs out). */
static char* summarize(const char* text) {
    const char* newline = strchr(text, '\n');
    KxText out = {NULL, 0, 0};
    char suffix[40];
    int more = 0;
    const char* p;
    if (!newline) return copy_text(text);
    for (p = newline; *p; ++p) {
        if (*p == '\n') ++more;
    }
    text_append(&out, text, (size_t)(newline - text));
    snprintf(suffix, sizeof suffix, " (+%d lines)", more);
    text_append_str(&out, suffix);
    return out.data ? out.data : copy_text("");
}

static int level_rank(const char* level) {
    if (str_is(level, "debug")) return 0;
    if (str_is(level, "info")) return 1;
    if (str_is(level, "warn")) return 2;
    return 3;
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

/* ---- The console buffer, read through the DevTools command -------------------------------------------------------- */
/* Console.getMessages answers {"id":1,"result":{"messages":[{"level":...,"category":...,"message":...,"timestamp":...},
 * ...]}}: every object is flat and every value is a string, so the parsing below only cuts the objects out of the array and
 * reads a key's value. A string value is decoded (\" \\ \n \t \r \b \f and \uXXXX, surrogate pairs included). */

typedef struct {
    char* level; /* debug / info / warn / error */
    char* category;
    char* text;
    char* time;
} KxMessage;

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

/* Four hex digits at p (fewer when the text ends first); *used is how many characters were read. */
static unsigned hex4(const char* p, int* used) {
    unsigned value = 0;
    int k;
    for (k = 0; k < 4 && p[k]; ++k) {
        const char c = p[k];
        value = value * 16 + (unsigned)(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
    }
    *used = k;
    return value;
}

static void append_utf8(KxText* out, unsigned code) {
    char bytes[4];
    size_t size;
    if (code < 0x80) {
        bytes[0] = (char)code;
        size = 1;
    } else if (code < 0x800) {
        bytes[0] = (char)(0xC0 | (code >> 6));
        bytes[1] = (char)(0x80 | (code & 0x3F));
        size = 2;
    } else if (code < 0x10000) {
        bytes[0] = (char)(0xE0 | (code >> 12));
        bytes[1] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[2] = (char)(0x80 | (code & 0x3F));
        size = 3;
    } else {
        bytes[0] = (char)(0xF0 | (code >> 18));
        bytes[1] = (char)(0x80 | ((code >> 12) & 0x3F));
        bytes[2] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[3] = (char)(0x80 | (code & 0x3F));
        size = 4;
    }
    text_append(out, bytes, size);
}

/* The JSON string literal starting at p (the opening quote) decoded to plain text; malloc'd. */
static char* decode_json_string(const char* p) {
    KxText out = {NULL, 0, 0};
    ++p;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            const char next = p[1];
            p += 2;
            switch (next) {
                case 'n': text_append(&out, "\n", 1); break;
                case 't': text_append(&out, "\t", 1); break;
                case 'r': text_append(&out, "\r", 1); break;
                case 'b': text_append(&out, "\b", 1); break;
                case 'f': text_append(&out, "\f", 1); break;
                case 'u': {
                    int used = 0;
                    unsigned code = hex4(p, &used);
                    p += used;
                    if (code >= 0xD800 && code < 0xDC00 && p[0] == '\\' && p[1] == 'u') {
                        const unsigned low = hex4(p + 2, &used);
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        p += 2 + used;
                    }
                    append_utf8(&out, code);
                    break;
                }
                default: text_append(&out, &next, 1); break; /* \" \\ \/ */
            }
        } else {
            const char* run = p;
            while (*p && *p != '"' && *p != '\\') ++p;
            if (p == run) ++p; /* a lone trailing backslash */
            text_append(&out, run, (size_t)(p - run));
        }
    }
    return out.data ? out.data : copy_text("");
}

/* Where the value after "key": starts in one flat {...} object (spaces skipped); NULL when the key is missing. Only a key
 * counts, not the same characters inside some other string: what comes before it must be { or , . */
static const char* json_value_start(const char* object, const char* key) {
    char needle[32];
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

/* A string value, decoded and malloc'd; empty when the key is missing or its value is not a string. */
static char* json_string(const char* object, const char* key) {
    const char* at = json_value_start(object, key);
    if (!at || *at != '"') return copy_text("");
    return decode_json_string(at);
}

static void free_message_fields(KxMessage* message) {
    free(message->level);
    free(message->category);
    free(message->text);
    free(message->time);
}

static void free_messages(KxMessage* messages, size_t count) {
    size_t i;
    for (i = 0; i < count; ++i) free_message_fields(&messages[i]);
    free(messages);
}

/* Every message in the buffer, oldest first; free with free_messages. */
static KxMessage* read_messages(size_t* out_count) {
    static const char needle[] = "\"messages\":[";
    char* response = dispatch_command(k_get_messages);
    KxMessage* messages = NULL;
    size_t count = 0;
    size_t capacity = 0;
    const char* array;
    const char* start = NULL;
    const char* p;
    int depth = 0;
    int in_string = 0;
    *out_count = 0;
    if (!response) return NULL;
    array = strstr(response, needle);
    if (!array) {
        free(response);
        return NULL;
    }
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
                KxMessage message;
                if (!object) break;
                memcpy(object, start, size);
                object[size] = '\0';
                message.level = json_string(object, "level");
                message.category = json_string(object, "category");
                message.text = json_string(object, "message");
                message.time = json_string(object, "timestamp");
                free(object);
                start = NULL;
                if (count == capacity) {
                    const size_t wanted = capacity ? capacity * 2 : 64;
                    KxMessage* grown = (KxMessage*)realloc(messages, wanted * sizeof *messages);
                    if (!grown) {
                        free_message_fields(&message);
                        break;
                    }
                    messages = grown;
                    capacity = wanted;
                }
                messages[count++] = message;
            }
        } else if (c == ']' && depth == 0 && p > array) {
            break;
        }
    }
    free(response);
    *out_count = count;
    return messages;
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

/* Redraws the counts and the list; when nothing changed (same summary) it does nothing, unless force is set. */
static void render(int force) {
    size_t count = 0;
    KxMessage* messages = read_messages(&count);
    char show_level[32];
    char number[32];
    int counts[4] = {0, 0, 0, 0};
    int min_rank;
    int shown = 0;
    KxText signature = {NULL, 0, 0};
    KxText html = {NULL, 0, 0};
    size_t i;

    kuex_get_value(g_doc, "showLevel", show_level, sizeof show_level);
    min_rank = str_is(show_level, "error") ? 3 : (str_is(show_level, "warn") ? 2 : 0);
    for (i = 0; i < count; ++i) ++counts[level_rank(messages[i].level)];

    text_append_str(&signature, show_level);
    snprintf(number, sizeof number, "|%d", (int)count);
    text_append_str(&signature, number);
    if (count > 0) {
        text_append_str(&signature, "|");
        text_append_str(&signature, messages[count - 1].text);
        text_append_str(&signature, "|");
        text_append_str(&signature, messages[count - 1].time);
    }
    if (!force && g_signature && signature.data && strcmp(g_signature, signature.data) == 0) goto done;
    free(g_signature);
    g_signature = signature.data;
    signature.data = NULL;

    snprintf(number, sizeof number, "%d", counts[0]);
    kuex_set_text(g_doc, "cntDebug", number);
    snprintf(number, sizeof number, "%d", counts[1]);
    kuex_set_text(g_doc, "cntInfo", number);
    snprintf(number, sizeof number, "%d", counts[2]);
    kuex_set_text(g_doc, "cntWarn", number);
    snprintf(number, sizeof number, "%d", counts[3]);
    kuex_set_text(g_doc, "cntError", number);
    snprintf(number, sizeof number, "%d", (int)count);
    kuex_set_text(g_doc, "cntTotal", number);

    /* Newest first, at most KX_SHOWN_MAX lines, only the levels the Show filter lets through. */
    for (i = count; i > 0 && shown < KX_SHOWN_MAX; --i) {
        const KxMessage* message = &messages[i - 1];
        char* summary;
        if (level_rank(message->level) < min_rank) continue;
        summary = summarize(message->text ? message->text : "");
        text_append_str(&html, "<div class=\"line l-");
        append_escaped(&html, message->level);
        text_append_str(&html, "\"><span class=\"lv\">");
        append_escaped(&html, message->level);
        text_append_str(&html, "</span><span class=\"cat\">");
        append_escaped(&html, message->category);
        text_append_str(&html, "</span><span class=\"msg\">");
        append_escaped(&html, summary);
        text_append_str(&html, "</span><span class=\"ts\">");
        append_escaped(&html, message->time);
        text_append_str(&html, "</span></div>");
        free(summary);
        ++shown;
    }
    kuex_set_inner_html(g_doc, "output", html.data ? html.data : "<div class=\"empty\">Nothing to show.</div>");
done:
    free(signature.data);
    free(html.data);
    free_messages(messages, count);
}

static KuiCLogLevel record_level(const char* value) {
    if (str_is(value, "error")) return KUI_C_LOG_ERROR;
    if (str_is(value, "warn")) return KUI_C_LOG_WARN;
    if (str_is(value, "info")) return KUI_C_LOG_INFO;
    return KUI_C_LOG_DEBUG;
}

/* The buffer is written by the page script and by the engine, neither of which goes through the host, so the buffer is
 * read on a timer; the DevTools client count is refreshed with it. */
static void on_tick(void* user_data) {
    (void)user_data;
    render(0);
    render_devtools_state();
}

static void on_record_level(KuiEvent* event, void* user_data) {
    char value[32];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "recordLevel", value, sizeof value);
    kui_console_set_min_level(record_level(value));
}

static void on_show_level(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render(1);
}

static void on_mirror(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kui_console_set_stderr_output(control_checked("mirror"));
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    free(dispatch_command(k_clear_messages));
    render(1);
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

/* Appends text as the inside of a Lua double-quoted string literal. */
static void append_lua_escaped(KxText* out, const char* text, size_t length) {
    size_t i;
    for (i = 0; i < length; ++i) {
        const unsigned char c = (unsigned char)text[i];
        char piece[8];
        if (c == '\\' || c == '"') {
            piece[0] = '\\';
            piece[1] = (char)c;
            text_append(out, piece, 2);
        } else if (c < 0x20) {
            snprintf(piece, sizeof piece, "\\%03d", (int)c);
            text_append(out, piece, strlen(piece));
        } else {
            text_append(out, (const char*)&c, 1);
        }
    }
}

/* A Lua error raised by a page script: print it to stderr (what the runtime did) and log it as console.error with the
 * same text as the engine's default handler: "<error> (<source>:<line>)". */
static void on_script_error(const char* error, size_t error_len, const char* source, size_t source_len, int line,
                            void* user_data) {
    KxText code = {NULL, 0};
    char suffix[24];
    int success = 0;
    (void)user_data;
    fprintf(stderr, "[Lua] %.*s:%d: %.*s\n", (int)source_len, source, line, (int)error_len, error);
    text_append_str(&code, "console.error(\"");
    append_lua_escaped(&code, error, error_len);
    if (source_len > 0) {
        text_append_str(&code, " (");
        append_lua_escaped(&code, source, source_len);
        if (line > 0) {
            snprintf(suffix, sizeof suffix, ":%d", line);
            text_append_str(&code, suffix);
        }
        text_append_str(&code, ")");
    }
    text_append_str(&code, "\")");
    if (code.data) kui_script_engine_eval(g_script, code.data, code.length, "<console>", 0, &success, NULL, 0, NULL);
    free(code.data);
}

static int ready(const KuiCExampleHost* host) {
    int started = 0;
    KuiTimerId timer = 0;
    g_window = host->window;
    g_doc = host->document;

    /* F12 starts the DevTools server and opens it in the system browser. */
    kui_platform_set_f12_devtools_enabled(1);
    /* The console is off by default: switch it on and record from Info up (the engine's default level); a Debug message
     * is only recorded after "Record from" on the page is set to Debug. */
    kui_console_set_enabled(1);
    kui_console_set_min_level(KUI_C_LOG_INFO);
    kui_console_set_stderr_output(0);
    /* The C runtime's own handler prints script errors to stderr only. Replace it with one that also writes them to the
     * console buffer the way the engine's default handler does, so a Lua error from a page handler shows up in the list
     * like in the C++ original (the Go and Rust runners keep the engine's default). The C ABI has no direct console
     * write call, so the handler asks the script engine to run console.error(...). */
    g_script = host->script;
    kui_script_engine_set_error_handler(host->script, on_script_error, NULL);
    /* Port 0 = pick a free one; a server the runner already started (KUI_EXAMPLE_DEVTOOLS_PORT) is simply returned. */
    kui_window_start_devtools(g_window, 0, &started);

    render(1);
    render_devtools_state();
    if (kui_platform_set_interval(on_tick, NULL, 200, &timer) != KUI_OK) return 1;

    return kuex_on(g_doc, "recordLevel", "change", on_record_level, NULL) ||
           kuex_on(g_doc, "showLevel", "change", on_show_level, NULL) ||
           kuex_on(g_doc, "mirror", "change", on_mirror, NULL) ||
           kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_devtools_01_console_log",
    "KUI — Console Logging",
    800, 600,
    0,
    "native/devtools/01_console_log/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
