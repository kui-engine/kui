/* native/devtools/03_hot_reload (C version). Same page (examples/native/devtools/03_hot_reload/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): change a file on disk and the window
 * follows it -- no restart, no page reload.
 *   - The host watches two files in one work folder: theme.css (CSS) and card.html (HTML). The folder is
 *     KUI_EXAMPLE_START_DIR when that is set, otherwise kui_hot_reload_demo in the system temp folder. A file that does not
 *     exist at start gets the first sample (the three samples live in hidden textareas of page.html, shared by every
 *     language); one that exists is kept.
 *   - Every 250 ms (kui_platform_set_interval) the host looks at the modification time and the size of both files (only
 *     that, the content is not read; a size of 0 means an editor is still saving, so it waits for the next look). A change
 *     reloads the file: CSS goes into <style id="live">, HTML into #preview; the load counter and the log follow. A deleted
 *     file is shown as missing (the preview keeps what it had) and is read again when it comes back.
 *   - "Watch for changes" off stops the looking (the tag says Paused); "Reload now" re-reads both files whether they
 *     changed or not; the buttons under "Act as your editor" rewrite a file with the next of three samples, which is what
 *     an editor's save does.
 *   - The C++ engine's kui::HotReload class is not part of the C ABI, so the example does this layer itself with the C
 *     file API (same behaviour: modification time + size).
 *
 * The window and the page come from the shared runtime (examples/c/runtime); this file is the whole example. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS /* _wfopen */
#endif
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* strict C11 hides stat / mkdir / st_mtim in glibc */
#endif
#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1 /* keeps st_mtimespec visible next to _POSIX_C_SOURCE */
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

#define KX_DASH "\xE2\x80\x94" /* U+2014 */

#define PATH_CAP 4096
#define SIG_CAP 64
#define LOG_LINE 160
#define LOG_MAX 8
#define POLL_MS 250
#define VARIANTS 3
#define FILE_COUNT 2
#define MISSING "missing"

typedef struct {
    const char* name;           /* theme.css / card.html */
    int is_css;
    const char* state_id;
    const char* loads_id;
    const char* variant_prefix; /* cssV / htmlV: the id prefix of the sample textareas in page.html */
    char path[PATH_CAP];
    char signature[SIG_CAP];    /* modification time + size; "missing" = no file; "" = not looked at yet */
    int loads;
    int variant;
} Watched;

static KuiDocument* g_doc;
static Watched g_files[FILE_COUNT] = {
    {"theme.css", 1, "cssState", "cssLoads", "cssV", "", "", 0, 0},
    {"card.html", 0, "htmlState", "htmlLoads", "htmlV", "", "", 0, 0},
};
static int g_watching = 1;
static int g_seq = 0;
static char g_log[LOG_MAX][LOG_LINE]; /* newest first */
static int g_log_count = 0;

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

/* ---- Files --------------------------------------------------------------------------------------------------------- */

static FILE* open_file(const char* path, int for_write) {
#ifdef _WIN32
    wchar_t wide[PATH_CAP];
    if (!to_wide(path, wide, PATH_CAP)) return NULL;
    return _wfopen(wide, for_write ? L"wb" : L"rb");
#else
    return fopen(path, for_write ? "wb" : "rb");
#endif
}

/* The whole file, byte for byte, as a malloc'd NUL-terminated buffer (*length = its size); NULL when it cannot be read. */
static char* read_file(const char* path, size_t* length) {
    FILE* file = open_file(path, 0);
    char* data = NULL;
    size_t size = 0;
    size_t capacity = 0;
    *length = 0;
    if (!file) return NULL;
    for (;;) {
        size_t got;
        if (size + 4097 > capacity) {
            size_t wanted = capacity ? capacity : 8192;
            char* grown;
            while (wanted < size + 4097) wanted *= 2;
            grown = (char*)realloc(data, wanted);
            if (!grown) break;
            data = grown;
            capacity = wanted;
        }
        got = fread(data + size, 1, capacity - size - 1, file);
        if (got == 0) break;
        size += got;
    }
    fclose(file);
    if (!data) return NULL;
    data[size] = '\0';
    *length = size;
    return data;
}

/* Writes the bytes to path (an existing file is truncated); 1 on success. */
static int write_file(const char* path, const char* text, size_t length) {
    FILE* file = open_file(path, 1);
    int ok;
    if (!file) return 0;
    ok = fwrite(text, 1, length, file) == length;
    if (fflush(file) != 0) ok = 0;
    if (fclose(file) != 0) ok = 0;
    return ok;
}

