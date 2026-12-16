/* apps/themed_select (C version). Same page (examples/apps/themed_select/page.html, shared by every language) and the same
 * host logic as the C++ master (main.cpp next to that page): how the dropdown popup of a <select> follows the theme.
 *
 * Every time a popup opens it takes its font and size from the select's computed style (row height = max(28, font size + 14)).
 * When the author colours a select or writes --kui-popup-* custom properties, those decide the popup colours. --kui-popup-* inherit
 * like any CSS variable: the page writes the dark (Catppuccin Mocha) and the light (Latte) popup colours on body, the host only
 * flips data-theme on <html> and every coloured dropdown changes skin together. The two selects under Planet show single
 * overrides: the host writes --kui-popup-selected-fg inline on body ("Theme default" removes the inline value, back to the one in
 * the theme), or writes an inline font-size on the Planet select (the popup row height follows).
 *
 * "Read back" on the right is what the host reads: Planet's current value and computed style (background, text colour, font size,
 * popup row height) and the inline --kui-popup-selected-fg on body. "change events" logs the change events of the Planet and the
 * untouched select (the latest 5). The untouched select has no colours, so it keeps the classic light popup in both themes.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_LOG_LINES 5
#define KX_LINE_CAP 96
#define KX_TEXT_CAP 64
#define KX_OVERRIDE_CAP 96
#define KX_READOUT_CAP 512
#define KX_SELECTED_FG "--kui-popup-selected-fg"

static KuiDocument* g_doc;
static int g_events;
static char g_log[KX_LOG_LINES][KX_LINE_CAP];
static int g_log_count;

/* Strips the leading and trailing spaces / tabs in place. */
static void trim(char* text) {
    size_t length = strlen(text);
    size_t first = 0;
    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\t')) --length;
    while (first < length && (text[first] == ' ' || text[first] == '\t')) ++first;
    memmove(text, text + first, length - first);
    text[length - first] = '\0';
}

/* The option values are lower-case English words; the display name is the same word with a capital first letter. */
static void label(const char* value, char* out, size_t capacity) {
    snprintf(out, capacity, "%s", value);
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
}

/* The live value of a form control (what the user picked); empty when the element is missing. */
static void control_value(const char* id, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    snprintf(buf, capacity, "%s", text ? text : "");
    free(text);
}

/* getComputedStyle(el).getPropertyValue(property), trimmed; empty when the element is missing. */
static void computed(const char* id, const char* property, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    size_t length = 0;
    buf[0] = '\0';
    if (!element) return;
    if (kui_element_get_computed_style_value(element, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(element);
    trim(buf);
}

/* "14px" -> 14 (only the leading whole number). */
static int pixels(const char* text) {
    int value = 0;
    for (; *text >= '0' && *text <= '9' && value < 100000000; ++text) value = value * 10 + (*text - '0');
    return value;
}

/* The single override of the selected row's text colour: read the inline style of body (getComputedStyle does not return custom
 * properties); with no inline value the colour comes from the theme. */
static void selected_override(char* buf, size_t capacity) {
    KuiElement* body = NULL;
    char raw[KX_TEXT_CAP];
    size_t length = 0;
    raw[0] = '\0';
    if (kui_document_body(g_doc, &body) == KUI_OK && body) {
        if (kui_element_get_style_property(body, KX_SELECTED_FG, 0, raw, sizeof raw, &length) != KUI_OK) raw[0] = '\0';
        raw[sizeof raw - 1] = '\0';
        kui_element_release(body);
    }
    trim(raw);
    if (raw[0] == '\0') snprintf(buf, capacity, "theme default");
    else snprintf(buf, capacity, "%s (inline on body)", raw);
}

static void refresh_readout(void) {
    char value[KX_TEXT_CAP];
    char name[KX_TEXT_CAP];
    char background[KX_TEXT_CAP];
    char color[KX_TEXT_CAP];
    char font_size[KX_TEXT_CAP];
    char selected[KX_OVERRIDE_CAP];
    char text[KX_READOUT_CAP];
    int size;
    int row;
    control_value("selPlanet", value, sizeof value);
    label(value, name, sizeof name);
    computed("selPlanet", "background-color", background, sizeof background);
    computed("selPlanet", "color", color, sizeof color);
    computed("selPlanet", "font-size", font_size, sizeof font_size);
    size = pixels(font_size);
    row = size + 14 > 28 ? size + 14 : 28;
    selected_override(selected, sizeof selected);
    snprintf(text, sizeof text,
             "Value        %s\n"
             "Background   %s\n"
             "Text         %s\n"
             "Font size    %s\n"
             "Popup row    %dpx\n"
             "Selected fg  %s",
             name, background, color, font_size, row, selected);
    kuex_set_text(g_doc, "readout", text);
}

/* Appends "<N>. <what>" to the log card and keeps the latest 5 lines. */
static void log_change(const char* what) {
    char text[KX_LOG_LINES * KX_LINE_CAP + 8];
    size_t used = 0;
    int i;
    ++g_events;
    if (g_log_count == KX_LOG_LINES) {
        memmove(g_log[0], g_log[1], sizeof g_log[0] * (KX_LOG_LINES - 1));
        --g_log_count;
    }
    snprintf(g_log[g_log_count++], KX_LINE_CAP, "%d. %s", g_events, what);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* Logs "<prefix>: <label of the select's current value>". */
static void log_selection(const char* id, const char* prefix) {
    char value[KX_TEXT_CAP];
    char name[KX_TEXT_CAP];
    char what[KX_LINE_CAP];
    control_value(id, value, sizeof value);
    label(value, name, sizeof name);
    snprintf(what, sizeof what, "%s: %s", prefix, name);
    log_change(what);
}

static void on_planet(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_selection("selPlanet", "Planet");
    refresh_readout();
}

static void on_plain(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_selection("selPlain", "Untouched");
}

/* Single override: write --kui-popup-selected-fg inline on body (every dropdown inherits it); "Theme default" removes the inline
 * value again. */
static void on_accent(KuiEvent* event, void* user_data) {
    KuiElement* body = NULL;
    char color[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    control_value("accentSel", color, sizeof color);
    if (kui_document_body(g_doc, &body) == KUI_OK && body) {
        if (color[0] == '\0') kui_element_remove_style_property(body, KX_SELECTED_FG, 0);
        else kui_element_set_style_property(body, KX_SELECTED_FG, 0, color, 0, 0);
        kui_element_release(body);
    }
    refresh_readout();
}

/* The font size is written on the Planet select only: the popup's font and row height follow its computed style. */
static void on_size(KuiEvent* event, void* user_data) {
    char size[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    control_value("sizeSel", size, sizeof size);
    kuex_set_style(g_doc, "selPlanet", "font-size", size);
    refresh_readout();
}

/* The two themes differ only by data-theme on <html>: the shared style's --kx-* and the page's two sets of --kui-popup-* change
 * together. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    {
        const int dark = strcmp(current, "light") != 0;
        kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
    refresh_readout();
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    refresh_readout();
    kuex_set_text(g_doc, "log", "No change yet");
    if (kuex_on(g_doc, "selPlanet", "change", on_planet, NULL)) return 1;
    if (kuex_on(g_doc, "selPlain", "change", on_plain, NULL)) return 1;
    if (kuex_on(g_doc, "accentSel", "change", on_accent, NULL)) return 1;
    if (kuex_on(g_doc, "sizeSel", "change", on_size, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_themed_select",
    "KUI — Themed Select",
    800, 600,
    0,
    "apps/themed_select/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
