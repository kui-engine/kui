/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/05_custom_element/main.c; edit that file, not this copy. */
/* KUI Quick Start - Custom Element (C version of examples/quickstart/05_custom_element/main.cpp).
 *
 * No window: define the custom element <x-counter> (observing its `value` attribute) before the page that ships beside
 * the program (assets/quickstart/05_custom_element/page.html) is loaded. The parser creates <x-counter> from the
 * definition and connects it (connected callback); the host changes `value` once (one attributeChanged callback) and
 * a second, unobserved attribute (no callback). What the callbacks saw goes into the page's log and is printed.
 * Exit code 0 on success, 1 on a failed call or wrong callback counts, 2 when the page is missing.
 * Every printed line is the same in the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; callbacks are plain functions with a user_data pointer. The source is pure ASCII
 * so it compiles under any code page. */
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

/* The page ships beside the program: <exe dir>/assets/quickstart/05_custom_element/page.html. */
static const char* kPage = "assets/quickstart/05_custom_element/page.html";

/* What the callbacks saw. The callbacks only record; the host changes the DOM outside of them. */
typedef struct Seen {
    int connected;
    int changed;
    char log[512];
} Seen;

static void append(Seen* seen, const char* line) {
    size_t used = strlen(seen->log);
    snprintf(seen->log + used, sizeof seen->log - used, "%s", line);
}

static void on_connected(KuiElement* element, void* user_data) {
    Seen* seen = (Seen*)user_data;
    (void)element;
    ++seen->connected;
    append(seen, "connected\n");
}

/* Strings arrive as pointer + length and are only valid during the call. */
static void on_attribute_changed(KuiElement* element, const char* name, size_t name_len, const char* old_value,
                                 size_t old_len, const char* new_value, size_t new_len, void* user_data) {
    Seen* seen = (Seen*)user_data;
    char line[160];
    (void)element;
    (void)old_value;
    (void)old_len;
    ++seen->changed;
    snprintf(line, sizeof line, "attributeChanged %.*s = %.*s\n", (int)name_len, name, (int)new_len,
             new_value ? new_value : "");
    append(seen, line);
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

static int run(const char* dir) {
    static Seen seen; /* outlives the document, so the callbacks never see a dead pointer */
    const char* observed[] = {"value"};
    KuiCCustomElementCallbacks callbacks;
    KuiDocument* doc = NULL;
    KuiElement* counter = NULL;
    KuiElement* log = NULL;
    char value[64];
    char text[96];
    size_t len = 0;

    CHECK(kui_document_create(&doc));

    /* Define before the page loads: the parser creates <x-counter> from this definition and connects it.
     * Only the observed attributes trigger attribute_changed. */
    memset(&callbacks, 0, sizeof callbacks);
    callbacks.connected = on_connected;
    callbacks.attribute_changed = on_attribute_changed;
    callbacks.observed_attributes = observed;
    callbacks.observed_attribute_count = 1;
    callbacks.user_data = &seen;
    CHECK(kui_document_define_custom_element(doc, "x-counter", 0, &callbacks));
    if (load_page(doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        kui_document_release(doc);
        return 2;
    }
    printf("page loaded: %s\n", kPage);

    if (kui_document_get_element_by_id(doc, "counter", 0, &counter) != KUI_OK ||
        kui_document_get_element_by_id(doc, "log", 0, &log) != KUI_OK) {
        fprintf(stderr, "FAILED: page.html has no #counter / #log\n");
        return 1;
    }
    CHECK(kui_element_set_attribute(counter, "value", 0, "42", 0));
    CHECK(kui_element_set_attribute(counter, "title", 0, "not observed", 0)); /* not observed: no callback */
    CHECK(kui_element_get_attribute(counter, "value", 0, value, sizeof value, &len));
    snprintf(text, sizeof text, "value = %s", value);
    CHECK(kui_element_set_text_content(counter, text, 0));
    CHECK(kui_element_set_text_content(log, seen.log, 0));

    printf("%s", seen.log);
    printf("connected=%d attribute_changed=%d\n", seen.connected, seen.changed);
    kui_element_release(log);
    kui_element_release(counter);
    kui_document_release(doc);
    if (seen.connected != 1 || seen.changed != 1) return 1;
    printf("PASS\n");
    return 0;
}

int main(int argc, char** argv) {
    char dir[4096];
    (void)argc;
    program_dir(argv[0], dir, sizeof dir);
    return run(dir);
}
