/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/01_dom_basics/main.c; edit that file, not this copy. */
/* KUI Quick Start - DOM Basics (C version of examples/quickstart/01_dom_basics/main.cpp).
 *
 * No window: load the page that ships beside the program (assets/quickstart/01_dom_basics/page.html) into a
 * document, look elements up, read and change text / attributes / an inline style, add, dispatch and remove an
 * event listener, and print what it sees. Exit code 0 on success, 1 on a failed call, 2 when the page is missing.
 * Every printed line is the same in the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only: no CRT, compiler or C++ standard requirement. Every call returns a status;
 * strings come back through caller-owned buffers (pass NULL / 0 first to ask for the length when it is unknown --
 * the short strings here fit a fixed buffer). The source is pure ASCII so it compiles under any code page. */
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

/* The page ships beside the program: <exe dir>/assets/quickstart/01_dom_basics/page.html. */
static const char* kPage = "assets/quickstart/01_dom_basics/page.html";

/* Listeners are plain functions; state reaches them through user_data. The KuiEvent* is only valid during the call. */
static void on_click(KuiEvent* event, void* user_data) {
    int* clicks = (int*)user_data;
    char type[32];
    size_t len = 0;
    ++*clicks;
    if (kui_event_get_type(event, type, sizeof type, &len) != KUI_OK) type[0] = '\0';
    printf("listener: %s #%d\n", type, *clicks);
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
    KuiDocument* doc = NULL;
    KuiElement* title = NULL;
    KuiElement* message = NULL;
    KuiListenerId id = 0;
    char text[256];
    size_t len = 0;
    int has = 0;
    int clicks = 0;

    CHECK(kui_document_create(&doc));
    if (load_page(doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        kui_document_release(doc);
        return 2;
    }
    printf("page loaded: %s\n", kPage);

    /* Look elements up: each lookup hands back a counted handle that has to be released. */
    if (kui_document_get_element_by_id(doc, "title", 0, &title) != KUI_OK ||
        kui_document_get_element_by_id(doc, "message", 0, &message) != KUI_OK) {
        fprintf(stderr, "FAILED: page.html has no #title / #message\n");
        return 1;
    }
    CHECK(kui_element_get_text_content(title, text, sizeof text, &len));
    printf("#title text: %s\n", text);

    /* Attributes: read one that exists; ask has_attribute about one that does not (reading it gives KUI_ERR_NOT_FOUND). */
    CHECK(kui_element_get_attribute(title, "class", 0, text, sizeof text, &len));
    printf("#title class: %s\n", text);
    CHECK(kui_element_has_attribute(title, "data-missing", 0, &has));
    printf("#title has data-missing: %s\n", has ? "yes" : "no");

    /* Change text and attributes, then read them back. */
    CHECK(kui_element_set_text_content(title, "Hello from KUI", 0));
    CHECK(kui_element_set_attribute(title, "data-step", 0, "changed", 0));
    CHECK(kui_element_set_text_content(message, "Changed by the program", 0));
    CHECK(kui_element_get_text_content(title, text, sizeof text, &len));
    printf("#title text now: %s\n", text);
    CHECK(kui_element_get_attribute(title, "data-step", 0, text, sizeof text, &len));
    printf("#title data-step: %s\n", text);
    CHECK(kui_element_get_text_content(message, text, sizeof text, &len));
    printf("#message text now: %s\n", text);

    /* Inline style: set one declaration and read it back (the inline declaration, not the computed style). A length
     * comes back as written; a colour would come back in a normalised spelling, so this uses a length. */
    CHECK(kui_element_set_style_property(message, "padding-left", 0, "12px", 0, 0));
    CHECK(kui_element_get_style_property(message, "padding-left", 0, text, sizeof text, &len));
    printf("#message inline padding-left: %s\n", text);

    /* Events: add a listener, dispatch click twice, remove it (removal needs the event name and the id), dispatch again. */
    CHECK(kui_element_add_event_listener(title, "click", 0, on_click, &clicks, &id));
    CHECK(kui_element_dispatch_event(title, "click", 0, 1, 1, NULL));
    CHECK(kui_element_dispatch_event(title, "click", 0, 1, 1, NULL));
    printf("click listener calls: %d\n", clicks);
    CHECK(kui_element_remove_event_listener(title, "click", 0, id));
    CHECK(kui_element_dispatch_event(title, "click", 0, 1, 1, NULL));
    printf("after removal: %d\n", clicks);

    kui_element_release(message);
    kui_element_release(title);
    kui_document_release(doc);
    printf("PASS\n");
    return clicks == 2 ? 0 : 1;
}

int main(int argc, char** argv) {
    char dir[4096];
    (void)argc;
    program_dir(argv[0], dir, sizeof dir);
    return run(dir);
}
