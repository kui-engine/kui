/* native/advanced/07_computed_styles (C version). Same page (examples/native/advanced/07_computed_styles/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): the page's #target is
 * styled with percentages, rem / em and var(), and the host reads its computed values back with
 * getComputedStyle(el).getPropertyValue (the native API calls it computedStylePropertyValue) into a table: a percentage
 * becomes px, an auto height becomes the computed px, rem / em become px, var() becomes rgb. The controls on the right
 * change #target's inline style (width, font-size, padding, and which semantic colour the colours come from); after every
 * change, and after every light / dark switch, the host reads the values again, and every change is logged.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_LOG_LINES 6
#define KX_LOG_LEN 80
#define KX_VALUE_CAP 32

static KuiDocument* g_doc;
static int g_seq = 1;                        /* running number of the log lines (#1 start) */
static char g_width[KX_VALUE_CAP] = "60%";   /* what the page's "written" line shows: every item the host changes */
static char g_font_size[KX_VALUE_CAP] = "1.5rem";
static char g_padding[KX_VALUE_CAP] = "16px";
static char g_tint[KX_VALUE_CAP] = "accent";
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* #target's computed value now (getComputedStyle(el).getPropertyValue; empty when #target is missing). */
static void computed(const char* property, char* buf, size_t capacity) {
    KuiElement* target = kuex_by_id(g_doc, "target");
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (!target) return;
    if (kui_element_get_computed_style_value(target, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(target);
}

/* The "written" line: width, font size, padding and colour are all percentages / relative units / var(); what the table
 * reads back is the computed value. */
static void show_written(void) {
    char text[320];
    snprintf(text, sizeof text, "width: %s; height: auto; font-size: %s; padding: %s; color: var(--kx-%s);", g_width,
             g_font_size, g_padding, g_tint);
    kuex_set_text(g_doc, "written", text);
}

/* Reads one computed value into the table cell with that id. */
static void show_computed(const char* id, const char* property) {
    char value[128];
    computed(property, value, sizeof value);
    kuex_set_text(g_doc, id, value);
}

/* Reads the table's "computed" column again. */
static void refresh(void) {
    show_computed("cpWidth", "width");
    show_computed("cpHeight", "height");
    show_computed("cpFont", "font-size");
    show_computed("cpPad", "padding-left");
    show_computed("cpColor", "color");
    show_computed("cpBg", "background-color");
}

/* The table is a snapshot of the moment it was read (after a window resize the percentage width becomes other pixels):
 * Read again reads it once more. */
static void on_read(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh();
    push_log("read");
}

static void on_width(KuiEvent* event, void* user_data) {
    char value[24];
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "width", value, sizeof value);
    snprintf(g_width, sizeof g_width, "%s%%", value);
    kuex_set_style(g_doc, "target", "width", g_width);
    kuex_set_text(g_doc, "widthValue", g_width);
    show_written();
    refresh();
    snprintf(reason, sizeof reason, "width: %s", g_width);
    push_log(reason);
}

static void on_font_size(KuiEvent* event, void* user_data) {
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "fontSize", g_font_size, sizeof g_font_size);
    kuex_set_style(g_doc, "target", "font-size", g_font_size);
    show_written();
    refresh();
    snprintf(reason, sizeof reason, "font-size: %s", g_font_size);
    push_log(reason);
}

static void on_padding(KuiEvent* event, void* user_data) {
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "padding", g_padding, sizeof g_padding);
    kuex_set_style(g_doc, "target", "padding", g_padding);
    show_written();
    refresh();
    snprintf(reason, sizeof reason, "padding: %s", g_padding);
    push_log(reason);
}

/* Which semantic colour the colours come from: text and border use var(--kx-<name>), the background uses
 * var(--kx-<name>-soft); the page only has var(), the computed values are rgb. */
static void on_tint(KuiEvent* event, void* user_data) {
    char css[64];
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "tint", g_tint, sizeof g_tint);
    snprintf(css, sizeof css, "var(--kx-%s)", g_tint);
    kuex_set_style(g_doc, "target", "color", css);
    kuex_set_style(g_doc, "target", "border-color", css);
    snprintf(css, sizeof css, "var(--kx-%s-soft)", g_tint);
    kuex_set_style(g_doc, "target", "background-color", css);
    show_written();
    refresh();
    snprintf(reason, sizeof reason, "tint: %s", g_tint);
    push_log(reason);
}

/* The two themes differ only by data-theme on <html>, every colour comes from the shared style's --kx-* tokens; after the
 * switch the computed colours follow, so the host reads them again. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    char reason[32];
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
    refresh();
    snprintf(reason, sizeof reason, "theme: %s", dark ? "light" : "dark");
    push_log(reason);
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    refresh();
    return kuex_on(g_doc, "readBtn", "click", on_read, NULL) ||
           kuex_on(g_doc, "width", "input", on_width, NULL) ||
           kuex_on(g_doc, "fontSize", "change", on_font_size, NULL) ||
           kuex_on(g_doc, "padding", "change", on_padding, NULL) ||
           kuex_on(g_doc, "tint", "change", on_tint, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_07_computed_styles",
    "KUI — Reading Computed Styles",
    800, 600,
    0,
    "native/advanced/07_computed_styles/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
