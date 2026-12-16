/* native/network/01_http_fetch (C version). Same page (examples/native/network/01_http_fetch/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a synchronous HTTP GET. Send GET reads the
 * live value of the address box (what the user typed, not the value attribute) and of the timeout box (seconds; atof
 * semantics: the longest numeric prefix, nothing parsable is 0; a value that is not above 0 means 10, above 60 means 60),
 * builds a fresh HTTP client (User-Agent "KUI native network example/1.0") and calls fetch_sync(url, timeout) - it blocks
 * until the response is back or the timeout runs out, and the window is frozen meanwhile (so there is no "waiting" picture).
 * A response (any status code) shows the tag "HTTP <code>" (2xx green, 1xx / 3xx blue, 4xx yellow, 5xx red), the status line
 * "<kind> . <bytes> bytes . <content type>" (Informational / Success / Redirect / Client error / Server error) and the first
 * 1800 bytes of the body ("(empty body)" when it is empty). A failure (cannot connect, timeout ...) shows a red tag "Failed",
 * the status line "Request failed" and the error text where the body goes. The elapsed time is measured by the host with the
 * platform's monotonic clock (milliseconds, rounded). The history below keeps the last 5 requests, newest first:
 * #number, address, status code (or failed), elapsed time.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_SHOWN_BODY_BYTES 1800
#define KX_MAX_HISTORY 5
#define KX_NUM_CAP 48
#define KX_ATTR_CAP 16

typedef struct {
    int seq;
    char* url; /* owned by the history */
    char result[KX_NUM_CAP]; /* "200", "failed" ... */
    const char* cls; /* h-ok / h-warn / h-bad */
    long ms;
} KxEntry;

static KuiDocument* g_doc;
static KxEntry g_history[KX_MAX_HISTORY]; /* newest first */
static int g_history_count;
static int g_seq;

/* A growing NUL-terminated string (the history markup is built in one). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxText;

static void text_append(KxText* text, const char* chunk, size_t length) {
    if (text->failed) return;
    if (text->length + length + 1 > text->capacity) {
        size_t wanted = text->capacity ? text->capacity : 256;
        char* grown;
        while (wanted < text->length + length + 1) wanted *= 2;
        grown = (char*)realloc(text->data, wanted);
        if (!grown) {
            text->failed = 1;
            return;
        }
        text->data = grown;
        text->capacity = wanted;
    }
    memcpy(text->data + text->length, chunk, length);
    text->length += length;
    text->data[text->length] = '\0';
}

static void text_append_str(KxText* text, const char* chunk) {
    text_append(text, chunk, strlen(chunk));
}

/* The four replacements the master's escapeHtml makes: & < > ". */
static void text_append_escaped(KxText* text, const char* chunk) {
    for (; *chunk; ++chunk) {
        if (*chunk == '&') text_append_str(text, "&amp;");
        else if (*chunk == '<') text_append_str(text, "&lt;");
        else if (*chunk == '>') text_append_str(text, "&gt;");
        else if (*chunk == '"') text_append_str(text, "&quot;");
        else text_append(text, chunk, 1);
    }
}

/* textContent from `length` bytes (the body may hold NUL bytes; length 0 would mean "NUL-terminated" in the API). */
static void set_text_bytes(const char* id, const char* text, size_t length) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_text_content(element, text, length);
    kui_element_release(element);
}

