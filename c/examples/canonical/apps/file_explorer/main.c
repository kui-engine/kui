/* apps/file_explorer (C version). Same page (examples/apps/file_explorer/page.html, shared by every language, no script) and
 * the same host logic as the C++ master (main.cpp next to that page): a browser for the real file system - address bar, Up,
 * Refresh, places, a Hidden files switch, the details of the selected item (size, modified time, attributes), and a folder
 * that cannot be read is shown with its reason (not found / access denied / not a folder), never as an empty folder.
 *
 * The C ABI has no file system interface, so every language uses its own standard library; for one test case to hold in all
 * four languages these rules are written the same way everywhere:
 * - paths are UTF-8 strings handled by the small functions in this file (not by a path library): the separator is '\\' on
 *   Windows ('/' is turned into '\\') and '/' elsewhere; a trailing separator is dropped (except on a root; "C:" becomes
 *   "C:\\"); root length: Windows "X:\\" is 3, two leading separators 2, one leading separator 1, elsewhere a leading '/' is
 *   1; the parent is everything up to the last separator (the root when that cuts into the root), a root has no parent; a
 *   relative path typed into the address bar is joined to the current folder;
 * - start folder: KUI_EXAMPLE_START_DIR, otherwise Home (Windows USERPROFILE, elsewhere HOME), otherwise the root ("C:\\" / "/");
 * - places, in order: Start folder (only when KUI_EXAMPLE_START_DIR is set), Home, Desktop and Documents (the folders of that
 *   name under Home; not exact when Windows redirects them, e.g. to OneDrive), Temp (Windows TEMP then TMP, elsewhere TMPDIR,
 *   otherwise /tmp), Root (the start folder's root; on Windows only a drive letter root); anything that is not an existing
 *   folder is left out;
 * - an entry's type follows links (stat): folder / file; an entry whose stat fails is still listed, as Unknown. Sorting:
 *   folders first, then the name compared byte by byte with only A-Z folded to lower case, ties by the original bytes;
 * - hidden: the name starts with '.', or on Windows the entry itself (not following links) has FILE_ATTRIBUTE_HIDDEN; hidden
 *   entries are shown only when Hidden files is ticked. Read-only is decided for files only: Windows FILE_ATTRIBUTE_READONLY
 *   (of the link target), elsewhere none of the three write permission bits;
 * - at most 500 rows are listed (building the DOM for a huge folder is slow); the status line then says so;
 * - size: "N B" below 1024, then KB / MB / GB by 1024 with one decimal; modified time: local "YYYY-MM-DD HH:MM";
 * - a folder that cannot be read is classified by the operating system's error code, in fixed English: not found (Windows
 *   2 / 3 / 15 / 53 / 67 / 123 / 161, elsewhere ENOENT / ENOTDIR) -> Folder not found; Windows 5, elsewhere EACCES / EPERM ->
 *   Access denied; anything else -> Cannot read this folder; a path that exists but is not a folder -> Not a folder. On an
 *   error the list is emptied and the error and the path are shown; Up / Refresh still work;
 * - a click selects a row and shows its details; a double click on a folder (or Open with a folder selected) goes into it;
 *   files only show their details, nothing is launched. After Refresh or toggling Hidden files the entry with the same name
 *   stays selected.
 *
 * Windows mirrors what MSVC's std::filesystem does: GetFileAttributesExW, and only for a reparse point CreateFileW +
 * GetFileInformationByHandle to read the target (a sharing violation falls back to FindFirstFileW, so files such as
 * pagefile.sys are listed as files); the folder is listed with FindFirstFileW / FindNextFileW.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L /* localtime_r, opendir under strict C11 */
#endif
#endif

#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#define SEP '\\'
#else
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#define SEP '/'
#endif

#define MAX_ROWS 500
#define MAX_PLACES 6
#define KX_DOT "\xC2\xB7"  /* U+00B7 */
#define KX_DASH "\xE2\x80\x94" /* U+2014 */
#define KX_KEY_CAP 32

typedef enum { KIND_FOLDER, KIND_FILE, KIND_UNKNOWN } Kind;

typedef struct {
    char* name;
    Kind kind;
    unsigned long long size;
    long long modified; /* Unix seconds */
    int hidden;
    int read_only;
} Entry;

