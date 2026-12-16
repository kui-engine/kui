/* native/styling/08_counter_css (C version). Same page (examples/native/styling/08_counter_css/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): CSS counters. The left list is
 * numbered steps (counter-reset start value, counter-increment step, counter(name, style) drawn as decimal / zero-padded /
 * roman / alpha), the right list is a document outline (nested lists, counters() draws 1, 1.1, 2). The generated numbers
 * are not in the DOM, so the host cannot read the text; it measures how wide each label is instead: every label is a
 * monospace inline-block (8px padding on both sides, 8px right margin), so the x of the item text (span.t) minus the x of
 * the item minus those 24px is the width of the label, and dividing that by the width of one character in the same font
 * (ten zeros in #ruler, divided by ten) gives "how many characters the label has". The host redraws both lists with
 * innerHTML from its state and reads them again after every redraw.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stdarg.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 64
#define KX_ID_CAP 32
#define KX_STEPS_HTML_CAP 4096
#define KX_OUTLINE_HTML_CAP 16384

#define KX_MAX_STEPS 10
#define KX_MAX_CHAPTERS 12
#define KX_MAX_SECTIONS 6

static const char* const k_step_names[KX_MAX_STEPS] = {
    "Initialize the platform", "Create a window", "Load the HTML", "Parse the CSS", "Compute the layout",
    "Paint the frame", "Present it", "Handle input", "Run animations", "Shut down"};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_fmt[KX_VALUE_CAP] = "decimal";
static int g_start = 1;
static int g_by = 1;
static int g_steps = 5;
static int g_chapters[KX_MAX_CHAPTERS] = {2, 0}; /* sections in each chapter */
static int g_chapter_count = 2;

/* Rounds to the nearest whole number, halves away from zero (C++ std::lround). */
static int rounded(float value) {
    return (int)lround((double)value);
}

static int max_int(int a, int b) {
    return a > b ? a : b;
}

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    if (kui_element_get_bounding_rect(element, &rect) != KUI_OK) {
        rect.x = rect.y = rect.width = rect.height = 0.0f;
    }
    kui_element_release(element);
    return rect;
}

