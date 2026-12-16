/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/10_pdf_export/main.c; edit that file, not this copy. */
/* KUI Quick Start - PDF Export (C version of examples/quickstart/10_pdf_export/main.cpp).
 *
 * Open a window with the page that ships beside the program (assets/quickstart/10_pdf_export/page.html); that page is
 * the document. Right away export it to an A4 PDF with an outline (kui-quickstart-pdf-export.pdf in the temporary
 * directory), write the result into the card on the right, then run the event loop until the window is closed. Give a
 * number of seconds on the command line (for example 1) to quit on its own after that long, so it can run unattended.
 *   "Export again": exports once more (overwriting the same file); the status line says how many exports so far.
 *   Theme button:   only flips data-theme on the root element; every colour comes from the shared style.
 * An @media print rule in the page decides what goes into the PDF: the header, the buttons and the result card are
 * hidden while exporting, only the report on the left stays. (The C ABI can also export a standalone document made
 * with kui_document_create; the window here keeps the five language versions the same.)
 * Standard output: "window opened: 800x600", "pdf written: kui-quickstart-pdf-export.pdf in the temporary directory",
 * "auto quit after N s" (with a number of seconds), and "event loop returned <code>" before exiting. Exit code 1 when
 * the first export fails, 2 when the page is missing. Behaviour and output are the same in the C++, C, Go and Rust
 * versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only; the source is pure ASCII so it compiles under any code page. */
#include <kui_c.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The page ships beside the program: <exe dir>/assets/quickstart/10_pdf_export/page.html. */
static const char* kPage = "assets/quickstart/10_pdf_export/page.html";
static const char* kFileName = "kui-quickstart-pdf-export.pdf";

static KuiDocument* g_doc;
static char g_output[4096];
static int g_exports;

static void set_text(const char* id, const char* text) {
    KuiElement* element = NULL;
    if (kui_document_get_element_by_id(g_doc, id, 0, &element) == KUI_OK) {
        kui_element_set_text_content(element, text, 0);
        kui_element_release(element);
    }
}

/* Size of a file in bytes, -1 when it cannot be opened. */
static long file_size(const char* path) {
    FILE* file;
    long size;
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* fopen: only reads the size back */
#endif
    file = fopen(path, "rb");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (!file) return -1;
    size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    fclose(file);
    return size;
}

/* The temporary directory: TEMP / TMP (Windows) or TMPDIR, otherwise /tmp. */
static void temp_output(char* out, size_t capacity) {
    const char* names[] = {"TEMP", "TMP", "TMPDIR"};
    const char* dir = NULL;
    size_t i;
    size_t n;
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* getenv: reading one variable */
#endif
    for (i = 0; i < sizeof names / sizeof names[0] && !dir; ++i) dir = getenv(names[i]);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (!dir || !*dir) dir = "/tmp";
    n = strlen(dir);
    snprintf(out, capacity, "%s%s%s", dir, (dir[n - 1] == '/' || dir[n - 1] == '\\') ? "" : "/", kFileName);
}

/* Export the whole document to a PDF, check that the file was written and how big it is, and write the result into
 * the page. Returns 1 when a non-empty file was written. */
static int export_pdf(void) {
    KuiCPDFOptions options;
    KuiElement* status = NULL;
    int written = 0;
    long bytes;
    int ok;
    char text[64];

    memset(&options, 0, sizeof options);
    options.title = "KUI Quick Start \xE2\x80\x94 PDF Export"; /* UTF-8; the escape keeps this file ASCII */
    options.author = "KUI";
    options.page_width_pt = 595.0f; /* A4: 595 x 842 pt */
    options.page_height_pt = 842.0f;
    options.generate_outline = 1;
    if (kui_document_print_to_pdf(g_doc, g_output, 0, &options, &written) != KUI_OK) written = 0;

    bytes = written ? file_size(g_output) : -1;
    ok = written && bytes > 0;
    if (ok) ++g_exports;
    if (!ok) snprintf(text, sizeof text, "Export failed");
    else snprintf(text, sizeof text, g_exports == 1 ? "Exported %d time" : "Exported %d times", g_exports);
    if (kui_document_get_element_by_id(g_doc, "status", 0, &status) == KUI_OK) {
        kui_element_set_text_content(status, text, 0);
        kui_element_set_attribute(status, "class", 0, ok ? "kx-tag kx-tag-success" : "kx-tag kx-tag-danger", 0);
        kui_element_release(status);
    }
    set_text("path", g_output);
    snprintf(text, sizeof text, "%ld bytes", ok ? bytes : 0L);
    set_text("size", text);
    return ok;
}

