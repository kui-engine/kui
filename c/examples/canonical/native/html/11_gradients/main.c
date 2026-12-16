/* native/html/11_gradients (C version). Same page (examples/native/html/11_gradients/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): the page's #preview is a fixed-height board and
 * the controls on the right write the gradient's type (linear / radial / conic / repeating-linear / repeating-radial /
 * repeating-conic), angle, centre (radial and conic), palette, the middle stop's position and the "hard stops" switch as
 * its background-image (an inline style); "Written CSS" is the line just written, the three chips are the current
 * palette's three stop colours. The controls that do not apply are disabled (a radial gradient has no angle, a linear one
 * has no centre). What gets painted is the engine's own gradient drawing.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 32
#define KX_STOP_CAP 24
#define KX_CSS_CAP 384

typedef struct {
    const char* name;
    const char* a;
    const char* b;
    const char* c;
} KxPalette;

static const KxPalette k_palettes[] = {
    {"sunset", "#f12711", "#f5af19", "#fff3b0"},
    {"ocean", "#00c6ff", "#0072ff", "#e0f7ff"},
    {"forest", "#11998e", "#38ef7d", "#f1ffd8"},
    {"violet", "#667eea", "#764ba2", "#fbc2eb"},
};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_type[KX_VALUE_CAP] = "linear";
static char g_palette[KX_VALUE_CAP] = "sunset";
static int g_angle = 135;
static char g_origin[KX_VALUE_CAP] = "50% 50%";
static int g_mid = 50;
static int g_hard = 0;

typedef struct {
    const char* id; /* the <select> */
    char* value;    /* the state field it fills */
} KxSelect;

static const KxSelect k_selects[] = {
    {"type", g_type},
    {"palette", g_palette},
    {"origin", g_origin},
};

static const KxPalette* current_palette(void) {
    size_t i;
    for (i = 0; i < sizeof k_palettes / sizeof k_palettes[0]; ++i) {
        if (strcmp(g_palette, k_palettes[i].name) == 0) return &k_palettes[i];
    }
    return &k_palettes[0];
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

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* A colour stop's position: ordinary gradients use percentages; a repeating gradient's period is 40px (linear / radial)
 * or 60deg (conic) and the position is the percentage of that period. */
static void stop_at(char* out, size_t capacity, int repeating, const char* kind, int percent) {
    if (!repeating) snprintf(out, capacity, "%d%%", percent);
    else if (strcmp(kind, "conic") == 0) snprintf(out, capacity, "%ddeg", percent * 60 / 100);
    else snprintf(out, capacity, "%dpx", percent * 40 / 100);
}

static void build_css(char* css, size_t capacity) {
    const KxPalette* palette = current_palette();
    const int repeating = strncmp(g_type, "repeating-", 10) == 0;
    const char* kind = repeating ? g_type + 10 : g_type;
    char at0[KX_STOP_CAP], at_mid[KX_STOP_CAP], at100[KX_STOP_CAP];
    char stops[192];
    char head[96];
    stop_at(at0, sizeof at0, repeating, kind, 0);
    stop_at(at_mid, sizeof at_mid, repeating, kind, g_mid);
    stop_at(at100, sizeof at100, repeating, kind, 100);
    if (g_hard) {
        snprintf(stops, sizeof stops, "%s %s, %s %s, %s %s, %s %s", palette->a, at0, palette->a, at_mid, palette->b,
                 at_mid, palette->b, at100);
    } else {
        snprintf(stops, sizeof stops, "%s %s, %s %s, %s %s", palette->a, at0, palette->b, at_mid, palette->c, at100);
    }
    if (strcmp(kind, "linear") == 0) snprintf(head, sizeof head, "%ddeg", g_angle);
    else if (strcmp(kind, "radial") == 0) snprintf(head, sizeof head, "circle at %s", g_origin);
    else snprintf(head, sizeof head, "from %ddeg at %s", g_angle, g_origin);
    snprintf(css, capacity, "%s-gradient(%s, %s)", g_type, head, stops);
}

/* Writes the state as the preview board's background-image, then refreshes "Written CSS", the chips and which controls
 * are enabled. */
static void update(void) {
    const KxPalette* palette = current_palette();
    char css[KX_CSS_CAP];
    build_css(css, sizeof css);
    kuex_set_style(g_doc, "preview", "background-image", css);
    kuex_set_text(g_doc, "css", css);
    kuex_set_text(g_doc, "kind", g_type);
    kuex_set_text(g_doc, "hexA", palette->a);
    kuex_set_text(g_doc, "hexB", palette->b);
    kuex_set_text(g_doc, "hexC", palette->c);
    kuex_set_style(g_doc, "chipA", "background-color", palette->a);
    kuex_set_style(g_doc, "chipB", "background-color", palette->b);
    kuex_set_style(g_doc, "chipC", "background-color", palette->c);
    set_disabled("angle", strcmp(g_type, "radial") == 0 || strcmp(g_type, "repeating-radial") == 0);
    set_disabled("origin", strcmp(g_type, "linear") == 0 || strcmp(g_type, "repeating-linear") == 0);
}

/* The three drop-downs: type, palette and centre, each stores its value as it is. */
static void on_select(KuiEvent* event, void* user_data) {
    const KxSelect* entry = (const KxSelect*)user_data;
    (void)event;
    kuex_get_value(g_doc, entry->id, entry->value, KX_VALUE_CAP);
    update();
}

static void on_angle(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "angle", value, sizeof value);
    g_angle = atoi(value);
    snprintf(text, sizeof text, "%d\xC2\xB0", g_angle);
    kuex_set_text(g_doc, "angleValue", text);
    update();
}

static void on_mid(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "mid", value, sizeof value);
    g_mid = atoi(value);
    snprintf(text, sizeof text, "%d%%", g_mid);
    kuex_set_text(g_doc, "midValue", text);
    update();
}

static void on_hard(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_hard = is_checked("hard");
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
    size_t i;
    g_doc = host->document;
    update();
    for (i = 0; i < sizeof k_selects / sizeof k_selects[0]; ++i) {
        if (kuex_on(g_doc, k_selects[i].id, "change", on_select, (void*)&k_selects[i])) return 1;
    }
    return kuex_on(g_doc, "angle", "input", on_angle, NULL) || kuex_on(g_doc, "mid", "input", on_mid, NULL) ||
           kuex_on(g_doc, "hard", "change", on_hard, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_11_gradients",
    "KUI — Gradients",
    800, 600,
    0,
    "native/html/11_gradients/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
