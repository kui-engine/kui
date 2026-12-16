/* apps/markdown_editor (C version). Same page (examples/apps/markdown_editor/page.html, shared by every language) and the same
 * host logic as the C++ master (main.cpp next to that page): Markdown on the left, a live preview on the right. The Markdown ->
 * HTML conversion is the Lua at the bottom of page.html (one copy for every language); every input event of the textarea redraws
 * the preview. The host only does the file and the state:
 * - the file: notes.md in the work folder (KUI_EXAMPLE_START_DIR when that is set, otherwise kui_markdown_editor in the system
 *   temp folder). At start it is opened when it exists, otherwise the sample goes in; Open reads it again from disk (when it is
 *   gone the state says "notes.md not found" and the text stays), Save writes it back; New empties the editor, Sample puts the
 *   sample back (the sample text is the hidden #sample in the page);
 * - the state: #docState is "Not saved yet / Saved / Modified" (any user edit makes it Modified); #stats is words, characters
 *   (Unicode code points) and lines;
 * - after the host changes the editor text from code it dispatches an input event, so the page script redraws the preview just
 *   as when the user types (the host's own input listener skips that one through a flag);
 * - the button at the top right switches between the dark and the light theme.
 *
 * The window, the page, the script engine that runs the page's Lua and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come
 * from the shared runtime (examples/c/runtime); this file is the whole example. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS /* _wfopen */
#endif
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* strict C11 hides mkdir in glibc */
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

#define KX_DOT "\xC2\xB7" /* U+00B7 */
#define PATH_CAP 4096
#define FILE_NAME "notes.md"

static KuiDocument* g_doc;
static char g_file[PATH_CAP];
static int g_programmatic; /* an input event the host dispatched itself: not a user edit */

/* ---- Paths and files ----------------------------------------------------------------------------------------------- */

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

/* The folder and every missing parent (what already exists is fine). */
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

static FILE* open_file(const char* path, int for_write) {
#ifdef _WIN32
    wchar_t wide[PATH_CAP];
    if (!to_wide(path, wide, PATH_CAP)) return NULL;
    return _wfopen(wide, for_write ? L"wb" : L"rb");
#else
    return fopen(path, for_write ? "wb" : "rb");
#endif
}

/* The whole file as a malloc'd NUL-terminated buffer; NULL when it cannot be read. */
static char* read_file(const char* path) {
    FILE* file = open_file(path, 0);
    char* data = NULL;
    size_t size = 0;
    size_t capacity = 0;
    if (!file) return NULL;
    for (;;) {
        size_t got;
        if (size + 4097 > capacity) {
            size_t wanted = capacity ? capacity * 2 : 8192;
            char* grown = (char*)realloc(data, wanted);
            if (!grown) break;
            data = grown;
            capacity = wanted;
        }
        got = fread(data + size, 1, capacity - size - 1, file);
        if (got == 0) break;
        size += got;
    }
    fclose(file);
    if (!data) data = (char*)malloc(1);
    if (data) data[size] = '\0';
    return data;
}

/* ---- The host ------------------------------------------------------------------------------------------------------ */

static void set_state(const char* state) {
    kuex_set_text(g_doc, "docState", state);
}

/* Words (separated by white space), characters (UTF-8 code points) and lines (0 for no text, otherwise newlines + 1). */
static void update_stats(const char* text) {
    char stats[128];
    int words = 0;
    int chars = 0;
    int lines = text[0] ? 1 : 0;
    int in_word = 0;
    const unsigned char* p;
    for (p = (const unsigned char*)text; *p; ++p) {
        const int space = *p == ' ' || *p == '\n' || *p == '\r' || *p == '\t';
        if ((*p & 0xC0) != 0x80) ++chars;
        if (*p == '\n') ++lines;
        if (!space && !in_word) ++words;
        in_word = !space;
    }
    snprintf(stats, sizeof stats, "%d words " KX_DOT " %d characters " KX_DOT " %d lines", words, chars, lines);
    kuex_set_text(g_doc, "stats", stats);
}

