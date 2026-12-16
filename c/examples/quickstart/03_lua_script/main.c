/* Copied by scripts/sync_example_mirrors.py from examples/c/quickstart/03_lua_script/main.c; edit that file, not this copy. */
/* KUI Quick Start - Lua Script (C version of examples/quickstart/03_lua_script/main.cpp).
 *
 * No window: load the page that ships beside the program (assets/quickstart/03_lua_script/page.html) into a
 * document, bind a Lua script engine to it, let the script change #output and read the result back from the host.
 * Exit code 0 on success, 1 on a failed call or a wrong result, 2 when the page is missing.
 * Every printed line is the same in the C++, C, Go and Rust versions (one test case checks all five builds).
 *
 * Plain C11 against <kui_c.h> only. Every call returns a status; strings come back through caller-owned buffers.
 * The source is pure ASCII so it compiles under any code page. */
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

/* The page ships beside the program: <exe dir>/assets/quickstart/03_lua_script/page.html. */
static const char* kPage = "assets/quickstart/03_lua_script/page.html";

/* The script the host runs: change the text of #output, then hand the new text back as the return value. */
static const char* kScript =
    "local output = document:getElementById('output')\n"
    "output.textContent = 'Lua result: ' .. tostring(6 * 7)\n"
    "return output.textContent";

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
    KuiScriptEngine* engine = NULL;
    KuiElement* element = NULL;
    KuiCScriptValue value;
    int success = 0;
    char text[256];
    size_t len = 0;

    CHECK(kui_document_create(&doc));
    if (load_page(doc, dir) == KUI_ERR_IO) {
        fprintf(stderr, "page not found: %s\n", kPage);
        kui_document_release(doc);
        return 2;
    }
    printf("page loaded: %s\n", kPage);

    /* KUI_ERR_NOT_SUPPORTED: this runtime was built without Lua. */
    CHECK(kui_script_engine_create(&engine));
    CHECK(kui_script_engine_bind_document(engine, doc)); /* `document` in the script is this document */
    CHECK(kui_document_get_element_by_id(doc, "script", 0, &element));
    CHECK(kui_element_set_text_content(element, kScript, 0)); /* show the script on the page */
    kui_element_release(element);

    /* eval_value also hands back the chunk's first return value; a Lua error leaves success at 0 and the message
     * in kui_script_engine_get_last_error. The returned string belongs to the engine (valid until its next run). */
    memset(&value, 0, sizeof value);
    CHECK(kui_script_engine_eval_value(engine, kScript, 0, "03_lua_script", 0, &success, &value));
    if (!success) {
        CHECK(kui_script_engine_get_last_error(engine, text, sizeof text, &len));
        fprintf(stderr, "FAILED: Lua error: %s\n", text);
        return 1;
    }
    printf("Lua returned: %.*s\n", (int)value.string_len, value.type == KUI_C_SCRIPT_STRING ? value.string_value : "");

    /* The host reads back what the script wrote into the DOM. */
    CHECK(kui_document_get_element_by_id(doc, "output", 0, &element));
    CHECK(kui_element_get_text_content(element, text, sizeof text, &len));
    kui_element_release(element);
    printf("#output now: %s\n", text);

    kui_script_engine_release(engine);
    kui_document_release(doc);
    if (strcmp(text, "Lua result: 42") != 0) return 1;
    printf("PASS\n");
    return 0;
}

int main(int argc, char** argv) {
    char dir[4096];
    (void)argc;
    program_dir(argv[0], dir, sizeof dir);
    return run(dir);
}
