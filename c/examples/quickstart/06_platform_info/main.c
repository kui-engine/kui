/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/06_platform_info/main.c; edit that file, not this copy. */
/* KUI Quick Start - Platform Info (C version of examples/quickstart/06_platform_info/main.cpp).
 *
 * No window: ask the platform layer for the OS name and version, the monitor count and the primary monitor's size and
 * scale, write them into the page that ships beside the program (assets/quickstart/06_platform_info/page.html,
 * loaded into a document) and print them. The values depend on the machine: the size is the primary monitor's extent
 * in virtual-screen coordinates (logical pixels), the scale its DPI scale factor.
 * Exit code 0 on success, 1 on a failed call, 2 when the page is missing.
 * The printed format is the same in the C++, C, Go and Rust versions (one test case checks all five builds).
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

/* The page ships beside the program: <exe dir>/assets/quickstart/06_platform_info/page.html. */
static const char* kPage = "assets/quickstart/06_platform_info/page.html";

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
    char name[128];
    char version[128];
    char os[260];
    char count[32];
    char size[64];
    char scale[32];
    const char* ids[] = {"os", "monitors", "primary", "scale"};
    const char* values[4];
    size_t len = 0;
    size_t monitors = 0;
    KuiCMonitorInfo primary;
    KuiDocument* doc = NULL;
    KuiElement* element = NULL;
    int i;

    /* Platform queries: the OS, every monitor, the primary one. Strings come back through caller-owned buffers. */
    CHECK(kui_platform_get_os_name(name, sizeof name, &len));
    CHECK(kui_platform_get_os_version(version, sizeof version, &len));
    CHECK(kui_platform_get_monitor_count(&monitors));
    CHECK(kui_platform_get_primary_monitor(&primary));
    snprintf(os, sizeof os, "%s %s", name, version);
    snprintf(count, sizeof count, "%u", (unsigned)monitors);
    snprintf(size, sizeof size, "%.0f x %.0f", primary.bounds_width, primary.bounds_height);
    snprintf(scale, sizeof scale, "%.2f", primary.scale);

    CHECK(kui_document_create(&doc));
    if (load_page(doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        kui_document_release(doc);
        return 2;
    }
    printf("page loaded: %s\n", kPage);
    values[0] = os;
    values[1] = count;
    values[2] = size;
    values[3] = scale;
    for (i = 0; i < 4; ++i) {
        if (kui_document_get_element_by_id(doc, ids[i], 0, &element) != KUI_OK) {
            fprintf(stderr, "FAILED: page.html has no #%s\n", ids[i]);
            return 1;
        }
        CHECK(kui_element_set_text_content(element, values[i], 0));
        kui_element_release(element);
    }
    kui_document_release(doc);

    printf("OS: %s\n", os);
    printf("Monitors: %s\n", count);
    printf("Primary monitor: %s, scale %s\n", size, scale);
    if (monitors == 0) return 1;
    printf("PASS\n");
    return 0;
}

int main(int argc, char** argv) {
    char dir[4096];
    int code;
    (void)argc;
    program_dir(argv[0], dir, sizeof dir);
    if (kui_platform_init() != KUI_OK) return 1; /* monitor information comes from the platform layer */
    code = run(dir);
    kui_platform_shutdown();
    return code;
}
