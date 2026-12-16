/* native/styling/07_word_wrap (C version). Same page (examples/native/styling/07_word_wrap/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): how text wraps in a box and what
 * happens when it does not fit. #wbox is the box being toggled (its width comes from the slider; the font size is 13px
 * and the line height 20px, fixed, so the number of lines = the content height / 20). The drop-downs change
 * overflow-wrap / word-break / white-space and the "too long?" handling (show it all / overflow: hidden / plus
 * text-overflow: ellipsis / max-height cut to two lines). The host writes all of that as inline styles, then reads back
 * what the engine laid out: how many lines there are, whether the text is wider than the box (scrollWidth) and whether
 * it is taller than the box (scrollHeight).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 64

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_sample[KX_VALUE_CAP] = "prose";
static int g_width = 200;
static char g_wrap[KX_VALUE_CAP] = "normal";
static char g_brk[KX_VALUE_CAP] = "normal";
static char g_space[KX_VALUE_CAP] = "normal";
static char g_cut[KX_VALUE_CAP] = "show";

/* A drop-down and the state string its chosen value goes into. */
typedef struct {
    const char* id;
    char* value;
} SelectBinding;

static SelectBinding k_selects[] = {
    {"sample", g_sample}, {"wrap", g_wrap}, {"brk", g_brk}, {"space", g_space}, {"cut", g_cut},
};

/* Rounds to the nearest whole number, halves away from zero (C++ std::lround). */
static int rounded(float value) { return (int)lround((double)value); }

static int is(const char* value, const char* expected) { return strcmp(value, expected) == 0; }

/* The leading integer of a form control's value (0 when there is none). */
static int control_int(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* The three sample texts: short words (normal wrapping), a text that is one very long word, a text that is one long checksum. */
static const char* sample_text(const char* key) {
    if (is(key, "word")) return "Supercalifragilisticexpialidocious";
    if (is(key, "hash")) return "a3f9c2e8b1d04567a3f9c2e8b1d04567a3f9c2e8b1d04567";
    return "The quick brown fox jumps over the lazy dog while the sun sets slowly behind the hills.";
}

/* Reads the real result the engine produced: scrollHeight includes the 8px padding above and below, so the number of
 * lines is (scrollHeight - 16) / 20. The metrics are whole pixels already. */
static void refresh(void) {
    float scroll_left = 0.0f, scroll_top = 0.0f, scroll_width = 0.0f, scroll_height = 0.0f;
    float client_left = 0.0f, client_top = 0.0f, client_width = 0.0f, client_height = 0.0f;
    KuiElement* box = kuex_by_id(g_doc, "wbox");
    char text[KX_TEXT_CAP];
    int scroll_w, scroll_h, client_w, client_h;

    if (!box) return;
    if (kui_element_get_scroll_metrics(box, &scroll_left, &scroll_top, &scroll_width, &scroll_height) != KUI_OK) {
        scroll_width = scroll_height = 0.0f;
    }
    if (kui_element_get_client_metrics(box, &client_left, &client_top, &client_width, &client_height) != KUI_OK) {
        client_width = client_height = 0.0f;
    }
    kui_element_release(box);
    scroll_w = rounded(scroll_width);
    scroll_h = rounded(scroll_height);
    client_w = rounded(client_width);
    client_h = rounded(client_height);

    snprintf(text, sizeof text, "%d", rounded(((float)scroll_h - 16.0f) / 20.0f));
    kuex_set_text(g_doc, "rLines", text);
    if (scroll_w > client_w) {
        snprintf(text, sizeof text, "yes, by %d px", scroll_w - client_w);
    } else {
        snprintf(text, sizeof text, "no");
    }
    kuex_set_text(g_doc, "rWide", text);
    if (scroll_h > client_h) {
        snprintf(text, sizeof text, "yes, by %d px", scroll_h - client_h);
    } else {
        snprintf(text, sizeof text, "no");
    }
    kuex_set_text(g_doc, "rTall", text);
}

/* Writes the state as inline styles, then reads it back. */
static void update(void) {
    char text[KX_VALUE_CAP];

    kuex_set_text(g_doc, "wbox", sample_text(g_sample));
    snprintf(text, sizeof text, "%dpx", g_width);
    kuex_set_style(g_doc, "wbox", "width", text);
    kuex_set_style(g_doc, "wbox", "overflow-wrap", g_wrap);
    kuex_set_style(g_doc, "wbox", "word-break", g_brk);
    kuex_set_style(g_doc, "wbox", "white-space", g_space);
    kuex_set_style(g_doc, "wbox", "overflow", is(g_cut, "show") ? "visible" : "hidden");
    kuex_set_style(g_doc, "wbox", "text-overflow", is(g_cut, "ellipsis") ? "ellipsis" : "clip");
    kuex_set_style(g_doc, "wbox", "max-height", is(g_cut, "clamp") ? "58px" : "none");
    refresh();
}

/* One of the five drop-downs changed: keep the chosen value in its state string. */
static void on_select(KuiEvent* event, void* user_data) {
    const SelectBinding* binding = (const SelectBinding*)user_data;
    (void)event;
    kuex_get_value(g_doc, binding->id, binding->value, KX_VALUE_CAP);
    update();
}

static void on_width(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_width = control_int("width");
    snprintf(text, sizeof text, "%d px", g_width);
    kuex_set_text(g_doc, "widthVal", text);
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
    size_t index;
    g_doc = host->document;
    update();
    for (index = 0; index < sizeof k_selects / sizeof k_selects[0]; ++index) {
        if (kuex_on(g_doc, k_selects[index].id, "change", on_select, &k_selects[index])) return 1;
    }
    return kuex_on(g_doc, "width", "input", on_width, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_07_word_wrap",
    "KUI — Word Wrap",
    800, 600,
    0,
    "native/styling/07_word_wrap/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
