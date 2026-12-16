/* =========================================================================
 * test_kui_c_abi.c - C ABI regression tests, written in C on purpose
 *
 * Written in C rather than C++ so that it also proves kui_c.h is C-clean and
 * that the ABI is usable from a translation unit with no C++ runtime at all.
 * ========================================================================= */
#include <kui_c.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

/* Compile-time ABI tripwires. A source-compatible edit can still break every
 * foreign-language binding if an enum value or public POD layout moves. */
static_assert(sizeof(KuiVersion) == 12, "KuiVersion ABI size changed");
static_assert(sizeof(KuiRect) == 16, "KuiRect ABI size changed");
static_assert(sizeof(KuiCMonitorInfo) == 40, "KuiCMonitorInfo ABI size changed");
#if UINTPTR_MAX == UINT64_MAX
static_assert(sizeof(KuiWindowProps) == 80, "KuiWindowProps x64 ABI size changed");
#endif
static_assert(KUI_OK == 0, "KuiStatus ABI value changed");
static_assert(KUI_ERR_INVALID_ARG == 1, "KuiStatus ABI value changed");
static_assert(KUI_ERR_BUFFER_TOO_SMALL == 8, "KuiStatus ABI value changed");
static_assert(KUI_C_MOUSE_MOVED == 0, "KuiCMouseEventType ABI value changed");
static_assert(KUI_C_MOUSE_PRESSED == 1, "KuiCMouseEventType ABI value changed");
static_assert(KUI_C_MOUSE_RELEASED == 2, "KuiCMouseEventType ABI value changed");
static_assert(KUI_C_MOUSE_WHEEL == 3, "KuiCMouseEventType ABI value changed");
static_assert(KUI_C_KEY_DOWN == 0, "KuiCKeyEventType ABI value changed");
static_assert(KUI_C_KEY_UP == 1, "KuiCKeyEventType ABI value changed");

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, what)                                                  \
    do {                                                                   \
        if (cond) {                                                        \
            ++g_passed;                                                    \
        } else {                                                           \
            ++g_failed;                                                    \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, (what));      \
        }                                                                  \
    } while (0)

#define CHECK_STATUS(expr, expected, what)                                 \
    do {                                                                   \
        KuiStatus _s = (expr);                                             \
        if (_s == (expected)) {                                            \
            ++g_passed;                                                    \
        } else {                                                           \
            ++g_failed;                                                    \
            printf("  FAIL %s:%d  %s -- expected %s, got %s\n",            \
                   __FILE__, __LINE__, (what),                             \
                   kui_status_message(expected), kui_status_message(_s));  \
        }                                                                  \
    } while (0)

static const char* kHtml =
    "<html><body>"
    "  <h1 id='title' class='greeting big'>Hello</h1>"
    "  <p id='empty'></p>"
    "</body></html>";

/* ------------------------------------------------------------------------- */
static void test_version_and_status(void) {
    KuiVersion v = kui_get_version();
    printf("[version & status]\n");
    CHECK(v.major == KUI_C_API_VERSION_MAJOR, "runtime/header major aligned");
    CHECK(v.minor == KUI_C_API_VERSION_MINOR, "runtime/header minor aligned");
    CHECK(v.patch == KUI_C_API_VERSION_PATCH, "runtime/header patch aligned");
    CHECK(kui_status_message(KUI_OK) != NULL, "status message never NULL");
    CHECK(strcmp(kui_status_message(KUI_ERR_NOT_FOUND), "not found") == 0,
          "NOT_FOUND message");
    /* An out-of-range value must still return a usable string, not crash. */
    CHECK(kui_status_message((KuiStatus)12345) != NULL,
          "unknown status still yields a string");
}

