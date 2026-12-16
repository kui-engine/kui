/* native/devtools/02_inspector (C version). Same page (examples/native/devtools/02_inspector/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): what the Elements panel of DevTools does,
 * done inside the application.
 *   - On the left is the page that gets inspected (a few nested elements, each with its own margin / border / padding). A
 *     click on any element selects it (data-picked is put on it, which draws a dashed outline).
 *   - On the right the selected element is read back: DOM.getElementById (tag, class, display, position, font size, colours,
 *     number of children, depth, inline style) and DOM.getBoxModel (the four corners of the content / padding / border /
 *     margin layers; the page subtracts them to get the number of every edge). Both are CDP commands run in-process
 *     (kui_devtools_dispatch_command) -- the same commands an external DevTools front end sends.
 *   - Bottom left edits the inline style like the Styles panel does: CSS.setProperty / CSS.removeProperty, then everything is
 *     read again so the box-model numbers change at once; Reset removes the whole style attribute.
 *   - The DevTools server is started once the window exists (kui_window_start_devtools); the corner of the page shows its
 *     port and how many clients are connected (never the token or the full address). F12
 *     (kui_platform_set_f12_devtools_enabled) opens the full DevTools in the system browser.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_MIDDLE_DOT "\xC2\xB7" /* U+00B7 */
#define KX_DASH "\xE2\x80\x94"   /* U+2014 */
#define KX_TIMES "\xC3\x97"      /* U+00D7 */

static KuiWindow* g_window;
static KuiDocument* g_doc;
static char* g_selected; /* the id of the selected element (NULL or empty = nothing selected yet) */

/* The ids of the twelve edge numbers (margin, border, padding; top, right, bottom, left) and of the ten computed values. */
static const char* const k_edge_ids[] = {"mT", "mR", "mB", "mL", "bT", "bR", "bB", "bL", "pT", "pR", "pB", "pL"};
static const char* const k_value_ids[] = {"pTag",      "pClass",    "pDisplay",  "pPosition", "pFont",
                                          "pOpacity",  "pColor",    "pBackground", "pChildren", "pDepth"};
static const char* const k_chip_ids[] = {"chip1", "chip2", "chip3", "chip4"};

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

/* The pieces joined into one malloc'd string; the argument list ends with NULL. */
static char* join(const char* first, ...) {
    KxText out = {NULL, 0, 0};
    va_list args;
    const char* piece;
    va_start(args, first);
    for (piece = first; piece; piece = va_arg(args, const char*)) text_append_str(&out, piece);
    va_end(args);
    return out.data ? out.data : copy_text("");
}

/* Appends text as the inside of a JSON string literal: " \ and the usual control characters escaped. */
static void append_json_escaped(KxText* out, const char* text) {
    const char* run = text;
    const char* p;
    for (p = text; *p; ++p) {
        const char* escape = NULL;
        switch (*p) {
            case '"': escape = "\\\""; break;
            case '\\': escape = "\\\\"; break;
            case '\n': escape = "\\n"; break;
            case '\r': escape = "\\r"; break;
            case '\t': escape = "\\t"; break;
            default: break;
        }
        if (escape) {
            text_append(out, run, (size_t)(p - run));
            text_append_str(out, escape);
            run = p + 1;
        }
    }
    text_append(out, run, (size_t)(p - run));
}

static int is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* The live value of the text box #id with spaces, tabs and line breaks cut off both ends; malloc'd (NULL when memory runs
 * out). */
static char* trimmed_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = element ? kuex_value_dup(element) : NULL;
    char* start;
    size_t length;
    if (element) kui_element_release(element);
    if (!text) return copy_text("");
    start = text;
    while (is_blank(*start)) ++start;
    length = strlen(start);
    while (length > 0 && is_blank(start[length - 1])) --length;
    memmove(text, start, length);
    text[length] = '\0';
    return text;
}

/* The id of an element, malloc'd ("" when it has none). */
static char* element_id_dup(KuiElement* element) {
    size_t length = 0;
    char* text;
    if (kui_element_get_id(element, NULL, 0, &length) != KUI_OK) return copy_text("");
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_element_get_id(element, text, length + 1, NULL) != KUI_OK) text[0] = '\0';
    return text;
}

