/* native/html/23_print_pdf (C version). Same page (examples/native/html/23_print_pdf/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): the page in the window is the document that gets
 * printed. The report on the left (#report) has 12 sections, the slider decides how many of them are printed (the host
 * writes the data-n attribute of #report, rules in the page hide the other sections); when printing, the engine turns on
 * @media print by itself: the header and the control bar are hidden (.no-print), the report is no longer height-limited,
 * a page break follows every section (except the last one), and @page carries a header, a footer and page numbers.
 * The drop-down chooses the paper (A4 / Letter, written into the page width and height of KuiCPDFOptions), the text box is
 * the PDF title. Export PDF writes the document into a file with kui_document_print_to_pdf, then the host reads the file
 * back and parses what is really in it: the number of pages (the /Count of the page tree root, the largest of all /Count
 * values), the paper (the first /MediaBox) and the title (/Title), plus the file size and how long printing took, and
 * writes them into the Result card on the right.
 *
 * The output folder is KUI_EXAMPLE_START_DIR, or kui_print_to_pdf_demo in the system temp folder when that is not set; the
 * file is kui_report.pdf in it. The PDF is binary (compressed streams contain NUL bytes), so it is searched by length, not
 * with strstr.
 *
 * The window and the page come from the shared runtime (examples/c/runtime); this file is the whole example. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS /* _wfopen, sscanf */
#endif
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* strict C11 hides mkdir in glibc */
#endif
#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#endif
#endif

#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define SEP_STR "\\"
#else
#include <sys/stat.h>
#include <sys/types.h>
#define SEP_STR "/"
#endif

#define KX_DASH "\xE2\x80\x94"   /* U+2014 */
#define KX_MIDDOT "\xC2\xB7"     /* U+00B7 */
#define KX_TIMES "\xC3\x97"      /* U+00D7 */

#define ASSET "native/html/23_print_pdf/page.html"
#define PATH_CAP 4096
#define PAPER_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_sections = 6;
static char g_paper[PAPER_CAP] = "a4";
static char g_file[PATH_CAP];          /* the PDF that is written (UTF-8) */

/* ---- Text and paths ------------------------------------------------------------------------------------------------ */

static int is_sep(char c) {
#ifdef _WIN32
    return c == '\\' || c == '/';
#else
    return c == '/';
#endif
}

#ifdef _WIN32
static int to_wide(const char* utf8, wchar_t* out, int capacity) {
    return MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, capacity) != 0;
}

static void to_utf8(const wchar_t* wide, char* out, size_t capacity) {
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)capacity, NULL, NULL)) out[0] = '\0';
}
#endif

/* An environment variable as UTF-8 text in out; 0 when it is not set or empty. */
static int env_text(const char* name, char* out, size_t capacity) {
#ifdef _WIN32
    wchar_t wide_name[64];
    wchar_t wide[PATH_CAP];
    DWORD length;
    out[0] = '\0';
    if (!to_wide(name, wide_name, (int)(sizeof wide_name / sizeof wide_name[0]))) return 0;
    length = GetEnvironmentVariableW(wide_name, wide, PATH_CAP);
    if (length == 0 || length >= PATH_CAP) return 0;
    to_utf8(wide, out, capacity);
    return out[0] != '\0';
#else
    const char* value = getenv(name);
    out[0] = '\0';
    if (!value || !value[0] || strlen(value) >= capacity) return 0;
    snprintf(out, capacity, "%s", value);
    return 1;
#endif
}

/* The system temp folder: TEMP, TMP, TMPDIR in that order, /tmp when none is set. */
static void temp_dir(char* out, size_t capacity) {
    static const char* const names[] = {"TEMP", "TMP", "TMPDIR"};
    size_t i;
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if (env_text(names[i], out, capacity)) return;
    }
    snprintf(out, capacity, "%s", "/tmp");
}

/* base + separator + name (no second separator when base already ends with one). */
static void join_path(const char* base, const char* name, char* out, size_t capacity) {
    const size_t length = strlen(base);
    const int has_sep = length > 0 && is_sep(base[length - 1]);
    snprintf(out, capacity, "%s%s%s", base, has_sep ? "" : SEP_STR, name);
}

static void make_dir(const char* path) {
#ifdef _WIN32
    wchar_t wide[PATH_CAP];
    if (to_wide(path, wide, PATH_CAP)) (void)CreateDirectoryW(wide, NULL);
#else
    (void)mkdir(path, 0777);
#endif
}

/* The folder and every missing parent (what already exists is fine; failures are ignored). */
static void make_dirs(const char* path) {
    char partial[PATH_CAP];
    const size_t length = strlen(path);
    size_t i;
    if (length == 0 || length >= PATH_CAP) return;
    memcpy(partial, path, length + 1);
    for (i = 1; i < length; ++i) {
        if (!is_sep(path[i]) || is_sep(path[i - 1])) continue;
        partial[i] = '\0';
        make_dir(partial);
        partial[i] = path[i];
    }
    make_dir(partial);
}

