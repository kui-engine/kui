/* native/devtools/06_network_panel (C version). Same page (examples/native/devtools/06_network_panel/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the DevTools command
 * Network.getResources lists what the page holds right now -- inline style elements (with their byte count), script sources
 * and pictures (with a load status loading / loaded / error and the natural size).
 *   - The left side adds things to the page: a picture (an embedded SVG: loads; a file that does not exist: fails; a local
 *     URL nobody listens on: fails) or a style sheet; Remove last / Remove all take them off again;
 *   - Every 300 ms the host reads the list back and draws it as the table on the right (pictures load asynchronously, so a
 *     status goes from loading to loaded / error); a summary line above the table counts resources, loaded and failed;
 *   - The command is a CDP command run in-process (kui_devtools_dispatch_command) -- the same one an external DevTools
 *     front end sends. The DevTools server is started once the window exists (kui_window_start_devtools); the corner of the
 *     page shows its port and how many clients are connected (never the token or the full address). F12
 *     (kui_platform_set_f12_devtools_enabled) opens the full DevTools in the system browser.
 * The engine's list holds only inline <style>, script sources and <img>: the page's own linked style sheet (<link>) and any
 * other request are not in it (the page says so).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_MIDDLE_DOT "\xC2\xB7"   /* U+00B7 */
#define KX_DASH "\xE2\x80\x94"     /* U+2014 */
#define KX_ELLIPSIS "\xE2\x80\xA6" /* U+2026 */
#define KX_TIMES "\xC3\x97"        /* U+00D7 */

#define KX_REFRESH_MS 300
#define KX_DATA_KEEP 28 /* a data: address is shortened to its first 28 bytes (all ASCII) */

static const char k_get_resources[] = "{\"id\":1,\"method\":\"Network.getResources\",\"params\":{}}";
static const char k_local_image[] =
    "data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' width='24' height='16'><rect width='24' height='16' "
    "fill='%2338bdf8'/></svg>";

static KuiWindow* g_window;
static KuiDocument* g_doc;
static int g_added;       /* how many things were added (gives lost files and style sheets names that never repeat) */
static char* g_signature; /* what the table was last drawn from: unchanged content is not redrawn */

/* ---- Small string helpers ----------------------------------------------------------------------------------------- */

/* A malloc'd copy of text (NULL when memory runs out). */
static char* copy_text(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/* text, or an empty string when it is NULL (a malloc that failed). */
static const char* nz(const char* text) {
    return text ? text : "";
}

/* A growable NUL-terminated string; data stays NULL until something is appended (free() it). */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} KxText;

/* Appends length bytes of piece; the piece is dropped when memory runs out. */
static void text_append(KxText* text, const char* piece, size_t length) {
    if (length == 0) return;
    if (text->length + length + 1 > text->capacity) {
        size_t wanted = text->capacity ? text->capacity : 64;
        char* grown;
        while (wanted < text->length + length + 1) wanted *= 2;
        grown = (char*)realloc(text->data, wanted);
        if (!grown) return;
        text->data = grown;
        text->capacity = wanted;
    }
    memcpy(text->data + text->length, piece, length);
    text->length += length;
    text->data[text->length] = '\0';
}

static void text_append_str(KxText* text, const char* piece) {
    if (piece) text_append(text, piece, strlen(piece));
}

static int str_is(const char* value, const char* expected) {
    return value && strcmp(value, expected) == 0;
}

/* Appends text with & < > " replaced by their entities (the only four the page's HTML needs). */
static void append_escaped(KxText* out, const char* text) {
    const char* run = text;
    const char* p;
    if (!text) return;
    for (p = text; *p; ++p) {
        const char* entity = NULL;
        switch (*p) {
            case '&': entity = "&amp;"; break;
            case '<': entity = "&lt;"; break;
            case '>': entity = "&gt;"; break;
            case '"': entity = "&quot;"; break;
            default: break;
        }
        if (entity) {
            text_append(out, run, (size_t)(p - run));
            text_append_str(out, entity);
            run = p + 1;
        }
    }
    text_append(out, run, (size_t)(p - run));
}

/* The name shown in the table, malloc'd: a data: address keeps only its beginning, a path only its last segment, <style> is
 * left as it is. */
static char* short_name(const char* name) {
    const char* slash = NULL;
    const char* p;
    if (strncmp(name, "data:", 5) == 0) {
        KxText out = {NULL, 0, 0};
        size_t keep = strlen(name);
        if (keep > KX_DATA_KEEP) keep = KX_DATA_KEEP;
        text_append(&out, name, keep);
        text_append_str(&out, KX_ELLIPSIS);
        return out.data ? out.data : copy_text("");
    }
    for (p = name; *p; ++p) {
        if (*p == '/' || *p == '\\') slash = p;
    }
    return copy_text(slash ? slash + 1 : name);
}

