/* native/component/08_tag_input (C version). Same page (examples/native/component/08_tag_input/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a tag input component. The tags are a
 * list of strings the host owns (HTML / CSS / C++ at the start, at most 6, each at most 20 characters) and every change draws
 * them again into #tagList (each tag with an x button on it); the text box #tagInput sits in the same wrapping box as the tags
 * but is not inside the part that is drawn again, so the focus and the draft survive. There are three ways to add a tag and
 * they share one tryAdd: Enter in the text box, a comma typed in the text box (a run like "Go,Rust": every piece before a
 * comma becomes a tag, the last piece stays in the text box) and a click on a suggestion button; the reason a tag was not added
 * goes to #msg (empty is ignored, more than 20 characters, a duplicate regardless of case, the limit). There are three ways to
 * remove one: a click on the x of a tag (event delegation: one click listener on #tagList, the target's nearest .tag-x is
 * looked up and its data-index is read), Backspace in an empty text box removes the last tag, and Clear all. Esc clears the
 * draft. The State card on the right reads back the count, the tag list and the draft (kept in step by every input event).
 * Tag text is escaped before it goes into the HTML, so typing <b>& is safe.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_MAX_TAGS 6
#define KX_MAX_LENGTH 20 /* in characters (UTF-8 code points) */
#define KX_SUGGESTION_COUNT 6
#define KX_TAG_CAP 81      /* 20 characters of at most 4 bytes each, plus the NUL */
#define KX_ESCAPED_CAP 512 /* a tag with every byte escaped (at most 6 bytes each) plus the NUL */
#define KX_LIST_CAP 12288  /* 6 tags of about 1150 bytes in the worst case */
#define KX_JOINED_CAP 1024 /* 6 tags and 5 separators */
#define KX_MESSAGE_CAP 256
#define KX_TEXT_CAP 64
#define KX_ID_CAP 16
#define KX_KEY_CAP 32
#define KX_ATTR_CAP 64

static char g_tags[KX_MAX_TAGS][KX_TAG_CAP] = {"HTML", "CSS", "C++"};
static int g_count = 3;
static char g_message[KX_MESSAGE_CAP] = "Ready.";
static int k_suggestion_index[KX_SUGGESTION_COUNT] = {0, 1, 2, 3, 4, 5}; /* not const: &k_suggestion_index[i] is user data */

static KuiDocument* g_doc;

/* snprintf at an offset: appends to buf and keeps pos inside the buffer (the text is cut, never overrun). */
static void put(char* buf, size_t capacity, size_t* pos, const char* format, ...) {
    va_list args;
    int written;
    if (*pos >= capacity) return;
    va_start(args, format);
    written = vsnprintf(buf + *pos, capacity - *pos, format, args);
    va_end(args);
    if (written < 0) return;
    *pos += (size_t)written;
    if (*pos >= capacity) *pos = capacity - 1;
}

