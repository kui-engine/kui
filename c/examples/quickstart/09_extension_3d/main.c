/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/09_extension_3d/main.c; edit that file, not this copy. */
/* KUI Quick Start - 3D Extension (C version of examples/quickstart/09_extension_3d/main.cpp).
 *
 * No window: load the DOM element extensions from a directory, check that <kui-3d-view> (provided by the 3D
 * extension) is available, write the result into the page that ships beside the program
 * (assets/quickstart/09_extension_3d/page.html) and print it. Exit code 0 when <kui-3d-view> is available, 1 when it
 * is not (or a call failed), 2 when the page is missing. The directory defaults to the program's own (the SDK packages
 * put kui_ext_3d and its procedural_pbr.filamat there); the first command-line argument picks another one.
 * Every printed line is the same in the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; the source is pure ASCII so it compiles under any code page. */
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

/* The page ships beside the program: <exe dir>/assets/quickstart/09_extension_3d/page.html. */
static const char* kPage = "assets/quickstart/09_extension_3d/page.html";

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

/* The page is there when it can be opened. */
static int page_exists(const char* dir) {
    char path[4096 + 64];
    FILE* file;
    snprintf(path, sizeof path, "%s%s", dir, kPage);
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* fopen: only checks that the file opens */
#endif
    file = fopen(path, "rb");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (file) fclose(file);
    return file != NULL;
}

static void set_text(KuiDocument* doc, const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
}

static int run(const char* dir, const char* directory, const char* shown) {
    KuiDocument* doc = NULL;
    char page[4096 + 64];
    char count_text[32];
    size_t loaded_now = 0;
    size_t count = 0;
    int available = 0;

    CHECK(kui_document_create(&doc));
    /* Extensions first, then the page: extension tags in the page (such as <kui-3d-view>) are created by the
     * extension while the page is parsed. */
    CHECK(kui_document_init_extensions(doc, directory, 0, &loaded_now));
    snprintf(page, sizeof page, "%s%s", dir, kPage);
    CHECK(kui_document_load_html_file(doc, page, 0));
    printf("page loaded: %s\n", kPage);

    /* How many extensions are loaded, and whether one of them provides <kui-3d-view> (asked by tag name). */
    CHECK(kui_document_get_extension_state(doc, &count, NULL));
    CHECK(kui_document_extension_is_loaded(doc, "kui-3d-view", 0, &available));
    printf("extension directory: %s\n", shown);
    printf("extensions loaded: %u\n", (unsigned)count);
    printf("kui-3d-view available: %s\n", available ? "yes" : "no");

    /* The result goes into the page too (invisible without a window; a windowed program would show these rows). */
    snprintf(count_text, sizeof count_text, "%u", (unsigned)count);
    set_text(doc, "dir", shown);
    set_text(doc, "count", count_text);
    set_text(doc, "view", available ? "yes" : "no");

    kui_document_release(doc);
    if (!available) return 1;
    printf("PASS\n");
    return 0;
}

int main(int argc, char** argv) {
    char dir[4096];
    const char* directory;
    const char* shown;
    int code;

    /* Beside the program first (dir comes from argv[0]); when argv[0] was a relative path and the working directory
     * is no longer the one the program was started from, try the current directory too. */
    program_dir(argv[0], dir, sizeof dir);
    if (!page_exists(dir)) {
        dir[0] = '\0';
        if (!page_exists(dir)) {
            fprintf(stderr, "page not found: %s\n", kPage);
            return 2;
        }
    }
    /* Extension directory: the argument when given (printed as is), otherwise the directory the page was found in
     * (printed as "(program directory)" because the path differs from machine to machine). */
    directory = argc > 1 ? argv[1] : (dir[0] != '\0' ? dir : ".");
    shown = argc > 1 ? argv[1] : "(program directory)";

    if (kui_platform_init() != KUI_OK) return 1;
    code = run(dir, directory, shown);
    kui_platform_shutdown();
    return code;
}