typedef struct {
    const char* name;
    char* path;
} Place;

static KuiDocument* g_doc;
static char* g_current;          /* the current folder */
static Entry* g_entries;         /* the whole folder, sorted */
static size_t g_entry_count;
static size_t g_entry_capacity;
static size_t g_rows[MAX_ROWS];  /* page row -> index into g_entries (hidden filtered, cut at 500) */
static size_t g_row_count;
static char* g_selected;         /* name of the selected item (NULL = nothing selected) */
static const char* g_error;      /* title of the error when the folder cannot be read (NULL = fine) */
static Place g_places[MAX_PLACES];
static size_t g_place_count;

/* ---- Strings ------------------------------------------------------------------------------------------------------- */

static char* str_dup_n(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

static char* str_dup(const char* text) { return str_dup_n(text, strlen(text)); }

/* A growable string for the HTML the host builds. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} Text;

static void text_add(Text* text, const char* format, ...) {
    va_list args;
    int needed;
    va_start(args, format);
    needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed < 0) return;
    if (text->length + (size_t)needed + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 256;
        char* grown;
        while (text->length + (size_t)needed + 1 > capacity) capacity *= 2;
        grown = (char*)realloc(text->data, capacity);
        if (!grown) return;
        text->data = grown;
        text->capacity = capacity;
    }
    va_start(args, format);
    vsnprintf(text->data + text->length, (size_t)needed + 1, format, args);
    va_end(args);
    text->length += (size_t)needed;
}

static const char* text_str(const Text* text) { return text->data ? text->data : ""; }

/* Appends text with & < > " escaped. */
static void text_add_escaped(Text* text, const char* raw) {
    const char* p;
    for (p = raw; *p; ++p) {
        switch (*p) {
        case '&': text_add(text, "&amp;"); break;
        case '<': text_add(text, "&lt;"); break;
        case '>': text_add(text, "&gt;"); break;
        case '"': text_add(text, "&quot;"); break;
        default: text_add(text, "%c", *p);
        }
    }
}

/* ---- Paths (the same rules in all four languages, see the top of the file) ---------------------------------------- */

static int is_sep(char c) {
#ifdef _WIN32
    return c == '\\' || c == '/';
#else
    return c == '/';
#endif
}

static size_t root_length(const char* p) {
    const size_t n = strlen(p);
#ifdef _WIN32
    if (n >= 3 && p[1] == ':' && is_sep(p[2])) return 3;
    if (n >= 2 && is_sep(p[0]) && is_sep(p[1])) return 2;
#endif
    return n > 0 && is_sep(p[0]) ? 1 : 0;
}

static int is_absolute(const char* p) {
#ifdef _WIN32
    if (strlen(p) >= 2 && p[1] == ':') return 1;
#endif
    return p[0] != '\0' && is_sep(p[0]);
}

/* malloc'd normalized copy. */
static char* normalize(const char* path) {
    size_t length = strlen(path);
    char* p = (char*)malloc(length + 2);
    if (!p) return NULL;
    memcpy(p, path, length + 1);
#ifdef _WIN32
    {
        size_t i;
        for (i = 0; i < length; ++i)
            if (p[i] == '/') p[i] = '\\';
    }
    if (length == 2 && p[1] == ':') {
        p[2] = '\\';
        p[3] = '\0';
        length = 3;
    }
#endif
    while (length > root_length(p) && is_sep(p[length - 1])) p[--length] = '\0';
    return p;
}

/* malloc'd base + separator + name (no second separator when base already ends with one). */
static char* join(const char* base, const char* name) {
    const size_t base_length = strlen(base);
    const size_t name_length = strlen(name);
    const int add_sep = base_length > 0 && !is_sep(base[base_length - 1]);
    char* out = (char*)malloc(base_length + name_length + 2);
    char* p;
    if (!out) return NULL;
    memcpy(out, base, base_length);
    p = out + base_length;
    if (add_sep) *p++ = SEP;
    memcpy(p, name, name_length + 1);
    return out;
}

/* malloc'd parent; NULL for a root (or a path without a separator). */
static char* parent_of(const char* p) {
    const size_t root = root_length(p);
    const char* cut = strrchr(p, SEP);
    if (strlen(p) <= root) return NULL;
    if (!cut) return NULL;
    return (size_t)(cut - p) < root ? str_dup_n(p, root) : str_dup_n(p, (size_t)(cut - p));
}

/* malloc'd root of a path ("" when there is none). */
static char* root_of(const char* p) {
#ifdef _WIN32
    return strlen(p) >= 3 && p[1] == ':' && is_sep(p[2]) ? str_dup_n(p, 3) : str_dup("");
#else
    (void)p;
    return str_dup("/");
#endif
}

#ifdef _WIN32
static wchar_t* to_wide(const char* utf8) {
    const int count = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t* wide;
    if (count <= 0) return NULL;
    wide = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)count);
    if (!wide) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, count)) {
        free(wide);
        return NULL;
    }
    return wide;
}