static void set_message(const char* format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(g_message, sizeof g_message, format, args);
    va_end(args);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static void focus_by_id(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_focus(element);
    kui_element_release(element);
}

static int is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Trims the range [*text, *text + *length) of ' ', '\t', '\r' and '\n' at both ends (the range is narrowed, not copied). */
static void trim_range(const char** text, size_t* length) {
    const char* begin = *text;
    const char* end = begin + *length;
    while (begin < end && is_space(*begin)) ++begin;
    while (end > begin && is_space(end[-1])) --end;
    *text = begin;
    *length = (size_t)(end - begin);
}

/* The number of characters: every byte that is not a UTF-8 continuation byte (10xxxxxx) starts one. */
static int utf8_length(const char* text, size_t length) {
    int count = 0;
    size_t i;
    for (i = 0; i < length; ++i) {
        if (((unsigned char)text[i] & 0xC0) != 0x80) ++count;
    }
    return count;
}

/* Compares without regard to case (only the ASCII letters are folded). */
static int same_tag(const char* a, size_t a_length, const char* b, size_t b_length) {
    size_t i;
    if (a_length != b_length) return 0;
    for (i = 0; i < a_length; ++i) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return 1;
}

static int has_tag(const char* text, size_t length) {
    int i;
    for (i = 0; i < g_count; ++i) {
        if (same_tag(g_tags[i], strlen(g_tags[i]), text, length)) return 1;
    }
    return 0;
}

/* & < > " become &amp; &lt; &gt; &quot; (the text is cut if it does not fit, never overrun). */
static void escape_html(const char* text, char* out, size_t capacity) {
    size_t pos = 0;
    char single[2] = {0, 0};
    if (capacity == 0) return;
    for (; *text; ++text) {
        const char* piece;
        size_t length;
        switch (*text) {
            case '&': piece = "&amp;"; break;
            case '<': piece = "&lt;"; break;
            case '>': piece = "&gt;"; break;
            case '"': piece = "&quot;"; break;
            default:
                single[0] = *text;
                piece = single;
        }
        length = strlen(piece);
        if (pos + length >= capacity) break;
        memcpy(out + pos, piece, length);
        pos += length;
    }
    out[pos] = '\0';
}

/* The text box's value as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* draft_dup(void) {
    KuiElement* input = kuex_by_id(g_doc, "tagInput");
    char* text = kuex_value_dup(input);
    if (input) kui_element_release(input);
    if (text) return text;
    text = (char*)malloc(1);
    if (text) text[0] = '\0';
    return text;
}

static int draft_is_empty(void) {
    char* text = draft_dup();
    const int empty = !text || text[0] == '\0';
    free(text);
    return empty;
}

static void render(void) {
    char html[KX_LIST_CAP];
    char escaped[KX_ESCAPED_CAP];
    char joined[KX_JOINED_CAP];
    char text[KX_TEXT_CAP];
    char id[KX_ID_CAP];
    char tag[KX_ATTR_CAP];
    char* draft;
    size_t pos = 0;
    size_t joined_pos = 0;
    int i;

    html[0] = '\0';
    joined[0] = '\0';
    for (i = 0; i < g_count; ++i) {
        escape_html(g_tags[i], escaped, sizeof escaped);
        put(html, sizeof html, &pos,
            "<span class=\"tag c%d\" role=\"listitem\"><span class=\"tag-text\">%s</span>"
            "<button class=\"tag-x\" type=\"button\" data-index=\"%d\" aria-label=\"Remove %s\">"
            "\xC3\x97"
            "</button></span>",
            i % 3, escaped, i, escaped);
        put(joined, sizeof joined, &joined_pos, "%s%s", i ? ", " : "", g_tags[i]);
    }
    kuex_set_inner_html(g_doc, "tagList", html);
    kuex_set_text(g_doc, "msg", g_message);
    snprintf(text, sizeof text, "%d of %d", g_count, KX_MAX_TAGS);
    kuex_set_text(g_doc, "count", text);
    kuex_set_text(g_doc, "tagsInfo", g_count == 0 ? "none" : joined);
    draft = draft_dup();
    kuex_set_text(g_doc, "draft", draft && draft[0] ? draft : "-");
    free(draft);
    for (i = 0; i < KX_SUGGESTION_COUNT; ++i) {
        snprintf(id, sizeof id, "s%d", i);
        kuex_get_attr(g_doc, id, "data-tag", tag, sizeof tag);
        set_disabled(id, has_tag(tag, strlen(tag)));
    }
    set_disabled("clearBtn", g_count == 0);
}

/* The three ways to add a tag share this: returns whether the tag was added; whether it worked or not, the reason goes to
 * g_message (the caller draws the page again). `raw` is not NUL-terminated, only [raw, raw + raw_length) is the text. */
static int try_add(const char* raw, size_t raw_length) {
    const char* text = raw;
    size_t length = raw_length;
    trim_range(&text, &length);
    if (length == 0) return 0;
    /* A tag of at most 20 characters is at most 80 bytes in valid UTF-8; anything longer cannot be stored and counts as too long. */
    if (utf8_length(text, length) > KX_MAX_LENGTH || length >= KX_TAG_CAP) {
        set_message("Tags can have at most %d characters", KX_MAX_LENGTH);
        return 0;
    }
    if (has_tag(text, length)) {
        set_message("\"%.*s\" is already added", (int)length, text);
        return 0;
    }
    if (g_count >= KX_MAX_TAGS) {
        set_message("Tag limit (%d) reached", KX_MAX_TAGS);
        return 0;
    }
    memcpy(g_tags[g_count], text, length);
    g_tags[g_count][length] = '\0';
    ++g_count;
    set_message("Added \"%.*s\"", (int)length, text);
    return 1;
}

static void remove_at(size_t index) {
    if (index >= (size_t)g_count) return;
    set_message("Removed \"%s\"", g_tags[index]);
    memmove(g_tags[index], g_tags[index + 1], ((size_t)g_count - index - 1) * KX_TAG_CAP);
    --g_count;
}

/* Event delegation: the target's nearest .tag-x carries the tag's index in data-index. Returns 0 when the target has no such
 * ancestor or the button has no usable data-index. */
static int tag_index(KuiEvent* event, size_t* index) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    char value[KX_ID_CAP];
    size_t length = 0;
    int has = 0;
    int found = 0;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return 0;
    if (kui_element_closest(target, ".tag-x", 0, &hit) == KUI_OK && hit) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit, "data-index", 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit, "data-index", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0') {
                *index = (size_t)parsed;
                found = 1;
            }
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return found;
}

