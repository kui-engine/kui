/* native/html/13_pseudo_elements (C version). Same page (examples/native/html/13_pseudo_elements/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): four cards each show one common use of
 * ::before / ::after - content: attr() plus a string (a badge's prefix and its optional suffix), an absolutely positioned
 * triangle drawn with borders (a tooltip's arrow, its size is the custom property --arrow), two flex: 1 empty
 * pseudo-elements around a text (a divider, its thickness is the custom property --line), and counter() numbering (a step
 * list that can grow and shrink). Pseudo-elements are not in the DOM, so the host cannot read them directly; it reads the
 * real layout they cause: the badges' widths (how much the prefix and suffix widen a badge), the tooltip's size, where the
 * divider's middle text sits and how wide it is, and how far the number pushes the step text to the right (past step 10 the
 * number has one more digit, so the text moves right again).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_MAX_STEPS 12
#define KX_VALUE_CAP 32
#define KX_HTML_CAP 1024

static const char* const k_step_names[] = {"Initialize the platform", "Create a window", "Load HTML content",
                                           "Run the event loop"};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_steps = 4;

static int rounded(float value) { return (int)lround((double)value); }

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* The live value of a form control as a malloc'd string of any length ("" when the element is missing); free() it. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    if (text) return text;
    text = (char*)malloc(1);
    if (!text) {
        fputs("pseudo_elements: out of memory\n", stderr);
        exit(1);
    }
    text[0] = '\0';
    return text;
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

/* The bounding rect of an element (all zero when it is missing). */
static KuiRect bounds_of(KuiElement* element) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    if (element) (void)kui_element_get_bounding_rect(element, &rect);
    return rect;
}

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of_id(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    KuiRect rect = bounds_of(element);
    if (element) kui_element_release(element);
    return rect;
}

/* The badges' widths: the prefix and the suffix both widen them. */
static void refresh_badges(void) {
    static const char* const k_ids[] = {"b1", "b2", "b3"};
    static const char* const k_names[] = {"Featured", "New", "Hot"};
    char text[96];
    size_t used = 0;
    size_t i;
    text[0] = '\0';
    for (i = 0; i < 3; ++i) {
        const KuiRect box = bounds_of_id(k_ids[i]);
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s %d", i ? " · " : "", k_names[i],
                                 rounded(box.width));
    }
    kuex_set_text(g_doc, "badgeRead", text);
}

static void refresh_tip(void) {
    const KuiRect box = bounds_of_id("tip");
    char text[64];
    snprintf(text, sizeof text, "tooltip %d × %d", rounded(box.width), rounded(box.height));
    kuex_set_text(g_doc, "tipRead", text);
}

/* Where the divider's middle text sits (relative to the divider's left end) and how wide it is. */
static void refresh_divider(void) {
    const KuiRect line = bounds_of_id("divider");
    const KuiRect label = bounds_of_id("dlabel");
    char text[64];
    snprintf(text, sizeof text, "label x %d · width %d", rounded(label.x - line.x), rounded(label.width));
    kuex_set_text(g_doc, "divRead", text);
}

/* How far a step's text is pushed right of its own row's left end (0 when either element is missing). */
static int text_offset(const char* item_selector, const char* text_selector) {
    KuiElement* item = NULL;
    KuiElement* span = NULL;
    int offset = 0;
    if (kui_document_query_selector(g_doc, item_selector, 0, &item) != KUI_OK) item = NULL;
    if (kui_document_query_selector(g_doc, text_selector, 0, &span) != KUI_OK) span = NULL;
    if (item && span) offset = rounded(bounds_of(span).x - bounds_of(item).x);
    if (item) kui_element_release(item);
    if (span) kui_element_release(span);
    return offset;
}

/* The first and the last step's text, relative to their own row's left end, pushed out by the number. */
static void refresh_steps(void) {
    char text[96];
    snprintf(text, sizeof text, "%d%s · first text x %d · last text x %d", g_steps, g_steps == 1 ? " step" : " steps",
             text_offset("#steps li:first-child", "#steps li:first-child .t"),
             text_offset("#steps li:last-child", "#steps li:last-child .t"));
    kuex_set_text(g_doc, "stepRead", text);
    set_disabled("addStep", g_steps >= KX_MAX_STEPS);
    set_disabled("removeStep", g_steps <= 1);
}

