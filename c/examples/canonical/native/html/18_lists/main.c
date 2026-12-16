/* native/html/18_lists (C version). Same page (examples/native/html/18_lists/page.html, shared by every language) and
 * the same host logic as the C++ master (main.cpp next to that page): the left side has an unordered list #ul and an
 * ordered list #ol, each with a nested sub-list in its second item (shown only when Nested lists is checked). The
 * drop-downs on the right write list-style-type (disc / circle / square / decimal / ... / none) as the inline style of
 * the two lists and list-style-position (outside / inside) to both; the slider and the check boxes write start and
 * reversed as attributes of #ol. The list markers (bullets, numbers, letters) are not in the DOM, so the host cannot
 * read them; it reads the layout they cause once the engine has laid the page out: how far the text of each list's first
 * item is from the list's left edge (a fixed padding with outside, plus the marker width with inside), how much the
 * nested list's text is indented relative to the outer text, and the heights of the two lists.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_ul_type[KX_VALUE_CAP] = "disc";
static char g_ol_type[KX_VALUE_CAP] = "decimal";
static char g_position[KX_VALUE_CAP] = "outside";
static int g_start = 1;
static int g_reversed = 0;
static int g_nested = 0;

static int rounded(float value) { return (int)lround((double)value); }

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    (void)kui_element_get_bounding_rect(element, &rect);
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

/* How far the left edge of `inner` is from the left edge of `outer`, rounded. */
static int x_offset(const char* inner, const char* outer) {
    const KuiRect a = bounds_of(inner);
    const KuiRect b = bounds_of(outer);
    return rounded(a.x - b.x);
}

/* Reads the real result the engine laid out. */
static void refresh(void) {
    char text[64];
    snprintf(text, sizeof text, "%d", x_offset("ulT", "ul"));
    kuex_set_text(g_doc, "rUl", text);
    snprintf(text, sizeof text, "%d", x_offset("olT", "ol"));
    kuex_set_text(g_doc, "rOl", text);
    if (g_nested) {
        snprintf(text, sizeof text, "%d · %d", x_offset("ulNT", "ulB"), x_offset("olNT", "olB"));
    } else {
        snprintf(text, sizeof text, "-");
    }
    kuex_set_text(g_doc, "rNest", text);
    snprintf(text, sizeof text, "%d · %d", rounded(bounds_of("ul").height), rounded(bounds_of("ol").height));
    kuex_set_text(g_doc, "rHeights", text);
}

/* Writes the state as the two lists' inline styles and #ol's attributes, then reads the result back. */
static void update(void) {
    char start_text[KX_VALUE_CAP];
    char css[192];
    size_t used;
    KuiElement* ol;
    snprintf(start_text, sizeof start_text, "%d", g_start);
    kuex_set_style(g_doc, "ul", "list-style-type", g_ul_type);
    kuex_set_style(g_doc, "ol", "list-style-type", g_ol_type);
    kuex_set_style(g_doc, "ul", "list-style-position", g_position);
    kuex_set_style(g_doc, "ol", "list-style-position", g_position);
    ol = kuex_by_id(g_doc, "ol");
    if (ol) {
        kui_element_set_attribute(ol, "start", 0, start_text, 0);
        if (g_reversed) {
            kui_element_set_attribute(ol, "reversed", 0, "", 0);
        } else {
            kui_element_remove_attribute(ol, "reversed", 0);
        }
    }
    kuex_set_class(g_doc, "lists", g_nested ? "cols nested" : "cols");
    /* Working around an engine defect (registered as T-BUG-OL-START-AND-REVERSED-ATTRIBUTE-CHANGES-DO-NOT-UPDATE-THE-LIST-MARKERS):
     * changing only start / reversed at run time does not update the markers until the list rebuilds its boxes, so #ol
     * is briefly display: none and restored, with one geometry read in between to make the engine lay out for real. */
    if (ol) {
        KuiRect ignored = {0.0f, 0.0f, 0.0f, 0.0f};
        kui_element_set_style_property(ol, "display", 0, "none", 0, 0);
        (void)kui_element_get_bounding_rect(ol, &ignored);
        kui_element_set_style_property(ol, "display", 0, "block", 0, 0);
        kui_element_release(ol);
    }
    used = (size_t)snprintf(css, sizeof css, "%s · %s · %s", g_ul_type, g_ol_type, g_position);
    if (g_start != 1 && used < sizeof css) {
        used += (size_t)snprintf(css + used, sizeof css - used, " · start %d", g_start);
    }
    if (g_reversed && used < sizeof css) {
        snprintf(css + used, sizeof css - used, " · reversed");
    }
    kuex_set_text(g_doc, "css", css);
    refresh();
}

static void on_ul_type(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "ulType", g_ul_type, sizeof g_ul_type);
    update();
}

static void on_ol_type(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "olType", g_ol_type, sizeof g_ol_type);
    update();
}

static void on_position(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "position", g_position, sizeof g_position);
    update();
}

static void on_start(KuiEvent* event, void* user_data) {
    char value[KX_VALUE_CAP];
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "start", value, sizeof value);
    g_start = atoi(value);
    snprintf(text, sizeof text, "%d", g_start);
    kuex_set_text(g_doc, "startValue", text);
    update();
}

static void on_reversed(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_reversed = is_checked("reversed");
    update();
}

static void on_nested(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_nested = is_checked("nested");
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
    return kuex_on(g_doc, "ulType", "change", on_ul_type, NULL) ||
           kuex_on(g_doc, "olType", "change", on_ol_type, NULL) ||
           kuex_on(g_doc, "position", "change", on_position, NULL) ||
           kuex_on(g_doc, "start", "input", on_start, NULL) ||
           kuex_on(g_doc, "reversed", "change", on_reversed, NULL) ||
           kuex_on(g_doc, "nested", "change", on_nested, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_18_lists",
    "KUI — Lists",
    800, 600,
    0,
    "native/html/18_lists/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