/* ---- The resource list, read through the DevTools command --------------------------------------------------------- */
/* Network.getResources answers {"id":1,"result":[{"name":...,"type":"stylesheet|script|image","status":"loaded|loading|error",
 * "size":N} or {...,"naturalWidth":W,"naturalHeight":H}, ...]}: every object is flat, so the parsing below only cuts the
 * objects out of the array and reads a key's value. A string value is decoded (\" \\ \n \t \r \b \f and \uXXXX, surrogate
 * pairs included). */

typedef struct {
    char* name;
    char* type;   /* stylesheet / script / image */
    char* status; /* loaded / loading / error */
    char* size;   /* "W x H" for a picture, "N B" when the engine gave a byte count, otherwise a dash */
} KxResource;

/* The response of a CDP command run in-process, malloc'd (NULL on failure; free() it). */
static char* dispatch_command(const char* command) {
    size_t capacity = 64 * 1024;
    for (;;) {
        size_t length = 0;
        char* json = (char*)malloc(capacity);
        KuiStatus status;
        if (!json) return NULL;
        status = kui_devtools_dispatch_command(g_doc, command, json, capacity, &length);
        if (status == KUI_OK) return json;
        free(json);
        if (status != KUI_ERR_BUFFER_TOO_SMALL || length + 1 <= capacity) return NULL;
        capacity = length + 1; /* the response did not fit: length is the full size, ask again with room for it */
    }
}

/* Four hex digits at p (fewer when the text ends first); *used is how many characters were read. */
static unsigned hex4(const char* p, int* used) {
    unsigned value = 0;
    int k;
    for (k = 0; k < 4 && p[k]; ++k) {
        const char c = p[k];
        value = value * 16 + (unsigned)(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
    }
    *used = k;
    return value;
}

static void append_utf8(KxText* out, unsigned code) {
    char bytes[4];
    size_t size;
    if (code < 0x80) {
        bytes[0] = (char)code;
        size = 1;
    } else if (code < 0x800) {
        bytes[0] = (char)(0xC0 | (code >> 6));
        bytes[1] = (char)(0x80 | (code & 0x3F));
        size = 2;
    } else if (code < 0x10000) {
        bytes[0] = (char)(0xE0 | (code >> 12));
        bytes[1] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[2] = (char)(0x80 | (code & 0x3F));
        size = 3;
    } else {
        bytes[0] = (char)(0xF0 | (code >> 18));
        bytes[1] = (char)(0x80 | ((code >> 12) & 0x3F));
        bytes[2] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[3] = (char)(0x80 | (code & 0x3F));
        size = 4;
    }
    text_append(out, bytes, size);
}

/* The JSON string literal starting at p (the opening quote) decoded to plain text; malloc'd. */
static char* decode_json_string(const char* p) {
    KxText out = {NULL, 0, 0};
    ++p;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            const char next = p[1];
            p += 2;
            switch (next) {
                case 'n': text_append(&out, "\n", 1); break;
                case 't': text_append(&out, "\t", 1); break;
                case 'r': text_append(&out, "\r", 1); break;
                case 'b': text_append(&out, "\b", 1); break;
                case 'f': text_append(&out, "\f", 1); break;
                case 'u': {
                    int used = 0;
                    unsigned code = hex4(p, &used);
                    p += used;
                    if (code >= 0xD800 && code < 0xDC00 && p[0] == '\\' && p[1] == 'u') {
                        const unsigned low = hex4(p + 2, &used);
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        p += 2 + used;
                    }
                    append_utf8(&out, code);
                    break;
                }
                default: text_append(&out, &next, 1); break; /* \" \\ \/ */
            }
        } else {
            const char* run = p;
            while (*p && *p != '"' && *p != '\\') ++p;
            if (p == run) ++p; /* a lone trailing backslash */
            text_append(&out, run, (size_t)(p - run));
        }
    }
    return out.data ? out.data : copy_text("");
}

/* Where the value after "key": starts in one flat {...} object (spaces skipped); NULL when the key is missing. Only a key
 * counts, not the same characters inside some other string: what comes before it must be { or , . */
static const char* json_value_start(const char* object, const char* key) {
    char needle[32];
    size_t needle_length;
    const char* at = object;
    snprintf(needle, sizeof needle, "\"%s\":", key);
    needle_length = strlen(needle);
    while ((at = strstr(at, needle)) != NULL) {
        const char* before = at;
        while (before > object && before[-1] == ' ') --before;
        if (before == object || before[-1] == '{' || before[-1] == ',') {
            const char* value = at + needle_length;
            while (*value == ' ') ++value;
            return value;
        }
        at += needle_length;
    }
    return NULL;
}