/* Listeners and timers are plain functions; the KuiEvent* is only valid during the call. */
static void on_export(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    export_pdf();
}

/* Light / dark themes differ only in data-theme on the root element. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char theme[16] = "";
    size_t len = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK) return;
    if (kui_element_get_attribute(root, "data-theme", 0, theme, sizeof theme, &len) != KUI_OK) theme[0] = '\0';
    dark = strcmp(theme, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    set_text("themeBtn", dark ? "Dark theme" : "Light theme");
}

static void on_quit(void* user_data) {
    (void)user_data;
    kui_platform_quit(0);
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

static int listen_click(const char* id, KuiEventListenerFn fn) {
    KuiElement* element = NULL;
    KuiStatus status = kui_document_get_element_by_id(g_doc, id, 0, &element);
    if (status == KUI_OK) {
        status = kui_element_add_event_listener(element, "click", 0, fn, NULL, NULL);
        kui_element_release(element);
    }
    if (status != KUI_OK) fprintf(stderr, "FAILED: listen #%s -> %s\n", id, kui_status_message(status));
    return status == KUI_OK;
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

int main(int argc, char** argv) {
    KuiWindowProps props;
    KuiWindow* window = NULL;
    const char* port;
    char dir[4096];
    int seconds = argc > 1 ? atoi(argv[1]) : 0;
    int exit_code = 1;

    program_dir(argv[0], dir, sizeof dir);
    temp_output(g_output, sizeof g_output);
    if (kui_platform_init() != KUI_OK) return 1;

    memset(&props, 0, sizeof props); /* 0 = library default for every field */
    props.title = "KUI Quick Start \xE2\x80\x94 PDF Export"; /* UTF-8; the escape keeps this file ASCII */
    props.width = 800;
    props.height = 600;
    if (kui_window_create(&props, &window) != KUI_OK) return 1;
    /* Test switch: with KUI_EXAMPLE_DEVTOOLS_PORT=<port> set (scripts/verify_example_ports.py sets it), serve DevTools
     * on that port so an automated case can click buttons and read the DOM back. Unset: nothing happens. */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) /* getenv: reading one variable */
#endif
    port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if (port && *port) {
        int started = 0; /* out_started is required */
        kui_window_start_devtools(window, (uint16_t)atoi(port), &started);
    }

    kui_window_get_document(window, &g_doc); /* the window owns it; this is a counted reference */
    if (load_page(g_doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        exit_code = 2;
    } else {
        printf("window opened: 800x600\n");
        if (!export_pdf()) {
            fprintf(stderr, "FAILED: the PDF was not written: %s\n", g_output);
        } else if (listen_click("exportBtn", on_export) && listen_click("themeBtn", on_theme)) {
            printf("pdf written: %s in the temporary directory\n", kFileName);
            if (seconds > 0) {
                printf("auto quit after %d s\n", seconds);
                kui_platform_set_timeout(on_quit, NULL, (uint32_t)seconds * 1000u, NULL);
            }
            fflush(stdout);
            kui_platform_run(&exit_code); /* blocks until quit or the window is closed */
            printf("event loop returned %d\n", exit_code);
        }
    }

    kui_document_release(g_doc);
    kui_window_release(window); /* destroys the window */
    kui_platform_shutdown();
    return exit_code;
}