/* ---- Files --------------------------------------------------------------------------------------------------------- */

static FILE* open_for_read(const char* path) {
#ifdef _WIN32
    wchar_t wide[PATH_CAP];
    if (!to_wide(path, wide, PATH_CAP)) return NULL;
    return _wfopen(wide, L"rb");
#else
    return fopen(path, "rb");
#endif
}

/* Deletes a file; a failure (it is not there) is ignored. */
static void remove_file(const char* path) {
#ifdef _WIN32
    wchar_t wide[PATH_CAP];
    if (to_wide(path, wide, PATH_CAP)) (void)DeleteFileW(wide);
#else
    (void)remove(path);
#endif
}

/* All bytes of a file in a malloc'd buffer with one extra NUL after the last byte (the NUL only keeps atoi / sscanf inside the
 * buffer; the PDF itself has NUL bytes, so it is searched by length). NULL, and *length 0, when the file is missing or
 * empty. */
static char* read_file(const char* path, size_t* length) {
    FILE* file = open_for_read(path);
    char* bytes = NULL;
    size_t used = 0;
    size_t capacity = 0;
    *length = 0;
    if (!file) return NULL;
    for (;;) {
        size_t got;
        if (capacity - used < 4097) {
            char* grown;
            capacity = capacity ? capacity * 2 : 262144;
            grown = (char*)realloc(bytes, capacity);
            if (!grown) {
                free(bytes);
                fclose(file);
                return NULL;
            }
            bytes = grown;
        }
        got = fread(bytes + used, 1, capacity - used - 1, file);
        if (got == 0) break;
        used += got;
    }
    fclose(file);
    if (used == 0) {
        free(bytes);
        return NULL;
    }
    bytes[used] = '\0';
    *length = used;
    return bytes;
}

/* ---- Reading the PDF back ------------------------------------------------------------------------------------------ */

/* The position of the first occurrence of key in bytes[from, length); length when there is none. */
static size_t find_bytes(const char* bytes, size_t length, size_t from, const char* key) {
    const size_t key_length = strlen(key);
    while (from + key_length <= length) {
        const char* hit = (const char*)memchr(bytes + from, (unsigned char)key[0], length - key_length - from + 1);
        if (!hit) break;
        from = (size_t)(hit - bytes);
        if (memcmp(hit, key, key_length) == 0) return from;
        ++from;
    }
    return length;
}

/* The largest of all "/Count <number>": the /Count of the page tree root is the total number of pages (an inner node only
 * counts its own subtree). */
static int pdf_pages(const char* bytes, size_t length) {
    static const char key[] = "/Count ";
    const size_t key_length = sizeof key - 1;
    int best = 0;
    size_t at;
    for (at = find_bytes(bytes, length, 0, key); at < length; at = find_bytes(bytes, length, at + key_length, key)) {
        const int count = atoi(bytes + at + key_length);
        if (count > best) best = count;
    }
    return best;
}

