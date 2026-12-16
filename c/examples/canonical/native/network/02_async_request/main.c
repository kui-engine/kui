/* native/network/02_async_request (C version). Same page (examples/native/network/02_async_request/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): asynchronous HTTP GETs. Every
 * Send GET builds a fresh HTTP client (User-Agent "KUI native network example/1.0") and starts one GET with
 * fetch_async_on_main_thread(url, timeout) - the callback runs on the UI thread, so it can change the page directly, and the
 * window keeps responding while it waits. "Send x3" starts three requests (three clients) for the same address; Cancel (one
 * per row) cancels that request (cancel_all on its client); Cancel all cancels every request still in flight. The timeout box
 * (seconds; atof semantics: the longest numeric prefix, nothing parsable is 0; a value that is not above 0 means 15, above 60
 * means 60) is a parameter of fetch_async_on_main_thread. The request list is newest first and keeps at most 6 requests (when
 * it is full the oldest finished one is dropped; a request still in flight is never dropped): each row is #number, address,
 * state, elapsed time, [Cancel]. State: Pending (waiting; the elapsed time advances every 100 ms, seconds with one decimal) /
 * "<status code> . <bytes> B" (a response, any status code; 2xx green, other 1xx / 3xx / 4xx yellow, 5xx red) / Failed (cannot
 * connect, timeout ...; red) / Cancelled (the request ended with an error after Cancel was clicked; grey). The elapsed time of
 * a finished request is measured by the host with the platform's monotonic clock (milliseconds, rounded).
 * Below the list the response of the latest finished request is shown: the status line "#N . HTTP <code> . <bytes> bytes .
 * <content type>" / "#N . Request failed" / "#N . Cancelled", and the first 1800 bytes of the body ("(empty body)" when it is
 * empty, the error text for a failure, "The request was cancelled." for a cancel).
 * Each request keeps its client until the request falls out of the list (a callback never releases its own client).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_SHOWN_BODY_BYTES 1800
#define KX_MAX_REQUESTS 6
#define KX_TICK_MS 100
#define KX_NUM_CAP 48
#define KX_ATTR_CAP 16
#define KX_USER_AGENT "KUI native network example/1.0"

typedef enum { KX_PENDING, KX_DONE, KX_FAILED, KX_CANCELLED } KxPhase;

typedef struct {
    int id;
    char* url;
    KuiHttpClient* client; /* kept until the request falls out of the list */
    KxPhase phase;
    int code;
    size_t bytes;
    char* type;
    char* preview; /* the first KX_SHOWN_BODY_BYTES bytes of the body (may hold NUL bytes) */
    size_t preview_length;
    char* error;
    double start_ms;
    long ms;
    int cancel_requested;
} KxReq;

static KuiDocument* g_doc;
static KxReq** g_reqs; /* newest first */
static size_t g_count;
static size_t g_capacity;
static int g_next_id;
static int g_last_done; /* id of the latest finished request; 0 = none yet */

/* A growing NUL-terminated string (the list markup is built in one). */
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