/* A string value, decoded and malloc'd; empty when the key is missing or its value is not a string. */
static char* json_string(const char* object, const char* key) {
    const char* at = json_value_start(object, key);
    if (!at || *at != '"') return copy_text("");
    return decode_json_string(at);
}

/* A number value; 0 when the key is missing or its value is not a number. */
static double json_number(const char* object, const char* key) {
    const char* at = json_value_start(object, key);
    char* end = NULL;
    double value;
    if (!at) return 0;
    value = strtod(at, &end);
    return end == at ? 0 : value;
}

/* One resource out of one flat object: a picture shows its natural size, anything with a byte count shows that. */
static KxResource make_resource(const char* object) {
    KxResource resource;
    char size[64];
    resource.name = json_string(object, "name");
    resource.type = json_string(object, "type");
    resource.status = json_string(object, "status");
    if (str_is(resource.type, "image")) {
        snprintf(size, sizeof size, "%d " KX_TIMES " %d", (int)json_number(object, "naturalWidth"),
                 (int)json_number(object, "naturalHeight"));
        resource.size = copy_text(size);
    } else if (strstr(object, "\"size\":") != NULL) {
        snprintf(size, sizeof size, "%lld B", (long long)json_number(object, "size"));
        resource.size = copy_text(size);
    } else {
        resource.size = copy_text(KX_DASH);
    }
    return resource;
}

static void free_resource_fields(KxResource* resource) {
    free(resource->name);
    free(resource->type);
    free(resource->status);
    free(resource->size);
}

static void free_resources(KxResource* resources, size_t count) {
    size_t i;
    for (i = 0; i < count; ++i) free_resource_fields(&resources[i]);
    free(resources);
}

/* Every resource the engine lists, in its order; free with free_resources. */
static KxResource* read_resources(size_t* out_count) {
    static const char needle[] = "\"result\":[";
    char* response = dispatch_command(k_get_resources);
    KxResource* resources = NULL;
    size_t count = 0;
    size_t capacity = 0;
    const char* array;
    const char* start = NULL;
    const char* p;
    int depth = 0;
    int in_string = 0;
    *out_count = 0;
    if (!response) return NULL;
    array = strstr(response, needle);
    if (!array) {
        free(response);
        return NULL;
    }
    array += sizeof needle - 2; /* the '[' */
    for (p = array; *p; ++p) {
        const char c = *p;
        if (in_string) {
            if (c == '\\') {
                if (p[1]) ++p;
            } else if (c == '"') {
                in_string = 0;
            }
            continue;
        }
        if (c == '"') {
            in_string = 1;
        } else if (c == '{') {
            if (depth == 0) start = p;
            ++depth;
        } else if (c == '}') {
            --depth;
            if (depth == 0 && start) {
                const size_t size = (size_t)(p - start) + 1;
                char* object = (char*)malloc(size + 1);
                KxResource resource;
                if (!object) break;
                memcpy(object, start, size);
                object[size] = '\0';
                resource = make_resource(object);
                free(object);
                start = NULL;
                if (count == capacity) {
                    const size_t wanted = capacity ? capacity * 2 : 16;
                    KxResource* grown = (KxResource*)realloc(resources, wanted * sizeof *resources);
                    if (!grown) {
                        free_resource_fields(&resource);
                        break;
                    }
                    resources = grown;
                    capacity = wanted;
                }
                resources[count++] = resource;
            }
        } else if (c == ']' && depth == 0 && p > array) {
            break;
        }
    }
    free(response);
    *out_count = count;
    return resources;
}

/* ---- The host ----------------------------------------------------------------------------------------------------- */

/* The DevTools state in the corner: port and client count (the token is never shown). */
static void render_devtools_state(void) {
    int running = 0;
    uint16_t port = 0;
    uint32_t clients = 0;
    char text[64];
    if (kui_window_get_devtools_state(g_window, &running, &port, &clients) != KUI_OK) running = 0;
    if (!running) {
        kuex_set_class(g_doc, "devState", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "devState", "DevTools is not running");
        return;
    }
    kuex_set_class(g_doc, "devState", clients > 0 ? "kx-tag kx-tag-success" : "kx-tag kx-tag-accent");
    snprintf(text, sizeof text, "DevTools :%u " KX_MIDDLE_DOT " %u %s", (unsigned)port, (unsigned)clients,
             clients == 1 ? "client" : "clients");
    kuex_set_text(g_doc, "devState", text);
}

