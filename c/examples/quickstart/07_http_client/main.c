/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/07_http_client/main.c; edit that file, not this copy. */
/* KUI Quick Start - HTTP Client (C version of examples/quickstart/07_http_client/main.cpp).
 *
 * No window: create an HTTP client and set its User-Agent. Only with a URL on the command line does it make one
 * synchronous GET and write the status, the content type and the first line of the body into the page that ships
 * beside the program (assets/quickstart/07_http_client/page.html, loaded into a document) -- by default nothing goes
 * online. Exit code 0 without a URL or when a response arrived (any status), 1 when the transfer failed (cannot
 * connect, timeout) or a call failed, 2 when the page is missing.
 * Every printed line is the same in the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only. A transfer failure is not a status code: the call succeeds and the response
 * carries an error text (status 0). The source is pure ASCII so it compiles under any code page. */
#include <kui_c.h>

#include <stdio.h>
#include <string.h>

#define CHECK(expr)                                                                      \
    do {                                                                                 \
        KuiStatus status_ = (expr);                                                      \
        if (status_ != KUI_OK) {                                                         \
            fprintf(stderr, "FAILED: %s -> %s\n", #expr, kui_status_message(status_));  \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

/* The page ships beside the program: <exe dir>/assets/quickstart/07_http_client/page.html. */
static const char* kPage = "assets/quickstart/07_http_client/page.html";

static KuiDocument* g_doc;

static void set_text(const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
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

/* One synchronous GET; prints and shows the response. Returns 0 when a response arrived, 1 otherwise. */
static int fetch(KuiHttpClient* client, const char* url) {
    KuiHttpResponse* response = NULL;
    char error[512];
    char type[256];
    char text[600];
    char head[61]; /* the first line of the body, at most 60 bytes */
    size_t len = 0;
    size_t body_len = 0;
    size_t i;
    int status = 0;

    set_text("url", url);
    CHECK(kui_http_client_fetch_sync(client, url, 0, 10.0, &response)); /* blocks until a response or 10 s */
    error[0] = '\0';
    CHECK(kui_http_response_get_error(response, error, sizeof error, &len));
    if (error[0] != '\0') {
        snprintf(text, sizeof text, "failed: %s", error);
        set_text("status", text);
        printf("HTTP request failed: %s\n", error);
        kui_http_response_release(response);
        return 1;
    }
    CHECK(kui_http_response_get_status(response, &status));
    type[0] = '\0';
    CHECK(kui_http_response_get_content_type(response, type, sizeof type, &len));
    /* Body: ask for its length, then read the start. A buffer shorter than the body reports KUI_ERR_BUFFER_TOO_SMALL
     * but still receives the start (NUL-terminated), which is all this needs. */
    CHECK(kui_http_response_get_body(response, NULL, 0, &body_len));
    head[0] = '\0';
    kui_http_response_get_body(response, (uint8_t*)head, sizeof head, &len);
    for (i = 0; head[i] != '\0' && head[i] != '\n'; ++i) {
    }
    head[i] = '\0';

    snprintf(text, sizeof text, "%d", status);
    set_text("status", text);
    set_text("type", type);
    set_text("body", head);
    printf("HTTP status: %d\n", status);
    printf("Content-Type: %s\n", type);
    printf("Body bytes: %u\n", (unsigned)body_len);
    printf("Body starts with: %s\n", head);
    kui_http_response_release(response);
    return 0;
}

static int run(const char* dir, int argc, char** argv) {
    KuiHttpClient* client = NULL;
    int code = 0;

    CHECK(kui_document_create(&g_doc));
    if (load_page(g_doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        kui_document_release(g_doc);
        return 2;
    }
    printf("page loaded: %s\n", kPage);

    CHECK(kui_http_client_create(&client));
    CHECK(kui_http_client_set_user_agent(client, "kui-quickstart/1.0", 0)); /* sent with every request of this client */
    if (argc < 2) {
        set_text("status", "not requested");
        printf("HTTP client ready. Pass a URL to fetch it.\n");
    } else {
        code = fetch(client, argv[1]);
    }
    kui_http_client_release(client);
    kui_document_release(g_doc);
    if (code != 0) return code;
    printf("PASS\n");
    return 0;
}

int main(int argc, char** argv) {
    char dir[4096];
    program_dir(argv[0], dir, sizeof dir);
    return run(dir, argc, argv);
}