static char* to_utf8(const wchar_t* wide) {
    const int count = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char* utf8;
    if (count <= 0) return str_dup("");
    utf8 = (char*)malloc((size_t)count);
    if (!utf8) return NULL;
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, count, NULL, NULL)) utf8[0] = '\0';
    return utf8;
}
#endif

/* An environment variable as a malloc'd UTF-8 string; NULL when it is not set or empty. */
static char* env_dup(const char* name) {
#ifdef _WIN32
    wchar_t* wide_name = to_wide(name);
    wchar_t* wide;
    DWORD size;
    char* value;
    if (!wide_name) return NULL;
    size = GetEnvironmentVariableW(wide_name, NULL, 0);
    if (size == 0) {
        free(wide_name);
        return NULL;
    }
    wide = (wchar_t*)malloc(sizeof(wchar_t) * size);
    if (!wide || GetEnvironmentVariableW(wide_name, wide, size) == 0) {
        free(wide);
        free(wide_name);
        return NULL;
    }
    free(wide_name);
    value = to_utf8(wide);
    free(wide);
    if (value && !value[0]) {
        free(value);
        value = NULL;
    }
    return value;
#else
    const char* value = getenv(name);
    return value && value[0] ? str_dup(value) : NULL;
#endif
}

/* ---- Reading the file system --------------------------------------------------------------------------------------- */

/* Operating system error code -> error title (see the top of the file). */
static const char* error_title(long code) {
#ifdef _WIN32
    switch (code) {
    case 2: case 3: case 15: case 53: case 67: case 123: case 161: return "Folder not found";
    case 5: return "Access denied";
    default: return "Cannot read this folder";
    }
#else
    if (code == ENOENT || code == ENOTDIR) return "Folder not found";
    if (code == EACCES || code == EPERM) return "Access denied";
    return "Cannot read this folder";
#endif
}

typedef struct {
    int folder;
    int read_only; /* Windows FILE_ATTRIBUTE_READONLY / no write bit at all */
    unsigned long long size;
    long long modified;
} Stat;

#ifdef _WIN32
static long long unix_seconds(FILETIME time) {
    const unsigned long long ticks = ((unsigned long long)time.dwHighDateTime << 32) | time.dwLowDateTime;
    return ((long long)ticks - 116444736000000000LL) / 10000000LL;
}

static void fill_stat(Stat* out, DWORD attributes, DWORD size_high, DWORD size_low, FILETIME written) {
    out->folder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->read_only = (attributes & FILE_ATTRIBUTE_READONLY) != 0;
    out->size = ((unsigned long long)size_high << 32) | size_low;
    out->modified = unix_seconds(written);
}
#endif