/* An attribute of an element, malloc'd ("" when it has none). */
static char* element_attr_dup(KuiElement* element, const char* name) {
    size_t length = 0;
    char* text;
    if (kui_element_get_attribute(element, name, 0, NULL, 0, &length) != KUI_OK) return copy_text("");
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_element_get_attribute(element, name, 0, text, length + 1, NULL) != KUI_OK) text[0] = '\0';
    return text;
}

/* ---- DevTools commands, run in-process ----------------------------------------------------------------------------- */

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

/* Runs {"id":1,"method":<method>,"params":<params>}; malloc'd response ("" when the command could not run). */
static char* devtools_command(const char* method, const char* params) {
    char* command = join("{\"id\":1,\"method\":\"", method, "\",\"params\":", params ? params : "{}", "}", NULL);
    char* response = dispatch_command(nz(command));
    free(command);
    return response ? response : copy_text("");
}

/* {"<key>":"<prefix><value>"} with the value escaped; malloc'd. */
static char* one_string_param(const char* key, const char* prefix, const char* value) {
    KxText params = {NULL, 0, 0};
    text_append_str(&params, "{\"");
    text_append_str(&params, key);
    text_append_str(&params, "\":\"");
    text_append_str(&params, prefix);
    append_json_escaped(&params, value);
    text_append_str(&params, "\"}");
    return params.data ? params.data : copy_text("{}");
}

/* The part of a response {"id":1,"result":...} after "result": (so a key search cannot hit the outer "id"); the whole
 * response when there is no result. Points into response. */
static const char* result_of(const char* response) {
    const char* at = strstr(response, "\"result\":");
    return at ? at + 9 : response;
}

/* ---- Reading flat JSON --------------------------------------------------------------------------------------------- */
/* DevTools answers with objects whose values are strings, numbers and booleans, so a key is simply looked up by name: the
 * first "key": whose previous non-blank character is { or , (a key, not text inside a string). A string value is decoded
 * (\" \\ \n \t \r \b \f and \uXXXX, surrogate pairs included). */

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