/* A file's "fingerprint": modification time (as fine as the platform gives it) + size; "missing" when the file is not
 * there (a folder of that name counts as not there). */
static void stamp_of(const char* path, char* out, size_t capacity) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data;
    wchar_t wide[PATH_CAP];
    if (!to_wide(path, wide, PATH_CAP) || !GetFileAttributesExW(wide, GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        snprintf(out, capacity, "%s", MISSING);
        return;
    }
    {
        const unsigned long long time =
            ((unsigned long long)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
        const unsigned long long size = ((unsigned long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
        snprintf(out, capacity, "%llu/%llu", time, size);
    }
#else
    struct stat info;
    long long seconds;
    long nanoseconds;
    if (stat(path, &info) != 0 || S_ISDIR(info.st_mode)) {
        snprintf(out, capacity, "%s", MISSING);
        return;
    }
#ifdef __APPLE__
    seconds = (long long)info.st_mtimespec.tv_sec;
    nanoseconds = (long)info.st_mtimespec.tv_nsec;
#else
    seconds = (long long)info.st_mtim.tv_sec;
    nanoseconds = (long)info.st_mtim.tv_nsec;
#endif
    snprintf(out, capacity, "%lld.%09ld/%llu", seconds, nanoseconds, (unsigned long long)info.st_size);
#endif
}

/* ---- The page ------------------------------------------------------------------------------------------------------ */

/* Adds a line to the log (newest first, at most LOG_MAX lines, numbered with a global counter) and redraws it. */
static void log_text(const char* text) {
    char joined[LOG_MAX * LOG_LINE];
    size_t used = 0;
    int i;
    if (g_log_count < LOG_MAX) ++g_log_count;
    memmove(g_log[1], g_log[0], (size_t)(g_log_count - 1) * LOG_LINE);
    snprintf(g_log[0], LOG_LINE, "[%d] %s", ++g_seq, text);
    for (i = 0; i < g_log_count; ++i) {
        const size_t length = strlen(g_log[i]);
        if (i > 0) joined[used++] = '\n';
        memcpy(joined + used, g_log[i], length);
        used += length;
    }
    joined[used] = '\0';
    kuex_set_text(g_doc, "log", joined);
}

/* "<file name> <tail>" as a log line. */
static void log_named(const Watched* file, const char* tail) {
    char line[LOG_LINE];
    snprintf(line, sizeof line, "%s %s", file->name, tail);
    log_text(line);
}

static void render_file(const Watched* file) {
    const int missing = strcmp(file->signature, MISSING) == 0;
    char loads[16];
    KuiElement* state = kuex_by_id(g_doc, file->state_id);
    if (state) {
        kui_element_set_class_name(state, missing ? "fstate is-missing" : "fstate", 0);
        kui_element_set_text_content(state, missing ? MISSING : "loaded", 0);
        kui_element_release(state);
    }
    snprintf(loads, sizeof loads, "%d", file->loads);
    kuex_set_text(g_doc, file->loads_id, loads);
}

static void render_watch_state(void) {
    KuiElement* tag = kuex_by_id(g_doc, "watchState");
    if (!tag) return;
    kui_element_set_class_name(tag, g_watching ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning", 0);
    kui_element_set_text_content(tag, g_watching ? "Watching" : "Paused", 0);
    kui_element_release(tag);
}

/* Reads a file again and puts it into the preview: CSS into <style id="live">, HTML into #preview. */
static void reload(Watched* file, const char* reason) {
    size_t length = 0;
    char* text;
    KuiElement* target;
    stamp_of(file->path, file->signature, sizeof file->signature);
    if (strcmp(file->signature, MISSING) == 0) {
        render_file(file);
        log_named(file, "is missing");
        return;
    }
    text = read_file(file->path, &length);
    target = kuex_by_id(g_doc, file->is_css ? "live" : "preview");
    if (target) {
        const char* body = text ? text : "";
        if (file->is_css) {
            kui_element_set_text_content(target, body, length);
        } else {
            kui_element_set_inner_html(target, body, length);
        }
        kui_element_release(target);
    }
    free(text);
    ++file->loads;
    render_file(file);
    log_named(file, reason);
}

/* One look: a file whose fingerprint changed is read again (one that has just been deleted is only recorded as missing). */
static void poll_files(void) {
    int i;
    if (!g_watching) return;
    for (i = 0; i < FILE_COUNT; ++i) {
        Watched* file = &g_files[i];
        char now[SIG_CAP];
        size_t length;
        stamp_of(file->path, now, sizeof now);
        if (strcmp(now, file->signature) == 0) continue;
        /* Size 0: an editor truncates before it writes, so this moment's file is half done -- wait for the next look. */
        length = strlen(now);
        if (length >= 2 && strcmp(now + length - 2, "/0") == 0) continue;
        if (strcmp(now, MISSING) == 0) {
            snprintf(file->signature, sizeof file->signature, "%s", now);
            render_file(file);
            log_named(file, "is missing");
        } else {
            reload(file, "changed: reloaded");
        }
    }
}

/* A sample (the text of a hidden textarea in page.html) written into the file, which is what an editor's save does. */
static int write_variant(Watched* file, int variant) {
    char id[32];
    KuiElement* source;
    char* text = NULL;
    int ok;
    file->variant = variant;
    snprintf(id, sizeof id, "%s%d", file->variant_prefix, variant);
    source = kuex_by_id(g_doc, id);
    if (source) {
        text = kuex_value_dup(source);
        kui_element_release(source);
    }
    ok = write_file(file->path, text ? text : "", text ? strlen(text) : 0);
    free(text);
    if (!ok) {
        char line[LOG_LINE];
        snprintf(line, sizeof line, "Could not write %s", file->name);
        log_text(line);
    }
    return ok;
}

/* ---- Event handlers ------------------------------------------------------------------------------------------------ */

static void on_tick(void* user_data) {
    (void)user_data;
    poll_files();
}

static void on_watch_change(KuiEvent* event, void* user_data) {
    KuiElement* toggle = kuex_by_id(g_doc, "watchToggle");
    int checked = 0;
    (void)event;
    (void)user_data;
    if (toggle) {
        if (kui_element_get_checked(toggle, &checked) != KUI_OK) checked = 0;
        kui_element_release(toggle);
    }
    g_watching = checked != 0;
    render_watch_state();
    poll_files();
}

static void on_reload_now(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < FILE_COUNT; ++i) reload(&g_files[i], "reloaded (forced)");
}

static void on_edit_css(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    write_variant(&g_files[0], (g_files[0].variant + 1) % VARIANTS);
}

static void on_edit_html(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    write_variant(&g_files[1], (g_files[1].variant + 1) % VARIANTS);
}

static void on_restore(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < FILE_COUNT; ++i) write_variant(&g_files[i], 0);
    log_text("Restored the sample files");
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

/* ---- The host ------------------------------------------------------------------------------------------------------ */

static int ready(const KuiCExampleHost* host) {
    char folder[PATH_CAP];
    char shown[PATH_CAP];
    KuiTimerId timer = 0;
    int i;
    g_doc = host->document;

    /* The work folder and the sample files (an existing file is kept, a missing one gets the first sample). */
    if (!env_text("KUI_EXAMPLE_START_DIR", folder, sizeof folder)) {
        char temp[PATH_CAP];
        temp_dir(temp, sizeof temp);
        join_path(temp, "kui_hot_reload_demo", folder, sizeof folder);
    }
    make_dirs(folder);
    snprintf(shown, sizeof shown, "%s", folder);
#ifdef _WIN32
    { /* the path is shown with forward slashes, like the C++ master's generic_string */
        char* p;
        for (p = shown; *p; ++p) {
            if (*p == '\\') *p = '/';
        }
    }
#endif
    kuex_set_text(g_doc, "folder", shown);
    for (i = 0; i < FILE_COUNT; ++i) {
        char stamp[SIG_CAP];
        join_path(folder, g_files[i].name, g_files[i].path, sizeof g_files[i].path);
        stamp_of(g_files[i].path, stamp, sizeof stamp);
        if (strcmp(stamp, MISSING) == 0) write_variant(&g_files[i], 0);
    }
    for (i = 0; i < FILE_COUNT; ++i) reload(&g_files[i], "loaded");

    if (kui_platform_set_interval(on_tick, NULL, POLL_MS, &timer) != KUI_OK) return 1;

    return kuex_on(g_doc, "watchToggle", "change", on_watch_change, NULL) ||
           kuex_on(g_doc, "reloadBtn", "click", on_reload_now, NULL) ||
           kuex_on(g_doc, "editCss", "click", on_edit_css, NULL) ||
           kuex_on(g_doc, "editHtml", "click", on_edit_html, NULL) ||
           kuex_on(g_doc, "restoreBtn", "click", on_restore, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_devtools_03_hot_reload",
    "KUI " KX_DASH " Hot Reload",
    800, 600,
    0,
    "native/devtools/03_hot_reload/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