/* The live value of a form control as a malloc'd string ("" when it has none); NULL only when memory runs out. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* value = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    if (!value) {
        value = (char*)malloc(1);
        if (value) value[0] = '\0';
    }
    return value;
}

typedef KuiStatus (*KxResponseStringFn)(KuiHttpResponse*, char*, size_t, size_t*);

/* A response string (error text, content type) of any length, malloc'd; NULL on failure. */
static char* response_string(KxResponseStringFn read, KuiHttpResponse* response) {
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

/* The history, newest first, at most KX_MAX_HISTORY entries: the oldest one falls out. */
static void push_history(const KxEntry* entry) {
    if (g_history_count == KX_MAX_HISTORY) {
        free(g_history[KX_MAX_HISTORY - 1].url);
        --g_history_count;
    }
    memmove(&g_history[1], &g_history[0], (size_t)g_history_count * sizeof g_history[0]);
    g_history[0] = *entry;
    ++g_history_count;
}

/* The whole #history is rewritten from the entries (innerHTML). */
static void render_history(void) {
    KxText html;
    char number[KX_NUM_CAP];
    int i;
    memset(&html, 0, sizeof html);
    for (i = 0; i < g_history_count; ++i) {
        const KxEntry* entry = &g_history[i];
        text_append_str(&html, "<div class=\"h-row\"><span class=\"h-n\">#");
        snprintf(number, sizeof number, "%d", entry->seq);
        text_append_str(&html, number);
        text_append_str(&html, "</span><span class=\"h-url\">");
        text_append_escaped(&html, entry->url);
        text_append_str(&html, "</span><span class=\"h-res ");
        text_append_str(&html, entry->cls);
        text_append_str(&html, "\">");
        text_append_str(&html, entry->result);
        text_append_str(&html, "</span><span class=\"h-ms\">");
        snprintf(number, sizeof number, "%ld", entry->ms);
        text_append_str(&html, number);
        text_append_str(&html, " ms</span></div>");
    }
    if (!html.failed && html.data) kuex_set_inner_html(g_doc, "history", html.data);
    free(html.data);
}

/* A failed request: red tag, "Request failed", the error text where the body goes. */
static void show_failure(const char* error, KxEntry* entry) {
    kuex_set_class(g_doc, "badge", "kx-tag kx-tag-danger");
    kuex_set_text(g_doc, "badge", "Failed");
    kuex_set_text(g_doc, "line", "Request failed");
    kuex_set_text(g_doc, "response", error);
    snprintf(entry->result, sizeof entry->result, "failed");
    entry->cls = "h-bad";
}

/* A response (any status code): the tag by status class, the status line, the first KX_SHOWN_BODY_BYTES of the body. */
static void show_response(KuiHttpResponse* response, KxEntry* entry) {
    const char* kind = "Unknown";
    const char* tag = "kx-tag";
    char* type = response_string(kui_http_response_get_content_type, response);
    char label[KX_NUM_CAP];
    char* line;
    char* shown;
    size_t length = 0, count, line_capacity;
    int code = 0;

    kui_http_response_get_status(response, &code);
    entry->cls = "h-warn";
    if (code >= 100 && code < 200) {
        kind = "Informational";
        tag = "kx-tag kx-tag-info";
    } else if (code >= 200 && code < 300) {
        kind = "Success";
        tag = "kx-tag kx-tag-success";
        entry->cls = "h-ok";
    } else if (code >= 300 && code < 400) {
        kind = "Redirect";
        tag = "kx-tag kx-tag-info";
    } else if (code >= 400 && code < 500) {
        kind = "Client error";
        tag = "kx-tag kx-tag-warning";
    } else if (code >= 500 && code < 600) {
        kind = "Server error";
        tag = "kx-tag kx-tag-danger";
        entry->cls = "h-bad";
    }
    kuex_set_class(g_doc, "badge", tag);
    snprintf(label, sizeof label, "HTTP %d", code);
    kuex_set_text(g_doc, "badge", label);

    kui_http_response_get_body(response, NULL, 0, &length);
    line_capacity = strlen(kind) + (type ? strlen(type) : 0) + 64;
    line = (char*)malloc(line_capacity);
    if (line) {
        snprintf(line, line_capacity, "%s \xC2\xB7 %zu bytes \xC2\xB7 %s", kind, length, type ? type : "");
        kuex_set_text(g_doc, "line", line);
        free(line);
    }
    free(type);

    /* Only the first KX_SHOWN_BODY_BYTES are shown; the byte count in the status line is the whole body. */
    count = length < KX_SHOWN_BODY_BYTES ? length : KX_SHOWN_BODY_BYTES;
    if (count == 0) {
        kuex_set_text(g_doc, "response", "(empty body)");
    } else {
        shown = (char*)malloc(count + 1);
        if (shown) {
            /* A longer body fills the buffer and reports BUFFER_TOO_SMALL: that is the cut we want. */
            kui_http_response_get_body(response, (uint8_t*)shown, count + 1, NULL);
            shown[count] = '\0';
            set_text_bytes("response", shown, count);
            free(shown);
        }
    }
    snprintf(entry->result, sizeof entry->result, "%d", code);
}

static void on_send(KuiEvent* event, void* user_data) {
    char* url = control_value("url");
    char* timeout_text = control_value("timeout");
    double timeout;
    double started = 0.0, finished = 0.0;
    KuiHttpClient* client = NULL;
    KuiHttpResponse* response = NULL;
    KxEntry entry;
    char* error;
    char elapsed[KX_NUM_CAP];
    long ms;
    (void)event;
    (void)user_data;
    if (!url || !timeout_text) {
        free(url);
        free(timeout_text);
        return;
    }
    /* atof: the longest numeric prefix ("10abc" is 10, "abc" is 0). Not above 0 (or not a number) means 10; above 60 means 60. */
    timeout = atof(timeout_text);
    free(timeout_text);
    if (!(timeout > 0)) timeout = 10.0;
    if (timeout > 60.0) timeout = 60.0;

    if (kui_http_client_create(&client) != KUI_OK) client = NULL;
    if (client) kui_http_client_set_user_agent(client, "KUI native network example/1.0", 0);
    (void)kui_platform_now(&started);
    /* Blocking: the window is frozen right here until the response is back or the timeout runs out. */
    if (client && kui_http_client_fetch_sync(client, url, 0, timeout, &response) != KUI_OK) {
        if (response) kui_http_response_release(response);
        response = NULL;
    }
    (void)kui_platform_now(&finished);
    ms = lround(finished - started);

    memset(&entry, 0, sizeof entry);
    entry.seq = ++g_seq;
    entry.url = url; /* the history owns it from here on */
    entry.ms = ms;
    error = response ? response_string(kui_http_response_get_error, response) : NULL;
    if (!response) show_failure(client ? "Could not complete the request" : "Could not create an HTTP client", &entry);
    else if (error && error[0]) show_failure(error, &entry);
    else show_response(response, &entry);
    free(error);
    snprintf(elapsed, sizeof elapsed, "%ld ms", ms);
    kuex_set_text(g_doc, "elapsed", elapsed);
    push_history(&entry);
    render_history();
    if (response) kui_http_response_release(response);
    if (client) kui_http_client_release(client);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[KX_ATTR_CAP];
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
    if (kuex_on(g_doc, "send", "click", on_send, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_network_01_http_fetch",
    "KUI — HTTP Fetch",
    800, 600,
    0,
    "native/network/01_http_fetch/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