/* Where the value after "key": starts (blanks skipped); NULL when the key is missing. */
static const char* json_value_start(const char* object, const char* key) {
    char needle[48];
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

static double json_number(const char* object, const char* key, double fallback) {
    const char* at = json_value_start(object, key);
    char* end = NULL;
    double value;
    if (!at) return fallback;
    value = strtod(at, &end);
    return end == at ? fallback : value;
}

/* "key":[1.5,2,3] -- up to max numbers of that array into out; returns how many were read (0 when the key is missing or is
 * not an array). */
static int json_numbers(const char* object, const char* key, double* out, int max) {
    const char* at = json_value_start(object, key);
    const char* cursor;
    int count = 0;
    if (!at || *at != '[') return 0;
    cursor = at + 1;
    while (*cursor && *cursor != ']' && count < max) {
        char* end = NULL;
        const double value = strtod(cursor, &end);
        if (end == cursor) break;
        out[count++] = value;
        cursor = end;
        while (*cursor == ',' || *cursor == ' ') ++cursor;
    }
    return count;
}

/* ---- Showing numbers and colours ----------------------------------------------------------------------------------- */

/* Whole numbers without a decimal point, everything else with one decimal. */
static void number_text(double value, char* out, size_t capacity) {
    if (value > -1e15 && value < 1e15) {
        /* round half away from zero */
        const long long whole = (long long)(value < 0 ? value - 0.5 : value + 0.5);
        const double distance = value - (double)whole;
        if ((distance < 0 ? -distance : distance) < 0.05) {
            snprintf(out, capacity, "%lld", whole);
            return;
        }
    }
    snprintf(out, capacity, "%.1f", value);
}

/* The engine gives colours as rgba(r,g,b,a) (a with two decimals): shown as #rrggbb; a half-transparent colour gets its
 * percentage after a dot, a fully transparent one is "transparent". */
static void color_text(const char* css, char* out, size_t capacity) {
    const char* open = strchr(css, '(');
    double parts[4] = {0, 0, 0, 1};
    const char* cursor;
    size_t used;
    int i;
    if (!open) {
        snprintf(out, capacity, "%s", css);
        return;
    }
    cursor = open + 1;
    for (i = 0; i < 4 && *cursor; ++i) {
        char* end = NULL;
        parts[i] = strtod(cursor, &end);
        if (end == cursor) break;
        cursor = end;
        while (*cursor == ',' || *cursor == ' ') ++cursor;
    }
    if (parts[3] < 0.005) {
        snprintf(out, capacity, "transparent");
        return;
    }
    snprintf(out, capacity, "#%02x%02x%02x", (unsigned)(int)parts[0], (unsigned)(int)parts[1], (unsigned)(int)parts[2]);
    if (parts[3] < 0.995) {
        used = strlen(out);
        snprintf(out + used, capacity - used, " " KX_MIDDLE_DOT " %d%%", (int)(parts[3] * 100 + 0.5));
    }
}

static void set_number(const char* id, double value) {
    char text[48];
    number_text(value, text, sizeof text);
    kuex_set_text(g_doc, id, text);
}

/* ---- The box model ------------------------------------------------------------------------------------------------- */

/* The first three corners (x1 y1 x2 y2 x3 y3) of one box-model layer are enough: top-left, top-right, bottom-right. */
typedef struct {
    double x1, y1, x2, y2, x3, y3;
} KxQuad;

/* One layer of DOM.getBoxModel's answer ("margin":[x1,y1,x2,y2,x3,y3,x4,y4]); 0 when it is not there. */
static int quad_of(const char* model, const char* key, KxQuad* quad) {
    double values[8];
    if (json_numbers(model, key, values, 8) < 8) return 0;
    quad->x1 = values[0];
    quad->y1 = values[1];
    quad->x2 = values[2];
    quad->y2 = values[3];
    quad->x3 = values[4];
    quad->y3 = values[5];
    return 1;
}

/* The four edges one layer has beyond the layer inside it (top, right, bottom, left). */
static void set_edges(const char* top, const char* right, const char* bottom, const char* left, const KxQuad* outer,
                      const KxQuad* inner) {
    set_number(top, inner->y1 - outer->y1);
    set_number(right, outer->x2 - inner->x2);
    set_number(bottom, outer->y3 - inner->y3);
    set_number(left, inner->x1 - outer->x1);
}

static int selected_empty(void) {
    return !g_selected || !g_selected[0];
}

static void clear_display(void) {
    size_t i;
    for (i = 0; i < sizeof k_edge_ids / sizeof k_edge_ids[0]; ++i) kuex_set_text(g_doc, k_edge_ids[i], "0");
    kuex_set_text(g_doc, "content", "0 " KX_TIMES " 0");
    kuex_set_text(g_doc, "selDesc", KX_DASH);
    for (i = 0; i < sizeof k_value_ids / sizeof k_value_ids[0]; ++i) kuex_set_text(g_doc, k_value_ids[i], KX_DASH);
    kuex_set_text(g_doc, "inlineStyle", "style: (none)");
}

/* DOM.getElementById for the selected element: the description, the computed values and the inline style. 0 when the
 * element is gone. */
static int refresh_info(void) {
    char* params = one_string_param("id", "", g_selected);
    char* response = devtools_command("DOM.getElementById", params);
    const char* info = result_of(response);
    char* tag = json_string(info, "tagName");
    char* class_name;
    char* classes;
    char* description;
    char* value;
    char* style;
    char* line;
    char number[48];
    char color[64];
    char* p;
    int found = nz(tag)[0] != '\0';
    free(params);
    if (!found) {
        free(tag);
        free(response);
        return 0;
    }
    class_name = json_string(info, "className");
    classes = copy_text(nz(class_name));
    for (p = classes; p && *p; ++p) {
        if (*p == ' ') *p = '.';
    }
    description = join(tag, "#", g_selected, nz(classes)[0] ? "." : "", nz(classes), NULL);
    kuex_set_text(g_doc, "selDesc", nz(description));
    kuex_set_text(g_doc, "pTag", tag);
    kuex_set_text(g_doc, "pClass", nz(class_name)[0] ? class_name : KX_DASH);

    value = json_string(info, "display");
    kuex_set_text(g_doc, "pDisplay", nz(value));
    free(value);
    value = json_string(info, "position");
    kuex_set_text(g_doc, "pPosition", nz(value));
    free(value);

    number_text(json_number(info, "fontSize", 0), number, sizeof number);
    line = join(number, "px", NULL);
    kuex_set_text(g_doc, "pFont", nz(line));
    free(line);
    number_text(json_number(info, "opacity", 1), number, sizeof number);
    kuex_set_text(g_doc, "pOpacity", number);

    value = json_string(info, "textColor");
    color_text(nz(value), color, sizeof color);
    kuex_set_text(g_doc, "pColor", color);
    free(value);
    value = json_string(info, "backgroundColor");
    color_text(nz(value), color, sizeof color);
    kuex_set_text(g_doc, "pBackground", color);
    free(value);

    set_number("pChildren", json_number(info, "childCount", 0));
    set_number("pDepth", json_number(info, "depth", 0));

    style = json_string(info, "style");
    line = join("style: ", nz(style)[0] ? style : "(none)", NULL);
    kuex_set_text(g_doc, "inlineStyle", nz(line));
    free(line);

    free(style);
    free(description);
    free(classes);
    free(class_name);
    free(tag);
    free(response);
    return 1;
}

/* DOM.getBoxModel for the selected element: the edge numbers of margin, border and padding and the content size. */
static void refresh_box_model(void) {
    char* params = one_string_param("selector", "#", g_selected);
    char* response = devtools_command("DOM.getBoxModel", params);
    const char* model = result_of(response);
    KxQuad margin;
    KxQuad border;
    KxQuad padding;
    KxQuad content;
    free(params);
    if (quad_of(model, "margin", &margin) && quad_of(model, "border", &border) && quad_of(model, "padding", &padding) &&
        quad_of(model, "content", &content)) {
        char width[48];
        char height[48];
        char* size;
        set_edges("mT", "mR", "mB", "mL", &margin, &border);
        set_edges("bT", "bR", "bB", "bL", &border, &padding);
        set_edges("pT", "pR", "pB", "pL", &padding, &content);
        number_text(content.x2 - content.x1, width, sizeof width);
        number_text(content.y3 - content.y1, height, sizeof height);
        size = join(width, " " KX_TIMES " ", height, NULL);
        kuex_set_text(g_doc, "content", nz(size));
        free(size);
    }
    free(response);
}

/* Reads the selected element again: description, box model, computed values and inline style. */
static void refresh(void) {
    if (selected_empty()) {
        clear_display();
        return;
    }
    if (!refresh_info()) {
        clear_display();
        return;
    }
    refresh_box_model();
}

/* Makes #id the selected element: data-picked moves from the previous one to it, then everything is read again. */
static void select_element(const char* id) {
    char* wanted = copy_text(id);
    KuiElement* element;
    if (!selected_empty()) {
        element = kuex_by_id(g_doc, g_selected);
        if (element) {
            kui_element_remove_attribute(element, "data-picked", 0);
            kui_element_release(element);
        }
    }
    free(g_selected);
    g_selected = wanted;
    element = kuex_by_id(g_doc, nz(g_selected));
    if (element) {
        kui_element_set_attribute(element, "data-picked", 0, "", 0);
        kui_element_release(element);
    }
    refresh();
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

/* The client count changes without the host being involved, so the corner is refreshed on a timer. */
static void on_tick(void* user_data) {
    (void)user_data;
    render_devtools_state();
}

static void set_message(const char* text) {
    kuex_set_text(g_doc, "editMsg", text);
}

/* A click anywhere in the sample page selects the nearest element (the target or an ancestor) that has an id; #sample has
 * one itself, so the walk never goes above it. */
static void on_sample_click(KuiEvent* event, void* user_data) {
    KuiElement* current = NULL;
    (void)user_data;
    if (kui_event_get_target(event, &current) != KUI_OK) return;
    while (current) {
        char* id = element_id_dup(current);
        KuiElement* parent = NULL;
        if (id && id[0]) {
            kui_element_release(current);
            select_element(id);
            free(id);
            return;
        }
        free(id);
        if (kui_element_parent(current, &parent) != KUI_OK) parent = NULL;
        kui_element_release(current);
        current = parent;
    }
}

/* A preset button: puts its property and value into the two text boxes (no input event is sent). */
static void on_chip(KuiEvent* event, void* user_data) {
    KuiElement* chip = NULL;
    char* property;
    char* value;
    (void)user_data;
    if (kui_event_get_target(event, &chip) != KUI_OK || !chip) return;
    property = element_attr_dup(chip, "data-prop");
    value = element_attr_dup(chip, "data-val");
    kui_element_release(chip);
    kuex_set_value(g_doc, "prop", nz(property));
    kuex_set_value(g_doc, "val", nz(value));
    free(property);
    free(value);
}

static void on_apply(KuiEvent* event, void* user_data) {
    char* property = trimmed_value("prop");
    char* value = trimmed_value("val");
    (void)event;
    (void)user_data;
    if (selected_empty()) {
        set_message("Select an element first.");
    } else if (!nz(property)[0]) {
        set_message("Type a property name first.");
    } else if (!nz(value)[0]) {
        set_message("Type a value, or use Remove property.");
    } else {
        KxText params = {NULL, 0, 0};
        char* response;
        char* message;
        text_append_str(&params, "{\"id\":\"");
        append_json_escaped(&params, g_selected);
        text_append_str(&params, "\",\"property\":\"");
        append_json_escaped(&params, property);
        text_append_str(&params, "\",\"value\":\"");
        append_json_escaped(&params, value);
        text_append_str(&params, "\"}");
        response = devtools_command("CSS.setProperty", params.data);
        free(params.data);
        if (strstr(response, "\"ok\":true")) {
            message = join("Applied ", property, ": ", value, " to #", g_selected, ".", NULL);
        } else {
            message = join("Could not apply: #", g_selected, " was not found.", NULL);
        }
        set_message(nz(message));
        free(message);
        free(response);
        refresh();
    }
    free(property);
    free(value);
}

static void on_remove(KuiEvent* event, void* user_data) {
    char* property = trimmed_value("prop");
    (void)event;
    (void)user_data;
    if (selected_empty()) {
        set_message("Select an element first.");
    } else if (!nz(property)[0]) {
        set_message("Type a property name first.");
    } else {
        KxText params = {NULL, 0, 0};
        char* response;
        char* message;
        text_append_str(&params, "{\"id\":\"");
        append_json_escaped(&params, g_selected);
        text_append_str(&params, "\",\"property\":\"");
        append_json_escaped(&params, property);
        text_append_str(&params, "\"}");
        response = devtools_command("CSS.removeProperty", params.data);
        free(params.data);
        if (strstr(response, "\"ok\":true")) {
            message = join("Removed ", property, " from #", g_selected, ".", NULL);
        } else {
            message = join("Could not remove: #", g_selected, " was not found.", NULL);
        }
        set_message(nz(message));
        free(message);
        free(response);
        refresh();
    }
    free(property);
}

/* Reset: the whole style attribute of the selected element goes. */
static void on_reset(KuiEvent* event, void* user_data) {
    KuiElement* element;
    char* message;
    (void)event;
    (void)user_data;
    if (selected_empty()) {
        set_message("Select an element first.");
        return;
    }
    element = kuex_by_id(g_doc, g_selected);
    if (element) {
        kui_element_remove_attribute(element, "style", 0);
        kui_element_release(element);
    }
    message = join("Cleared the inline style of #", g_selected, ".", NULL);
    set_message(nz(message));
    free(message);
    refresh();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. The
 * colours the inspector shows change with the theme, so the selected element is read again. */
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
    refresh();
}

static int ready(const KuiCExampleHost* host) {
    int started = 0;
    KuiTimerId timer = 0;
    size_t i;
    g_window = host->window;
    g_doc = host->document;

    /* F12 starts the DevTools server and opens it in the system browser. */
    kui_platform_set_f12_devtools_enabled(1);
    /* Port 0 = pick a free one; a server the runner already started (KUI_EXAMPLE_DEVTOOLS_PORT) is simply returned. */
    kui_window_start_devtools(g_window, 0, &started);
    render_devtools_state();
    if (kui_platform_set_interval(on_tick, NULL, 500, &timer) != KUI_OK) return 1;

    /* A click on any element of the sample page selects it (the listener sits on #sample and sees the bubbling click). */
    if (kuex_on(g_doc, "sample", "click", on_sample_click, NULL)) return 1;
    select_element("profile");

    for (i = 0; i < sizeof k_chip_ids / sizeof k_chip_ids[0]; ++i) {
        if (kuex_on(g_doc, k_chip_ids[i], "click", on_chip, NULL)) return 1;
    }
    return kuex_on(g_doc, "applyBtn", "click", on_apply, NULL) ||
           kuex_on(g_doc, "removeBtn", "click", on_remove, NULL) ||
           kuex_on(g_doc, "resetBtn", "click", on_reset, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_devtools_02_inspector",
    "KUI " KX_DASH " DOM Inspector",
    800, 600,
    0,
    "native/devtools/02_inspector/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