/* The first "/MediaBox [a b c d]": the paper is the width and height c - a and d - b in pt ("?" when it cannot be read). */
static void pdf_paper(const char* bytes, size_t length, char* out, size_t capacity) {
    static const char key[] = "/MediaBox [";
    const size_t at = find_bytes(bytes, length, 0, key);
    double v[4] = {0.0, 0.0, 0.0, 0.0};
    if (at >= length || sscanf(bytes + at + sizeof key - 1, "%lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3]) != 4) {
        snprintf(out, capacity, "?");
        return;
    }
    snprintf(out, capacity, "%d " KX_TIMES " %d pt", (int)lround(v[2] - v[0]), (int)lround(v[3] - v[1]));
}

/* A malloc'd copy of the first `count` bytes of text, NUL-terminated; NULL when memory runs out. */
static char* dup_bytes(const char* text, size_t count) {
    char* copy = (char*)malloc(count + 1);
    if (!copy) return NULL;
    memcpy(copy, text, count);
    copy[count] = '\0';
    return copy;
}

/* The text between "/Title (" and the next ")" as a malloc'd string ("(none)" when there is none); NULL when memory runs
 * out. */
static char* pdf_title(const char* bytes, size_t length) {
    static const char key[] = "/Title (";
    const size_t at = find_bytes(bytes, length, 0, key);
    if (at < length) {
        const size_t start = at + sizeof key - 1;
        const size_t end = find_bytes(bytes, length, start, ")");
        if (end < length) return dup_bytes(bytes + start, end - start);
    }
    return dup_bytes("(none)", 6);
}

/* ---- The page ------------------------------------------------------------------------------------------------------ */

/* The current value of a form control as a malloc'd string ("" when the control is missing); NULL when memory runs out. */
static char* control_value_dup(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = NULL;
    if (element) {
        text = kuex_value_dup(element);
        kui_element_release(element);
    }
    if (!text) {
        text = (char*)malloc(1);
        if (text) text[0] = '\0';
    }
    return text;
}

/* The slider's number: its text, the "N section(s)" tag, and the data-n of #report (the page's rules hide the other sections). */
static void show_sections(void) {
    char text[48];
    KuiElement* report;
    snprintf(text, sizeof text, "%d", g_sections);
    kuex_set_text(g_doc, "sectionsValue", text);
    snprintf(text, sizeof text, "%d %s", g_sections, g_sections == 1 ? "section" : "sections");
    kuex_set_text(g_doc, "count", text);
    report = kuex_by_id(g_doc, "report");
    if (report) {
        snprintf(text, sizeof text, "%d", g_sections);
        kui_element_set_attribute(report, "data-n", 0, text, 0);
        kui_element_release(report);
    }
}

/* The "Result" card. */
static void show_result(int ok, const char* status, const char* pages, const char* title, const char* size,
                        const char* path) {
    kuex_set_text(g_doc, "rStatus", status);
    kuex_set_class(g_doc, "rStatus", ok ? "res-val ok" : "res-val fail");
    kuex_set_text(g_doc, "rFile", pages);
    kuex_set_text(g_doc, "rTitle", title);
    kuex_set_text(g_doc, "rSize", size);
    kuex_set_text(g_doc, "rPath", path);
}

/* Export PDF: kui_document_print_to_pdf writes the file, then the file is read back and parsed. */
static void export_pdf(void) {
    const int a4 = strcmp(g_paper, "a4") == 0;
    KuiCPDFOptions options;
    char* doc_title = control_value_dup("docTitle");
    char* bytes;
    size_t length = 0;
    double start = 0.0;
    double end = 0.0;
    int written = 0;
    memset(&options, 0, sizeof options);
    options.title = doc_title ? doc_title : "";
    options.author = "KUI examples";
    options.subject = "printToPDF demo";
    options.page_width_pt = a4 ? 595.0f : 612.0f;
    options.page_height_pt = a4 ? 842.0f : 792.0f;
    remove_file(g_file);
    (void)kui_platform_now(&start);
    if (kui_document_print_to_pdf(g_doc, g_file, 0, &options, &written) != KUI_OK) written = 0;
    (void)kui_platform_now(&end);
    free(doc_title);
    bytes = read_file(g_file, &length);
    if (!written || !bytes) {
        free(bytes);
        show_result(0, "Export failed", "-", "-", "-", g_file);
        return;
    }
    {
        char paper[64];
        char pages_text[160];
        char size_text[96];
        char* title = pdf_title(bytes, length);
        const int pages = pdf_pages(bytes, length);
        pdf_paper(bytes, length, paper, sizeof paper);
        snprintf(pages_text, sizeof pages_text, "%d %s " KX_MIDDOT " %s", pages, pages == 1 ? "page" : "pages", paper);
        snprintf(size_text, sizeof size_text, "%.1f KB " KX_MIDDOT " %.1f ms", (double)length / 1024.0, end - start);
        show_result(1, "Exported", pages_text, title ? title : "(none)", size_text, g_file);
        free(title);
    }
    free(bytes);
}

/* ---- Event handlers ------------------------------------------------------------------------------------------------ */

static void on_sections(KuiEvent* event, void* user_data) {
    char value[PAPER_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "sections", value, sizeof value);
    g_sections = atoi(value);
    show_sections();
}

static void on_paper(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "paper", g_paper, sizeof g_paper);
}

static void on_export(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    export_pdf();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    dark = strcmp(current, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
}

static int ready(const KuiCExampleHost* host) {
    char folder[PATH_CAP];
    g_doc = host->document;

    /* The output folder: KUI_EXAMPLE_START_DIR, otherwise kui_print_to_pdf_demo in the system temp folder. */
    if (!env_text("KUI_EXAMPLE_START_DIR", folder, sizeof folder)) {
        char temp[PATH_CAP];
        temp_dir(temp, sizeof temp);
        join_path(temp, "kui_print_to_pdf_demo", folder, sizeof folder);
    }
    make_dirs(folder);
    join_path(folder, "kui_report.pdf", g_file, sizeof g_file);
#ifdef _WIN32
    { /* the path is shown (and used) with forward slashes, like the C++ master's generic_u8string */
        char* p;
        for (p = g_file; *p; ++p) {
            if (*p == '\\') *p = '/';
        }
    }
#endif

    show_sections();
    return kuex_on(g_doc, "sections", "input", on_sections, NULL) ||
           kuex_on(g_doc, "paper", "change", on_paper, NULL) ||
           kuex_on(g_doc, "exportBtn", "click", on_export, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_23_print_pdf",
    "KUI " KX_DASH " Print to PDF",
    800, 600,
    0,
    ASSET,
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