/* The editor's current text as a malloc'd string (never NULL: an empty string when it cannot be read). */
static char* control_text(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    if (!text) {
        text = (char*)malloc(1);
        if (text) text[0] = '\0';
    }
    return text;
}

/* Replaces the editor text from code, then dispatches input so the page script redraws the preview (the same as
 * el.dispatchEvent(new Event('input')) in a browser). */
static void set_editor_text(const char* text) {
    KuiElement* editor = kuex_by_id(g_doc, "editor");
    if (!editor) return;
    (void)kui_element_set_value(editor, text, 0);
    g_programmatic = 1;
    (void)kui_element_dispatch_event(editor, "input", 0, 1, 0, NULL);
    g_programmatic = 0;
    kui_element_release(editor);
    update_stats(text);
}

static void open_notes(void) {
    char* text = read_file(g_file);
    if (!text) {
        set_state(FILE_NAME " not found");
        return;
    }
    set_editor_text(text);
    free(text);
    set_state("Saved");
}

static void save_notes(void) {
    char* text = control_text("editor");
    FILE* file = open_file(g_file, 1);
    int ok = 0;
    if (file && text) {
        const size_t length = strlen(text);
        ok = fwrite(text, 1, length, file) == length;
        if (fflush(file) != 0) ok = 0;
    }
    if (file && fclose(file) != 0) ok = 0;
    free(text);
    set_state(ok ? "Saved" : "Save failed");
}

/* Every edit the user makes (typing, deleting, pasting, undo) fires input: the page script redraws the preview, the host
 * refreshes the counts and marks the text Modified. */
static void on_input(KuiEvent* event, void* user_data) {
    char* text;
    (void)event;
    (void)user_data;
    if (g_programmatic) return;
    text = control_text("editor");
    if (text) update_stats(text);
    free(text);
    set_state("Modified");
}

static void on_new(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_editor_text("");
    set_state("Modified");
}

static void on_sample(KuiEvent* event, void* user_data) {
    char* sample = control_text("sample");
    (void)event;
    (void)user_data;
    if (sample) set_editor_text(sample);
    free(sample);
    set_state("Modified");
}

static void on_open(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    open_notes();
}

static void on_save(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    save_notes();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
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
    char folder[PATH_CAP];
    char shown[PATH_CAP];
    char* p;
    FILE* existing;
    g_doc = host->document;

    /* The work folder and the file: an existing notes.md is opened, otherwise the sample goes in (nothing is saved yet). */
    if (!env_text("KUI_EXAMPLE_START_DIR", folder, sizeof folder)) {
        char temp[PATH_CAP];
        temp_dir(temp, sizeof temp);
        join_path(temp, "kui_markdown_editor", folder, sizeof folder);
    }
    make_dirs(folder);
    join_path(folder, FILE_NAME, g_file, sizeof g_file);
    snprintf(shown, sizeof shown, "%s", g_file);
    for (p = shown; *p; ++p) {
        if (*p == '\\') *p = '/'; /* shown with forward slashes, like the C++ master's generic path text */
    }
    kuex_set_text(g_doc, "filePath", shown);
    existing = open_file(g_file, 0);
    if (existing) {
        fclose(existing);
        open_notes();
    } else {
        char* sample = control_text("sample");
        if (sample) set_editor_text(sample);
        free(sample);
        set_state("Not saved yet");
    }

    if (kuex_on(g_doc, "editor", "input", on_input, NULL)) return 1;
    if (kuex_on(g_doc, "newBtn", "click", on_new, NULL)) return 1;
    if (kuex_on(g_doc, "sampleBtn", "click", on_sample, NULL)) return 1;
    if (kuex_on(g_doc, "openBtn", "click", on_open, NULL)) return 1;
    if (kuex_on(g_doc, "saveBtn", "click", on_save, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_markdown_editor",
    "KUI — Markdown Editor",
    800, 600,
    0,
    "apps/markdown_editor/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