static void text_append_int(KxText* text, long value) {
    char number[KX_NUM_CAP];
    snprintf(number, sizeof number, "%ld", value);
    text_append_str(text, number);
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

static char* dup_text(const char* text) {
    const size_t length = strlen(text);
    char* copy = (char*)malloc(length + 1);
    if (copy) memcpy(copy, text, length + 1);
    return copy;
}

/* The platform's monotonic clock in milliseconds (0 when it cannot be read). */
static double now_ms(void) {
    double now = 0.0;
    if (kui_platform_now(&now) != KUI_OK) return 0.0;
    return now;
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

static KxReq* find_req(int id) {
    size_t i;
    for (i = 0; i < g_count; ++i) {
        if (g_reqs[i]->id == id) return g_reqs[i];
    }
    return NULL;
}

/* Releases a request and its client (only called for a request that has finished, so nothing is in flight). */
static void free_req(KxReq* req) {
    if (!req) return;
    if (req->client) kui_http_client_release(req->client);
    free(req->url);
    free(req->type);
    free(req->preview);
    free(req->error);
    free(req);
}

/* Puts the request at the front of the list. */
static int push_front(KxReq* req) {
    if (g_count == g_capacity) {
        const size_t wanted = g_capacity ? g_capacity * 2 : 8;
        KxReq** grown = (KxReq**)realloc(g_reqs, wanted * sizeof *g_reqs);
        if (!grown) return 0;
        g_reqs = grown;
        g_capacity = wanted;
    }
    memmove(&g_reqs[1], &g_reqs[0], g_count * sizeof *g_reqs);
    g_reqs[0] = req;
    ++g_count;
    return 1;
}

static const char* phase_class(const KxReq* req) {
    switch (req->phase) {
        case KX_PENDING: return "pending";
        case KX_CANCELLED: return "cancelled";
        case KX_FAILED: return "bad";
        case KX_DONE:
            if (req->code >= 200 && req->code < 300) return "ok";
            return req->code >= 500 && req->code < 600 ? "bad" : "warn";
    }
    return "";
}

static void state_text(const KxReq* req, char* out, size_t capacity) {
    switch (req->phase) {
        case KX_PENDING: snprintf(out, capacity, "Pending"); break;
        case KX_CANCELLED: snprintf(out, capacity, "Cancelled"); break;
        case KX_FAILED: snprintf(out, capacity, "Failed"); break;
        case KX_DONE: snprintf(out, capacity, "%d \xC2\xB7 %zu B", req->code, req->bytes); break;
    }
}

static void time_text(const KxReq* req, char* out, size_t capacity) {
    if (req->phase == KX_PENDING) snprintf(out, capacity, "%.1f s", (now_ms() - req->start_ms) / 1000.0);
    else snprintf(out, capacity, "%ld ms", req->ms);
}

static void render_summary(void) {
    int pending = 0, done = 0, failed = 0, cancelled = 0;
    char text[192];
    size_t i;
    for (i = 0; i < g_count; ++i) {
        const KxPhase phase = g_reqs[i]->phase;
        if (phase == KX_PENDING) ++pending;
        else if (phase == KX_DONE) ++done;
        else if (phase == KX_FAILED) ++failed;
        else ++cancelled;
    }
    snprintf(text, sizeof text, "%zu requests \xC2\xB7 %d pending \xC2\xB7 %d done \xC2\xB7 %d failed \xC2\xB7 %d cancelled",
             g_count, pending, done, failed, cancelled);
    kuex_set_text(g_doc, "summary", text);
}

/* The whole list is rewritten (only when a request is added or changes state; the elapsed time of a pending row is changed
 * by the timer alone, so a Cancel button is never redrawn under the pointer). */
static void render_requests(void) {
    KxText html;
    size_t i;
    memset(&html, 0, sizeof html);
    for (i = 0; i < g_count; ++i) {
        const KxReq* req = g_reqs[i];
        char state[KX_NUM_CAP * 2];
        char elapsed[KX_NUM_CAP];
        state_text(req, state, sizeof state);
        time_text(req, elapsed, sizeof elapsed);
        text_append_str(&html, "<div class=\"req ");
        text_append_str(&html, phase_class(req));
        text_append_str(&html, "\" id=\"req");
        text_append_int(&html, req->id);
        text_append_str(&html, "\"><span class=\"rid\">#");
        text_append_int(&html, req->id);
        text_append_str(&html, "</span><span class=\"rurl\">");
        text_append_escaped(&html, req->url);
        text_append_str(&html, "</span><span class=\"rstate\">");
        text_append_str(&html, state);
        text_append_str(&html, "</span><span class=\"rtime\" id=\"rt");
        text_append_int(&html, req->id);
        text_append_str(&html, "\">");
        text_append_str(&html, elapsed);
        text_append_str(&html, "</span>");
        if (req->phase == KX_PENDING) {
            text_append_str(&html, "<button class=\"kx-btn kx-btn-sm cancel\" type=\"button\" data-id=\"");
            text_append_int(&html, req->id);
            text_append_str(&html, "\">Cancel</button>");
        }
        text_append_str(&html, "</div>");
    }
    if (g_count == 0) text_append_str(&html, "<p class=\"empty\">No requests yet.</p>");
    if (!html.failed && html.data) kuex_set_inner_html(g_doc, "requests", html.data);
    free(html.data);
    render_summary();
}

/* The latest finished request: the status line and the first KX_SHOWN_BODY_BYTES of the body (or the error text). */
static void render_detail(void) {
    const KxReq* req = find_req(g_last_done);
    KxText line;
    if (!req) return; /* none yet, or it has fallen out of the list */
    memset(&line, 0, sizeof line);
    text_append_str(&line, "#");
    text_append_int(&line, req->id);
    text_append_str(&line, " \xC2\xB7 ");
    if (req->phase == KX_DONE) {
        text_append_str(&line, "HTTP ");
        text_append_int(&line, req->code);
        text_append_str(&line, " \xC2\xB7 ");
        text_append_int(&line, (long)req->bytes);
        text_append_str(&line, " bytes \xC2\xB7 ");
        text_append_str(&line, req->type ? req->type : "");
        if (!line.failed && line.data) kuex_set_text(g_doc, "detailLine", line.data);
        if (req->bytes == 0) kuex_set_text(g_doc, "response", "(empty body)");
        else if (req->preview) set_text_bytes("response", req->preview, req->preview_length);
    } else if (req->phase == KX_FAILED) {
        text_append_str(&line, "Request failed");
        if (!line.failed && line.data) kuex_set_text(g_doc, "detailLine", line.data);
        kuex_set_text(g_doc, "response", req->error ? req->error : "");
    } else {
        text_append_str(&line, "Cancelled");
        if (!line.failed && line.data) kuex_set_text(g_doc, "detailLine", line.data);
        kuex_set_text(g_doc, "response", "The request was cancelled.");
    }
    free(line.data);
}

/* The response of a request, on the UI thread. It owns the response handle: everything is read first, then the handle is
 * released, then the page is redrawn. */
static void on_response(KuiHttpResponse* response, void* user_data) {
    const int id = (int)(uintptr_t)user_data;
    KxReq* req;
    char* error;
    if (!response) return; /* out of memory, or the platform is shutting down: nothing may touch the page */
    req = find_req(id);
    if (!req) { /* already pushed out of the list */
        kui_http_response_release(response);
        return;
    }
    req->ms = lround(now_ms() - req->start_ms);
    error = response_string(kui_http_response_get_error, response);
    if (error && error[0]) {
        req->phase = req->cancel_requested ? KX_CANCELLED : KX_FAILED;
        free(req->error);
        req->error = error;
        error = NULL;
    } else {
        size_t length = 0, count;
        int code = 0;
        kui_http_response_get_status(response, &code);
        kui_http_response_get_body(response, NULL, 0, &length);
        req->phase = KX_DONE;
        req->code = code;
        req->bytes = length;
        free(req->type);
        req->type = response_string(kui_http_response_get_content_type, response);
        free(req->preview);
        req->preview = NULL;
        req->preview_length = 0;
        /* Only the first KX_SHOWN_BODY_BYTES are kept; the byte count is the whole body. A longer body fills the buffer and
         * reports BUFFER_TOO_SMALL: that is the cut we want. */
        count = length < KX_SHOWN_BODY_BYTES ? length : KX_SHOWN_BODY_BYTES;
        if (count > 0) {
            char* shown = (char*)malloc(count + 1);
            if (shown) {
                kui_http_response_get_body(response, (uint8_t*)shown, count + 1, NULL);
                shown[count] = '\0';
                req->preview = shown;
                req->preview_length = count;
            }
        }
    }
    free(error);
    kui_http_response_release(response);
    g_last_done = id;
    render_requests();
    render_detail();
}

/* Atof: the longest numeric prefix ("10abc" is 10, "abc" is 0). Not above 0 (or not a number) means 15; above 60 means 60. */
static double timeout_seconds(void) {
    char* text = control_value("timeout");
    double timeout = text ? atof(text) : 0.0;
    free(text);
    if (!(timeout > 0)) timeout = 15.0;
    if (timeout > 60.0) timeout = 60.0;
    return timeout;
}

static void start_request(const char* url, double timeout) {
    KxReq* req = (KxReq*)calloc(1, sizeof *req);
    const char* failure = NULL;
    if (!req) return;
    req->id = ++g_next_id;
    req->url = dup_text(url);
    if (!req->url) {
        free(req);
        return;
    }
    if (kui_http_client_create(&req->client) != KUI_OK) req->client = NULL;
    if (req->client) kui_http_client_set_user_agent(req->client, KX_USER_AGENT, 0);
    req->start_ms = now_ms();
    if (!push_front(req)) {
        free_req(req);
        return;
    }
    /* Full: the oldest finished request is dropped (with its client); one still in flight is not, so the list can briefly
     * hold more than KX_MAX_REQUESTS. */
    while (g_count > KX_MAX_REQUESTS && g_reqs[g_count - 1]->phase != KX_PENDING) {
        free_req(g_reqs[g_count - 1]);
        --g_count;
    }
    if (!req->client) {
        failure = "Could not create an HTTP client";
    } else if (kui_http_client_fetch_async_on_main_thread(req->client, req->url, 0, timeout, on_response,
                                                          (void*)(uintptr_t)req->id) != KUI_OK) {
        failure = "Could not start the request";
    }
    if (failure) { /* the master's C++ call cannot report this; the request is shown as failed instead of waiting forever */
        req->phase = KX_FAILED;
        req->error = dup_text(failure);
        req->ms = lround(now_ms() - req->start_ms);
        g_last_done = req->id;
    }
    render_requests();
    if (failure) render_detail();
}

/* Only for a request still in flight: remember that Cancel was asked, then cancel its client. The state changes when the
 * callback arrives (the request ends with an error), not here. */
static void cancel_request(int id) {
    KxReq* req = find_req(id);
    if (!req || req->phase != KX_PENDING) return;
    req->cancel_requested = 1;
    if (req->client) kui_http_client_cancel_all(req->client);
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

static void on_send(KuiEvent* event, void* user_data) {
    char* url = control_value("url");
    (void)event;
    (void)user_data;
    if (!url) return;
    start_request(url, timeout_seconds());
    free(url);
}

static void on_send_many(KuiEvent* event, void* user_data) {
    char* url = control_value("url");
    double timeout;
    int i;
    (void)event;
    (void)user_data;
    if (!url) return;
    timeout = timeout_seconds();
    for (i = 0; i < 3; ++i) start_request(url, timeout);
    free(url);
}

static void on_cancel_all(KuiEvent* event, void* user_data) {
    size_t i;
    (void)event;
    (void)user_data;
    /* cancel_request never changes the list (the states change in the callbacks), so walking it by index is safe. */
    for (i = 0; i < g_count; ++i) cancel_request(g_reqs[i]->id);
}

/* A click on the list (event delegation): the nearest button.cancel carries the request number in data-id. */
static void on_requests_click(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)user_data;
    if (!closest_attr(event, "button.cancel", "data-id", value, sizeof value)) return;
    cancel_request(atoi(value));
}

/* The resident timer: only the elapsed-time text of each pending row changes (the list is not redrawn). */
static void on_tick(void* user_data) {
    size_t i;
    (void)user_data;
    for (i = 0; i < g_count; ++i) {
        const KxReq* req = g_reqs[i];
        char id[KX_NUM_CAP];
        char elapsed[KX_NUM_CAP];
        if (req->phase != KX_PENDING) continue;
        snprintf(id, sizeof id, "rt%d", req->id);
        time_text(req, elapsed, sizeof elapsed);
        kuex_set_text(g_doc, id, elapsed);
    }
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
    if (kuex_on(g_doc, "sendMany", "click", on_send_many, NULL)) return 1;
    if (kuex_on(g_doc, "cancelAll", "click", on_cancel_all, NULL)) return 1;
    if (kuex_on(g_doc, "requests", "click", on_requests_click, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    /* The timer stays for the whole run: while nothing is pending, a tick does nothing. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_network_02_async_request",
    "KUI — Async HTTP Request",
    800, 600,
    0,
    "native/network/02_async_request/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