/* Redraws the list (the numbers come from counter()). */
static void render_steps(void) {
    char html[KX_HTML_CAP];
    size_t used = 0;
    int i;
    html[0] = '\0';
    for (i = 0; i < g_steps && used < sizeof html; ++i) {
        char name[KX_VALUE_CAP];
        if (i < 4) snprintf(name, sizeof name, "%s", k_step_names[i]);
        else snprintf(name, sizeof name, "Step %d", i + 1);
        used += (size_t)snprintf(html + used, sizeof html - used, "<li><span class=\"t\">%s</span></li>", name);
    }
    kuex_set_inner_html(g_doc, "steps", html);
}

static void refresh_all(void) {
    refresh_badges();
    refresh_tip();
    refresh_divider();
    refresh_steps();
}

/* Badges: data-mark goes to all three badges. */
static void on_mark(KuiEvent* event, void* user_data) {
    static const char* const k_ids[] = {"b1", "b2", "b3"};
    char* mark = control_value("mark");
    size_t i;
    (void)event;
    (void)user_data;
    for (i = 0; i < 3; ++i) set_attr(k_ids[i], "data-mark", mark);
    free(mark);
    refresh_badges();
}

/* Ticking "::after count" gives the container with-count. */
static void on_counts(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_class(g_doc, "badges", is_checked("counts") ? "with-count" : "");
    refresh_badges();
}

/* Tooltip: which side the arrow is on (a class name). */
static void on_side(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char class_name[KX_VALUE_CAP + 16];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "side", value, sizeof value);
    snprintf(class_name, sizeof class_name, "tipbox arrow-%s", value);
    kuex_set_class(g_doc, "tip", class_name);
    refresh_tip();
}

/* Tooltip: how big the arrow is (the custom property --arrow). */
static void on_arrow(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char size[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "arrow", value, sizeof value);
    snprintf(size, sizeof size, "%spx", value);
    kuex_set_style(g_doc, "tip", "--arrow", size);
    kuex_set_text(g_doc, "arrowValue", size);
    refresh_tip();
}

/* Divider: the middle text. */
static void on_label(KuiEvent* event, void* user_data) {
    char* label = control_value("label");
    (void)event;
    (void)user_data;
    kuex_set_text(g_doc, "dlabel", label);
    free(label);
    refresh_divider();
}

/* Divider: the thickness (the custom property --line). */
static void on_thick(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char thickness[KX_VALUE_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "thick", value, sizeof value);
    snprintf(thickness, sizeof thickness, "%spx", value);
    kuex_set_style(g_doc, "divider", "--line", thickness);
    kuex_set_text(g_doc, "thickValue", thickness);
    refresh_divider();
}

/* Steps: redraw the list, then read the first and the last step's text position again. */
static void on_add_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_steps < KX_MAX_STEPS) ++g_steps;
    render_steps();
    refresh_steps();
}

static void on_remove_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_steps > 1) --g_steps;
    render_steps();
    refresh_steps();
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
    refresh_all();
    return kuex_on(g_doc, "mark", "input", on_mark, NULL) || kuex_on(g_doc, "counts", "change", on_counts, NULL) ||
           kuex_on(g_doc, "side", "change", on_side, NULL) || kuex_on(g_doc, "arrow", "input", on_arrow, NULL) ||
           kuex_on(g_doc, "label", "input", on_label, NULL) || kuex_on(g_doc, "thick", "input", on_thick, NULL) ||
           kuex_on(g_doc, "addStep", "click", on_add_step, NULL) ||
           kuex_on(g_doc, "removeStep", "click", on_remove_step, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_13_pseudo_elements",
    "KUI — Pseudo Elements",
    800, 600,
    0,
    "native/html/13_pseudo_elements/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