/* stat following links. 0 on success, otherwise the operating system's error code. */
static long stat_follow(const char* path, Stat* out) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data;
    wchar_t* wide = to_wide(path);
    long code = 0;
    if (!wide) return ERROR_INVALID_NAME;
    if (!GetFileAttributesExW(wide, GetFileExInfoStandard, &data)) {
        code = (long)GetLastError();
        if (code == ERROR_SHARING_VIOLATION) {
            /* Files held open exclusively (pagefile.sys): the directory entry still has the metadata. */
            WIN32_FIND_DATAW found;
            HANDLE handle = FindFirstFileW(wide, &found);
            if (handle != INVALID_HANDLE_VALUE) {
                FindClose(handle);
                data.dwFileAttributes = found.dwFileAttributes;
                data.nFileSizeHigh = found.nFileSizeHigh;
                data.nFileSizeLow = found.nFileSizeLow;
                data.ftLastWriteTime = found.ftLastWriteTime;
                code = 0;
            } else {
                code = (long)GetLastError();
            }
        }
        if (code) {
            free(wide);
            return code;
        }
    }
    if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        /* A link: read what it points to. */
        BY_HANDLE_FILE_INFORMATION info;
        HANDLE handle = CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (handle == INVALID_HANDLE_VALUE) {
            code = (long)GetLastError();
            free(wide);
            return code ? code : 1;
        }
        if (!GetFileInformationByHandle(handle, &info)) {
            code = (long)GetLastError();
            CloseHandle(handle);
            free(wide);
            return code ? code : 1;
        }
        CloseHandle(handle);
        fill_stat(out, info.dwFileAttributes, info.nFileSizeHigh, info.nFileSizeLow, info.ftLastWriteTime);
    } else {
        fill_stat(out, data.dwFileAttributes, data.nFileSizeHigh, data.nFileSizeLow, data.ftLastWriteTime);
    }
    free(wide);
    return 0;
#else
    struct stat st;
    if (stat(path, &st) != 0) return errno ? (long)errno : (long)EIO;
    out->folder = S_ISDIR(st.st_mode);
    out->read_only = (st.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0;
    out->size = (unsigned long long)st.st_size;
    out->modified = (long long)st.st_mtime;
    return 0;
#endif
}

static int is_folder(const char* path) {
    Stat st;
    return stat_follow(path, &st) == 0 && st.folder;
}

static void clear_entries(void) {
    size_t i;
    for (i = 0; i < g_entry_count; ++i) free(g_entries[i].name);
    g_entry_count = 0;
}

/* Adds one entry of the current folder; hidden_attribute is the entry's own (not followed) Windows hidden attribute. */
static void add_entry(const char* name, int hidden_attribute) {
    Entry entry;
    Stat st;
    char* full;
    if (g_entry_count == g_entry_capacity) {
        const size_t capacity = g_entry_capacity ? g_entry_capacity * 2 : 64;
        Entry* grown = (Entry*)realloc(g_entries, sizeof(Entry) * capacity);
        if (!grown) return;
        g_entries = grown;
        g_entry_capacity = capacity;
    }
    memset(&entry, 0, sizeof entry);
    entry.name = str_dup(name);
    if (!entry.name) return;
    entry.kind = KIND_UNKNOWN;
    entry.hidden = name[0] == '.' || hidden_attribute;
    full = join(g_current, name);
    if (full && stat_follow(full, &st) == 0) {
        entry.kind = st.folder ? KIND_FOLDER : KIND_FILE;
        if (entry.kind == KIND_FILE) {
            entry.size = st.size;
            entry.read_only = st.read_only;
        }
        entry.modified = st.modified;
    }
    free(full);
    g_entries[g_entry_count++] = entry;
}

/* Byte comparison with only A-Z folded; ties by the original bytes; a prefix comes first. */
static int name_compare(const char* a, const char* b) {
    const size_t la = strlen(a);
    const size_t lb = strlen(b);
    const size_t n = la < lb ? la : lb;
    size_t i;
    int raw;
    for (i = 0; i < n; ++i) {
        unsigned char x = (unsigned char)a[i];
        unsigned char y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + 32);
        if (x != y) return x < y ? -1 : 1;
    }
    if (la != lb) return la < lb ? -1 : 1;
    raw = memcmp(a, b, la);
    return raw < 0 ? -1 : raw > 0 ? 1 : 0;
}

static int entry_compare(const void* left, const void* right) {
    const Entry* a = (const Entry*)left;
    const Entry* b = (const Entry*)right;
    const int fa = a->kind == KIND_FOLDER;
    const int fb = b->kind == KIND_FOLDER;
    if (fa != fb) return fa ? -1 : 1;
    return name_compare(a->name, b->name);
}

/* Reads the current folder: on success fills g_entries and clears g_error; on failure g_entries is empty and g_error is the
 * error title. */
