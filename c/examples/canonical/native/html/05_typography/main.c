/* native/html/05_typography (C version). Same page (examples/native/html/05_typography/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the page's #sample is a paragraph
 * whose style the controls on the right change as inline styles: font-size (12..32), line-height (1..2.5 times),
 * letter-spacing (0..6px), font-weight, text-align, text-decoration and text-transform. The stage has a fixed height and
 * overflow: hidden, so lines that no longer fit are clipped; that is why the readout does not look at the picture but at
 * what the engine laid out: the paragraph's bounding box (width x height), the computed font-size, how high one line is
 * (the height of #probe, an invisible one-letter paragraph that gets the same font settings) and the number of lines
 * counted from that (box height / one line, rounded).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

typedef struct {
    const char* id;        /* the range input */
    const char* value_id;  /* the label that shows its value */
    const char* property;  /* the inline style property it writes on #sample */
    const char* unit;      /* appended to the control's value ("" for the unitless line-height) */
} KxSlider;

typedef struct {
    const char* id;        /* the <select> */
    const char* property;  /* the inline style property it writes on #sample */
} KxSelect;

static const KxSlider k_sliders[] = {
    {"size", "sizeValue", "font-size", "px"},
    {"lh", "lhValue", "line-height", ""},
    {"ls", "lsValue", "letter-spacing", "px"},
};

static const KxSelect k_selects[] = {
    {"weight", "font-weight"},
    {"align", "text-align"},
    {"deco", "text-decoration"},
    {"transform", "text-transform"},
};

static KuiDocument* g_doc;

/* Written to #sample; the four properties that change how high a line is or how wide a letter is also go to the
 * invisible #probe (one-letter paragraph), which the readout measures to learn how high one line is. */
static void set_sample(const char* property, const char* value) {
    kuex_set_style(g_doc, "sample", property, value);
    if (strcmp(property, "font-size") == 0 || strcmp(property, "line-height") == 0 ||
        strcmp(property, "letter-spacing") == 0 || strcmp(property, "font-weight") == 0) {
        kuex_set_style(g_doc, "probe", property, value);
    }
}

static int rounded(float value) { return (int)lround((double)value); }

/* An element's bounding rect (all zero when it cannot be read). */
static KuiRect bounds_of(KuiElement* element) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    (void)kui_element_get_bounding_rect(element, &rect);
    return rect;
}

/* An element's computed pixel value ("16px" -> 16; 0 when the value is empty). */
static int computed_pixels(KuiElement* element, const char* property) {
    char value[64];
    size_t length = 0;
    value[0] = '\0';
    if (kui_element_get_computed_style_value(element, property, 0, value, sizeof value, &length) != KUI_OK) {
        value[0] = '\0';
    }
    value[sizeof value - 1] = '\0';
    return atoi(value);
}

/* What the engine laid out: the paragraph's bounding box, the computed font-size / line-height, and the line count. */
static void measure(void) {
    KuiElement* sample = kuex_by_id(g_doc, "sample");
    KuiElement* probe = kuex_by_id(g_doc, "probe");
    KuiRect box;
    float line_height;
    float ratio;
    int font_size, lines;
    char text[64];
    if (!sample || !probe) {
        if (sample) kui_element_release(sample);
        if (probe) kui_element_release(probe);
        return;
    }
    box = bounds_of(sample);
    line_height = bounds_of(probe).height; /* how high one line is: the height of the invisible one-letter paragraph */
    font_size = computed_pixels(sample, "font-size");
    kui_element_release(sample);
    kui_element_release(probe);
    ratio = line_height > 0 ? box.height / line_height : 0.0f;
    lines = line_height > 0 ? rounded(ratio) : 0;
    snprintf(text, sizeof text, "%d \xC3\x97 %d", rounded(box.width), rounded(box.height));
    kuex_set_text(g_doc, "boxSize", text);
    snprintf(text, sizeof text, "%d px", font_size);
    kuex_set_text(g_doc, "fontSize", text);
    snprintf(text, sizeof text, "%d px", rounded(line_height));
    kuex_set_text(g_doc, "lineHeight", text);
    snprintf(text, sizeof text, "%d", lines);
    kuex_set_text(g_doc, "lineCount", text);
    snprintf(text, sizeof text, "Lines: %d", lines);
    kuex_set_text(g_doc, "lines", text);
}

/* The three sliders: the value plus its unit becomes the inline style on #sample and shows in the label. */
static void on_slider(KuiEvent* event, void* user_data) {
    const KxSlider* slider = (const KxSlider*)user_data;
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP + 8];
    (void)event;
    kuex_get_value(g_doc, slider->id, value, sizeof value);
    snprintf(text, sizeof text, "%s%s", value, slider->unit);
    set_sample(slider->property, text);
    kuex_set_text(g_doc, slider->value_id, text);
    measure();
}

/* The four drop-downs: the value is the CSS keyword / number, written to #sample as it is. */
static void on_select(KuiEvent* event, void* user_data) {
    const KxSelect* entry = (const KxSelect*)user_data;
    char value[KX_VALUE_CAP];
    (void)event;
    kuex_get_value(g_doc, entry->id, value, sizeof value);
    set_sample(entry->property, value);
    measure();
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
    size_t i;
    g_doc = host->document;
    measure();
    for (i = 0; i < sizeof k_sliders / sizeof k_sliders[0]; ++i) {
        if (kuex_on(g_doc, k_sliders[i].id, "input", on_slider, (void*)&k_sliders[i])) return 1;
    }
    for (i = 0; i < sizeof k_selects / sizeof k_selects[0]; ++i) {
        if (kuex_on(g_doc, k_selects[i].id, "change", on_select, (void*)&k_selects[i])) return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_05_typography",
    "KUI — Typography",
    800, 600,
    0,
    "native/html/05_typography/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