/* Enter: the draft becomes a tag, and the text box is emptied when it was added (a duplicate / too long / full leaves the
 * draft to be edited). Backspace in an empty text box removes the last tag. Esc clears the draft. */
static void on_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") == 0) {
        char* draft = draft_dup();
        const int added = try_add(draft ? draft : "", draft ? strlen(draft) : 0);
        free(draft);
        if (added) kuex_set_value(g_doc, "tagInput", "");
        render();
    } else if (strcmp(key, "Backspace") == 0 && draft_is_empty() && g_count > 0) {
        remove_at((size_t)g_count - 1);
        render();
    } else if (strcmp(key, "Escape") == 0) {
        kuex_set_value(g_doc, "tagInput", "");
        render();
    }
}

/* Typing or pasting a comma: every piece before a comma becomes a tag (a failed one does not stop the rest), the last piece
 * stays in the text box (set even when it is empty; setting the value does not fire another input event). */
static void on_input(KuiEvent* event, void* user_data) {
    char* draft = draft_dup();
    const char* text = draft ? draft : "";
    const char* start = text;
    const char* comma;
    (void)event;
    (void)user_data;
    if (!strchr(text, ',')) {
        free(draft);
        render();
        return;
    }
    while ((comma = strchr(start, ',')) != NULL) {
        try_add(start, (size_t)(comma - start));
        start = comma + 1;
    }
    kuex_set_value(g_doc, "tagInput", start);
    free(draft);
    render();
}

/* A click on the x of a tag: the focus goes back to the text box (the button that was clicked has been drawn away). */
static void on_tag_click(KuiEvent* event, void* user_data) {
    size_t index = 0;
    const int found = tag_index(event, &index); /* the handles are released before the page is drawn again */
    (void)user_data;
    if (!found) return;
    remove_at(index);
    render();
    focus_by_id("tagInput");
}

static void on_suggestion(KuiEvent* event, void* user_data) {
    char id[KX_ID_CAP];
    char tag[KX_ATTR_CAP];
    (void)event;
    snprintf(id, sizeof id, "s%d", *(const int*)user_data);
    kuex_get_attr(g_doc, id, "data-tag", tag, sizeof tag);
    try_add(tag, strlen(tag));
    render();
    focus_by_id("tagInput");
}

static void on_clear(KuiEvent* event, void* user_data) {
    const int count = g_count;
    (void)event;
    (void)user_data;
    if (count == 0) return;
    g_count = 0;
    set_message("Cleared %d %s", count, count == 1 ? "tag" : "tags");
    render();
    focus_by_id("tagInput");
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
    char id[KX_ID_CAP];
    int i;
    g_doc = host->document;
    render();
    if (kuex_on(g_doc, "tagInput", "keydown", on_key_down, NULL) || kuex_on(g_doc, "tagInput", "input", on_input, NULL) ||
        kuex_on(g_doc, "tagList", "click", on_tag_click, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_SUGGESTION_COUNT; ++i) {
        snprintf(id, sizeof id, "s%d", i);
        if (kuex_on(g_doc, id, "click", on_suggestion, &k_suggestion_index[i])) return 1;
    }
    return kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_08_tag_input",
    "KUI — Tag Input",
    800, 600,
    0,
    "native/component/08_tag_input/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
