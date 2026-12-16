/* native/html/21_html_loader (C version). Same page (examples/native/html/21_html_loader/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the text box on the left is a
 * sample HTML page (editable), "File path" is the file it is written to (by default hello.html in the folder named by
 * KUI_EXAMPLE_START_DIR, or in kui_html_loader_demo in the system temp folder when that is not set), Save writes the text
 * box into that file, and Load file loads the file as the current document with kui_document_load_html_file:
 *   - on success the window shows the file's content and the host inserts a loader bar at the very start of <body>
 *     (file name . number of elements . load time . title, plus "Back to loader", which loads this panel again);
 *   - on failure (the path does not exist / is a folder) the document is left alone and the panel stays as it was.
 * The "Result" card on the right writes what really happened: status, file size, load time, document title and the number
 * of elements. A <link href="theme.css"> in the sample page is resolved against the folder of the file (after a successful
 * load the document's base path is that folder).
 *
 * Every handle of the old document is invalid once a file is loaded, so elements are always looked up again by id and
 * released right away. The click handlers run on elements of the document they replace, so they never touch the event's
 * target afterwards.
 *
 * The window and the page come from the shared runtime (examples/c/runtime); this file is the whole example. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS /* _wfopen */
#endif
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* strict C11 hides stat / mkdir in glibc */
#endif
#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#endif
#endif

#include "kui_c_example_dom.h"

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

#define ASSET "native/html/21_html_loader/page.html"
#define PATH_CAP 4096

/* The bar inserted at the start of <body> after a successful load (inline styles: the loaded page does not have to know any
 * style sheet). */
#define BAR_HTML \
    "<div id=\"loaderBar\" style=\"position: fixed; left: 0; right: 0; bottom: 0; z-index: 2147483647; display: flex; flex-direction: row; align-items: center; gap: 12px; " \
    "padding: 8px 14px; background: #111827; color: #e5e7eb; border-top: 1px solid #374151; font-family: 'Segoe UI', sans-serif; font-size: 13px;\">" \
    "<span id=\"loaderInfo\" style=\"flex: 1;\"></span>" \
    "<button id=\"loaderBack\" type=\"button\" style=\"padding: 6px 12px; border: 1px solid #4b5563; border-radius: 6px; background: #1f2937; color: #e5e7eb; font-size: 13px;\">Back to loader</button>" \
    "</div>"

/* The example's state (the page is the view; coming back to the panel puts all of this back). */
static KuiDocument* g_doc;
static char g_path[PATH_CAP];          /* file path (UTF-8) */
static char* g_source = NULL;          /* page source in the panel; NULL / empty = keep the sample written in page.html */
static int g_light = 0;
/* The last result (written again when the panel comes back). */
static const char* g_status = "Nothing done yet";
static int g_status_ok = 0;
static int g_status_fail = 0;
static char g_size[48] = "-";
static char g_time[64] = "-";
static char* g_title = NULL;           /* NULL = "-" */
static char g_elements[16] = "-";

static int bind_panel(void);
static void on_back(KuiEvent* event, void* user_data);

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

/* The last part of a path (what follows the last separator); the whole text when there is no separator. */
static const char* file_name_of(const char* path) {
    const char* name = path;
    const char* p;
    for (p = path; *p; ++p) {
        if (is_sep(*p)) name = p + 1;
    }
    return name;
}