static void read_folder(void) {
    Stat st;
    long code;
    clear_entries();
    g_error = NULL;
    code = stat_follow(g_current, &st);
    if (code) {
        g_error = error_title(code);
        return;
    }
    if (!st.folder) {
        g_error = "Not a folder";
        return;
    }
#ifdef _WIN32
    {
        char* pattern = join(g_current, "*");
        wchar_t* wide = pattern ? to_wide(pattern) : NULL;
        WIN32_FIND_DATAW found;
        HANDLE handle;
        free(pattern);
        if (!wide) {
            g_error = error_title(ERROR_INVALID_NAME);
            return;
        }
        handle = FindFirstFileW(wide, &found);
        free(wide);
        if (handle == INVALID_HANDLE_VALUE) {
            code = (long)GetLastError();
            if (code != ERROR_FILE_NOT_FOUND) g_error = error_title(code); /* no entry at all (a drive root): empty */
            return;
        }
        do {
            char* name;
            if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
            name = to_utf8(found.cFileName);
            if (!name) continue;
            add_entry(name, (found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0);
            free(name);
        } while (FindNextFileW(handle, &found));
        FindClose(handle);
    }
#else
    {
        DIR* dir = opendir(g_current);
        struct dirent* item;
        if (!dir) {
            g_error = error_title(errno ? (long)errno : (long)EIO);
            return;
        }
        while ((item = readdir(dir)) != NULL) {
            if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0) continue;
            add_entry(item->d_name, 0);
        }
        closedir(dir);
    }
#endif
    if (g_entry_count > 1) qsort(g_entries, g_entry_count, sizeof(Entry), entry_compare);
}

/* ---- Display ------------------------------------------------------------------------------------------------------- */

/* One decimal place in integer arithmetic, rounding half up (not a float format: languages round an exact half
 * differently, 1280 B = 1.25 KB would disagree). */
static void size_text(unsigned long long bytes, char* out, size_t capacity) {
    static const char* const units[] = {"KB", "MB", "GB"};
    unsigned long long divisor = 1024;
    unsigned long long tenths;
    int unit = 0;
    if (bytes < 1024) {
        snprintf(out, capacity, "%llu B", bytes);
        return;
    }
    while (unit < 2 && bytes >= divisor * 1024) {
        divisor *= 1024;
        ++unit;
    }
    tenths = (bytes * 10 + divisor / 2) / divisor;
    snprintf(out, capacity, "%llu.%llu %s", tenths / 10, tenths % 10, units[unit]);
}

