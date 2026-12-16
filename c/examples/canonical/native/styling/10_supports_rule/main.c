/* native/styling/10_supports_rule (C version). Same page (examples/native/styling/10_supports_rule/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the page's own style sheet
 * holds eight @supports rules, each turning one row's dot (#d0..#d7) from opacity 0.35 to 1 when the engine understands
 * the condition; the host reads the computed opacity and writes Supported / Not supported. On the right, the drop-down
 * or the text box gives one complete condition (it may combine and / or / not, or use selector(...)); the host writes it
 * into <style id="supRule"> as `@supports <condition> { #supProbe { opacity: 1 } }` and reads #supProbe's computed
 * opacity back: 1 means the engine understood it, so the answer is what the engine really evaluated, not fixed text.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_OPACITY_CAP 32

/* The example's state: the condition being tried (a heap string, so a typed condition can be any length). */
static KuiDocument* g_doc;
static char* g_condition;

/* A heap copy of the text (NULL only when memory runs out). */
static char* copy_text(const char* text) {
    size_t size = strlen(text) + 1;
    char* copy = (char*)malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/* The live value of a form control as a heap string (empty when it cannot be read). */
static char* control_dup(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    return text ? text : copy_text("");
}

/* Takes ownership of `text` as the new condition. */
static void set_condition(char* text) {
    free(g_condition);
    g_condition = text;
}

/* The opacity of the element with that id is 1: its @supports rule held. */
static int supported(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char value[KX_OPACITY_CAP];
    size_t length = 0;
    int yes = 0;
    if (!element) return 0;
    value[0] = '\0';
    if (kui_element_get_computed_style_value(element, "opacity", 0, value, sizeof value, &length) == KUI_OK) {
        value[sizeof value - 1] = '\0';
        yes = strcmp(value, "1") == 0;
    }
    kui_element_release(element);
    return yes;
}

/* Reads the engine's real answer: the page's own eight @supports rules, and the one being tried on the right. */
static void refresh(void) {
    char id[8];
    int i;
    for (i = 0; i < 8; ++i) {
        int yes;
        snprintf(id, sizeof id, "d%d", i);
        yes = supported(id);
        snprintf(id, sizeof id, "s%d", i);
        kuex_set_text(g_doc, id, yes ? "Supported" : "Not supported");
    }
    kuex_set_text(g_doc, "rResult", supported("supProbe") ? "Supported" : "Not supported");
}

/* Writes the condition as an @supports rule into <style id="supRule">, then reads the result back. */
static void apply(void) {
    static const char prefix[] = "@supports ";
    static const char suffix[] = " { #supProbe { opacity: 1 } }";
    const char* condition = g_condition ? g_condition : "";
    size_t size = (sizeof prefix - 1) + strlen(condition) + sizeof suffix;
    char* rule = (char*)malloc(size);
    if (rule) {
        snprintf(rule, size, "%s%s%s", prefix, condition, suffix);
        kuex_set_text(g_doc, "supRule", rule);
        free(rule);
    }
    refresh();
}

/* Pick an example in the drop-down: write it into the text box (no input event), then apply it. */
static void on_preset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_condition(control_dup("preset"));
    kuex_set_value(g_doc, "sup", g_condition ? g_condition : "");
    apply();
}

/* Every character typed into the text box is applied. */
static void on_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_condition(control_dup("sup"));
    apply();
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
    g_condition = copy_text("(display: grid)");
    apply();
    return kuex_on(g_doc, "preset", "change", on_preset, NULL) || kuex_on(g_doc, "sup", "input", on_input, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_10_supports_rule",
    "KUI — @supports",
    800, 600,
    0,
    "native/styling/10_supports_rule/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
