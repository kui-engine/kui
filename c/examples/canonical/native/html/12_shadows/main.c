/* native/html/12_shadows (C version). Same page (examples/native/html/12_shadows/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): the page's #box is the card on the stage and the
 * controls on the right (offset x / y, blur, spread, opacity, colour, inset) write the shadow as its box-shadow inline
 * style; the three sliders of the "text-shadow" card (offset x / y, blur) write the text-shadow of the word #word (same
 * colour and opacity as the card's shadow; none when all three values are 0). "Written CSS" lists the two declarations
 * just written. How a shadow looks is decided by the engine's own shadow painting; the test case compares the same page
 * pixel by pixel against Chrome.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 32

typedef struct {
    const char* name;
    int r, g, b;
} KxRgb;

static const KxRgb k_colors[] = {{"black", 0, 0, 0}, {"blue", 59, 130, 246}, {"pink", 236, 72, 153}};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_bx = 0;
static int g_by = 10;
static int g_blur = 10;
static int g_spread = 0;
static int g_alpha = 25;
static char g_color[KX_VALUE_CAP] = "black";
static int g_inset = 0;
static int g_tx = 0;
static int g_ty = 0;
static int g_tblur = 0;

typedef struct {
    const char* id;    /* the slider */
    const char* label; /* the <span> beside it that shows "<value>px" */
    int* field;        /* the state field it fills */
} KxSlider;

static const KxSlider k_sliders[] = {
    {"bx", "bxValue", &g_bx},       {"by", "byValue", &g_by},       {"blur", "blurValue", &g_blur},
    {"spread", "spreadValue", &g_spread}, {"tx", "txValue", &g_tx}, {"ty", "tyValue", &g_ty},
    {"tblur", "tblurValue", &g_tblur},
};

/* The CSS number of the opacity slider (0, 25, 50, 75, 100). */
static const char* alpha_text(int percent) {
    switch (percent) {
    case 0: return "0";
    case 25: return "0.25";
    case 50: return "0.5";
    case 75: return "0.75";
    default: return "1";
    }
}

/* The chosen colour with the chosen opacity as a CSS rgba() (the first colour when the name is unknown). */
static void rgba(char* out, size_t capacity) {
    const KxRgb* chosen = &k_colors[0];
    size_t i;
    for (i = 0; i < sizeof k_colors / sizeof k_colors[0]; ++i) {
        if (strcmp(g_color, k_colors[i].name) == 0) chosen = &k_colors[i];
    }
    snprintf(out, capacity, "rgba(%d, %d, %d, %s)", chosen->r, chosen->g, chosen->b, alpha_text(g_alpha));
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

/* Writes the state as #box's box-shadow and #word's text-shadow, and lists them in "Written CSS". */
static void update(void) {
    char color[64];
    char box[160];
    char text[160];
    char css[384];
    rgba(color, sizeof color);
    snprintf(box, sizeof box, "%s%dpx %dpx %dpx %dpx %s", g_inset ? "inset " : "", g_bx, g_by, g_blur, g_spread, color);
    if (g_tx == 0 && g_ty == 0 && g_tblur == 0) {
        snprintf(text, sizeof text, "none");
    } else {
        snprintf(text, sizeof text, "%dpx %dpx %dpx %s", g_tx, g_ty, g_tblur, color);
    }
    kuex_set_style(g_doc, "box", "box-shadow", box);
    kuex_set_style(g_doc, "word", "text-shadow", text);
    snprintf(css, sizeof css, "box-shadow: %s\ntext-shadow: %s", box, text);
    kuex_set_text(g_doc, "css", css);
}

/* The seven offset / blur / spread sliders: the value goes into the state, the label beside it follows. */
static void on_slider(KuiEvent* event, void* user_data) {
    const KxSlider* entry = (const KxSlider*)user_data;
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    kuex_get_value(g_doc, entry->id, value, sizeof value);
    *entry->field = atoi(value);
    snprintf(text, sizeof text, "%dpx", *entry->field);
    kuex_set_text(g_doc, entry->label, text);
    update();
}

static void on_alpha(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "alpha", value, sizeof value);
    g_alpha = atoi(value);
    kuex_set_text(g_doc, "alphaValue", alpha_text(g_alpha));
    update();
}

static void on_color(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "color", g_color, sizeof g_color);
    update();
}

static void on_inset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_inset = is_checked("inset");
    update();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --sh-* tokens. */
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
    for (i = 0; i < sizeof k_sliders / sizeof k_sliders[0]; ++i) {
        if (kuex_on(g_doc, k_sliders[i].id, "input", on_slider, (void*)&k_sliders[i])) return 1;
    }
    return kuex_on(g_doc, "alpha", "input", on_alpha, NULL) || kuex_on(g_doc, "color", "change", on_color, NULL) ||
           kuex_on(g_doc, "inset", "change", on_inset, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_12_shadows",
    "KUI — Shadows",
    800, 600,
    0,
    "native/html/12_shadows/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
