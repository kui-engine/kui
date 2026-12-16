/* native/styling/09_media_queries (C version). Same page (examples/native/styling/09_media_queries/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the size of the window (the
 * viewport) decides which @media conditions hold. "Try a condition": the drop-down or the text box gives a condition, the
 * host writes it as the rule `@media <condition> { #mqProbe { opacity: 1 } }` into <style id="mqRule"> (#mqProbe is 0.35
 * otherwise) and then reads the engine's computed opacity of #mqProbe back - 1 means the condition holds, so the verdict is
 * what the engine really evaluated, not a guess of the host. The four buttons really change the native window's client
 * width (the height stays 600), dragging an edge does the same; every size change calls the onResize callback and the host
 * reads everything again. The "six cards" follow two @media rules in the page's own style sheet (two columns up to a
 * viewport width of 700px, one column up to 500px); the host counts how many columns the cards really lie in (the number of
 * distinct x positions).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TEXT_CAP 128
#define KX_CARDS 6

static KuiDocument* g_doc;
static KuiWindow* g_window;
/* The only state: the media condition currently applied (malloc'd, never NULL once ready runs). */
static char* g_condition;

static char* copy_string(const char* text) {
    size_t length = strlen(text);
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length + 1);
    return copy;
}

static void set_condition(const char* text) {
    char* copy = copy_string(text);
    if (!copy) return;
    free(g_condition);
    g_condition = copy;
}

/* Current value of a form control as a malloc'd string of any length ("" when it has none); free() the result. */
static char* read_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    return text ? text : copy_string("");
}

/* Reads what the engine evaluated: #mqProbe's computed opacity is 1 exactly when the condition holds; the window (viewport)
 * size; how many columns the six cards lie in (the number of distinct x positions). */
static void refresh(void) {
    char opacity[KX_TEXT_CAP];
    char text[KX_TEXT_CAP];
    int xs[KX_CARDS];
    int distinct = 0;
    int width = 0;
    int height = 0;
    int index;
    KuiElement* probe = kuex_by_id(g_doc, "mqProbe");
    KuiElement* root = NULL;

    opacity[0] = '\0';
    if (probe) {
        size_t length = 0;
        if (kui_element_get_computed_style_value(probe, "opacity", 0, opacity, sizeof opacity, &length) != KUI_OK) {
            opacity[0] = '\0';
        }
        opacity[sizeof opacity - 1] = '\0';
        kui_element_release(probe);
    }
    kuex_set_text(g_doc, "rResult", strcmp(opacity, "1") == 0 ? "matches" : "does not match");

    /* The client area of <html> is the viewport; the C ABI already returns whole pixels. */
    if (kui_document_root(g_doc, &root) == KUI_OK && root) {
        float client_width = 0.0f;
        float client_height = 0.0f;
        if (kui_element_get_client_metrics(root, NULL, NULL, &client_width, &client_height) == KUI_OK) {
            width = (int)lround((double)client_width);
            height = (int)lround((double)client_height);
        }
        kui_element_release(root);
    }
    /* "\xC3\x97" is the multiplication sign U+00D7 in UTF-8. */
    snprintf(text, sizeof text, "%d \xC3\x97 %d px", width, height);
    kuex_set_text(g_doc, "rWindow", text);

    for (index = 1; index <= KX_CARDS; ++index) {
        char id[16];
        KuiElement* card;
        snprintf(id, sizeof id, "mc%d", index);
        card = kuex_by_id(g_doc, id);
        if (!card) continue;
        {
            KuiRect rect;
            if (kui_element_get_bounding_rect(card, &rect) == KUI_OK) {
                const int x = (int)lround((double)rect.x);
                int seen = 0;
                int i;
                for (i = 0; i < distinct; ++i) {
                    if (xs[i] == x) seen = 1;
                }
                if (!seen) xs[distinct++] = x;
            }
        }
        kui_element_release(card);
    }
    snprintf(text, sizeof text, "%d %s", distinct, distinct == 1 ? "column" : "columns");
    kuex_set_text(g_doc, "rCols", text);
}

/* Writes the condition as the rule inside <style id="mqRule">, then reads the result back. */
static void apply(void) {
    KuiElement* rule = kuex_by_id(g_doc, "mqRule");
    if (rule) {
        const size_t capacity = strlen(g_condition) + 64;
        char* css = (char*)malloc(capacity);
        if (css) {
            snprintf(css, capacity, "@media %s { #mqProbe { opacity: 1 } }", g_condition);
            kui_element_set_text_content(rule, css, 0);
            free(css);
        }
        kui_element_release(rule);
    }
    refresh();
}

/* Pick an example in the drop-down: write it into the text box (no input event), then apply it. */
static void on_preset(KuiEvent* event, void* user_data) {
    char* text = read_value("preset");
    (void)event;
    (void)user_data;
    if (!text) return;
    set_condition(text);
    kuex_set_value(g_doc, "mq", text);
    free(text);
    apply();
}

/* Every character typed into the text box is applied. */
static void on_input(KuiEvent* event, void* user_data) {
    char* text = read_value("mq");
    (void)event;
    (void)user_data;
    if (!text) return;
    set_condition(text);
    free(text);
    apply();
}

/* Called by the platform on every size change, also for the ones the width buttons cause below. */
static void on_resize(uint32_t width, uint32_t height, void* user_data) {
    (void)width;
    (void)height;
    (void)user_data;
    refresh();
}

/* The width buttons really change the native window's client width (the height stays 600); the onResize notification that
 * follows reads everything again. The width travels in user_data. */
static void on_width(KuiEvent* event, void* user_data) {
    (void)event;
    kui_window_resize(g_window, (int)(intptr_t)user_data, 600);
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
    g_window = host->window;
    set_condition("(max-width: 700px)");
    if (!g_condition) return 1;
    apply();

    if (kuex_on(g_doc, "preset", "change", on_preset, NULL)) return 1;
    if (kuex_on(g_doc, "mq", "input", on_input, NULL)) return 1;
    if (kui_window_on_resize(g_window, on_resize, NULL) != KUI_OK) return 1;
    if (kuex_on(g_doc, "w480", "click", on_width, (void*)(intptr_t)480)) return 1;
    if (kuex_on(g_doc, "w640", "click", on_width, (void*)(intptr_t)640)) return 1;
    if (kuex_on(g_doc, "w800", "click", on_width, (void*)(intptr_t)800)) return 1;
    if (kuex_on(g_doc, "w1000", "click", on_width, (void*)(intptr_t)1000)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_styling_09_media_queries",
    "KUI — Media Queries",
    800, 600,
    0,
    "native/styling/09_media_queries/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
