/* native/styling/02_font_stacks (C version). Same page (examples/native/styling/02_font_stacks/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #fs is the sample text, the drop-down
 * writes its font-family as an inline style (a missing font that falls back, a generic family as the last resort each have
 * an entry), the slider changes the size and the check box switches bold; #ref1 .. #ref6 are the same sentence at the same
 * size and weight, each naming one fixed font (invisible, they only exist to be measured). The host reads the widths the
 * engine laid out: the sample's, and the six references' - a reference with the same width is the font the sample really
 * uses (when the fonts earlier in the stack are not installed, it falls to a later one).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 128
#define KX_TEXT_CAP 192

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_stack[KX_VALUE_CAP] = "'Segoe UI', sans-serif";
static int g_size = 20;
static int g_bold = 0;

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

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* "<width rounded to a whole number> px". */
static void px(double width, char* out, size_t capacity) {
    snprintf(out, capacity, "%ld px", lround(width));
}

/* Reads the real widths the engine laid out: the sample's, and each of the six references'; a reference with the same
 * width is the font the sample uses. */
static void refresh(void) {
    static const char* const k_names[6] = {"Segoe UI", "Times New Roman", "Consolas", "serif", "sans-serif", "monospace"};
    char like[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    char id[16];
    const double sample = (double)bounds_of("fs").width;
    int i;

    like[0] = '\0';
    px(sample, text, sizeof text);
    kuex_set_text(g_doc, "rWidth", text);
    for (i = 0; i < 6; ++i) {
        double width;
        snprintf(id, sizeof id, "ref%d", i + 1);
        width = (double)bounds_of(id).width;
        snprintf(id, sizeof id, "w%d", i + 1);
        px(width, text, sizeof text);
        kuex_set_text(g_doc, id, text);
        if (fabs(width - sample) < 0.05) {
            if (like[0] != '\0') strncat(like, ", ", sizeof like - strlen(like) - 1);
            strncat(like, k_names[i], sizeof like - strlen(like) - 1);
        }
    }
    kuex_set_text(g_doc, "rLike", like[0] != '\0' ? like : "none of the six");
}

/* Writes the state as the sample's and the references' inline styles, then reads the widths back. */
static void update(void) {
    char size[KX_VALUE_CAP];
    char text[KX_TEXT_CAP];
    char id[16];
    const char* weight = g_bold ? "700" : "400";
    int i;

    snprintf(size, sizeof size, "%dpx", g_size);
    kuex_set_style(g_doc, "fs", "font-family", g_stack);
    kuex_set_style(g_doc, "fs", "font-size", size);
    kuex_set_style(g_doc, "fs", "font-weight", weight);
    for (i = 1; i <= 6; ++i) {
        snprintf(id, sizeof id, "ref%d", i);
        kuex_set_style(g_doc, id, "font-size", size);
        kuex_set_style(g_doc, id, "font-weight", weight);
    }
    snprintf(text, sizeof text, "font-family: %s", g_stack);
    kuex_set_text(g_doc, "stackText", text);
    refresh();
}

static void on_stack(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "stack", g_stack, sizeof g_stack);
    update();
}

static void on_size(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_size = control_int("size");
    snprintf(text, sizeof text, "%dpx", g_size);
    kuex_set_text(g_doc, "sizeValue", text);
    update();
}

static void on_bold(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_bold = is_checked("bold");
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
    return kuex_on(g_doc, "stack", "change", on_stack, NULL) || kuex_on(g_doc, "size", "input", on_size, NULL) ||
           kuex_on(g_doc, "bold", "change", on_bold, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_02_font_stacks",
    "KUI — Font Stacks",
    800, 600,
    0,
    "native/styling/02_font_stacks/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