/* Redraws the table and the summary line; when the table would come out the same it does nothing, unless force is set. */
static void render(int force) {
    size_t count = 0;
    KxResource* resources = read_resources(&count);
    KxText html = {NULL, 0, 0};
    const char* body;
    char summary[96];
    int loaded = 0;
    int failed = 0;
    size_t i;
    for (i = 0; i < count; ++i) {
        const KxResource* resource = &resources[i];
        char* name = short_name(nz(resource->name));
        if (str_is(resource->status, "loaded")) ++loaded;
        if (str_is(resource->status, "error")) ++failed;
        text_append_str(&html, "<div class=\"res s-");
        append_escaped(&html, resource->status);
        text_append_str(&html, "\"><span class=\"c-name\">");
        append_escaped(&html, name);
        text_append_str(&html, "</span><span class=\"c-type\">");
        append_escaped(&html, resource->type);
        text_append_str(&html, "</span><span class=\"c-status\">");
        append_escaped(&html, resource->status);
        text_append_str(&html, "</span><span class=\"c-size\">");
        append_escaped(&html, resource->size);
        text_append_str(&html, "</span></div>");
        free(name);
    }
    body = nz(html.data);
    if (!force && g_signature && strcmp(g_signature, body) == 0) goto done;
    free(g_signature);
    g_signature = copy_text(body);
    kuex_set_inner_html(g_doc, "rows", body);
    snprintf(summary, sizeof summary, "%u %s " KX_MIDDLE_DOT " %d loaded " KX_MIDDLE_DOT " %d failed", (unsigned)count,
             count == 1 ? "resource" : "resources", loaded, failed);
    kuex_set_text(g_doc, "summary", summary);
done:
    free(html.data);
    free_resources(resources, count);
}

/* Puts child (a new element) at the end of #sandbox, then drops this file's reference to it. */
static void append_to_sandbox(KuiElement* child) {
    KuiElement* sandbox = kuex_by_id(g_doc, "sandbox");
    kuex_append_release(sandbox, child);
    if (sandbox) kui_element_release(sandbox);
}

static void on_add_image(KuiEvent* event, void* user_data) {
    char kind[32];
    char generated[96];
    const char* src = k_local_image;
    KuiElement* image = NULL;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "srcKind", kind, sizeof kind);
    ++g_added;
    if (str_is(kind, "missing")) {
        snprintf(generated, sizeof generated, "missing-picture-%d.png", g_added);
        src = generated;
    } else if (str_is(kind, "remote")) {
        snprintf(generated, sizeof generated, "http://127.0.0.1:9/unreachable-%d.png", g_added);
        src = generated;
    }
    if (kui_document_create_element(g_doc, "img", 0, &image) == KUI_OK && image) {
        kui_element_set_attribute(image, "src", 0, src, 0);
        append_to_sandbox(image);
    }
    render(0);
}

static void on_add_sheet(KuiEvent* event, void* user_data) {
    char css[64];
    (void)event;
    (void)user_data;
    ++g_added;
    snprintf(css, sizeof css, ".sheet-%d{opacity:1}", g_added);
    append_to_sandbox(kuex_make_element(g_doc, "style", css, NULL));
    render(0);
}

static void on_remove_last(KuiEvent* event, void* user_data) {
    KuiElement* sandbox = kuex_by_id(g_doc, "sandbox");
    (void)event;
    (void)user_data;
    if (sandbox) {
        KuiElement* last = NULL;
        if (kui_element_last_child(sandbox, &last) == KUI_OK && last) {
            kui_element_remove_child(sandbox, last);
            kui_element_release(last);
        }
        kui_element_release(sandbox);
    }
    render(0);
}

static void on_remove_all(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_inner_html(g_doc, "sandbox", "");
    render(0);
}

/* The list changes without the host being involved (pictures load asynchronously, the client count moves), so the table and
 * the corner are refreshed on a timer. */
static void on_tick(void* user_data) {
    (void)user_data;
    render_devtools_state();
    render(0);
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
    int started = 0;
    KuiTimerId timer = 0;
    g_window = host->window;
    g_doc = host->document;

    /* F12 starts the DevTools server and opens it in the system browser. */
    kui_platform_set_f12_devtools_enabled(1);
    /* Port 0 = pick a free one; a server the runner already started (KUI_EXAMPLE_DEVTOOLS_PORT) is simply returned. */
    kui_window_start_devtools(g_window, 0, &started);
    render_devtools_state();
    render(1);
    if (kui_platform_set_interval(on_tick, NULL, KX_REFRESH_MS, &timer) != KUI_OK) return 1;

    return kuex_on(g_doc, "addImage", "click", on_add_image, NULL) ||
           kuex_on(g_doc, "addSheet", "click", on_add_sheet, NULL) ||
           kuex_on(g_doc, "removeLast", "click", on_remove_last, NULL) ||
           kuex_on(g_doc, "removeAll", "click", on_remove_all, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_devtools_06_network_panel",
    "KUI " KX_DASH " Network Panel",
    800, 600,
    0,
    "native/devtools/06_network_panel/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