/* ------------------------------------------------------------------------- */
static void test_null_arguments(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    size_t       len = 0;
    char         buf[8];

    printf("[null arguments]\n");
    CHECK_STATUS(kui_document_create(NULL), KUI_ERR_INVALID_ARG, "create(NULL)");
    CHECK_STATUS(kui_document_release(NULL), KUI_ERR_INVALID_ARG, "release(NULL)");
    CHECK_STATUS(kui_document_retain(NULL), KUI_ERR_INVALID_ARG, "retain(NULL)");
    CHECK_STATUS(kui_element_release(NULL), KUI_ERR_INVALID_ARG, "el release(NULL)");
    CHECK_STATUS(kui_element_get_tag_name(NULL, buf, sizeof buf, &len),
                 KUI_ERR_INVALID_ARG, "get_tag_name(NULL)");

    CHECK_STATUS(kui_document_create(&doc), KUI_OK, "create");
    CHECK_STATUS(kui_document_body(doc, NULL), KUI_ERR_INVALID_ARG, "body(out=NULL)");
    CHECK_STATUS(kui_document_get_element_by_id(doc, "x", 0, NULL),
                 KUI_ERR_INVALID_ARG, "by_id(out=NULL)");
    CHECK_STATUS(kui_element_has_attribute(NULL, "a", 0, NULL),
                 KUI_ERR_INVALID_ARG, "has_attribute all NULL");
    (void)el;
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* T-BUG-LOAD-HTML-FILE-MISSING-FILE-REPORTS-SUCCESS: a file that cannot be opened is KUI_ERR_IO and
 * leaves the document (content and base path) exactly as it was; an empty file is a valid load. */
static int write_text_file(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    fputs(text, f);
    fclose(f);
    return 1;
}

static void test_load_html_file(void) {
    static const char kProbe[] = "kui_c_abi_load_file_probe.html";
    static const char kEmpty[] = "kui_c_abi_load_file_empty.html";
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    char         base[64];
    size_t       len = 0;

    printf("[load_html_file]\n");
    CHECK_STATUS(kui_document_create(&doc), KUI_OK, "create");
    CHECK_STATUS(kui_document_load_html_file(NULL, kProbe, 0), KUI_ERR_INVALID_ARG, "load file: NULL doc");
    CHECK_STATUS(kui_document_load_html_file(doc, NULL, 0), KUI_ERR_INVALID_ARG, "load file: NULL path");

    CHECK_STATUS(kui_document_load_html(doc, "<html><body><p id='before'>kept</p></body></html>", 0),
                 KUI_OK, "seed document");
    CHECK_STATUS(kui_document_set_base_path(doc, "keep/", 0), KUI_OK, "seed base path");

    /* Missing file: IO error, nothing changes. */
    remove(kProbe);
    CHECK_STATUS(kui_document_load_html_file(doc, "kui_c_abi_no_such_file.html", 0), KUI_ERR_IO,
                 "load file: missing file is an I/O error");
    CHECK_STATUS(kui_document_load_html_file(doc, "no_such_dir/kui_c_abi_no_such_file.html", 0), KUI_ERR_IO,
                 "load file: missing file in a missing directory is an I/O error");
    CHECK_STATUS(kui_document_get_element_by_id(doc, "before", 0, &el), KUI_OK,
                 "failed load kept the old page");
    if (el) { kui_element_release(el); el = NULL; }
    CHECK_STATUS(kui_document_get_base_path(doc, base, sizeof base, &len), KUI_OK, "get base path");
    CHECK(strcmp(base, "keep/") == 0, "failed load kept the base path");

    /* A directory cannot be loaded either. */
    CHECK_STATUS(kui_document_load_html_file(doc, ".", 0), KUI_ERR_IO, "load file: a directory is an I/O error");
    CHECK_STATUS(kui_document_get_element_by_id(doc, "before", 0, &el), KUI_OK,
                 "directory load kept the old page");
    if (el) { kui_element_release(el); el = NULL; }

    /* Existing file (relative to the current directory); path_len cuts the string short. */
    if (write_text_file(kProbe, "<html><body><p id='from-file'>hello</p></body></html>")) {
        char padded[96];
        snprintf(padded, sizeof padded, "%sXXXX", kProbe);
        CHECK_STATUS(kui_document_load_html_file(doc, padded, strlen(kProbe)), KUI_OK,
                     "load file: existing file, explicit path_len");
        CHECK_STATUS(kui_document_get_element_by_id(doc, "from-file", 0, &el), KUI_OK, "file content is loaded");
        if (el) { kui_element_release(el); el = NULL; }
        CHECK_STATUS(kui_document_get_element_by_id(doc, "before", 0, &el), KUI_ERR_NOT_FOUND,
                     "successful load replaced the old page");
        remove(kProbe);
    } else {
        CHECK(0, "could not write the probe file in the current directory");
    }

    /* An empty file is a valid (empty) document, not an error. */
    if (write_text_file(kEmpty, "")) {
        CHECK_STATUS(kui_document_load_html_file(doc, kEmpty, 0), KUI_OK, "load file: empty file is a load");
        CHECK_STATUS(kui_document_get_element_by_id(doc, "from-file", 0, &el), KUI_ERR_NOT_FOUND,
                     "empty file replaced the old page");
        remove(kEmpty);
    } else {
        CHECK(0, "could not write the empty probe file");
    }

    kui_document_release(doc);
}

/* T-BUG-WIN-NARROW-FILE-OPEN-NON-ASCII-PATH: paths are UTF-8. A file whose name contains non-ASCII
 * characters (here U+8DEF U+5F84, written as UTF-8 escapes so the source encoding does not matter) must load;
 * on Windows the engine used to read it through an ANSI-code-page file API and report an I/O error. */
static int write_text_file_utf8_path(const char* utf8_path, const char* text) {
#ifdef _WIN32
    wchar_t wide[260];
    FILE*   f;
    int     n = MultiByteToWideChar(CP_UTF8, 0, utf8_path, -1, wide, 260);
    if (n <= 0) return 0;
    f = _wfopen(wide, L"wb");
#else
    FILE* f = fopen(utf8_path, "wb");
#endif
    if (!f) return 0;
    fputs(text, f);
    fclose(f);
    return 1;
}

static void remove_file_utf8_path(const char* utf8_path) {
#ifdef _WIN32
    wchar_t wide[260];
    if (MultiByteToWideChar(CP_UTF8, 0, utf8_path, -1, wide, 260) > 0) _wremove(wide);
#else
    remove(utf8_path);
#endif
}

static void test_load_html_file_non_ascii_path(void) {
    static const char kPath[] = "kui_c_abi_\xE8\xB7\xAF\xE5\xBE\x84_probe.html";
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;

    printf("[load_html_file non-ascii path]\n");
    CHECK_STATUS(kui_document_create(&doc), KUI_OK, "create");
    if (write_text_file_utf8_path(kPath, "<html><body><p id='from-utf8-path'>hello</p></body></html>")) {
        CHECK_STATUS(kui_document_load_html_file(doc, kPath, 0), KUI_OK,
                     "load file: a UTF-8 path with non-ASCII characters opens");
        CHECK_STATUS(kui_document_get_element_by_id(doc, "from-utf8-path", 0, &el), KUI_OK,
                     "content of the non-ASCII-named file is loaded");
        if (el) { kui_element_release(el); el = NULL; }
        remove_file_utf8_path(kPath);
    } else {
        CHECK(0, "could not write the non-ASCII-named probe file in the current directory");
    }
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
static void test_lookup_and_not_found(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;

    printf("[lookup]\n");
    CHECK_STATUS(kui_document_create(&doc), KUI_OK, "create");
    CHECK_STATUS(kui_document_load_html(doc, kHtml, 0), KUI_OK, "load_html");

    CHECK_STATUS(kui_document_body(doc, &el), KUI_OK, "body");
    CHECK(el != NULL, "body handle non-NULL");
    kui_element_release(el);
    el = NULL;

    CHECK_STATUS(kui_document_get_element_by_id(doc, "title", 0, &el), KUI_OK,
                 "get_element_by_id");
    kui_element_release(el);
    el = NULL;

    /* Absent id must report NOT_FOUND and leave out untouched at NULL. */
    CHECK_STATUS(kui_document_get_element_by_id(doc, "nope", 0, &el),
                 KUI_ERR_NOT_FOUND, "absent id");
    CHECK(el == NULL, "out stays NULL on NOT_FOUND");

    CHECK_STATUS(kui_document_query_selector(doc, ".greeting", 0, &el), KUI_OK,
                 "query_selector by class");
    kui_element_release(el);
    el = NULL;
    CHECK_STATUS(kui_document_query_selector(doc, ".absent", 0, &el),
                 KUI_ERR_NOT_FOUND, "query_selector no match");

    /* Explicit length instead of NUL termination: pass a longer buffer and say
     * how many bytes count. */
    CHECK_STATUS(kui_document_get_element_by_id(doc, "titleXXXX", 5, &el), KUI_OK,
                 "explicit length ignores trailing bytes");
    if (el) { kui_element_release(el); el = NULL; }

    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
static void test_two_call_string_pattern(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    size_t       need = 0, len = 0;
    /* Must be smaller than strlen(tag) + 1 to trigger truncation. The tag here
     * is "h1", so 3 bytes would fit exactly and correctly return KUI_OK. */
    char         small[2];
    char*        exact;

    printf("[two-call string pattern]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &el);

    /* 1. length query */
    CHECK_STATUS(kui_element_get_tag_name(el, NULL, 0, &need), KUI_OK,
                 "length query with NULL buffer");
    CHECK(need > 0, "reported length non-zero");

    /* 2. a buffer that is too small: truncated, NUL-terminated, full length
     *    still reported */
    CHECK_STATUS(kui_element_get_tag_name(el, small, sizeof small, &len),
                 KUI_ERR_BUFFER_TOO_SMALL, "too-small buffer");
    CHECK(small[sizeof small - 1] == '\0', "truncated output still NUL-terminated");
    CHECK(len == need, "out_len reports required length, not written length");

    /* 3. exactly-sized buffer (need + 1 for the terminator) */
    exact = (char*)malloc(need + 1);
    CHECK(exact != NULL, "malloc");
    if (exact) {
        CHECK_STATUS(kui_element_get_tag_name(el, exact, need + 1, &len), KUI_OK,
                     "exactly-sized buffer");
        CHECK(strlen(exact) == need, "written length matches reported");
        free(exact);
    }

    /* 4. length query without out_len has no observable effect -> error */
    CHECK_STATUS(kui_element_get_tag_name(el, NULL, 0, NULL), KUI_ERR_INVALID_ARG,
                 "no buffer and no out_len");

    /* 5. an empty value round-trips as length 0 rather than an error */
    {
        KuiElement* empty = NULL;
        char        buf[8];
        kui_document_get_element_by_id(doc, "empty", 0, &empty);
        CHECK_STATUS(kui_element_get_text_content(empty, buf, sizeof buf, &len),
                     KUI_OK, "empty text content");
        CHECK(len == 0 && buf[0] == '\0', "empty value is length 0, NUL-terminated");
        kui_element_release(empty);
    }

    kui_element_release(el);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
static void test_attributes(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    char         buf[64];
    size_t       len = 0;
    int          has = 0;

    printf("[attributes]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &el);

    CHECK_STATUS(kui_element_get_attribute(el, "class", 0, buf, sizeof buf, &len),
                 KUI_OK, "get existing attribute");
    CHECK(strcmp(buf, "greeting big") == 0, "attribute value");

    /* Absence must be NOT_FOUND, not an empty string -- otherwise a caller
     * cannot tell `class=""` from no class at all. */
    CHECK_STATUS(kui_element_get_attribute(el, "missing", 0, buf, sizeof buf, &len),
                 KUI_ERR_NOT_FOUND, "absent attribute is NOT_FOUND");

    CHECK_STATUS(kui_element_has_attribute(el, "class", 0, &has), KUI_OK, "has_attribute");
    CHECK(has == 1, "has_attribute true");
    CHECK_STATUS(kui_element_has_attribute(el, "missing", 0, &has), KUI_OK, "has_attribute 2");
    CHECK(has == 0, "has_attribute false");

    CHECK_STATUS(kui_element_set_attribute(el, "data-x", 0, "42", 0), KUI_OK, "set");
    CHECK_STATUS(kui_element_get_attribute(el, "data-x", 0, buf, sizeof buf, &len),
                 KUI_OK, "get after set");
    CHECK(strcmp(buf, "42") == 0, "value after set");

    /* Setting an empty value keeps the attribute present. */
    CHECK_STATUS(kui_element_set_attribute(el, "data-x", 0, "", 0), KUI_OK, "set empty");
    CHECK_STATUS(kui_element_has_attribute(el, "data-x", 0, &has), KUI_OK, "has after empty");
    CHECK(has == 1, "empty-valued attribute is still present");

    CHECK_STATUS(kui_element_remove_attribute(el, "data-x", 0), KUI_OK, "remove");
    CHECK_STATUS(kui_element_has_attribute(el, "data-x", 0, &has), KUI_OK, "has after remove");
    CHECK(has == 0, "removed attribute absent");

    kui_element_release(el);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* The reason handles are reference-counted rather than raw pointers: a handle
 * must not dangle when the element leaves the document. Reloading the HTML
 * replaces the entire old tree, which in a raw-pointer design would leave the
 * handle pointing at freed memory. */
static void test_handle_outlives_dom_removal(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    char         tag[64];
    size_t       len = 0;

    printf("[handle outlives DOM removal]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &el);

    CHECK_STATUS(kui_element_get_tag_name(el, tag, sizeof tag, &len), KUI_OK,
                 "tag before reload");
    CHECK(len > 0, "tag non-empty before reload");

    /* Replace the whole tree the element belonged to. */
    CHECK_STATUS(kui_document_load_html(doc, "<html><body><p>new</p></body></html>", 0),
                 KUI_OK, "reload replaces tree");

    /* The element is no longer reachable from the document... */
    {
        KuiElement* gone = NULL;
        CHECK_STATUS(kui_document_get_element_by_id(doc, "title", 0, &gone),
                     KUI_ERR_NOT_FOUND, "old id no longer in document");
    }

    /* ...but the handle we hold is still valid, because it owns a reference. */
    memset(tag, 0, sizeof tag);
    CHECK_STATUS(kui_element_get_tag_name(el, tag, sizeof tag, &len), KUI_OK,
                 "handle still usable after its element left the tree");
    CHECK(len > 0, "tag still readable after removal");

    kui_element_release(el);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* retain/release must balance: an extra retain keeps the object alive past the
 * first release. Verified by using the handle in between. */
static void test_retain_release_balance(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    char         tag[64];
    size_t       len = 0;

    printf("[retain/release balance]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &el);

    CHECK_STATUS(kui_element_retain(el), KUI_OK, "retain");
    CHECK_STATUS(kui_element_release(el), KUI_OK, "first release");
    /* Still alive thanks to the retain. */
    CHECK_STATUS(kui_element_get_tag_name(el, tag, sizeof tag, &len), KUI_OK,
                 "usable after balanced release");
    CHECK_STATUS(kui_element_release(el), KUI_OK, "final release");

    /* Same for the document handle. */
    CHECK_STATUS(kui_document_retain(doc), KUI_OK, "doc retain");
    CHECK_STATUS(kui_document_release(doc), KUI_OK, "doc release 1");
    CHECK_STATUS(kui_document_body(doc, &el), KUI_OK, "doc usable after balanced release");
    if (el) kui_element_release(el);
    CHECK_STATUS(kui_document_release(doc), KUI_OK, "doc final release");
}

/* ------------------------------------------------------------------------- */
static void test_create_element_and_text(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    char         buf[64];
    size_t       len = 0;

    printf("[create element & text]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);

    CHECK_STATUS(kui_document_create_element(doc, "div", 0, &el), KUI_OK, "create_element");
    CHECK(el != NULL, "new element handle");

    CHECK_STATUS(kui_element_set_text_content(el, "text via C", 0), KUI_OK, "set text");
    CHECK_STATUS(kui_element_get_text_content(el, buf, sizeof buf, &len), KUI_OK, "get text");
    CHECK(strcmp(buf, "text via C") == 0, "text round-trip");

    /* UTF-8 must survive unchanged. */
    CHECK_STATUS(kui_element_set_text_content(el, "\xE4\xB8\xAD\xE6\x96\x87", 0), KUI_OK,
                 "set UTF-8 text");
    CHECK_STATUS(kui_element_get_text_content(el, buf, sizeof buf, &len), KUI_OK,
                 "get UTF-8 text");
    CHECK(len == 6, "UTF-8 length is in bytes");
    CHECK(strcmp(buf, "\xE4\xB8\xAD\xE6\x96\x87") == 0, "UTF-8 bytes unchanged");

    kui_element_release(el);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
static void test_extended_dom(void) {
    KuiDocument* doc = NULL;
    KuiElement* body = NULL;
    KuiElement* parent = NULL;
    KuiElement* child = NULL;
    KuiElement* found = NULL;
    KuiElement* results[2] = {NULL, NULL};
    char buf[128];
    size_t len = 0;
    size_t count = 0;
    int contains = 0;

    printf("[extended DOM]\n");
    CHECK_STATUS(kui_document_create(&doc), KUI_OK, "create");
    CHECK_STATUS(kui_document_load_html(doc, kHtml, 0), KUI_OK, "load");
    CHECK_STATUS(kui_document_add_stylesheet(doc, ".item { color: red; }", 0),
                 KUI_OK, "add stylesheet");
    CHECK_STATUS(kui_document_clear_stylesheets(doc), KUI_OK, "clear stylesheets");
    CHECK_STATUS(kui_document_body(doc, &body), KUI_OK, "body");
    CHECK_STATUS(kui_document_create_element(doc, "section", 0, &parent), KUI_OK,
                 "create parent");
    CHECK_STATUS(kui_document_create_element(doc, "span", 0, &child), KUI_OK,
                 "create child");
    CHECK_STATUS(kui_element_set_attribute(parent, "id", 0, "host", 0), KUI_OK,
                 "parent id");
    CHECK_STATUS(kui_element_set_class_name(child, "item hot", 0), KUI_OK,
                 "set className");
    CHECK_STATUS(kui_element_get_class_name(child, buf, sizeof buf, &len), KUI_OK,
                 "get className");
    CHECK(strcmp(buf, "item hot") == 0, "className round-trip");
    CHECK_STATUS(kui_element_class_list_toggle(child, "hot", 0), KUI_OK,
                 "toggle class off");
    CHECK_STATUS(kui_element_class_list_contains(child, "hot", 0, &contains), KUI_OK,
                 "contains toggled class");
    CHECK(contains == 0, "toggle removed class");

    CHECK_STATUS(kui_element_append_child(parent, child), KUI_OK, "append child");
    CHECK_STATUS(kui_element_append_child(body, parent), KUI_OK, "append parent");
    CHECK_STATUS(kui_element_child_count(parent, &count), KUI_OK, "child count");
    CHECK(count == 1, "one element child");
    CHECK_STATUS(kui_element_last_child(parent, &found), KUI_OK, "last child");
    CHECK(found != NULL, "last child handle");
    if (found) { kui_element_release(found); found = NULL; }

    CHECK_STATUS(kui_element_set_inner_html(parent,
                 "<b class='item'>one</b><i class='item'>two</i>", 0),
                 KUI_OK, "set innerHTML");
    CHECK_STATUS(kui_element_get_inner_html(parent, buf, sizeof buf, &len), KUI_OK,
                 "get innerHTML");
    CHECK(strstr(buf, "one") != NULL && strstr(buf, "two") != NULL,
          "innerHTML serialized content");
    CHECK_STATUS(kui_element_query_selector(parent, "b.item", 0, &found), KUI_OK,
                 "element querySelector");
    if (found) { kui_element_release(found); found = NULL; }
    CHECK_STATUS(kui_document_query_selector_all(doc, ".item", 0, NULL, 0, &count),
                 KUI_OK, "querySelectorAll count");
    CHECK(count == 2, "querySelectorAll count is two");
    CHECK_STATUS(kui_document_query_selector_all(doc, ".item", 0, results, 2, &count),
                 KUI_OK, "querySelectorAll values");
    if (results[0]) kui_element_release(results[0]);
    if (results[1]) kui_element_release(results[1]);

    CHECK_STATUS(kui_element_remove_child(body, parent), KUI_OK, "remove child");
    CHECK_STATUS(kui_element_get_tag_name(parent, buf, sizeof buf, &len), KUI_OK,
                 "removed handle remains valid");

    kui_element_release(child);
    kui_element_release(parent);
    kui_element_release(body);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* Events. The callback is a plain C function receiving user_data, which is how
 * state gets out of it -- there is no capture mechanism in C. */
typedef struct {
    int    calls;
    char   last_type[32];
    int    target_was_element;
    int    mouse_probe_status;   /* what a mouse accessor returned on this event */
    int    prevent;              /* set by the test: call preventDefault? */
    int    stop;                 /* set by the test: call stopPropagation? */
} ListenerState;

static void on_event(KuiEvent* evt, void* user_data) {
    ListenerState* st = (ListenerState*)user_data;
    KuiElement*    target = NULL;
    size_t         len = 0;
    float          x = 0.0f, y = 0.0f;

    ++st->calls;
    kui_event_get_type(evt, st->last_type, sizeof st->last_type, &len);

    /* A handle obtained from an event is an ordinary counted handle and must be
     * released -- unlike the KuiEvent* itself. */
    if (kui_event_get_target(evt, &target) == KUI_OK && target) {
        st->target_was_element = 1;
        kui_element_release(target);
    }

    /* This is a plain Event, not a MouseEvent, so mouse accessors must decline
     * rather than return garbage. */
    st->mouse_probe_status = (int)kui_event_mouse_get_client_xy(evt, &x, &y);

    if (st->prevent) kui_event_prevent_default(evt);
    if (st->stop)    kui_event_stop_propagation(evt);
}

static void test_events(void) {
    KuiDocument*  doc = NULL;
    KuiElement*   title = NULL;
    KuiElement*   body = NULL;
    ListenerState st;
    ListenerState parent_st;
    KuiListenerId id = 0, parent_id = 0;
    int           not_canceled = -1;

    printf("[events]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &title);
    kui_document_body(doc, &body);

    memset(&st, 0, sizeof st);
    CHECK_STATUS(kui_element_add_event_listener(title, "click", 0, on_event, &st, &id),
                 KUI_OK, "add_event_listener");

    /* Argument validation. */
    CHECK_STATUS(kui_element_add_event_listener(title, "click", 0, NULL, NULL, NULL),
                 KUI_ERR_INVALID_ARG, "add with NULL callback");
    CHECK_STATUS(kui_element_add_event_listener(NULL, "click", 0, on_event, NULL, NULL),
                 KUI_ERR_INVALID_ARG, "add on NULL element");

    /* Dispatch and confirm the trampoline actually reached the C function. */
    CHECK_STATUS(kui_element_dispatch_event(title, "click", 0, 1, 1, &not_canceled),
                 KUI_OK, "dispatch_event");
    CHECK(st.calls == 1, "listener invoked exactly once");
    CHECK(strcmp(st.last_type, "click") == 0, "event type readable in callback");
    CHECK(st.target_was_element == 1, "event target resolved to an element");
    CHECK(st.mouse_probe_status == (int)KUI_ERR_NOT_SUPPORTED,
          "mouse accessor declines a non-mouse event");
    CHECK(not_canceled == 1, "not canceled when nobody prevents default");

    /* preventDefault must come back through the dispatch return. */
    st.prevent = 1;
    not_canceled = -1;
    CHECK_STATUS(kui_element_dispatch_event(title, "click", 0, 1, 1, &not_canceled),
                 KUI_OK, "dispatch with preventDefault");
    CHECK(st.calls == 2, "listener invoked again");
    CHECK(not_canceled == 0, "preventDefault reported as canceled");
    st.prevent = 0;

    /* Bubbling: a listener on body sees an event dispatched at title. */
    memset(&parent_st, 0, sizeof parent_st);
    CHECK_STATUS(kui_element_add_event_listener(body, "click", 0, on_event, &parent_st,
                                                &parent_id), KUI_OK, "listener on body");
    CHECK_STATUS(kui_element_dispatch_event(title, "click", 0, 1, 1, NULL), KUI_OK,
                 "dispatch bubbling");
    CHECK(parent_st.calls == 1, "event bubbled to body");

    /* stopPropagation on the child keeps it from reaching body. */
    st.stop = 1;
    CHECK_STATUS(kui_element_dispatch_event(title, "click", 0, 1, 1, NULL), KUI_OK,
                 "dispatch with stopPropagation");
    CHECK(parent_st.calls == 1, "stopPropagation kept the event from body");
    st.stop = 0;

    /* A non-bubbling event must not reach body either. */
    CHECK_STATUS(kui_element_dispatch_event(title, "click", 0, 0, 1, NULL), KUI_OK,
                 "dispatch non-bubbling");
    CHECK(parent_st.calls == 1, "non-bubbling event stayed at the target");

    /* Removal needs the event name as well as the id. */
    CHECK_STATUS(kui_element_remove_event_listener(title, "click", 0, id), KUI_OK,
                 "remove_event_listener");
    {
        const int before = st.calls;
        CHECK_STATUS(kui_element_dispatch_event(title, "click", 0, 1, 1, NULL), KUI_OK,
                     "dispatch after removal");
        CHECK(st.calls == before, "removed listener no longer fires");
    }

    /* Bulk removal. */
    CHECK_STATUS(kui_element_remove_event_listeners(body, "click", 0), KUI_OK,
                 "remove_event_listeners");
    {
        const int before = parent_st.calls;
        kui_element_dispatch_event(title, "click", 0, 1, 1, NULL);
        CHECK(parent_st.calls == before, "bulk-removed listeners no longer fire");
    }

    /* T-BUG-C-ABI-DISPATCH-EVENT-DETACHED-ELEMENT: the header says "The element must be
     * attached to a document; KUI_ERR_INVALID_ARG otherwise". create_element gives the new
     * element an owner document but does not put it in the tree, so owner-document alone is
     * not "attached": the element has to be reachable from the document root. */
    {
        KuiElement* orphan = NULL;
        KuiElement* leaf = NULL;
        ListenerState orphan_st;
        ListenerState leaf_st;
        KuiListenerId orphan_id = 0, leaf_id = 0;
        int out = -1;

        memset(&orphan_st, 0, sizeof orphan_st);
        memset(&leaf_st, 0, sizeof leaf_st);
        CHECK_STATUS(kui_document_create_element(doc, "div", 0, &orphan), KUI_OK, "create orphan");
        CHECK_STATUS(kui_document_create_element(doc, "span", 0, &leaf), KUI_OK, "create leaf");
        CHECK_STATUS(kui_element_add_event_listener(orphan, "click", 0, on_event, &orphan_st,
                                                    &orphan_id), KUI_OK, "listener on orphan");
        CHECK_STATUS(kui_element_add_event_listener(leaf, "click", 0, on_event, &leaf_st,
                                                    &leaf_id), KUI_OK, "listener on leaf");

        /* Never inserted: rejected, nothing dispatched, the out parameter is left alone. */
        CHECK_STATUS(kui_element_dispatch_event(orphan, "click", 0, 1, 1, &out),
                     KUI_ERR_INVALID_ARG, "dispatch on a never-attached element");
        CHECK(orphan_st.calls == 0, "no listener ran for the rejected dispatch");
        CHECK(out == -1, "out_not_canceled untouched on failure");

        /* Attached: works again. */
        CHECK_STATUS(kui_element_append_child(body, orphan), KUI_OK, "attach orphan under body");
        CHECK_STATUS(kui_element_dispatch_event(orphan, "click", 0, 1, 1, &out), KUI_OK,
                     "dispatch once attached");
        CHECK(orphan_st.calls == 1, "listener ran once attached");

        /* A leaf whose own parent is detached is not attached either, even though the
         * leaf has a parent. */
        CHECK_STATUS(kui_element_append_child(orphan, leaf), KUI_OK, "leaf under attached div");
        CHECK_STATUS(kui_element_dispatch_event(leaf, "click", 0, 1, 1, NULL), KUI_OK,
                     "dispatch on a nested attached element");
        CHECK(leaf_st.calls == 1 && orphan_st.calls == 2, "nested dispatch bubbled to its parent");
        CHECK_STATUS(kui_element_remove_child(body, orphan), KUI_OK, "detach the subtree");
        CHECK_STATUS(kui_element_dispatch_event(orphan, "click", 0, 1, 1, NULL),
                     KUI_ERR_INVALID_ARG, "dispatch on the removed subtree root");
        CHECK_STATUS(kui_element_dispatch_event(leaf, "click", 0, 1, 1, NULL),
                     KUI_ERR_INVALID_ARG, "dispatch on an element of the removed subtree");
        CHECK(leaf_st.calls == 1 && orphan_st.calls == 2, "no listener ran for the removed subtree");

        /* Back in the tree: both work again. */
        CHECK_STATUS(kui_element_append_child(body, orphan), KUI_OK, "re-attach the subtree");
        CHECK_STATUS(kui_element_dispatch_event(leaf, "click", 0, 1, 1, NULL), KUI_OK,
                     "dispatch after re-attach");
        CHECK(leaf_st.calls == 2, "listener ran after re-attach");

        kui_element_release(leaf);
        kui_element_release(orphan);
    }

    kui_element_release(body);
    kui_element_release(title);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
static void test_inline_style(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    char         buf[128];
    size_t       len = 0, count = 0;
    int          important = -1;

    printf("[inline style]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &el);

    /* A property that was never set is absent, not empty. */
    CHECK_STATUS(kui_element_get_style_property(el, "color", 0, buf, sizeof buf, &len),
                 KUI_ERR_NOT_FOUND, "unset property is NOT_FOUND");

    CHECK_STATUS(kui_element_set_style_property(el, "color", 0, "red", 0, 0), KUI_OK,
                 "set color");
    CHECK_STATUS(kui_element_get_style_property(el, "color", 0, buf, sizeof buf, &len),
                 KUI_OK, "get color");
    /* Values come back serialized. Report the actual form so the assertion below
     * is based on measurement rather than assumption. */
    /* Measured: named colours serialize to hex, so the value that comes back is
     * not the string that went in. Asserting the exact form rather than merely
     * "non-empty" so a change in serialization shows up here. */
    CHECK(strcmp(buf, "#ff0000") == 0, "color serializes to #ff0000, not \"red\"");

    CHECK_STATUS(kui_element_set_style_property(el, "width", 0, "100px", 0, 0), KUI_OK,
                 "set width");
    CHECK_STATUS(kui_element_get_style_property(el, "width", 0, buf, sizeof buf, &len),
                 KUI_OK, "get width");
    CHECK(strstr(buf, "100") != NULL, "width round-trips");

    /* !important is tracked separately from the value. */
    CHECK_STATUS(kui_element_style_property_is_important(el, "color", 0, &important),
                 KUI_OK, "is_important on a normal property");
    CHECK(important == 0, "not important by default");
    CHECK_STATUS(kui_element_set_style_property(el, "color", 0, "blue", 0, 1), KUI_OK,
                 "set important");
    CHECK_STATUS(kui_element_style_property_is_important(el, "color", 0, &important),
                 KUI_OK, "is_important after");
    CHECK(important == 1, "important flag observed");
    CHECK_STATUS(kui_element_style_property_is_important(el, "nope", 0, &important),
                 KUI_ERR_NOT_FOUND, "is_important on unset property");

    /* Enumeration, for inspection tools. */
    CHECK_STATUS(kui_element_get_style_property_count(el, &count), KUI_OK, "property count");
    CHECK(count >= 2, "at least the two properties we set");
    CHECK_STATUS(kui_element_get_style_property_name(el, 0, buf, sizeof buf, &len), KUI_OK,
                 "property name at 0");
    CHECK(len > 0, "property name non-empty");
    CHECK_STATUS(kui_element_get_style_property_name(el, count + 100, buf, sizeof buf, &len),
                 KUI_ERR_NOT_FOUND, "out-of-range index");

    /* Whole-declaration text. */
    CHECK_STATUS(kui_element_get_style_text(el, buf, sizeof buf, &len), KUI_OK, "cssText read");
    CHECK(len > 0, "cssText non-empty");
    CHECK_STATUS(kui_element_set_style_text(el, "margin: 4px; padding: 2px", 0), KUI_OK,
                 "cssText write");
    CHECK_STATUS(kui_element_get_style_property(el, "margin", 0, buf, sizeof buf, &len),
                 KUI_OK, "property visible after cssText write");
    /* The old properties are gone, since setCssText replaces the declaration. */
    CHECK_STATUS(kui_element_get_style_property(el, "color", 0, buf, sizeof buf, &len),
                 KUI_ERR_NOT_FOUND, "cssText write replaced the declaration");

    /* The CSSOM writes are mirrored into the style attribute (3.61.9): getAttribute, cloneNode
     * and outerHTML see what kui_element_set_style_property / set_style_text wrote. */
    {
        char text[128];
        size_t text_len = 0;
        CHECK_STATUS(kui_element_get_style_text(el, text, sizeof text, &text_len), KUI_OK,
                     "cssText read for the attribute comparison");
        CHECK_STATUS(kui_element_get_attribute(el, "style", 0, buf, sizeof buf, &len), KUI_OK,
                     "style attribute present after CSSOM writes");
        CHECK(strcmp(buf, text) == 0, "style attribute equals the CSSOM text");
        CHECK(strstr(buf, "margin") != NULL, "style attribute carries the written declaration");
    }

    CHECK_STATUS(kui_element_remove_style_property(el, "margin", 0), KUI_OK, "remove");
    CHECK_STATUS(kui_element_get_style_property(el, "margin", 0, buf, sizeof buf, &len),
                 KUI_ERR_NOT_FOUND, "removed property absent");
    {
        /* Removing a declaration updates the attribute too; the padding one is still there. */
        CHECK_STATUS(kui_element_get_attribute(el, "style", 0, buf, sizeof buf, &len), KUI_OK,
                     "style attribute after remove");
        CHECK(strstr(buf, "margin") == NULL && strstr(buf, "padding") != NULL,
              "style attribute no longer mentions the removed declaration");
    }

    CHECK_STATUS(kui_element_set_style_property(NULL, "color", 0, "red", 0, 0),
                 KUI_ERR_INVALID_ARG, "set on NULL element");
    CHECK_STATUS(kui_element_get_style_property_count(el, NULL), KUI_ERR_INVALID_ARG,
                 "count with NULL out");

    kui_element_release(el);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* Geometry reads laid-out boxes. This document was never attached to a window
 * and never laid out, so the values are legitimately zero -- the assertions here
 * are about the calls behaving correctly (writing every requested field,
 * rejecting an all-NULL call), not about specific numbers, which would need a
 * real layout pass to be meaningful. */
static void test_geometry(void) {
    KuiDocument* doc = NULL;
    KuiElement*  el  = NULL;
    KuiRect      r;
    float        a = -1.0f, b = -1.0f, c = -1.0f, d = -1.0f;

    printf("[geometry]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);
    kui_document_get_element_by_id(doc, "title", 0, &el);

    memset(&r, 0xFF, sizeof r);
    CHECK_STATUS(kui_element_get_bounding_rect(el, &r), KUI_OK, "bounding rect");
    CHECK(r.width >= 0.0f && r.height >= 0.0f, "rect dimensions not negative");
    CHECK_STATUS(kui_element_get_bounding_rect(el, NULL), KUI_ERR_INVALID_ARG,
                 "bounding rect with NULL out");

    CHECK_STATUS(kui_element_get_client_metrics(el, &a, &b, &c, &d), KUI_OK, "client metrics");
    CHECK(a != -1.0f || b != -1.0f || c != -1.0f || d != -1.0f, "client metrics written");

    a = b = c = d = -1.0f;
    CHECK_STATUS(kui_element_get_offset_metrics(el, &a, &b, &c, &d), KUI_OK, "offset metrics");
    CHECK(a != -1.0f || b != -1.0f || c != -1.0f || d != -1.0f, "offset metrics written");

    a = b = c = d = -1.0f;
    CHECK_STATUS(kui_element_get_scroll_metrics(el, &a, &b, &c, &d), KUI_OK, "scroll metrics");
    CHECK(a != -1.0f || b != -1.0f || c != -1.0f || d != -1.0f, "scroll metrics written");

    /* Partial reads: ask for one field only. */
    a = -1.0f;
    CHECK_STATUS(kui_element_get_client_metrics(el, NULL, NULL, &a, NULL), KUI_OK,
                 "single-field read");
    CHECK(a != -1.0f, "requested field written");

    /* Asking for nothing is a caller error, not a silent success. */
    CHECK_STATUS(kui_element_get_client_metrics(el, NULL, NULL, NULL, NULL),
                 KUI_ERR_INVALID_ARG, "all-NULL metrics call");
    CHECK_STATUS(kui_element_get_scroll_metrics(NULL, &a, &b, &c, &d),
                 KUI_ERR_INVALID_ARG, "metrics on NULL element");

    kui_element_release(el);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* T-BUG-MOUSE-EVENT-OFFSET-PAGE-XY-ZERO: injected mouse events carry page
 * coordinates (client + viewport scroll) and offset coordinates (relative to
 * the target's padding box). Before the fix both were always 0,0. */
typedef struct {
    int   calls;
    float client_x, client_y, page_x, page_y, offset_x, offset_y;
} MouseXYState;

static void on_mouse_xy(KuiEvent* evt, void* user_data) {
    MouseXYState* st = (MouseXYState*)user_data;
    ++st->calls;
    kui_event_mouse_get_client_xy(evt, &st->client_x, &st->client_y);
    kui_event_mouse_get_page_xy(evt, &st->page_x, &st->page_y);
    kui_event_mouse_get_offset_xy(evt, &st->offset_x, &st->offset_y);
}

static int near_f(float a, float b) { return a - b < 0.01f && b - a < 0.01f; }

static void test_mouse_coordinates(void) {
    KuiDocument* doc = NULL;
    KuiElement*  root = NULL;
    KuiElement*  pad = NULL;
    MouseXYState st;
    static const char* html =
        "<html><body style='margin:0'>"
        "<div style='height:2000px'></div>"
        "<div id='pad' style='position:absolute;left:40px;top:230px;width:100px;height:50px;"
        "border:4px solid #000;padding:6px'></div>"
        "</body></html>";

    printf("[mouse coordinates]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_root(doc, &root);
    kui_document_get_element_by_id(doc, "pad", 0, &pad);
    CHECK(root != NULL && pad != NULL, "mouse coordinates fixture");
    if (!root || !pad) {
        if (root) kui_element_release(root);
        if (pad) kui_element_release(pad);
        kui_document_release(doc);
        return;
    }
    /* Scroll the viewport by 200: #pad's border box is now at viewport (40, 30),
     * its padding box at (44, 34). */
    CHECK_STATUS(kui_element_set_scroll_position(root, 0.0f, 200.0f), KUI_OK, "scroll the root");

    memset(&st, 0, sizeof st);
    CHECK_STATUS(kui_element_add_event_listener(pad, "click", 0, on_mouse_xy, &st, NULL),
                 KUI_OK, "listen for click");
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_PRESSED, 55.0f, 45.0f,
                                      KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0);
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_RELEASED, 55.0f, 45.0f,
                                      KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0);
    CHECK(st.calls == 1, "injected click reached #pad");
    CHECK(near_f(st.client_x, 55.0f) && near_f(st.client_y, 45.0f), "client xy is the injected point");
    CHECK(near_f(st.page_x, 55.0f) && near_f(st.page_y, 245.0f), "page xy = client + viewport scroll");
    CHECK(near_f(st.offset_x, 11.0f) && near_f(st.offset_y, 11.0f),
          "offset xy is relative to the padding box (inside the 4px border)");

    kui_element_release(pad);
    kui_element_release(root);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* T-BUG-POINTER-CAPTURE-EVENTS-NO-TARGET: gotpointercapture / lostpointercapture
 * are dispatched at the capturing element and bubble; events the engine fires
 * directly at one element (here: the scroll event of a programmatic scroll)
 * have that element as target and current target. Before the fix both target
 * accessors returned KUI_ERR_NOT_FOUND for these events. */
typedef struct {
    int  calls;
    char target_id[16];
    char current_id[16];
    int  bubbles;
} TargetState;

static void element_id(KuiElement* el, char* out, size_t cap) {
    size_t len = 0;
    out[0] = '\0';
    if (el) {
        kui_element_get_id(el, out, cap, &len);
        kui_element_release(el);
    } else {
        snprintf(out, cap, "-");
    }
}

static void on_target_probe(KuiEvent* evt, void* user_data) {
    TargetState* st = (TargetState*)user_data;
    KuiElement*  target = NULL;
    KuiElement*  current = NULL;
    int          cancelable = 0, prevented = 0;
    ++st->calls;
    kui_event_get_target(evt, &target);
    element_id(target, st->target_id, sizeof st->target_id);
    kui_event_get_current_target(evt, &current);
    element_id(current, st->current_id, sizeof st->current_id);
    kui_event_get_flags(evt, &st->bubbles, &cancelable, &prevented);
}

/* kui_window_request_close: a "close" listener that can veto (kui_event_prevent_default) and, when asked to,
 * re-enter kui_window_request_close from inside the listener to prove the guard against recursion. */
typedef struct {
    int        calls;
    int        veto;
    int        reenter;
    int        nested_closed;
    int        nested_status;
    KuiWindow* window;
} CloseProbe;

static void on_close_probe(KuiEvent* evt, void* user_data) {
    CloseProbe* st = (CloseProbe*)user_data;
    ++st->calls;
    if (st->reenter) {
        int closed = -1;
        st->nested_status = (int)kui_window_request_close(st->window, &closed);
        st->nested_closed = closed;
    }
    if (st->veto) kui_event_prevent_default(evt);
}

static void test_event_targets_of_engine_events(void) {
    KuiDocument* doc = NULL;
    KuiElement*  outer = NULL;
    KuiElement*  box = NULL;
    TargetState  box_st, outer_st, scroll_st;
    static const char* html =
        "<html><body style='margin:0'>"
        "<div id='outer'><div id='box' style='width:80px;height:60px;overflow:auto'>"
        "<div style='height:400px'></div></div></div>"
        "</body></html>";

    printf("[engine event targets]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "outer", 0, &outer);
    kui_document_get_element_by_id(doc, "box", 0, &box);
    CHECK(outer != NULL && box != NULL, "event target fixture");
    if (!outer || !box) {
        if (outer) kui_element_release(outer);
        if (box) kui_element_release(box);
        kui_document_release(doc);
        return;
    }

    memset(&box_st, 0, sizeof box_st);
    memset(&outer_st, 0, sizeof outer_st);
    kui_element_add_event_listener(box, "gotpointercapture", 0, on_target_probe, &box_st, NULL);
    kui_element_add_event_listener(outer, "gotpointercapture", 0, on_target_probe, &outer_st, NULL);
    CHECK_STATUS(kui_element_set_pointer_capture(box, 1), KUI_OK, "set pointer capture");
    CHECK(box_st.calls == 1 && strcmp(box_st.target_id, "box") == 0 &&
              strcmp(box_st.current_id, "box") == 0,
          "gotpointercapture: target and current target are the capturing element");
    CHECK(box_st.bubbles == 1, "gotpointercapture bubbles");
    CHECK(outer_st.calls == 1 && strcmp(outer_st.target_id, "box") == 0 &&
              strcmp(outer_st.current_id, "outer") == 0,
          "gotpointercapture bubbles to the parent with the capturing element as target");
    CHECK_STATUS(kui_element_release_pointer_capture(box, 1), KUI_OK, "release pointer capture");

    memset(&scroll_st, 0, sizeof scroll_st);
    kui_element_add_event_listener(box, "scroll", 0, on_target_probe, &scroll_st, NULL);
    CHECK_STATUS(kui_element_set_scroll_position(box, 0.0f, 50.0f), KUI_OK, "scroll the box");
    CHECK(scroll_st.calls == 1 && strcmp(scroll_st.target_id, "box") == 0 &&
              strcmp(scroll_st.current_id, "box") == 0,
          "scroll event fired by the engine has the scrolled element as target");
    CHECK(scroll_st.bubbles == 0, "an element's scroll event does not bubble (like browsers)");

    /* T-BUG-ELEMENT-SCROLL-EVENT-BUBBLES-UNLIKE-BROWSERS: the ancestor only sees the scroll in the
     * capture phase; its plain (bubble-phase) listener never runs for a non-bubbling event. */
    {
        TargetState outer_cap, outer_bub;
        memset(&outer_cap, 0, sizeof outer_cap);
        memset(&outer_bub, 0, sizeof outer_bub);
        kui_element_add_event_listener_ex(outer, "scroll", 0, on_target_probe, &outer_cap, 1, NULL);
        kui_element_add_event_listener(outer, "scroll", 0, on_target_probe, &outer_bub, NULL);
        CHECK_STATUS(kui_element_set_scroll_position(box, 0.0f, 90.0f), KUI_OK, "scroll the box again");
        CHECK(outer_cap.calls == 1 && strcmp(outer_cap.target_id, "box") == 0 &&
                  strcmp(outer_cap.current_id, "outer") == 0 && outer_cap.bubbles == 0,
              "the ancestor's capture listener sees the box's scroll event");
        CHECK(outer_bub.calls == 0, "the ancestor's bubble listener does not see an element's scroll event");
    }

    kui_element_release(box);
    kui_element_release(outer);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* T-BUG-C-ABI-DEVTOOLS-DISPATCH-MOUSE-IGNORES-CLICK-COUNT: click_count is the
 * click count of the injected press / release (like CDP clickCount): 2 makes
 * the click the second of a double-click, 1 never does, however quickly the
 * clicks follow each other. 0 keeps counting by timing and distance like real
 * input. Before the fix click_count was ignored and always inferred. */
static void on_count(KuiEvent* evt, void* user_data) {
    (void)evt;
    ++*(int*)user_data;
}

static void inject_click(KuiDocument* doc, float x, float y, int click_count) {
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_PRESSED, x, y, KUI_C_MOUSE_BUTTON_LEFT, 0,
                                      click_count, 0, 0);
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_RELEASED, x, y, KUI_C_MOUSE_BUTTON_LEFT, 0,
                                      click_count, 0, 0);
}

/* T-BUG-ELEMENT-FOCUS-NOT-FOCUSABLE: kui_element_focus is HTML focus() -- a plain div or a
 * hidden control does not take focus (still KUI_OK), tabindex -1 makes a div focusable, and an
 * element shown just before the call can take focus at once. */
static int has_focus_of(KuiElement* el) {
    int focused = -1;
    if (kui_element_has_focus(el, &focused) != KUI_OK) return -1;
    return focused;
}

static void test_focus_requires_focusable(void) {
    KuiDocument* doc = NULL;
    KuiElement*  button = NULL;
    KuiElement*  plain = NULL;
    KuiElement*  neg = NULL;
    KuiElement*  hidden = NULL;
    static const char* html =
        "<html><body>"
        "<button id='button'>b</button><div id='plain'>plain</div>"
        "<div id='neg' tabindex='-1'>neg</div>"
        "<input id='hidden' style='display:none'>"
        "</body></html>";

    printf("[focus requires a focusable area]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "button", 0, &button);
    kui_document_get_element_by_id(doc, "plain", 0, &plain);
    kui_document_get_element_by_id(doc, "neg", 0, &neg);
    kui_document_get_element_by_id(doc, "hidden", 0, &hidden);
    CHECK(button && plain && neg && hidden, "focus fixture");
    if (button && plain && neg && hidden) {
        CHECK_STATUS(kui_element_focus(button), KUI_OK, "focus button");
        CHECK(has_focus_of(button) == 1, "button takes focus");
        CHECK_STATUS(kui_element_focus(plain), KUI_OK, "focus plain div still returns KUI_OK");
        CHECK(has_focus_of(plain) == 0 && has_focus_of(button) == 1,
              "plain div does not take focus, focus stays on the button");
        CHECK_STATUS(kui_element_focus(hidden), KUI_OK, "focus hidden input");
        CHECK(has_focus_of(hidden) == 0 && has_focus_of(button) == 1,
              "display:none input does not take focus");
        CHECK_STATUS(kui_element_focus(neg), KUI_OK, "focus tabindex -1 div");
        CHECK(has_focus_of(neg) == 1, "tabindex -1 div takes focus");
        kui_element_set_attribute(hidden, "style", 0, "display:inline-block", 0);
        CHECK_STATUS(kui_element_focus(hidden), KUI_OK, "focus input just shown");
        CHECK(has_focus_of(hidden) == 1, "input shown just before focus takes focus");
    }
    if (button) kui_element_release(button);
    if (plain) kui_element_release(plain);
    if (neg) kui_element_release(neg);
    if (hidden) kui_element_release(hidden);
    kui_document_release(doc);
}

static void test_injected_click_count(void) {
    KuiDocument* doc = NULL;
    KuiElement*  pad = NULL;
    int          clicks = 0, dblclicks = 0;
    static const char* html =
        "<html><body style='margin:0'>"
        "<div id='pad' style='width:200px;height:100px'></div>"
        "</body></html>";

    printf("[injected click count]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "pad", 0, &pad);
    CHECK(pad != NULL, "click count fixture");
    if (!pad) {
        kui_document_release(doc);
        return;
    }
    kui_element_add_event_listener(pad, "click", 0, on_count, &clicks, NULL);
    kui_element_add_event_listener(pad, "dblclick", 0, on_count, &dblclicks, NULL);

    /* A fresh document: click_count 2 alone is the second click of a double-click. */
    inject_click(doc, 50.0f, 50.0f, 2);
    CHECK(clicks == 1 && dblclicks == 1, "click_count 2 fires click and dblclick");

    /* Two click_count-1 clicks on the same spot right after each other stay single clicks. */
    clicks = dblclicks = 0;
    inject_click(doc, 60.0f, 50.0f, 1);
    inject_click(doc, 60.0f, 50.0f, 1);
    CHECK(clicks == 2 && dblclicks == 0, "click_count 1 never makes a double-click");

    /* click_count 0: counted by timing and distance, like real input. */
    clicks = dblclicks = 0;
    inject_click(doc, 120.0f, 50.0f, 0);
    inject_click(doc, 120.0f, 50.0f, 0);
    CHECK(clicks == 2 && dblclicks == 1, "click_count 0 counts quick clicks like real input");

    CHECK_STATUS(kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_PRESSED, 50.0f, 50.0f,
                                                   KUI_C_MOUSE_BUTTON_LEFT, 0, -1, 0, 0),
                 KUI_ERR_INVALID_ARG, "negative click_count is rejected");

    kui_element_release(pad);
    kui_document_release(doc);
}

/* T-BUG-CLICK-FOCUS-AND-TAB-START-IGNORE-ANCESTORS: an injected click focuses the first focusable
 * area on the way up from the hit element (a button's inner span -> the button, a tabindex
 * container's child -> the container), clicking a plain area blurs, and Tab then continues from the
 * click (the sequential focus navigation starting point) instead of starting at the first element. */
static void inject_tab(KuiDocument* doc, int shift) {
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Tab", 0, "Tab", 0, shift ? 8 : 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Tab", 0, "Tab", 0, shift ? 8 : 0, NULL, 0, 0);
}

static void test_click_focus_walks_ancestors(void) {
    KuiDocument* doc = NULL;
    KuiElement*  first = NULL;
    KuiElement*  box = NULL;
    KuiElement*  second = NULL;
    static const char* html =
        "<html><body style='margin:0'>"
        "<button id='first' style='position:absolute;left:0;top:0;width:100px;height:30px'>1</button>"
        "<div id='box' tabindex='-1' style='position:absolute;left:0;top:50px;width:200px;height:60px'>"
        "<span id='inside' style='position:absolute;left:10px;top:10px;width:60px;height:20px'>text</span></div>"
        "<p id='plain' style='position:absolute;left:0;top:130px;width:200px;height:30px;margin:0'>plain</p>"
        "<button id='second' style='position:absolute;left:0;top:180px;width:100px;height:30px'>2"
        "<span style='position:absolute;left:5px;top:5px;width:80px;height:15px'>in</span></button>"
        "</body></html>";

    printf("[click focus walks the ancestors]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "first", 0, &first);
    kui_document_get_element_by_id(doc, "box", 0, &box);
    kui_document_get_element_by_id(doc, "second", 0, &second);
    CHECK(first && box && second, "click focus fixture");
    if (!(first && box && second)) goto done;

    /* The span inside the tabindex container: the container takes focus. */
    inject_click(doc, 40.0f, 70.0f, 1);
    CHECK(has_focus_of(box) == 1, "click on a child of a tabindex container focuses the container");

    /* A plain paragraph: no focusable area up the chain, the container loses focus. */
    inject_click(doc, 60.0f, 145.0f, 1);
    CHECK(has_focus_of(box) == 0 && has_focus_of(first) == 0 && has_focus_of(second) == 0,
          "click on a plain area blurs");

    /* Tab continues from the click: the next tabbable element after the paragraph is #second. */
    inject_tab(doc, 0);
    CHECK(has_focus_of(second) == 1 && has_focus_of(first) == 0,
          "Tab after a click on a plain area continues from that place");
    /* Shift+Tab from #second goes back to #first (the tabindex=-1 container is not in the order). */
    inject_tab(doc, 1);
    CHECK(has_focus_of(first) == 1, "Shift+Tab goes to the previous tabbable element");

    /* Click inside the button's span: the button takes focus. */
    inject_click(doc, 40.0f, 192.0f, 1);
    CHECK(has_focus_of(second) == 1, "click on a span inside a button focuses the button");

done:
    if (first) kui_element_release(first);
    if (box) kui_element_release(box);
    if (second) kui_element_release(second);
    kui_document_release(doc);
}

/* T-BUG-MOUSEDOWN-PREVENT-DEFAULT-IGNORED: a canceled mousedown (kui_event_prevent_default in the
 * listener) skips the default actions of the press -- click focus, including the blur to body when the
 * press lands on a plain area -- while the click event is still delivered and its own default actions
 * (here the focus a <label> forwards on click) still run. A canceled pointerdown does the same and
 * additionally suppresses the compatibility mousedown / mouseup. Behavior measured in Chrome. */
typedef struct {
    int mousedown;
    int mouseup;
    int click;
} PressCounts;

static void count_mousedown(KuiEvent* evt, void* user) { (void)evt; ((PressCounts*)user)->mousedown++; }
static void count_mouseup(KuiEvent* evt, void* user) { (void)evt; ((PressCounts*)user)->mouseup++; }
static void count_click(KuiEvent* evt, void* user) { (void)evt; ((PressCounts*)user)->click++; }
static void cancel_event(KuiEvent* evt, void* user) {
    (void)user;
    kui_event_prevent_default(evt);
}

static void test_mousedown_prevent_default_skips_press_defaults(void) {
    KuiDocument* doc = NULL;
    KuiElement*  first = NULL;
    KuiElement*  second = NULL;
    KuiElement*  note = NULL;
    KuiElement*  lab = NULL;
    KuiElement*  field = NULL;
    KuiListenerId id = 0;
    PressCounts counts = {0, 0, 0};
    static const char* html =
        "<html><body style='margin:0'>"
        "<button id='first' style='position:absolute;left:0;top:0;width:100px;height:30px'>1</button>"
        "<button id='second' style='position:absolute;left:0;top:50px;width:100px;height:30px'>2</button>"
        "<p id='note' style='position:absolute;left:0;top:100px;width:200px;height:30px;margin:0'>note</p>"
        "<label id='lab' for='field' style='position:absolute;left:0;top:150px;width:100px;height:30px'>label</label>"
        "<input id='field' style='position:absolute;left:120px;top:150px;width:80px;height:30px'>"
        "</body></html>";

    printf("[mousedown preventDefault skips the press defaults]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "first", 0, &first);
    kui_document_get_element_by_id(doc, "second", 0, &second);
    kui_document_get_element_by_id(doc, "note", 0, &note);
    kui_document_get_element_by_id(doc, "lab", 0, &lab);
    kui_document_get_element_by_id(doc, "field", 0, &field);
    CHECK(first && second && note && lab && field, "mousedown preventDefault fixture");
    if (!(first && second && note && lab && field)) goto done;

    CHECK_STATUS(kui_element_focus(first), KUI_OK, "focus the first button");
    CHECK(has_focus_of(first) == 1, "the first button is focused");

    /* Not canceled: the press moves focus as usual. */
    inject_click(doc, 40.0f, 65.0f, 1);
    CHECK(has_focus_of(second) == 1 && has_focus_of(first) == 0, "an ordinary press moves focus");

    /* Canceled mousedown on the first button: focus stays on #second, the click is still delivered. */
    CHECK_STATUS(kui_element_add_event_listener(first, "mousedown", 0, cancel_event, NULL, &id), KUI_OK,
                 "cancel mousedown on #first");
    CHECK_STATUS(kui_element_add_event_listener(first, "click", 0, count_click, &counts, NULL), KUI_OK,
                 "count click on #first");
    inject_click(doc, 40.0f, 15.0f, 1);
    CHECK(has_focus_of(second) == 1 && has_focus_of(first) == 0,
          "a canceled mousedown does not move focus");
    CHECK(counts.click == 1, "the click event is still delivered");
    CHECK_STATUS(kui_element_remove_event_listener(first, "mousedown", 0, id), KUI_OK,
                 "remove the mousedown cancel");

    /* Canceled mousedown on a plain area: no blur to body either. */
    CHECK_STATUS(kui_element_add_event_listener(note, "mousedown", 0, cancel_event, NULL, NULL), KUI_OK,
                 "cancel mousedown on #note");
    inject_click(doc, 60.0f, 115.0f, 1);
    CHECK(has_focus_of(second) == 1, "a canceled mousedown on a plain area does not blur");

    /* The label's click default action (forward focus to its control) is unaffected. */
    CHECK_STATUS(kui_element_add_event_listener(lab, "mousedown", 0, cancel_event, NULL, NULL), KUI_OK,
                 "cancel mousedown on #lab");
    inject_click(doc, 40.0f, 165.0f, 1);
    CHECK(has_focus_of(field) == 1, "the label still forwards focus on click");

    /* A canceled pointerdown: no compatibility mousedown / mouseup, click and the focus skip as above. */
    counts.mousedown = counts.mouseup = counts.click = 0;
    CHECK_STATUS(kui_element_add_event_listener(first, "mousedown", 0, count_mousedown, &counts, NULL),
                 KUI_OK, "count mousedown on #first");
    CHECK_STATUS(kui_element_add_event_listener(first, "mouseup", 0, count_mouseup, &counts, NULL),
                 KUI_OK, "count mouseup on #first");
    CHECK_STATUS(kui_element_add_event_listener(first, "pointerdown", 0, cancel_event, NULL, NULL), KUI_OK,
                 "cancel pointerdown on #first");
    inject_click(doc, 40.0f, 15.0f, 1);
    CHECK(counts.mousedown == 0 && counts.mouseup == 0, "a canceled pointerdown suppresses mousedown / mouseup");
    CHECK(counts.click == 1, "a canceled pointerdown still delivers click");
    CHECK(has_focus_of(field) == 1 && has_focus_of(first) == 0, "a canceled pointerdown does not move focus");

done:
    if (first) kui_element_release(first);
    if (second) kui_element_release(second);
    if (note) kui_element_release(note);
    if (lab) kui_element_release(lab);
    if (field) kui_element_release(field);
    kui_document_release(doc);
}

/* T-BUG-MOUSEUP-NOT-DISPATCHED-WHEN-RELEASED-OUTSIDE-THE-WINDOW: a press that is dragged out of the window and released
 * there still ends: pointerup / mouseup / click land on the document element (<html>), the way Chrome reports a release
 * outside the viewport, so a drag implemented with document listeners does not stay stuck. A release with no press
 * recorded does nothing. Behavior measured in Chrome (CDP mouse events at x = -5). */
static void test_release_outside_window_reaches_the_document_element(void) {
    KuiDocument* doc = NULL;
    KuiElement*  root = NULL;
    KuiElement*  button = NULL;
    PressCounts  at_root = {0, 0, 0};
    static const char* html =
        "<html><body style='margin:0'>"
        "<button id='b' style='position:absolute;left:100px;top:100px;width:80px;height:40px'>b</button>"
        "</body></html>";

    printf("[a release outside the window reaches the document element]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_query_selector(doc, "html", 0, &root);
    kui_document_get_element_by_id(doc, "b", 0, &button);
    CHECK(root && button, "release-outside fixture");
    if (!(root && button)) goto done;
    CHECK_STATUS(kui_element_add_event_listener(root, "mouseup", 0, count_mouseup, &at_root, NULL), KUI_OK,
                 "count mouseup on <html>");
    CHECK_STATUS(kui_element_add_event_listener(root, "click", 0, count_click, &at_root, NULL), KUI_OK,
                 "count click on <html>");

    /* Press on the button, drag out of the window, release there. */
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_PRESSED, 140.0f, 120.0f, KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0);
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_MOVED, -5.0f, 150.0f, KUI_C_MOUSE_BUTTON_LEFT, 0, 0, 0, 0);
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_RELEASED, -5.0f, 150.0f, KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0);
    CHECK(at_root.mouseup == 1, "the release outside the window dispatches mouseup on <html>");
    CHECK(at_root.click == 1, "the click of that press goes to the common ancestor (<html>)");

    /* The press ended with that release: a lone release outside does nothing. */
    kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_RELEASED, -5.0f, 150.0f, KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0);
    CHECK(at_root.click == 1, "a release with no press recorded does not click");

done:
    if (root) kui_element_release(root);
    if (button) kui_element_release(button);
    kui_document_release(doc);
}

/* T-BUG-LABEL-ACTIVATION-IGNORES-DESCENDANT-CLICKS-AND-NESTED-CONTROLS: a click inside a <label> (the label itself or any
 * descendant) is forwarded to its control - the element `for` points at, else the first labelable descendant: the
 * control gets focus and a click (and toggles). Clicks on the control itself, on other interactive content of the label
 * (a link), or with a disabled control forward nothing. Behavior measured in Chrome. */
typedef struct {
    int click;
    int change;
} LabelCounts;

static void count_label_click(KuiEvent* evt, void* user) { (void)evt; ((LabelCounts*)user)->click++; }
static void count_label_change(KuiEvent* evt, void* user) { (void)evt; ((LabelCounts*)user)->change++; }

static void click_center(KuiDocument* doc, KuiElement* el) {
    KuiRect r = {0.0f, 0.0f, 0.0f, 0.0f};
    kui_element_get_bounding_rect(el, &r);
    inject_click(doc, r.x + r.width / 2.0f, r.y + r.height / 2.0f, 1);
}

static void test_label_forwards_clicks_from_descendants(void) {
    KuiDocument* doc = NULL;
    KuiElement*  nested = NULL;
    KuiElement*  linked = NULL;
    KuiElement*  disabled = NULL;
    KuiElement*  s1 = NULL;
    KuiElement*  a2 = NULL;
    KuiElement*  s2 = NULL;
    KuiElement*  s3 = NULL;
    LabelCounts  nested_counts = {0, 0};
    LabelCounts  linked_counts = {0, 0};
    LabelCounts  disabled_counts = {0, 0};
    static const char* html =
        "<html><body style='margin:0'>"
        "<label id='l1' style='position:absolute;left:0;top:0;width:200px;height:30px'>"
        "<input id='nested' type='checkbox' style='width:20px;height:20px'>"
        "<span id='s1' style='display:inline-block;width:60px;height:24px'>text</span></label>"
        "<label for='linked' style='position:absolute;left:0;top:60px;width:200px;height:30px'>"
        "<a id='a2' href='#x' style='display:inline-block;width:60px;height:24px'>link</a>"
        "<span id='s2' style='display:inline-block;width:60px;height:24px'>text</span></label>"
        "<input id='linked' type='checkbox' style='position:absolute;left:300px;top:60px;width:20px;height:20px'>"
        "<label for='disabled' style='position:absolute;left:0;top:120px;width:200px;height:30px'>"
        "<span id='s3' style='display:inline-block;width:60px;height:24px'>text</span></label>"
        "<input id='disabled' type='checkbox' disabled style='position:absolute;left:300px;top:120px;width:20px;height:20px'>"
        "</body></html>";

    printf("[a label forwards clicks from its descendants to its control]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "nested", 0, &nested);
    kui_document_get_element_by_id(doc, "linked", 0, &linked);
    kui_document_get_element_by_id(doc, "disabled", 0, &disabled);
    kui_document_get_element_by_id(doc, "s1", 0, &s1);
    kui_document_get_element_by_id(doc, "a2", 0, &a2);
    kui_document_get_element_by_id(doc, "s2", 0, &s2);
    kui_document_get_element_by_id(doc, "s3", 0, &s3);
    CHECK(nested && linked && disabled && s1 && a2 && s2 && s3, "label fixture");
    if (!(nested && linked && disabled && s1 && a2 && s2 && s3)) goto done;
    kui_element_add_event_listener(nested, "click", 0, count_label_click, &nested_counts, NULL);
    kui_element_add_event_listener(nested, "change", 0, count_label_change, &nested_counts, NULL);
    kui_element_add_event_listener(linked, "click", 0, count_label_click, &linked_counts, NULL);
    kui_element_add_event_listener(linked, "change", 0, count_label_change, &linked_counts, NULL);
    kui_element_add_event_listener(disabled, "click", 0, count_label_click, &disabled_counts, NULL);
    kui_element_add_event_listener(disabled, "change", 0, count_label_change, &disabled_counts, NULL);

    /* Click on a span inside a label whose control is a nested checkbox (no `for`): forwarded, focused, toggled. */
    click_center(doc, s1);
    CHECK(nested_counts.click == 1 && nested_counts.change == 1, "a click on a descendant toggles the nested control");
    CHECK(has_focus_of(nested) == 1, "the control is focused by the forwarded click");

    /* Click on the checkbox itself: toggles once, the label does not forward a second time. */
    click_center(doc, nested);
    CHECK(nested_counts.click == 2 && nested_counts.change == 2, "a click on the control toggles it exactly once");

    /* Click on the link inside the label with `for`: interactive content, nothing is forwarded. */
    click_center(doc, a2);
    CHECK(linked_counts.click == 0 && linked_counts.change == 0, "a click on a link inside the label forwards nothing");
    /* Click on the plain text next to it: forwarded to the control `for` points at. */
    click_center(doc, s2);
    CHECK(linked_counts.click == 1 && linked_counts.change == 1, "a click on label text toggles the `for` control");

    /* A disabled control receives nothing. */
    click_center(doc, s3);
    CHECK(disabled_counts.click == 0 && disabled_counts.change == 0, "a disabled control is not activated by its label");

done:
    if (nested) kui_element_release(nested);
    if (linked) kui_element_release(linked);
    if (disabled) kui_element_release(disabled);
    if (s1) kui_element_release(s1);
    if (a2) kui_element_release(a2);
    if (s2) kui_element_release(s2);
    if (s3) kui_element_release(s3);
    kui_document_release(doc);
}

/* T-BUG-FOCUS-VISIBLE-IGNORES-INPUT-MODALITY: :focus-visible follows the input modality like a
 * browser. A button focused by a mouse click does not match (a text-entry control always does); a
 * key press -- Ctrl / Alt / Meta combinations excepted -- makes the focused element match; a Tab
 * focus matches; a scripted focus keeps the modality of the last interaction. Behavior measured in
 * Chrome. */
static int focus_visible_of(KuiElement* el) {
    int matches = -1;
    if (kui_element_matches(el, ":focus-visible", 0, &matches) != KUI_OK) return -1;
    return matches;
}

static void test_focus_visible_follows_input_modality(void) {
    KuiDocument* doc = NULL;
    KuiElement*  first = NULL;
    KuiElement*  second = NULL;
    KuiElement*  field = NULL;
    static const char* html =
        "<html><body style='margin:0'>"
        "<button id='first' style='position:absolute;left:0;top:0;width:100px;height:30px'>1</button>"
        "<button id='second' style='position:absolute;left:0;top:50px;width:100px;height:30px'>2</button>"
        "<input id='field' style='position:absolute;left:0;top:100px;width:100px;height:30px'>"
        "</body></html>";

    printf("[focus-visible follows the input modality]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "first", 0, &first);
    kui_document_get_element_by_id(doc, "second", 0, &second);
    kui_document_get_element_by_id(doc, "field", 0, &field);
    CHECK(first && second && field, "focus-visible fixture");
    if (!(first && second && field)) goto done;

    /* A mouse click on a button: focused, but not focus-visible. */
    inject_click(doc, 40.0f, 15.0f, 1);
    CHECK(has_focus_of(first) == 1, "the click focuses the button");
    CHECK(focus_visible_of(first) == 0, "a mouse-focused button does not match :focus-visible");

    /* Ctrl+A is a shortcut, not keyboard navigation; a plain key press is. */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "a", 0, "KeyA", 0, 2 /* ctrl */, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "a", 0, "KeyA", 0, 2, NULL, 0, 0);
    CHECK(focus_visible_of(first) == 0, "a Ctrl combination does not change the modality");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "a", 0, "KeyA", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "a", 0, "KeyA", 0, 0, NULL, 0, 0);
    CHECK(focus_visible_of(first) == 1, "a key press makes the focused element match :focus-visible");

    /* A scripted focus keeps the modality of the last interaction (keyboard here). */
    CHECK_STATUS(kui_element_focus(second), KUI_OK, "script focus on the second button");
    CHECK(focus_visible_of(second) == 1, "a scripted focus after keyboard input matches");

    /* A mouse press clears the keyboard flag: a mouse-focused button after that does not match, and a
     * scripted focus follows. A text-entry control matches whatever the modality. */
    inject_click(doc, 40.0f, 65.0f, 1);
    CHECK(focus_visible_of(second) == 0, "a mouse press on the focused button turns it back");
    CHECK_STATUS(kui_element_focus(first), KUI_OK, "script focus after a mouse press");
    CHECK(focus_visible_of(first) == 0, "a scripted focus after a mouse interaction does not match");
    inject_click(doc, 40.0f, 115.0f, 1);
    CHECK(has_focus_of(field) == 1 && focus_visible_of(field) == 1,
          "a mouse-focused text input always matches :focus-visible");

    /* Tab focus matches. */
    inject_tab(doc, 1);
    CHECK(has_focus_of(second) == 1 && focus_visible_of(second) == 1, "a Tab-focused button matches");

done:
    if (first) kui_element_release(first);
    if (second) kui_element_release(second);
    if (field) kui_element_release(field);
    kui_document_release(doc);
}

/* T-BUG-INPUT-CHANGE-EVENTS-DO-NOT-BUBBLE: the input / change events a form control fires for user
 * interaction go through the full DOM dispatch: they bubble (and can be seen in the capture phase) to a
 * <form> listener, are not cancelable, and keep the control as target. Before the fix they were only
 * delivered to listeners on the control itself, so a delegating listener on the form saw nothing. */
typedef struct {
    int  calls;
    int  capture_calls;
    char target_id[16];
    char current_id[16];
    int  bubbles;
    int  cancelable;
    int  prevented_after;
} FormEventState;

static void on_form_event(KuiEvent* evt, void* user_data) {
    FormEventState* st = (FormEventState*)user_data;
    KuiElement*     target = NULL;
    KuiElement*     current = NULL;
    int             prevented = 0;
    ++st->calls;
    kui_event_get_target(evt, &target);
    element_id(target, st->target_id, sizeof st->target_id);
    kui_event_get_current_target(evt, &current);
    element_id(current, st->current_id, sizeof st->current_id);
    kui_event_prevent_default(evt);
    kui_event_get_flags(evt, &st->bubbles, &st->cancelable, &prevented);
    st->prevented_after = prevented;
}

static void on_form_capture(KuiEvent* evt, void* user_data) {
    (void)evt;
    ++((FormEventState*)user_data)->capture_calls;
}

static void test_form_control_events_bubble(void) {
    KuiDocument* doc = NULL;
    KuiElement*  form = NULL;
    KuiElement*  text = NULL;
    KuiElement*  box = NULL;
    FormEventState input_st, change_st;
    static const char* html =
        "<html><body style='margin:0'>"
        "<form id='f' style='position:absolute;left:0;top:0;width:300px;height:200px'>"
        "<input id='t' type='text' style='position:absolute;left:0;top:0;width:120px;height:24px'>"
        "<input id='box' type='checkbox' style='position:absolute;left:0;top:60px;width:20px;height:20px'>"
        "</form></body></html>";

    printf("[form control input / change events bubble]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "f", 0, &form);
    kui_document_get_element_by_id(doc, "t", 0, &text);
    kui_document_get_element_by_id(doc, "box", 0, &box);
    CHECK(form && text && box, "form control fixture");
    if (!(form && text && box)) goto done;

    memset(&input_st, 0, sizeof input_st);
    memset(&change_st, 0, sizeof change_st);
    kui_element_add_event_listener(form, "input", 0, on_form_event, &input_st, NULL);
    kui_element_add_event_listener_ex(form, "input", 0, on_form_capture, &input_st, 1, NULL);
    kui_element_add_event_listener(form, "change", 0, on_form_event, &change_st, NULL);

    /* Typing into the text box: input reaches the form, change does not (no commit yet). */
    CHECK_STATUS(kui_element_focus(text), KUI_OK, "focus the text box");
    CHECK_STATUS(kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "a", 0, "KeyA", 0, 0, "a", 0, 0),
                 KUI_OK, "type a character");
    CHECK(input_st.calls == 1 && input_st.capture_calls == 1,
          "typing: the form's capture and bubble input listeners both run once");
    CHECK(strcmp(input_st.target_id, "t") == 0 && strcmp(input_st.current_id, "f") == 0,
          "typing: target is the text box, current target the form");
    CHECK(input_st.bubbles == 1 && input_st.cancelable == 0 && input_st.prevented_after == 0,
          "input bubbles, is not cancelable, preventDefault has no effect");

    /* T-BUG-TEXT-CONTROL-CHANGE-EVENT-NOT-FIRED: typing alone dispatches no change; Enter in a single-line text box
     * commits the edit (one change, target = the text box); typing again and moving the focus away (here: clicking
     * the checkbox) commits on blur, before the checkbox's own input / change. */
    CHECK(change_st.calls == 0, "typing alone dispatches no change");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    CHECK(change_st.calls == 1 && strcmp(change_st.target_id, "t") == 0 && strcmp(change_st.current_id, "f") == 0,
          "Enter commits the edit: the form sees one change from the text box");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    CHECK(change_st.calls == 1, "Enter again without a new edit dispatches nothing");
    CHECK_STATUS(kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "b", 0, "KeyB", 0, 0, "b", 0, 0),
                 KUI_OK, "type another character");

    /* Clicking the checkbox: the text box commits on blur (change), then input and change from the checkbox. */
    inject_click(doc, 10.0f, 70.0f, 1);
    CHECK(input_st.calls == 3 && change_st.calls == 3,
          "checkbox click: blur commit of the text box plus the checkbox's own input and change");
    CHECK(strcmp(change_st.target_id, "box") == 0 && strcmp(change_st.current_id, "f") == 0,
          "change: target is the checkbox, current target the form");
    CHECK(change_st.bubbles == 1 && change_st.cancelable == 0 && change_st.prevented_after == 0,
          "change bubbles, is not cancelable, preventDefault has no effect");

done:
    if (form) kui_element_release(form);
    if (text) kui_element_release(text);
    if (box) kui_element_release(box);
    kui_document_release(doc);
}

/* T-BUG-C-ABI-KEYBOARD-EVENT-HAS-NO-KEY-CODE-OR-CHAR-CODE: the legacy numeric fields of a KeyboardEvent --
 * kui_event_key_get_key_code (keyCode / which) and kui_event_key_get_char_code (charCode), read from the engine's
 * own tables so they match a browser: keydown / keyup carry the virtual key code (65 for the A key whatever the
 * case, 13 Enter, 27 Escape) and no char code; keypress carries the produced character's UTF-16 code unit in both
 * (97 for 'a', 13 for Enter). A mouse event is not a keyboard event: KUI_ERR_NOT_SUPPORTED. */
typedef struct {
    int       calls;
    uint32_t  key_code[8];
    uint32_t  char_code[8];
    KuiStatus key_status[8];
    KuiStatus char_status[8];
    KuiStatus null_key_out;     /* kui_event_key_get_key_code(evt, NULL) */
    KuiStatus null_evt;         /* kui_event_key_get_char_code(NULL, &v) */
} KeyCodeState;

static void on_key_code_event(KuiEvent* evt, void* user_data) {
    KeyCodeState* st = (KeyCodeState*)user_data;
    uint32_t v = 0;
    if (st->calls >= 8) return;
    st->key_code[st->calls] = 0xFFFFFFFFu;
    st->char_code[st->calls] = 0xFFFFFFFFu;
    st->key_status[st->calls] = kui_event_key_get_key_code(evt, &st->key_code[st->calls]);
    st->char_status[st->calls] = kui_event_key_get_char_code(evt, &st->char_code[st->calls]);
    st->null_key_out = kui_event_key_get_key_code(evt, NULL);
    st->null_evt = kui_event_key_get_char_code(NULL, &v);
    ++st->calls;
}

static void on_key_code_mouse(KuiEvent* evt, void* user_data) {
    KeyCodeState* st = (KeyCodeState*)user_data;
    if (st->calls >= 8) return;
    st->key_status[st->calls] = kui_event_key_get_key_code(evt, &st->key_code[st->calls]);
    st->char_status[st->calls] = kui_event_key_get_char_code(evt, &st->char_code[st->calls]);
    ++st->calls;
}

static void test_key_event_numeric_fields(void) {
    KuiDocument* doc = NULL;
    KuiElement*  field = NULL;
    KeyCodeState down, press, up, click;
    static const char* html =
        "<html><body style='margin:0'>"
        "<input id='t' type='text' style='position:absolute;left:0;top:0;width:120px;height:24px'>"
        "</body></html>";

    printf("[key event numeric fields]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "t", 0, &field);
    CHECK(field != NULL, "key code fixture");
    if (!field) goto done;

    memset(&down, 0, sizeof down);
    memset(&press, 0, sizeof press);
    memset(&up, 0, sizeof up);
    memset(&click, 0, sizeof click);
    kui_element_add_event_listener(field, "keydown", 0, on_key_code_event, &down, NULL);
    kui_element_add_event_listener(field, "keypress", 0, on_key_code_event, &press, NULL);
    kui_element_add_event_listener(field, "keyup", 0, on_key_code_event, &up, NULL);
    kui_element_add_event_listener(field, "click", 0, on_key_code_mouse, &click, NULL);
    CHECK_STATUS(kui_element_focus(field), KUI_OK, "focus the text box");

    /* A letter: keydown / keyup 65 (the A key, whatever the case), the character message (Windows sends it after
     * the keydown) makes the keypress, whose key code equals its char code 97. */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "a", 0, "KeyA", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "a", 0, "KeyA", 0, 0, "a", 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "a", 0, "KeyA", 0, 0, NULL, 0, 0);
    CHECK(down.calls == 1 && down.key_status[0] == KUI_OK && down.key_code[0] == 65,
          "keydown 'a': key_code is the virtual key code 65");
    CHECK(down.char_status[0] == KUI_OK && down.char_code[0] == 0, "keydown 'a': char_code is 0");
    CHECK(press.calls == 1 && press.key_status[0] == KUI_OK && press.key_code[0] == 97 &&
          press.char_status[0] == KUI_OK && press.char_code[0] == 97,
          "keypress 'a': key_code and char_code are both 97");
    CHECK(up.calls == 1 && up.key_code[0] == 65 && up.char_code[0] == 0, "keyup 'a': key_code 65, char_code 0");
    CHECK(down.null_key_out == KUI_ERR_INVALID_ARG && down.null_evt == KUI_ERR_INVALID_ARG,
          "a NULL out pointer / NULL event is rejected");

    /* Shift+A: the key is "A" but the virtual key code is still 65; the keypress is 65 ('A'). */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "A", 0, "KeyA", 0, 8, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "A", 0, "KeyA", 0, 8, "A", 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "A", 0, "KeyA", 0, 8, NULL, 0, 0);
    CHECK(down.calls == 2 && down.key_code[1] == 65 && press.calls == 2 && press.char_code[1] == 65 &&
          press.key_code[1] == 65, "Shift+A: virtual key code 65, keypress char code 65");

    /* Enter: keydown 13; its keypress (Shift / no modifier) has char_code 13 as well. */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    CHECK(down.calls == 3 && down.key_code[2] == 13 && down.char_code[2] == 0, "keydown Enter: 13");
    CHECK(press.calls == 3 && press.char_code[2] == 13 && press.key_code[2] == 13, "keypress Enter: 13 / 13");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Escape", 0, "Escape", 0, 0, NULL, 0, 0);
    CHECK(down.calls == 4 && down.key_code[3] == 27, "keydown Escape: 27");

    /* A mouse event is not a keyboard event. */
    CHECK_STATUS(kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_PRESSED, 10, 10, KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0),
                 KUI_OK, "press on the text box");
    CHECK_STATUS(kui_devtools_dispatch_mouse_event(doc, KUI_C_MOUSE_RELEASED, 10, 10, KUI_C_MOUSE_BUTTON_LEFT, 0, 1, 0, 0),
                 KUI_OK, "release on the text box");
    CHECK(click.calls == 1 && click.key_status[0] == KUI_ERR_NOT_SUPPORTED && click.char_status[0] == KUI_ERR_NOT_SUPPORTED,
          "a click is not a keyboard event: both accessors return KUI_ERR_NOT_SUPPORTED");

done:
    if (field) kui_element_release(field);
    if (doc) kui_document_release(doc);
}

/* T-BUG-TEXT-CONTROL-INPUT-EVENT-IS-PLAIN-EVENT: the `input` event of a text box is an InputEvent --
 * kui_event_get_type_tag() is KUI_C_EVENT_INPUT and kui_event_input_get_data / _get_input_type / _get_is_composing
 * read what the browser's InputEvent.data / inputType / isComposing hold. The `input` event of a range slider is a
 * plain event: the three accessors return KUI_ERR_NOT_SUPPORTED, as the keyboard / mouse accessors do for
 * other kinds of event. */
typedef struct {
    int              calls;
    KuiCEventTypeTag tag;
    char             data[32];
    char             input_type[48];
    int              composing;
    KuiStatus        data_status;
    KuiStatus        type_status;
    KuiStatus        composing_status;
    KuiStatus        null_status;      /* kui_event_input_get_is_composing(evt, NULL) */
    KuiStatus        null_evt_status;  /* kui_event_input_get_data(NULL, ...) */
} InputEventState;

static void on_input_event(KuiEvent* evt, void* user_data) {
    InputEventState* st = (InputEventState*)user_data;
    size_t length = 0;
    int composing = -1;
    ++st->calls;
    st->tag = (KuiCEventTypeTag)-1;
    kui_event_get_type_tag(evt, &st->tag);
    st->data[0] = '\0';
    st->input_type[0] = '\0';
    st->data_status = kui_event_input_get_data(evt, st->data, sizeof st->data, &length);
    st->type_status = kui_event_input_get_input_type(evt, st->input_type, sizeof st->input_type, &length);
    st->composing_status = kui_event_input_get_is_composing(evt, &composing);
    st->composing = composing;
    st->null_status = kui_event_input_get_is_composing(evt, NULL);
    st->null_evt_status = kui_event_input_get_data(NULL, st->data, sizeof st->data, &length);
}

/* T-BUG-BEFOREINPUT-ONLY-FIRED-FOR-TYPED-TEXT-AND-IME-COMMIT: every edit of a text control (here Backspace, Ctrl+Backspace
 * at the boundary, Enter in a text box) dispatches a cancelable `beforeinput` before the change; preventDefault from a C
 * listener stops the edit and suppresses `input`. */
typedef struct BeforeInputState {
    int calls;
    int input_calls;
    int cancelable;
    int prevent;
    char input_type[48];
} BeforeInputState;

static void on_before_input(KuiEvent* evt, void* user_data) {
    BeforeInputState* st = (BeforeInputState*)user_data;
    int bubbles = 0, cancelable = 0, prevented = 0;
    size_t len = 0;
    st->calls++;
    kui_event_get_flags(evt, &bubbles, &cancelable, &prevented);
    st->cancelable = cancelable;
    st->input_type[0] = '\0';
    kui_event_input_get_input_type(evt, st->input_type, sizeof st->input_type, &len);
    if (st->prevent) kui_event_prevent_default(evt);
}

static void on_after_input(KuiEvent* evt, void* user_data) {
    (void)evt;
    ((BeforeInputState*)user_data)->input_calls++;
}

static void test_beforeinput_cancels_edits(void) {
    KuiDocument* doc = NULL;
    KuiElement*  text = NULL;
    BeforeInputState st;
    char value[64];
    size_t length = 0;
    static const char* html =
        "<html><body style='margin:0'>"
        "<input id='t' type='text' style='position:absolute;left:0;top:0;width:120px;height:24px'>"
        "</body></html>";

    printf("[beforeinput on edits]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "t", 0, &text);
    CHECK(text != NULL, "beforeinput fixture");
    if (!text) goto done;

    memset(&st, 0, sizeof st);
    kui_element_add_event_listener(text, "beforeinput", 0, on_before_input, &st, NULL);
    kui_element_add_event_listener(text, "input", 0, on_after_input, &st, NULL);
    CHECK_STATUS(kui_element_focus(text), KUI_OK, "focus the text box");
    CHECK_STATUS(kui_element_set_value(text, "abc", 3), KUI_OK, "set the value (cursor at the end)");

    /* A cancelable beforeinput(deleteContentBackward) precedes the deletion; letting it through edits the value. */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Backspace", 0, "Backspace", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Backspace", 0, "Backspace", 0, 0, NULL, 0, 0);
    kui_element_get_value(text, value, sizeof value, &length);
    CHECK(st.calls == 1 && st.cancelable == 1 && strcmp(st.input_type, "deleteContentBackward") == 0,
          "Backspace: one cancelable beforeinput(deleteContentBackward)");
    CHECK(st.input_calls == 1 && strcmp(value, "ab") == 0, "not canceled: the value changes and input follows");

    /* preventDefault from the C listener drops the edit: no change, no input. */
    st.prevent = 1;
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Backspace", 0, "Backspace", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Backspace", 0, "Backspace", 0, 0, NULL, 0, 0);
    kui_element_get_value(text, value, sizeof value, &length);
    CHECK(st.calls == 2 && st.input_calls == 1 && strcmp(value, "ab") == 0,
          "canceled: the value stays and no input event is dispatched");

    /* Typing is still one beforeinput(insertText) and canceling it drops the character. */
    CHECK_STATUS(kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "x", 0, "KeyX", 0, 0, "x", 0, 0), KUI_OK, "type a character");
    kui_element_get_value(text, value, sizeof value, &length);
    CHECK(st.calls == 3 && strcmp(st.input_type, "insertText") == 0 && strcmp(value, "ab") == 0,
          "typed text: beforeinput(insertText) canceled, value unchanged");
    st.prevent = 0;
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "x", 0, "KeyX", 0, 0, "x", 0, 0);
    kui_element_get_value(text, value, sizeof value, &length);
    CHECK(st.calls == 4 && st.input_calls == 2 && strcmp(value, "abx") == 0, "typed text: not canceled, one beforeinput and one input");

done:
    if (text) kui_element_release(text);
    kui_document_release(doc);
}

static void test_input_event_accessors(void) {
    KuiDocument* doc = NULL;
    KuiElement*  text = NULL;
    KuiElement*  range = NULL;
    InputEventState text_st, range_st;
    static const char* html =
        "<html><body style='margin:0'>"
        "<input id='t' type='text' style='position:absolute;left:0;top:0;width:120px;height:24px'>"
        "<input id='r' type='range' min='0' max='100' value='50' "
        "style='position:absolute;left:0;top:60px;width:160px;height:24px'>"
        "</body></html>";

    printf("[input event accessors]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "t", 0, &text);
    kui_document_get_element_by_id(doc, "r", 0, &range);
    CHECK(text && range, "input event fixture");
    if (!(text && range)) goto done;

    memset(&text_st, 0, sizeof text_st);
    memset(&range_st, 0, sizeof range_st);
    kui_element_add_event_listener(text, "input", 0, on_input_event, &text_st, NULL);
    kui_element_add_event_listener(range, "input", 0, on_input_event, &range_st, NULL);

    /* Typing: insertText, data is the typed character, not composing. */
    CHECK_STATUS(kui_element_focus(text), KUI_OK, "focus the text box");
    CHECK_STATUS(kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "a", 0, "KeyA", 0, 0, "a", 0, 0),
                 KUI_OK, "type a character");
    CHECK(text_st.calls == 1 && text_st.tag == KUI_C_EVENT_INPUT, "typing: one input event, tag KUI_C_EVENT_INPUT");
    CHECK(text_st.data_status == KUI_OK && strcmp(text_st.data, "a") == 0, "typing: data is the typed character");
    CHECK(text_st.type_status == KUI_OK && strcmp(text_st.input_type, "insertText") == 0, "typing: inputType insertText");
    CHECK(text_st.composing_status == KUI_OK && text_st.composing == 0, "typing: is_composing 0");
    CHECK(text_st.null_status == KUI_ERR_INVALID_ARG && text_st.null_evt_status == KUI_ERR_INVALID_ARG,
          "NULL out_is_composing / NULL event are rejected");

    /* Backspace: deleteContentBackward, nothing inserted so data reads "". */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Backspace", 0, "Backspace", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Backspace", 0, "Backspace", 0, 0, NULL, 0, 0);
    CHECK(text_st.calls == 2 && strcmp(text_st.input_type, "deleteContentBackward") == 0 && text_st.data[0] == '\0',
          "Backspace: deleteContentBackward with empty data");

    /* IME: preview and commit are insertCompositionText, is_composing 1, data is the composition string. */
    CHECK_STATUS(kui_devtools_dispatch_ime_event(doc, KUI_C_IME_START, NULL, 0), KUI_OK, "IME start");
    CHECK_STATUS(kui_devtools_dispatch_ime_event(doc, KUI_C_IME_UPDATE, "ni", 2), KUI_OK, "IME update");
    CHECK(text_st.calls == 3 && strcmp(text_st.input_type, "insertCompositionText") == 0 &&
          strcmp(text_st.data, "ni") == 0 && text_st.composing == 1,
          "IME preview: insertCompositionText, data is the composition string, is_composing 1");
    CHECK_STATUS(kui_devtools_dispatch_ime_event(doc, KUI_C_IME_COMMIT, "\xE4\xBD\xA0", 3), KUI_OK, "IME commit");
    CHECK(text_st.calls == 4 && strcmp(text_st.input_type, "insertCompositionText") == 0 &&
          strcmp(text_st.data, "\xE4\xBD\xA0") == 0 && text_st.composing == 1,
          "IME commit: insertCompositionText with the committed text, is_composing 1");

    /* A range slider's input is a plain event. */
    CHECK_STATUS(kui_element_focus(range), KUI_OK, "focus the range");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "ArrowRight", 0, "ArrowRight", 0, 0, NULL, 0, 0);
    CHECK(range_st.calls == 1 && range_st.tag == KUI_C_EVENT_BASE, "range: a plain event (KUI_C_EVENT_BASE)");
    CHECK(range_st.data_status == KUI_ERR_NOT_SUPPORTED && range_st.type_status == KUI_ERR_NOT_SUPPORTED &&
          range_st.composing_status == KUI_ERR_NOT_SUPPORTED,
          "range: the input accessors return KUI_ERR_NOT_SUPPORTED");

done:
    if (text) kui_element_release(text);
    if (range) kui_element_release(range);
    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
static void test_devtools_automation(void) {
    KuiDocument* doc = NULL;
    float quads[32];
    float width = -1.0f, height = -1.0f;
    size_t need = 0;
    char* response = NULL;

    printf("[devtools automation]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, kHtml, 0);

    CHECK_STATUS(kui_devtools_get_box_model(doc, "#title", quads, &width, &height),
                 KUI_OK, "get box model");
    CHECK(width >= 0.0f && height >= 0.0f, "box model dimensions are non-negative");
    CHECK_STATUS(kui_devtools_get_box_model(doc, ".absent", quads, &width, &height),
                 KUI_ERR_NOT_FOUND, "box model absent selector");
    CHECK_STATUS(kui_devtools_dispatch_mouse_event(
                     doc, (KuiCMouseEventType)99, 0, 0, KUI_C_MOUSE_BUTTON_NONE,
                     0, 1, 0, 0),
                 KUI_ERR_INVALID_ARG, "reject invalid mouse event type");
    CHECK_STATUS(kui_devtools_dispatch_key_event(
                     doc, KUI_C_KEY_DOWN, "a", 0, "KeyA", 0, 16, NULL, 0, 0),
                 KUI_ERR_INVALID_ARG, "reject invalid modifier bits");
    CHECK_STATUS(kui_devtools_dispatch_key_event(
                     doc, KUI_C_KEY_DOWN, "a", 0, "KeyA", 0, 0, NULL, 0, 0),
                 KUI_OK, "dispatch key event");

    CHECK_STATUS(kui_devtools_dispatch_command(
                     doc, "{\"id\":1,\"method\":\"DOM.getDocument\"}",
                     NULL, 0, &need),
                 KUI_OK, "raw command length query");
    CHECK(need > 0, "raw command produced a response");
    response = (char*)malloc(need + 1);
    CHECK(response != NULL, "allocate raw command response");
    if (response) {
        CHECK_STATUS(kui_devtools_dispatch_command(
                         doc, "{\"id\":1,\"method\":\"DOM.getDocument\"}",
                         response, need + 1, &need),
                     KUI_OK, "raw command response");
        CHECK(strstr(response, "\"id\":1") != NULL, "raw command preserves id");
        free(response);
    }

    kui_document_release(doc);
}

/* ------------------------------------------------------------------------- */
/* Platform and Window.
 *
 * What is deliberately NOT tested here: kui_platform_run (blocks until quit),
 * and whether a created window actually appears. Both need a real display and a
 * human or a GUI harness; asserting on them from a headless unit test would be
 * asserting on the environment, not the ABI. examples/window_demo.c covers the
 * full open-a-window path for manual runs.
 *
 * What IS tested: argument validation, which needs no display at all, plus timer
 * registration and clearing when platform init succeeds. */
static int g_timer_fired = 0;

static void on_timer(void* user_data) {
    int* counter = (int*)user_data;
    ++(*counter);
}

static void test_platform_and_window(void) {
    KuiTimerId id = 0;
    int        code = -1;

    printf("[platform & window]\n");

    /* Argument validation happens before anything touches the platform, so these
     * are safe with no init. */
    CHECK_STATUS(kui_platform_set_timeout(NULL, NULL, 10, &id), KUI_ERR_INVALID_ARG,
                 "set_timeout with NULL callback");
    CHECK_STATUS(kui_platform_set_interval(NULL, NULL, 10, &id), KUI_ERR_INVALID_ARG,
                 "set_interval with NULL callback");
    CHECK_STATUS(kui_platform_request_idle(NULL, NULL), KUI_ERR_INVALID_ARG,
                 "request_idle with NULL callback");
    CHECK_STATUS(kui_window_create(NULL, NULL), KUI_ERR_INVALID_ARG,
                 "window_create with NULL out");
    CHECK_STATUS(kui_window_release(NULL), KUI_ERR_INVALID_ARG, "window_release(NULL)");
    CHECK_STATUS(kui_window_show(NULL), KUI_ERR_INVALID_ARG, "window_show(NULL)");
    CHECK_STATUS(kui_window_get_document(NULL, NULL), KUI_ERR_INVALID_ARG,
                 "get_document(NULL)");
    CHECK_STATUS(kui_window_is_visible(NULL, NULL), KUI_ERR_INVALID_ARG,
                 "is_visible(NULL)");
    CHECK_STATUS(kui_window_get_native_handle(NULL, NULL), KUI_ERR_INVALID_ARG,
                 "native_handle(NULL)");
    CHECK_STATUS(kui_window_resize(NULL, 100, 100), KUI_ERR_INVALID_ARG, "resize(NULL)");
    CHECK_STATUS(kui_window_set_opacity(NULL, 0.5f), KUI_ERR_INVALID_ARG, "opacity(NULL)");

    /* Range checks that do not need a window either. */
    {
        KuiWindow* dummy = NULL;
        /* Using NULL for the handle means the NULL check fires first, so these
         * only prove the argument order; the real range check is exercised via
         * the window created below when init succeeds. */
        CHECK_STATUS(kui_window_resize(dummy, -1, 10), KUI_ERR_INVALID_ARG,
                     "negative size rejected");
    }

    /* Everything past here needs a platform. On a machine with no display this
     * legitimately fails, so report and skip rather than fail the suite. */
    if (kui_platform_init() != KUI_OK) {
        printf("    (platform init unavailable here -- skipping timer/window checks)\n");
        return;
    }

    g_timer_fired = 0;
    CHECK_STATUS(kui_platform_set_timeout(on_timer, &g_timer_fired, 50, &id), KUI_OK,
                 "set_timeout registers");
    CHECK(id != 0, "timer id is non-zero");
    CHECK_STATUS(kui_platform_clear_timer(id), KUI_OK, "clear_timer");
    /* Clearing an id twice, or an unknown id, must not fault. */
    CHECK_STATUS(kui_platform_clear_timer(id), KUI_OK, "clear_timer is idempotent");
    CHECK_STATUS(kui_platform_clear_timer(999999), KUI_OK, "clear unknown timer");

    CHECK_STATUS(kui_platform_set_interval(on_timer, &g_timer_fired, 1000, &id), KUI_OK,
                 "set_interval registers");
    CHECK_STATUS(kui_platform_clear_timer(id), KUI_OK, "clear interval");

    /* out_id is optional. */
    CHECK_STATUS(kui_platform_set_timeout(on_timer, &g_timer_fired, 10, NULL), KUI_OK,
                 "set_timeout without out_id");
    CHECK_STATUS(kui_platform_request_idle(on_timer, &g_timer_fired), KUI_OK,
                 "request_idle registers");

    /* Pumping the loop once must return rather than block. */
    CHECK_STATUS(kui_platform_poll_events(), KUI_OK, "poll_events returns");

    /* quit() before run() just records the exit code; it must not fault. */
    CHECK_STATUS(kui_platform_quit(0), KUI_OK, "quit before run");
    (void)code;

    /* A window, created hidden -- no show(), so nothing appears on screen. This
     * still exercises creation, the document handle, and destruction. */
    {
        KuiWindowProps props;
        KuiWindow*     w = NULL;
        KuiDocument*   doc = NULL;
        KuiElement*    body = NULL;
        char           buf[64];
        size_t         len = 0;
        int            visible = -1;
        float          ratio = 0.0f;

        /* memset to zero must yield an ordinary window -- that is the contract
         * the negatively-phrased no_resize / no_decorations fields exist for. */
        memset(&props, 0, sizeof props);
        props.title  = "kui_c test window";
        props.width  = 320;
        props.height = 240;

        if (kui_window_create(&props, &w) != KUI_OK || !w) {
            printf("    (window creation unavailable here -- skipping window checks)\n");
            kui_platform_shutdown();
            return;
        }
        ++g_passed;   /* creation itself */

        CHECK_STATUS(kui_window_get_title(w, buf, sizeof buf, &len), KUI_OK, "get_title");
        CHECK(strcmp(buf, "kui_c test window") == 0, "title round-trips");
        CHECK_STATUS(kui_window_set_title(w, "renamed", 0), KUI_OK, "set_title");
        CHECK_STATUS(kui_window_get_title(w, buf, sizeof buf, &len), KUI_OK, "get_title again");
        CHECK(strcmp(buf, "renamed") == 0, "title updated");

        /* Measured: a freshly created window already reports visible -- creation
         * shows it, there is no hidden-until-show() step. Assert a legal boolean
         * rather than a guessed initial state, then verify hide() actually takes
         * effect, which is the behaviour worth pinning. hide() is used rather
         * than show() so the suite does not flash a window on screen. */
        CHECK_STATUS(kui_window_is_visible(w, &visible), KUI_OK, "is_visible");
        CHECK(visible == 0 || visible == 1, "is_visible reports a boolean");
        CHECK_STATUS(kui_window_hide(w), KUI_OK, "hide");
        CHECK_STATUS(kui_window_is_visible(w, &visible), KUI_OK, "is_visible after hide");
        CHECK(visible == 0, "hidden after hide()");

        CHECK_STATUS(kui_window_get_device_pixel_ratio(w, &ratio), KUI_OK, "dpr");
        CHECK(ratio > 0.0f, "dpr positive");

        CHECK_STATUS(kui_window_set_opacity(w, 1.5f), KUI_ERR_INVALID_ARG,
                     "opacity out of range rejected");
        CHECK_STATUS(kui_window_set_opacity(w, 0.9f), KUI_OK, "opacity in range");
        CHECK_STATUS(kui_window_resize(w, -5, 10), KUI_ERR_INVALID_ARG,
                     "negative resize rejected");

        /* The window owns its document; the handle we get is counted. */
        CHECK_STATUS(kui_window_get_document(w, &doc), KUI_OK, "get_document");
        CHECK(doc != NULL, "document handle non-NULL");
        CHECK_STATUS(kui_document_load_html(doc, kHtml, 0), KUI_OK, "load into window doc");
        CHECK_STATUS(kui_document_body(doc, &body), KUI_OK, "body of window doc");

        {
            void* native = NULL;
            CHECK_STATUS(kui_window_get_native_handle(w, &native), KUI_OK, "native handle");
            CHECK(native != NULL, "native handle non-NULL");
        }

        /* T-BUG-WINDOW-EVENT-LISTENERS-DO-NOT-RECEIVE-BUBBLING-DOM-EVENTS-KEYDOWN-CLICK-MOUSEUP: the window is the
         * outermost stop of the DOM event path, so a window listener (bubble phase here -- the C ABI has no capture
         * option) sees events bubbling up from the page: the target is the original element, the current target is
         * empty (the window is not a node), a window's own events (blur) keep working and a stopPropagation below
         * keeps a click from reaching the window. */
        {
            static const char* window_html =
                "<html><body style='margin:0'>"
                "<button id='wb' type='button' style='display:block;width:80px;height:24px'>b</button>"
                "</body></html>";
            TargetState  win_click, win_keydown, win_blur;
            KuiElement*  wb = NULL;
            KuiListenerId win_click_id = 0;

            memset(&win_click, 0, sizeof win_click);
            memset(&win_keydown, 0, sizeof win_keydown);
            memset(&win_blur, 0, sizeof win_blur);
            CHECK_STATUS(kui_document_load_html(doc, window_html, 0), KUI_OK, "load the window listener page");
            CHECK_STATUS(kui_document_get_element_by_id(doc, "wb", 0, &wb), KUI_OK, "find the button");
            CHECK_STATUS(kui_window_add_event_listener(w, "click", 0, on_target_probe, &win_click, 0, &win_click_id),
                         KUI_OK, "window click listener");
            CHECK_STATUS(kui_window_add_event_listener(w, "keydown", 0, on_target_probe, &win_keydown, 0, NULL),
                         KUI_OK, "window keydown listener");
            CHECK_STATUS(kui_window_add_event_listener(w, "blur", 0, on_target_probe, &win_blur, 0, NULL),
                         KUI_OK, "window blur listener");

            inject_click(doc, 10.0f, 10.0f, 1);
            CHECK(win_click.calls == 1 && strcmp(win_click.target_id, "wb") == 0 && win_click.bubbles == 1,
                  "a click on the page bubbles up to the window listener (target = the clicked element)");
            CHECK(strcmp(win_click.current_id, "-") == 0, "the window is not a node: no current target");

            CHECK_STATUS(kui_element_focus(wb), KUI_OK, "focus the button");
            kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "x", 0, "KeyX", 0, 0, NULL, 0, 0);
            CHECK(win_keydown.calls == 1 && strcmp(win_keydown.target_id, "wb") == 0,
                  "keydown on the focused element reaches the window listener");
            CHECK(win_blur.calls == 0, "DOM events do not trigger the window's own blur listener");

            /* stopPropagation on the way up keeps the event from the window. */
            {
                ListenerState stopper;
                memset(&stopper, 0, sizeof stopper);
                stopper.stop = 1;
                kui_element_add_event_listener(wb, "click", 0, on_event, &stopper, NULL);
                inject_click(doc, 10.0f, 10.0f, 1);
                CHECK(stopper.calls == 1 && win_click.calls == 1,
                      "stopPropagation on the target keeps the click from reaching the window");
            }

            /* Removing the listener stops the deliveries. */
            CHECK_STATUS(kui_window_remove_event_listener(w, "click", 0, win_click_id), KUI_OK, "remove window listener");
            kui_element_remove_event_listeners(wb, "click", 0);
            inject_click(doc, 10.0f, 10.0f, 1);
            CHECK(win_click.calls == 1, "a removed window listener sees no more clicks");
            kui_element_release(wb);
        }

        /* kui_window_request_close goes through the same decision as the system's own close request: the
         * cancelable "close" window event is dispatched and a listener's preventDefault vetoes. kui_window_close
         * stays the forced close. Hidden windows are closed here for real, so this runs last. */
        {
            CloseProbe    probe;
            KuiListenerId close_id = 0;
            int           closed = -1, should = -1;

            memset(&probe, 0, sizeof probe);
            probe.window = w;
            probe.veto = 1;
            CHECK_STATUS(kui_window_request_close(NULL, &closed), KUI_ERR_INVALID_ARG,
                         "request_close rejects a NULL window");
            CHECK_STATUS(kui_window_add_event_listener(w, "close", 0, on_close_probe, &probe, 0, &close_id),
                         KUI_OK, "window close listener");

            CHECK_STATUS(kui_window_request_close(w, &closed), KUI_OK, "request_close, vetoed by the listener");
            CHECK(closed == 0 && probe.calls == 1, "a preventDefault in the close listener vetoes the request");
            CHECK_STATUS(kui_window_should_close(w, &should), KUI_OK, "should_close after a veto");
            CHECK(should == 0, "a vetoed request leaves the window open");

            /* Not vetoed any more: the listener re-enters request_close, which must not recurse. */
            probe.veto = 0;
            probe.reenter = 1;
            probe.nested_closed = -1;
            CHECK_STATUS(kui_window_request_close(w, &closed), KUI_OK, "request_close, not vetoed");
            CHECK(closed == 1 && probe.calls == 2, "no veto: the window closes, the listener ran once more");
            CHECK(probe.nested_status == KUI_OK && probe.nested_closed == 0,
                  "request_close from inside the close listener does not recurse and reports 0");
            CHECK_STATUS(kui_window_should_close(w, &should), KUI_OK, "should_close after the request");
            CHECK(should == 1, "a request that went through sets should_close");

            /* out_closed is optional; a window that is already closed has nothing left to veto. */
            CHECK_STATUS(kui_window_request_close(w, NULL), KUI_OK, "request_close accepts a NULL out_closed");
            CHECK_STATUS(kui_window_remove_event_listener(w, "close", 0, close_id), KUI_OK,
                         "remove the close listener");
        }

        /* Releasing the window destroys it. The document reference we hold keeps
         * the document alive regardless -- the point of the counted handle. */
        CHECK_STATUS(kui_window_release(w), KUI_OK, "window_release destroys");
        CHECK_STATUS(kui_element_get_tag_name(body, buf, sizeof buf, &len), KUI_OK,
                     "element from a released window's document still usable");

        kui_element_release(body);
        kui_document_release(doc);
    }

    kui_platform_shutdown();
}

/* ------------------------------------------------------------------------- */
/* T-BUG-BUTTON-CHECKBOX-RADIO-NOT-KEYBOARD-ACTIVATABLE: Enter / Space on a focused button, checkbox or radio activates it like a click. */
static void press_key(KuiDocument* doc, const char* key, const char* code) {
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, key, 0, code, 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, key, 0, code, 0, 0, NULL, 0, 0);
}

static void test_keyboard_activates_buttons_checkboxes_and_radios(void) {
    KuiDocument* doc = NULL;
    KuiElement*  button = NULL;
    KuiElement*  check = NULL;
    KuiElement*  disabled = NULL;
    KuiElement*  r1 = NULL;
    KuiElement*  r2 = NULL;
    LabelCounts  button_counts = {0, 0};
    LabelCounts  check_counts = {0, 0};
    LabelCounts  disabled_counts = {0, 0};
    LabelCounts  r2_counts = {0, 0};
    int          checked = 0;
    static const char* html =
        "<html><body style='margin:0'>"
        "<button id='b' type='button' style='display:block;width:80px;height:24px'>b</button>"
        "<input id='c' type='checkbox' style='display:block;width:20px;height:20px'>"
        "<button id='d' type='button' disabled style='display:block;width:80px;height:24px'>d</button>"
        "<input id='r1' type='radio' name='g' style='display:block;width:20px;height:20px'>"
        "<input id='r2' type='radio' name='g' style='display:block;width:20px;height:20px'>"
        "</body></html>";

    printf("[keyboard activation of buttons, checkboxes and radios]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "b", 0, &button);
    kui_document_get_element_by_id(doc, "c", 0, &check);
    kui_document_get_element_by_id(doc, "d", 0, &disabled);
    kui_document_get_element_by_id(doc, "r1", 0, &r1);
    kui_document_get_element_by_id(doc, "r2", 0, &r2);
    CHECK(button && check && disabled && r1 && r2, "keyboard activation fixture");
    if (!(button && check && disabled && r1 && r2)) goto done;
    kui_element_add_event_listener(button, "click", 0, count_label_click, &button_counts, NULL);
    kui_element_add_event_listener(check, "click", 0, count_label_click, &check_counts, NULL);
    kui_element_add_event_listener(check, "change", 0, count_label_change, &check_counts, NULL);
    kui_element_add_event_listener(disabled, "click", 0, count_label_click, &disabled_counts, NULL);
    kui_element_add_event_listener(r2, "click", 0, count_label_click, &r2_counts, NULL);
    kui_element_add_event_listener(r2, "change", 0, count_label_change, &r2_counts, NULL);

    /* A button: Enter clicks on keydown, Space clicks on keyup. */
    CHECK_STATUS(kui_element_focus(button), KUI_OK, "focus the button");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    CHECK(button_counts.click == 1, "Enter clicks the focused button on keydown");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Enter", 0, "Enter", 0, 0, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, " ", 0, "Space", 0, 0, NULL, 0, 0);
    CHECK(button_counts.click == 1, "Space does not click on keydown");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, " ", 0, "Space", 0, 0, NULL, 0, 0);
    CHECK(button_counts.click == 2, "Space clicks the focused button on keyup");

    /* A checkbox: Space toggles it (click, change); Enter does nothing. */
    CHECK_STATUS(kui_element_focus(check), KUI_OK, "focus the checkbox");
    press_key(doc, "Enter", "Enter");
    CHECK(check_counts.click == 0 && check_counts.change == 0, "Enter does not toggle a checkbox");
    press_key(doc, " ", "Space");
    kui_element_get_checked(check, &checked);
    CHECK(check_counts.click == 1 && check_counts.change == 1 && checked == 1, "Space toggles the focused checkbox");

    /* Radios: the arrow keys move focus within the group and select the next radio. */
    CHECK_STATUS(kui_element_focus(r1), KUI_OK, "focus the first radio");
    press_key(doc, "ArrowDown", "ArrowDown");
    kui_element_get_checked(r2, &checked);
    CHECK(r2_counts.click == 1 && r2_counts.change == 1 && checked == 1 && has_focus_of(r2) == 1,
          "ArrowDown moves focus to the next radio of the group and selects it");

    /* A disabled button cannot be focused: no keyboard activation. */
    kui_element_focus(disabled);
    press_key(doc, "Enter", "Enter");
    CHECK(disabled_counts.click == 0, "a disabled button receives no keyboard click");

done:
    if (button) kui_element_release(button);
    if (check) kui_element_release(check);
    if (disabled) kui_element_release(disabled);
    if (r1) kui_element_release(r1);
    if (r2) kui_element_release(r2);
    kui_document_release(doc);
}

/* T-BUG-INPUT-VALUE-SANITIZATION-NOT-APPLIED-TO-SETTER: kui_element_set_value goes through the HTML value sanitization algorithm. */
static void test_set_value_sanitizes_like_a_browser(void) {
    KuiDocument* doc = NULL;
    KuiElement*  text = NULL;
    KuiElement*  num = NULL;
    KuiElement*  email = NULL;
    KuiElement*  color = NULL;
    char         value[64];
    size_t       length = 0;
    static const char* html =
        "<html><body>"
        "<input id='t' type='text' maxlength='3'><input id='n' type='number'>"
        "<input id='e' type='email'><input id='c' type='color'>"
        "</body></html>";

    printf("[set_value follows the value sanitization algorithm]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "t", 0, &text);
    kui_document_get_element_by_id(doc, "n", 0, &num);
    kui_document_get_element_by_id(doc, "e", 0, &email);
    kui_document_get_element_by_id(doc, "c", 0, &color);
    CHECK(text && num && email && color, "sanitization fixture");
    if (!(text && num && email && color)) goto done;

    /* maxlength only limits user typing: a programmatic value is stored whole. */
    CHECK_STATUS(kui_element_set_value(text, "abcdef", 6), KUI_OK, "set a value longer than maxlength");
    kui_element_get_value(text, value, sizeof value, &length);
    CHECK(strcmp(value, "abcdef") == 0, "maxlength does not truncate the programmatic value");
    /* Single-line text controls drop CR / LF. */
    CHECK_STATUS(kui_element_set_value(text, "a\nb\r\nc", 6), KUI_OK, "set a value with newlines");
    kui_element_get_value(text, value, sizeof value, &length);
    CHECK(strcmp(value, "abc") == 0, "newlines are stripped from a text control value");
    /* number: only a valid floating-point number is kept. */
    CHECK_STATUS(kui_element_set_value(num, "1.5", 3), KUI_OK, "set a valid number");
    kui_element_get_value(num, value, sizeof value, &length);
    CHECK(strcmp(value, "1.5") == 0, "a valid number is kept as written");
    CHECK_STATUS(kui_element_set_value(num, "abc", 3), KUI_OK, "set an invalid number");
    kui_element_get_value(num, value, sizeof value, &length);
    CHECK(value[0] == '\0', "an invalid number becomes the empty string");
    /* email: leading / trailing whitespace is stripped. */
    CHECK_STATUS(kui_element_set_value(email, "  x@y  ", 7), KUI_OK, "set an email with spaces");
    kui_element_get_value(email, value, sizeof value, &length);
    CHECK(strcmp(value, "x@y") == 0, "email whitespace is trimmed");
    /* color: any CSS color becomes #rrggbb, anything else #000000. */
    CHECK_STATUS(kui_element_set_value(color, "red", 3), KUI_OK, "set a named color");
    kui_element_get_value(color, value, sizeof value, &length);
    CHECK(strcmp(value, "#ff0000") == 0, "a color name becomes #rrggbb");
    CHECK_STATUS(kui_element_set_value(color, "nope", 4), KUI_OK, "set an invalid color");
    kui_element_get_value(color, value, sizeof value, &length);
    CHECK(strcmp(value, "#000000") == 0, "an invalid color becomes #000000");

done:
    if (text) kui_element_release(text);
    if (num) kui_element_release(num);
    if (email) kui_element_release(email);
    if (color) kui_element_release(color);
    kui_document_release(doc);
}

/* T-BUG-TEXTAREA-HAS-NO-WORD-DELETE-OR-UNDO-REDO: Ctrl+Z / Ctrl+Y and Ctrl+Backspace work in a <textarea> like in an <input>
 * (Cmd instead of Ctrl on macOS). */
static void test_textarea_undo_redo_and_word_delete(void) {
    KuiDocument* doc = NULL;
    KuiElement*  area = NULL;
    char         value[64];
    size_t       length = 0;
    /* The built-in editing shortcuts (undo / redo, word deletion, clipboard, select all) listen for the platform's
     * primary modifier: Cmd (Meta, bit 4) on macOS, Ctrl (bit 2) on Windows and Linux. The injected keys carry the
     * one this platform uses; Ctrl+Z is not undo on macOS. */
#ifdef __APPLE__
    const int    primary = 4;
#else
    const int    primary = 2;
#endif
    static const char* html =
        "<html><body style='margin:0'>"
        "<textarea id='t' style='display:block;width:200px;height:60px'></textarea>"
        "</body></html>";

    printf("[textarea undo / redo and word deletion]\n");
    kui_document_create(&doc);
    kui_document_load_html(doc, html, 0);
    kui_document_get_element_by_id(doc, "t", 0, &area);
    CHECK(area != NULL, "textarea fixture");
    if (!area) goto done;
    CHECK_STATUS(kui_element_focus(area), KUI_OK, "focus the textarea");

    /* Consecutive typing is one undo step. */
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "a", 0, "KeyA", 0, 0, "a", 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "b", 0, "KeyB", 0, 0, "b", 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_CHAR, "c", 0, "KeyC", 0, 0, "c", 0, 0);
    kui_element_get_value(area, value, sizeof value, &length);
    CHECK(strcmp(value, "abc") == 0, "typed text");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "z", 0, "KeyZ", 0, primary, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "z", 0, "KeyZ", 0, primary, NULL, 0, 0);
    kui_element_get_value(area, value, sizeof value, &length);
    CHECK(value[0] == '\0', "primary+Z (Ctrl / Cmd) undoes the typing in one step");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "y", 0, "KeyY", 0, primary, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "y", 0, "KeyY", 0, primary, NULL, 0, 0);
    kui_element_get_value(area, value, sizeof value, &length);
    CHECK(strcmp(value, "abc") == 0, "primary+Y redoes it");

    /* primary+Backspace deletes back to the start of the word. */
    CHECK_STATUS(kui_element_set_value(area, "foo bar", 7), KUI_OK, "set the value (cursor at the end)");
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_DOWN, "Backspace", 0, "Backspace", 0, primary, NULL, 0, 0);
    kui_devtools_dispatch_key_event(doc, KUI_C_KEY_UP, "Backspace", 0, "Backspace", 0, primary, NULL, 0, 0);
    kui_element_get_value(area, value, sizeof value, &length);
    CHECK(strcmp(value, "foo ") == 0, "primary+Backspace (Ctrl / Cmd) deletes the last word");

done:
    if (area) kui_element_release(area);
    kui_document_release(doc);
}

int main(void) {
    /* Unbuffered: if a test faults, buffered output is lost and the run looks
     * like it produced nothing at all, which misdirects the diagnosis. */
    setvbuf(stdout, NULL, _IONBF, 0);

    printf("KUI C ABI tests\n\n");

    test_version_and_status();
    test_null_arguments();
    test_load_html_file();
    test_load_html_file_non_ascii_path();
    test_lookup_and_not_found();
    test_two_call_string_pattern();
    test_attributes();
    test_handle_outlives_dom_removal();
    test_retain_release_balance();
    test_create_element_and_text();
    test_extended_dom();
    test_events();
    test_inline_style();
    test_geometry();
    test_mouse_coordinates();
    test_event_targets_of_engine_events();
    test_focus_requires_focusable();
    test_injected_click_count();
    test_click_focus_walks_ancestors();
    test_mousedown_prevent_default_skips_press_defaults();
    test_release_outside_window_reaches_the_document_element();
    test_label_forwards_clicks_from_descendants();
    test_keyboard_activates_buttons_checkboxes_and_radios();
    test_focus_visible_follows_input_modality();
    test_form_control_events_bubble();
    test_key_event_numeric_fields();
    test_input_event_accessors();
    test_beforeinput_cancels_edits();
    test_set_value_sanitizes_like_a_browser();
    test_textarea_undo_redo_and_word_delete();
    test_devtools_automation();
    test_platform_and_window();

    printf("\n%d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