/* Local date and time of day ("YYYY-MM-DD", "HH:MM"). */
static void local_parts(long long seconds, char* date, size_t date_capacity, char* clock, size_t clock_capacity) {
    const time_t t = (time_t)seconds;
    struct tm tm;
    memset(&tm, 0, sizeof tm);
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    snprintf(date, date_capacity, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    snprintf(clock, clock_capacity, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

/* "Folder", "Unknown", "File" or "<EXT> file" (the extension with a-z upper-cased); malloc'd. */
static char* type_text(const Entry* entry) {
    const char* dot;
    char* text;
    size_t ext_length;
    size_t i;
    if (entry->kind == KIND_FOLDER) return str_dup("Folder");
    if (entry->kind == KIND_UNKNOWN) return str_dup("Unknown");
    dot = strrchr(entry->name, '.');
    if (!dot || dot == entry->name || dot[1] == '\0') return str_dup("File");
    ext_length = strlen(dot + 1);
    text = (char*)malloc(ext_length + sizeof " file");
    if (!text) return NULL;
    for (i = 0; i < ext_length; ++i) {
        const char c = dot[1 + i];
        text[i] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    }
    memcpy(text + ext_length, " file", sizeof " file");
    return text;
}

static const char* attributes_text(const Entry* entry) {
    if (entry->hidden && entry->read_only) return "hidden, read-only";
    if (entry->hidden) return "hidden";
    if (entry->read_only) return "read-only";
    return "none";
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled)
        kui_element_set_attribute(element, "disabled", 0, "", 0);
    else
        kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static int show_hidden(void) {
    KuiElement* box = kuex_by_id(g_doc, "showHidden");
    int checked = 0;
    if (!box) return 0;
    if (kui_element_get_checked(box, &checked) != KUI_OK) checked = 0;
    kui_element_release(box);
    return checked;
}

static const Entry* selected_entry(void) {
    size_t i;
    if (!g_selected) return NULL;
    for (i = 0; i < g_row_count; ++i)
        if (strcmp(g_entries[g_rows[i]].name, g_selected) == 0) return &g_entries[g_rows[i]];
    return NULL;
}

static void set_selected(const char* name) {
    free(g_selected);
    g_selected = name ? str_dup(name) : NULL;
}

/* "row dir" / "row file" / "row unknown", plus " hidden-item", plus " selected" for the selected item. */
static void row_class_text(const Entry* entry, char* out, size_t capacity) {
    snprintf(out, capacity, "%s%s%s",
             entry->kind == KIND_FOLDER ? "row dir" : entry->kind == KIND_FILE ? "row file" : "row unknown",
             entry->hidden ? " hidden-item" : "", g_selected && strcmp(entry->name, g_selected) == 0 ? " selected" : "");
}

static void render_details(void) {
    const Entry* entry = selected_entry();
    char* type;
    if (!entry) {
        kuex_set_text(g_doc, "selName", "Nothing selected");
        kuex_set_text(g_doc, "selType", KX_DASH);
        kuex_set_text(g_doc, "selSize", KX_DASH);
        kuex_set_text(g_doc, "selDate", KX_DASH);
        kuex_set_text(g_doc, "selClock", "");
        kuex_set_text(g_doc, "selAttrs", KX_DASH);
        set_disabled("openBtn", 1);
        return;
    }
    kuex_set_text(g_doc, "selName", entry->name);
    type = type_text(entry);
    kuex_set_text(g_doc, "selType", type ? type : "");
    free(type);
    if (entry->kind == KIND_FILE) {
        char size[32];
        size_text(entry->size, size, sizeof size);
        kuex_set_text(g_doc, "selSize", size);
    } else {
        kuex_set_text(g_doc, "selSize", KX_DASH);
    }
    if (entry->kind == KIND_UNKNOWN) {
        kuex_set_text(g_doc, "selDate", KX_DASH);
        kuex_set_text(g_doc, "selClock", "");
    } else {
        char date[32];
        char clock[16];
        local_parts(entry->modified, date, sizeof date, clock, sizeof clock);
        kuex_set_text(g_doc, "selDate", date);
        kuex_set_text(g_doc, "selClock", clock);
    }
    kuex_set_text(g_doc, "selAttrs", attributes_text(entry));
    set_disabled("openBtn", entry->kind != KIND_FOLDER);
}

/* The list, the error / empty folder notices and the status line; the selection is kept by name (dropped when it is gone). */
static void render_list(void) {
    const int hidden_shown = show_hidden();
    size_t folders = 0;
    size_t files = 0;
    size_t hidden = 0;
    size_t visible = 0;
    size_t i;
    Text html = {0};
    g_row_count = 0;
    for (i = 0; i < g_entry_count; ++i) {
        const Entry* entry = &g_entries[i];
        if (entry->hidden && !hidden_shown) {
            ++hidden;
            continue;
        }
        ++visible;
        if (entry->kind == KIND_FOLDER)
            ++folders;
        else
            ++files;
        if (g_row_count < MAX_ROWS) g_rows[g_row_count++] = i;
    }
    if (!selected_entry()) set_selected(NULL);

    for (i = 0; i < g_row_count; ++i) {
        const Entry* entry = &g_entries[g_rows[i]];
        char* type = type_text(entry);
        char size[32];
        char date[32];
        char clock[16];
        size[0] = '\0';
        if (entry->kind == KIND_FILE) size_text(entry->size, size, sizeof size);
        char row_class[48];
        row_class_text(entry, row_class, sizeof row_class);
        text_add(&html, "<div class=\"%s\" data-index=\"%u\" role=\"listitem\"><span class=\"icon\"></span><span class=\"c-name\">",
                 row_class, (unsigned)i);
        text_add_escaped(&html, entry->name);
        text_add(&html, "</span><span class=\"c-type\">");
        text_add_escaped(&html, type ? type : "");
        text_add(&html, "</span><span class=\"c-size\">%s</span><span class=\"c-time\">", size);
        if (entry->kind != KIND_UNKNOWN) {
            local_parts(entry->modified, date, sizeof date, clock, sizeof clock);
            text_add(&html, "%s %s", date, clock);
        }
        text_add(&html, "</span></div>");
        free(type);
    }
    kuex_set_inner_html(g_doc, "list", text_str(&html));
    free(html.data);

    set_attr("error", "class", g_error ? "notice" : "notice kx-hidden");
    kuex_set_text(g_doc, "errorTitle", g_error ? g_error : "");
    kuex_set_text(g_doc, "errorPath", g_error ? g_current : "");
    set_attr("empty", "class", !g_error && visible == 0 ? "notice" : "notice kx-hidden");

    if (g_error) {
        kuex_set_text(g_doc, "status", "Not available");
    } else {
        Text status = {0};
        text_add(&status, "%u %s " KX_DOT " %u %s", (unsigned)folders, folders == 1 ? "folder" : "folders", (unsigned)files,
                 files == 1 ? "file" : "files");
        if (hidden > 0) text_add(&status, " " KX_DOT " %u hidden", (unsigned)hidden);
        if (visible > g_row_count) text_add(&status, " " KX_DOT " showing the first %u", (unsigned)MAX_ROWS);
        kuex_set_text(g_doc, "status", text_str(&status));
        free(status.data);
    }
    render_details();
}

/* Selects another item: only the old and the new row get their class back and the details are redrawn. Rebuilding the list
 * would take the clicked row out of the document, and the dblclick of the same press would be lost. */
static void select_name(const char* name) {
    char* old = g_selected;
    size_t i;
    g_selected = str_dup(name);
    for (i = 0; i < g_row_count; ++i) {
        const Entry* entry = &g_entries[g_rows[i]];
        if (strcmp(entry->name, name) == 0 || (old && strcmp(entry->name, old) == 0)) {
            char selector[64];
            char row_class[48];
            KuiElement* row = NULL;
            snprintf(selector, sizeof selector, "#list .row[data-index=\"%u\"]", (unsigned)i);
            if (kui_document_query_selector(g_doc, selector, 0, &row) != KUI_OK || !row) continue;
            row_class_text(entry, row_class, sizeof row_class);
            kui_element_set_attribute(row, "class", 0, row_class, 0);
            kui_element_release(row);
        }
    }
    free(old);
    render_details();
}

static void render_places(void) {
    Text html = {0};
    size_t i;
    for (i = 0; i < g_place_count; ++i) {
        text_add(&html, "<button class=\"place%s\" type=\"button\" data-index=\"%u\" title=\"",
                 strcmp(g_places[i].path, g_current) == 0 ? " active" : "", (unsigned)i);
        text_add_escaped(&html, g_places[i].path);
        text_add(&html, "\">");
        text_add_escaped(&html, g_places[i].name);
        text_add(&html, "</button>");
    }
    kuex_set_inner_html(g_doc, "places", text_str(&html));
    free(html.data);
}

static void navigate(const char* path) {
    char* normal = normalize(path);
    char* parent;
    if (!normal) return;
    free(g_current);
    g_current = normal;
    set_selected(NULL);
    kuex_set_value(g_doc, "address", g_current);
    parent = parent_of(g_current);
    set_disabled("upBtn", parent == NULL);
    free(parent);
    read_folder();
    render_list();
    render_places();
}

static void go_to_address(void) {
    KuiElement* address = kuex_by_id(g_doc, "address");
    char* text = kuex_value_dup(address);
    char* start;
    char* end;
    if (address) kui_element_release(address);
    if (!text) return;
    start = text;
    while (*start == ' ' || *start == '\t') ++start;
    if (!*start) {
        free(text);
        return;
    }
    end = start + strlen(start);
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) --end;
    *end = '\0';
    if (is_absolute(start)) {
        navigate(start);
    } else {
        char* joined = join(g_current, start);
        if (joined) navigate(joined);
        free(joined);
    }
    free(text);
}

static void open_folder_entry(const Entry* entry) {
    char* path;
    if (!entry || entry->kind != KIND_FOLDER) return;
    path = join(g_current, entry->name);
    if (path) navigate(path);
    free(path);
}

/* data-index of the event target as a number; -1 when the target has none. */
static long target_index(KuiEvent* event) {
    KuiElement* target = NULL;
    char index[32];
    size_t length = 0;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return -1;
    index[0] = '\0';
    if (kui_element_get_attribute(target, "data-index", 0, index, sizeof index, &length) != KUI_OK) index[0] = '\0';
    index[sizeof index - 1] = '\0';
    kui_element_release(target);
    if (!index[0]) return -1;
    return (long)strtoul(index, NULL, 10);
}

/* The target of a click / double click is a row (the row's children do not take the mouse); data-index indexes g_rows. */
static const Entry* row_of(KuiEvent* event) {
    const long row = target_index(event);
    return row >= 0 && (size_t)row < g_row_count ? &g_entries[g_rows[row]] : NULL;
}

static void on_up(KuiEvent* event, void* user_data) {
    char* parent = parent_of(g_current);
    (void)event;
    (void)user_data;
    if (parent) navigate(parent);
    free(parent);
}

static void on_refresh(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    read_folder();
    render_list();
}

static void on_go(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    go_to_address();
}

static void on_address_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") == 0) go_to_address();
}

static void on_open(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    open_folder_entry(selected_entry());
}

static void on_show_hidden(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    render_list();
}

static void on_list_click(KuiEvent* event, void* user_data) {
    const Entry* entry = row_of(event);
    (void)user_data;
    if (entry && (!g_selected || strcmp(entry->name, g_selected) != 0)) { /* the selected row again (the second click of a
                                                                              double click): no redraw */
        select_name(entry->name);
    }
}

static void on_list_dblclick(KuiEvent* event, void* user_data) {
    (void)user_data;
    open_folder_entry(row_of(event));
}

static void on_places_click(KuiEvent* event, void* user_data) {
    const long index = target_index(event);
    (void)user_data;
    if (index >= 0 && (size_t)index < g_place_count) navigate(g_places[index].path);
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

/* A place is listed only when it is an existing folder. Takes ownership of path. */
static void add_place(const char* name, char* path) {
    char* normal;
    if (!path || !path[0] || g_place_count == MAX_PLACES) {
        free(path);
        return;
    }
    normal = normalize(path);
    free(path);
    if (normal && is_folder(normal)) {
        g_places[g_place_count].name = name;
        g_places[g_place_count].path = normal;
        ++g_place_count;
    } else {
        free(normal);
    }
}

static int ready(const KuiCExampleHost* host) {
    char* start_env;
    char* home;
    char* temp;
    char* start;
    g_doc = host->document;

    /* The start folder and the places (see the top of the file). */
    start_env = env_dup("KUI_EXAMPLE_START_DIR");
#ifdef _WIN32
    home = env_dup("USERPROFILE");
    temp = env_dup("TEMP");
    if (!temp) temp = env_dup("TMP");
    start = normalize(start_env ? start_env : home ? home : "C:\\");
#else
    home = env_dup("HOME");
    temp = env_dup("TMPDIR");
    if (!temp) temp = str_dup("/tmp");
    start = normalize(start_env ? start_env : home ? home : "/");
#endif
    if (!start) return 1;
    if (start_env) add_place("Start folder", str_dup(start));
    if (home) {
        char* home_normal = normalize(home);
        add_place("Home", str_dup(home));
        if (home_normal) {
            add_place("Desktop", join(home_normal, "Desktop"));
            add_place("Documents", join(home_normal, "Documents"));
        }
        free(home_normal);
    }
    add_place("Temp", temp); /* takes temp */
    add_place("Root", root_of(start));
    navigate(start);
    free(start);
    free(start_env);
    free(home);

    if (kuex_on(g_doc, "upBtn", "click", on_up, NULL)) return 1;
    if (kuex_on(g_doc, "refreshBtn", "click", on_refresh, NULL)) return 1;
    if (kuex_on(g_doc, "goBtn", "click", on_go, NULL)) return 1;
    if (kuex_on(g_doc, "address", "keydown", on_address_key, NULL)) return 1;
    if (kuex_on(g_doc, "openBtn", "click", on_open, NULL)) return 1;
    if (kuex_on(g_doc, "showHidden", "change", on_show_hidden, NULL)) return 1;
    if (kuex_on(g_doc, "list", "click", on_list_click, NULL)) return 1;
    if (kuex_on(g_doc, "list", "dblclick", on_list_dblclick, NULL)) return 1;
    if (kuex_on(g_doc, "places", "click", on_places_click, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_file_explorer",
    "KUI — File Explorer",
    800, 600,
    0,
    "apps/file_explorer/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