/* Sets one attribute of the element with that id. */
static void set_attribute(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Appends printf-style text to buf (used bytes in *used), never past its capacity. */
static void append(char* buf, size_t capacity, size_t* used, const char* format, ...) {
    va_list args;
    int written;
    if (*used >= capacity) return;
    va_start(args, format);
    written = vsnprintf(buf + *used, capacity - *used, format, args);
    va_end(args);
    if (written < 0) return;
    *used += (size_t)written;
    if (*used >= capacity) *used = capacity - 1;
}

/* How many characters the label of one item has: the x of span.t minus the x of the item, minus the label's 8px right
 * margin and the 8px padding on both sides, divided by the width of one character. */
static int label_chars(const char* item_id, float char_width) {
    char text_id[KX_ID_CAP];
    KuiRect item;
    KuiRect text;
    snprintf(text_id, sizeof text_id, "%st", item_id);
    item = bounds_of(item_id);
    text = bounds_of(text_id);
    return rounded((text.x - item.x - 24.0f) / char_width);
}

/* Reads the real result the engine produced: how many characters each label has, the longest one. */
static void refresh(void) {
    const float char_width = bounds_of("ruler").width / 10.0f;
    int steps_longest = 0;
    int sections = 0;
    int outline_longest = 0;
    char text[KX_TEXT_CAP];
    char chapter[KX_ID_CAP];
    char section[KX_ID_CAP];
    int c;
    int s;
    int i;

    for (i = 0; i < g_steps; ++i) {
        snprintf(chapter, sizeof chapter, "st%d", i);
        steps_longest = max_int(steps_longest, label_chars(chapter, char_width));
    }
    snprintf(text, sizeof text, "%d", g_steps);
    kuex_set_text(g_doc, "rSteps", text);
    snprintf(text, sizeof text, "%d characters", steps_longest);
    kuex_set_text(g_doc, "rLabel", text);

    for (c = 0; c < g_chapter_count; ++c) {
        snprintf(chapter, sizeof chapter, "ch%d", c);
        outline_longest = max_int(outline_longest, label_chars(chapter, char_width));
        for (s = 0; s < g_chapters[c]; ++s) {
            snprintf(section, sizeof section, "ch%ds%d", c, s);
            outline_longest = max_int(outline_longest, label_chars(section, char_width));
            ++sections;
        }
    }
    snprintf(text, sizeof text, "%d", g_chapter_count);
    kuex_set_text(g_doc, "rChapters", text);
    snprintf(text, sizeof text, "%d", sections);
    kuex_set_text(g_doc, "rSections", text);
    snprintf(text, sizeof text, "%d characters", outline_longest);
    kuex_set_text(g_doc, "rOutLabel", text);
}

/* Redraws the two lists from the state. The start value goes on the container as an inline counter-reset (for the first
 * label to be exactly `start` it is start - by), the step goes on every item as an inline counter-increment. */
static void update(void) {
    static char steps_html[KX_STEPS_HTML_CAP];
    static char outline_html[KX_OUTLINE_HTML_CAP];
    size_t used = 0;
    char value[KX_TEXT_CAP];
    int c;
    int s;
    int i;

    snprintf(value, sizeof value, "list steps fmt-%s", g_fmt);
    set_attribute("steps", "class", value);
    snprintf(value, sizeof value, "step %d", g_start - g_by);
    kuex_set_style(g_doc, "steps", "counter-reset", value);
    steps_html[0] = '\0';
    for (i = 0; i < g_steps; ++i) {
        append(steps_html, sizeof steps_html, &used, "<li id=\"st%d\" style=\"counter-increment: step %d\">", i, g_by);
        append(steps_html, sizeof steps_html, &used, "<span id=\"st%dt\" class=\"t\">%s</span></li>", i,
               k_step_names[i]);
    }
    kuex_set_inner_html(g_doc, "steps", steps_html);

    used = 0;
    outline_html[0] = '\0';
    for (c = 0; c < g_chapter_count; ++c) {
        append(outline_html, sizeof outline_html, &used, "<li id=\"ch%d\"><span id=\"ch%dt\" class=\"t\">Chapter</span>",
               c, c);
        if (g_chapters[c] > 0) {
            append(outline_html, sizeof outline_html, &used, "<ul>");
            for (s = 0; s < g_chapters[c]; ++s) {
                append(outline_html, sizeof outline_html, &used,
                       "<li id=\"ch%ds%d\"><span id=\"ch%ds%dt\" class=\"t\">Section</span></li>", c, s, c, s);
            }
            append(outline_html, sizeof outline_html, &used, "</ul>");
        }
        append(outline_html, sizeof outline_html, &used, "</li>");
    }
    kuex_set_inner_html(g_doc, "outline", outline_html);
    refresh();
}

static void on_fmt(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "fmt", g_fmt, sizeof g_fmt);
    update();
}

static void on_start(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "start", value, sizeof value);
    g_start = atoi(value);
    update();
}

static void on_by(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "by", value, sizeof value);
    g_by = atoi(value);
    update();
}

static void on_add_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_steps < KX_MAX_STEPS) ++g_steps;
    update();
}

static void on_del_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_steps > 1) --g_steps;
    update();
}

static void on_add_chapter(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_chapter_count < KX_MAX_CHAPTERS) g_chapters[g_chapter_count++] = 0;
    update();
}

static void on_add_section(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_chapters[g_chapter_count - 1] < KX_MAX_SECTIONS) ++g_chapters[g_chapter_count - 1];
    update();
}

static void on_del_outline(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_chapters[g_chapter_count - 1] > 0) {
        --g_chapters[g_chapter_count - 1];
    } else if (g_chapter_count > 1) {
        --g_chapter_count;
    }
    update();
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
    g_doc = host->document;
    update();
    return kuex_on(g_doc, "fmt", "change", on_fmt, NULL) || kuex_on(g_doc, "start", "change", on_start, NULL) ||
           kuex_on(g_doc, "by", "change", on_by, NULL) || kuex_on(g_doc, "addStep", "click", on_add_step, NULL) ||
           kuex_on(g_doc, "delStep", "click", on_del_step, NULL) ||
           kuex_on(g_doc, "addChapter", "click", on_add_chapter, NULL) ||
           kuex_on(g_doc, "addSection", "click", on_add_section, NULL) ||
           kuex_on(g_doc, "delOutline", "click", on_del_outline, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_08_counter_css",
    "KUI — CSS Counters",
    800, 600,
    0,
    "native/styling/08_counter_css/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
