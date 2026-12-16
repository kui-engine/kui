/* native/styling/11_import_rule (C version). Same page (examples/native/styling/11_import_rule/page.html, shared by
 * every language, with the four import-*.css files next to it) and the same host logic as the C++ master (main.cpp next
 * to that page): @import pulls other CSS files into one style sheet, ahead of its own rules. The sample card #card gets
 * its look from four CSS files shipped with the example: import-base.css is the base, import-ocean.css /
 * import-forest.css / import-sunset.css each give one theme class (theme-ocean / theme-forest / theme-sunset) that changes
 * colour, corner radius and title size; the page's style sheet pulls them in with four @import lines. The drop-down puts
 * a theme class on #card, the check box adds the sharp class (`.imp-card.sharp { border-radius: 2px; }` written after the
 * imports: same specificity as the theme files' rules, the later one wins). The host reads the engine's computed values:
 * padding (from import-base.css), border colour, corner radius and title size (from the theme files).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 32
#define KX_COMPUTED_CAP 64
#define KX_CLASS_CAP 96
#define KX_TEXT_CAP 128

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_theme[KX_VALUE_CAP] = "none";
static int g_sharp = 0;

/* Whether the check box with that id is checked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* The computed value of a property on the element with that id (empty when it is missing). */
static void computed(const char* id, const char* property, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (!element) return;
    if (kui_element_get_computed_style_value(element, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(element);
}

/* Reads the computed value of one property and writes it as the text of #target. */
static void show_computed(const char* source_id, const char* property, const char* target_id) {
    char value[KX_COMPUTED_CAP];
    computed(source_id, property, value, sizeof value);
    kuex_set_text(g_doc, target_id, value);
}

/* The chosen theme + the sharp switch -> the class attribute of #card. */
static void card_class(char* out, size_t capacity) {
    size_t used;
    snprintf(out, capacity, "imp-card");
    if (strcmp(g_theme, "none") != 0) {
        used = strlen(out);
        snprintf(out + used, capacity - used, " theme-%s", g_theme);
    }
    if (g_sharp) {
        used = strlen(out);
        snprintf(out + used, capacity - used, " sharp");
    }
}

/* Reads the values the engine computed. */
static void refresh(void) {
    show_computed("card", "padding-top", "rPad");
    show_computed("card", "border-top-color", "rBorder");
    show_computed("card", "border-top-left-radius", "rRadius");
    show_computed("impName", "font-size", "rTitle");
}

static void update(void) {
    char text[KX_CLASS_CAP];
    char shown[KX_TEXT_CAP];
    KuiElement* card;
    card_class(text, sizeof text);
    card = kuex_by_id(g_doc, "card");
    if (card) {
        kui_element_set_attribute(card, "class", 0, text, 0);
        kui_element_release(card);
    }
    snprintf(shown, sizeof shown, "class=\"%s\"", text);
    kuex_set_text(g_doc, "classText", shown);
    refresh();
}

static void on_theme_select(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "theme", g_theme, sizeof g_theme);
    update();
}

static void on_sharp(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_sharp = is_checked("sharp");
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
    return kuex_on(g_doc, "theme", "change", on_theme_select, NULL) || kuex_on(g_doc, "sharp", "change", on_sharp, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_11_import_rule",
    "KUI — @import",
    800, 600,
    0,
    "native/styling/11_import_rule/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
