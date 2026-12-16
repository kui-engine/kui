/* native/styling/12_scoped_styles (C version). Same page (examples/native/styling/12_scoped_styles/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): keep a style rule inside one
 * component. KUI has no Shadow DOM and no <style scoped>; what scopes a rule is the selector itself: a descendant selector
 * with the component's class name, CSS nesting, and & for the outer selector inside nesting. The page holds three
 * components (.widget-a / -b / -c) with the same class names .title / .body, each styled only under its own class name
 * (A with a descendant selector, B with nesting, C with nesting plus &), so they look different and do not affect each
 * other. "Add one more rule": a drop-down picks a way of writing the rule and a component; the host writes it as one rule
 * inside <style id="scopeRule"> that marks .title with `opacity: 0.5`, then reads the engine's computed opacity of the
 * three .title elements: an unscoped `.title { ... }` leaks into every component, the forms with a component class only
 * reach the selected one.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_VALUE_CAP 32
#define KX_RULE_CAP 192
#define KX_MARK "opacity: 0.5"

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_form[KX_VALUE_CAP] = "none";
static char g_target[KX_VALUE_CAP] = "a";

/* One drop-down: its id and the state string it writes. */
typedef struct {
    const char* id;
    char* state;
    size_t capacity;
} Select;

static Select g_selects[2] = {
    {"form", g_form, sizeof g_form},
    {"target", g_target, sizeof g_target},
};

/* The chosen way of writing the rule + the chosen component -> the text of one rule (empty when there is no extra rule). */
static void rule_text(char* out, size_t capacity) {
    char widget[KX_VALUE_CAP + 16];
    snprintf(widget, sizeof widget, ".widget-%s", g_target);
    if (strcmp(g_form, "bare") == 0) {
        snprintf(out, capacity, ".title { " KX_MARK " }");
    } else if (strcmp(g_form, "prefix") == 0) {
        snprintf(out, capacity, "%s .title { " KX_MARK " }", widget);
    } else if (strcmp(g_form, "child") == 0) {
        snprintf(out, capacity, "%s > .title { " KX_MARK " }", widget);
    } else if (strcmp(g_form, "nest") == 0) {
        snprintf(out, capacity, "%s { .title { " KX_MARK " } }", widget);
    } else if (strcmp(g_form, "amp") == 0) {
        snprintf(out, capacity, "%s { & .title { " KX_MARK " } }", widget);
    } else if (strcmp(g_form, "where") == 0) {
        snprintf(out, capacity, ":where(%s) .title { " KX_MARK " }", widget);
    } else {
        out[0] = '\0';
    }
}

/* Is the .title of one component marked (its computed opacity is 0.5)? */
static const char* title_state(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char value[KX_VALUE_CAP];
    size_t length = 0;
    int faded;
    if (!element) return "normal";
    value[0] = '\0';
    if (kui_element_get_computed_style_value(element, "opacity", 0, value, sizeof value, &length) != KUI_OK) {
        value[0] = '\0';
    }
    value[sizeof value - 1] = '\0';
    kui_element_release(element);
    faded = strcmp(value, "0.5") == 0;
    return faded ? "faded" : "normal";
}

/* Writes the rule into <style id="scopeRule">, then reads the computed value of the three .title elements. */
static void update(void) {
    char rule[KX_RULE_CAP];
    rule_text(rule, sizeof rule);
    kuex_set_text(g_doc, "scopeRule", rule);
    kuex_set_text(g_doc, "ruleText", rule[0] ? rule : "(no extra rule)");
    kuex_set_text(g_doc, "rA", title_state("ta"));
    kuex_set_text(g_doc, "rB", title_state("tb"));
    kuex_set_text(g_doc, "rC", title_state("tc"));
}

static void on_select(KuiEvent* event, void* user_data) {
    const Select* select = (const Select*)user_data;
    (void)event;
    kuex_get_value(g_doc, select->id, select->state, select->capacity);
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
    int i;
    g_doc = host->document;
    update();
    for (i = 0; i < 2; ++i) {
        if (kuex_on(g_doc, g_selects[i].id, "change", on_select, &g_selects[i])) return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_12_scoped_styles",
    "KUI — Scoped Styles",
    800, 600,
    0,
    "native/styling/12_scoped_styles/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