/* The folder part of a path (without the last separator) in out; 0 when the path has no folder part. */
static int parent_of(const char* path, char* out, size_t capacity) {
    const char* last = NULL;
    const char* p;
    size_t length;
    for (p = path; *p; ++p) {
        if (is_sep(*p)) last = p;
    }
    if (!last) return 0;
    length = (size_t)(last - path);
    if (length == 0) length = 1; /* the root folder keeps its separator */
    if (length >= capacity) return 0;
    memcpy(out, path, length);
    out[length] = '\0';
    return 1;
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

static FILE* open_for_write(const char* path) {
#ifdef _WIN32
    wchar_t wide[PATH_CAP];
    if (!to_wide(path, wide, PATH_CAP)) return NULL;
    return _wfopen(wide, L"wb");
#else
    return fopen(path, "wb");
#endif
}

/* Writes the bytes to path, byte for byte (no newline conversion; an existing file is truncated); 1 on success. */
static int write_file(const char* path, const char* text, size_t length) {
    FILE* file = open_for_write(path);
    int ok;
    if (!file) return 0;
    ok = fwrite(text, 1, length, file) == length;
    if (fflush(file) != 0) ok = 0;
    if (fclose(file) != 0) ok = 0;
    return ok;
}

/* The size in bytes of a regular file; 0 when it cannot be read (missing, a folder ...). */
static unsigned long long file_size_of(const char* path) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data;
    wchar_t wide[PATH_CAP];
    if (!to_wide(path, wide, PATH_CAP) || !GetFileAttributesExW(wide, GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return 0;
    }
    return ((unsigned long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
#else
    struct stat info;
    if (stat(path, &info) != 0 || !S_ISREG(info.st_mode)) return 0;
    return (unsigned long long)info.st_size;
#endif
}

/* ---- The page ------------------------------------------------------------------------------------------------------ */

/* Replaces *slot with a malloc'd copy of text (NULL clears it). */
static void replace_text(char** slot, const char* text) {
    char* copy = NULL;
    if (text) {
        const size_t length = strlen(text);
        copy = (char*)malloc(length + 1);
        if (copy) memcpy(copy, text, length + 1);
    }
    free(*slot);
    *slot = copy;
}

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

/* The panel's text box and path box, remembered for the next time the panel is shown. */
static void remember_inputs(void) {
    char* source = control_value_dup("source");
    free(g_source);
    g_source = source;
    kuex_get_value(g_doc, "path", g_path, sizeof g_path);
}

/* data-theme on <html>: the two themes differ only by it; every colour comes from the shared style's --kx-* tokens. */
static void apply_theme(void) {
    KuiElement* root = NULL;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    kui_element_set_attribute(root, "data-theme", 0, g_light ? "light" : "dark", 0);
    kui_element_release(root);
}

/* The "Result" card, from the remembered result. */
static void show_result(void) {
    kuex_set_text(g_doc, "rStatus", g_status);
    kuex_set_class(g_doc, "rStatus", g_status_ok ? "res-val ok" : g_status_fail ? "res-val fail" : "res-val");
    kuex_set_text(g_doc, "rSize", g_size);
    kuex_set_text(g_doc, "rTime", g_time);
    kuex_set_text(g_doc, "rTitle", g_title ? g_title : "-");
    kuex_set_text(g_doc, "rElements", g_elements);
}

/* The document's <title> text ("" when there is none) as a malloc'd string; NULL for "" or when memory runs out. */
static char* document_title(void) {
    KuiElement* root = NULL;
    KuiElement* title = NULL;
    char* text = NULL;
    size_t length = 0;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return NULL;
    if (kui_element_query_selector(root, "title", 0, &title) == KUI_OK && title) {
        if (kui_element_get_text_content(title, NULL, 0, &length) == KUI_OK) {
            text = (char*)malloc(length + 1);
            if (text && kui_element_get_text_content(title, text, length + 1, &length) != KUI_OK) {
                free(text);
                text = NULL;
            }
        }
        kui_element_release(title);
    }
    kui_element_release(root);
    return text;
}

/* The number of elements in the document: the root <html> plus all its descendants. */
static int count_elements(void) {
    int count = 1;
    size_t descendants = 0;
    KuiElement* root = NULL;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return count;
    if (kui_element_query_selector_all(root, "*", 0, NULL, 0, &descendants) == KUI_OK) count += (int)descendants;
    kui_element_release(root);
    return count;
}

/* The loader bar's text: file name . elements . load time . title. */
static void show_loader_info(const char* title) {
    const char* name = file_name_of(g_path);
    const size_t capacity = strlen(name) + strlen(g_elements) + strlen(g_time) + strlen(title) + 64;
    char* text = (char*)malloc(capacity);
    if (!text) return;
    snprintf(text, capacity, "%s " KX_MIDDOT " %s elements " KX_MIDDOT " %s " KX_MIDDOT " %s", name, g_elements, g_time,
             title);
    kuex_set_text(g_doc, "loaderInfo", text);
    free(text);
}

/* Loads the panel (page.html) again with the same function Load file uses, then puts the remembered state back. */
static void back_to_panel(void) {
    char path[PATH_CAP];
    if (!kui_c_example_find_asset(ASSET, path, sizeof path)) return;
    if (kui_document_load_html_file(g_doc, path, 0) != KUI_OK) return;
    (void)bind_panel();
}

static void on_back(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    back_to_panel();
}

/* ---- Event handlers ------------------------------------------------------------------------------------------------ */

/* Save: writes the text box into the file. */
static void on_save(KuiEvent* event, void* user_data) {
    char parent[PATH_CAP];
    const char* text;
    size_t length;
    (void)event;
    (void)user_data;
    remember_inputs();
    text = g_source ? g_source : "";
    length = strlen(text);
    if (parent_of(g_path, parent, sizeof parent)) make_dirs(parent);
    if (!write_file(g_path, text, length)) {
        g_status = "Could not save the file";
        g_status_ok = 0;
        g_status_fail = 1;
    } else {
        g_status = "Saved";
        g_status_ok = 1;
        g_status_fail = 0;
        snprintf(g_size, sizeof g_size, "%llu bytes", (unsigned long long)length);
    }
    show_result();
}

/* Load file: loads the file; on success the window turns into the file's content with a loader bar on top of it, on failure
 * the panel stays and shows the error. */
static void on_load(KuiEvent* event, void* user_data) {
    KuiElement* body = NULL;
    char* title;
    const char* title_text;
    unsigned long long bytes;
    double start = 0.0;
    double end = 0.0;
    double elapsed;
    int loaded;
    int elements;
    (void)event;
    (void)user_data;
    remember_inputs();
    bytes = file_size_of(g_path);
    (void)kui_platform_now(&start);
    loaded = kui_document_load_html_file(g_doc, g_path, 0) == KUI_OK;
    (void)kui_platform_now(&end);
    elapsed = end - start;
    if (!loaded) {
        /* The document did not change: the panel is still there. */
        g_status = "Could not open the file";
        g_status_ok = 0;
        g_status_fail = 1;
        snprintf(g_size, sizeof g_size, "-");
        snprintf(g_time, sizeof g_time, "-");
        replace_text(&g_title, NULL);
        snprintf(g_elements, sizeof g_elements, "-");
        show_result();
        return;
    }
    /* The document is now the file's content: record the result first, then insert the bar (the elements are counted
     * before it goes in). */
    title = document_title();
    elements = count_elements();
    title_text = (title && title[0]) ? title : "(no title)";
    g_status = "Loaded";
    g_status_ok = 1;
    g_status_fail = 0;
    snprintf(g_size, sizeof g_size, "%llu bytes", bytes);
    snprintf(g_time, sizeof g_time, "%.1f ms", elapsed);
    replace_text(&g_title, title_text);
    snprintf(g_elements, sizeof g_elements, "%d", elements);
    if (kui_document_body(g_doc, &body) == KUI_OK && body) {
        (void)kui_element_insert_adjacent_html(body, "afterbegin", 0, BAR_HTML, 0);
        kui_element_release(body);
    }
    show_loader_info(title_text);
    free(title);
    (void)kuex_on(g_doc, "loaderBack", "click", on_back, NULL);
}

static void on_theme(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_light = !g_light;
    apply_theme();
    kuex_set_text(g_doc, "themeBtn", g_light ? "Dark theme" : "Light theme");
}

/* After the panel (page.html) is loaded: puts the remembered state back and hooks up the buttons. */
static int bind_panel(void) {
    kuex_set_value(g_doc, "path", g_path);
    if (g_source && g_source[0]) kuex_set_value(g_doc, "source", g_source);
    apply_theme();
    kuex_set_text(g_doc, "themeBtn", g_light ? "Dark theme" : "Light theme");
    show_result();
    return kuex_on(g_doc, "saveBtn", "click", on_save, NULL) ||
           kuex_on(g_doc, "loadBtn", "click", on_load, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static int ready(const KuiCExampleHost* host) {
    char folder[PATH_CAP];
    g_doc = host->document;

    /* The work folder: KUI_EXAMPLE_START_DIR, otherwise kui_html_loader_demo in the system temp folder. The file may not
     * exist yet; then Load file gets the real "could not open". */
    if (!env_text("KUI_EXAMPLE_START_DIR", folder, sizeof folder)) {
        char temp[PATH_CAP];
        temp_dir(temp, sizeof temp);
        join_path(temp, "kui_html_loader_demo", folder, sizeof folder);
    }
    make_dirs(folder);
    join_path(folder, "hello.html", g_path, sizeof g_path);
#ifdef _WIN32
    { /* the path is shown with forward slashes, like the C++ master's generic_string */
        char* p;
        for (p = g_path; *p; ++p) {
            if (*p == '\\') *p = '/';
        }
    }
#endif

    return bind_panel();
}

static const KuiCExampleSpec k_example = {
    "native_html_21_html_loader",
    "KUI " KX_DASH " HTML Loader",
    800, 600,
    0,
    ASSET,
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
