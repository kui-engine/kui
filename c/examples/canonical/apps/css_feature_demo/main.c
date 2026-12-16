/* apps/css_feature_demo (C version). Same page (examples/apps/css_feature_demo/page.html, shared by every language) and the
 * same host logic as the C++ master (main.cpp next to that page): twelve groups of everyday CSS (selectors, box model,
 * positioning, text, backgrounds and borders, flexbox, grid, visual effects, transforms, transitions and animations, colors,
 * units and functions), one group at a time. Every demo is CSS in the page; the host does the rest:
 * - navigation: the buttons on the left and Previous / Next (disabled at either end) switch the current group (only the
 *   classes of the sections and the navigation items change); the status line says "Group N of 12 · <name>";
 * - read back: each section's data-probes lists "element id:CSS property" pairs; when its group is shown the host reads them
 *   with getComputedStyle and writes them into the read-back box at the bottom;
 * - interaction: the motion group toggles the "on" class of #trStage (the transitions run to the new values and back) and the
 *   "paused" class of #animStage (animation-play-state); the units group's slider writes the container's inline width (20% to
 *   100%), so calc() / clamp() / min() follow it and the read-back box reads their widths again;
 * - the button at the top right switches between the dark and the light theme.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

static const char* const k_groups[] = {"selectors", "box",     "position",   "text",   "background", "flexbox",
                                       "grid",      "effects", "transforms", "motion", "colors",     "units"};
#define KX_GROUP_COUNT ((int)(sizeof k_groups / sizeof k_groups[0]))
#define KX_DOT "\xC2\xB7" /* U+00B7 */

static KuiDocument* g_doc;
static int g_current;

/* getComputedStyle(el).getPropertyValue(property), trimmed; "(missing)" when there is no such element. */
static void computed(const char* id, const char* property, char* buf, size_t capacity) {
    KuiElement* element = kuex_by_id(g_doc, id);
    size_t length = 0;
    size_t start = 0;
    size_t end;
    buf[0] = '\0';
    if (!element) {
        snprintf(buf, capacity, "(missing)");
        return;
    }
    if (kui_element_get_computed_style_value(element, property, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(element);
    while (buf[start] == ' ' || buf[start] == '\t' || buf[start] == '\r' || buf[start] == '\n') ++start;
    end = strlen(buf);
    while (end > start && (buf[end - 1] == ' ' || buf[end - 1] == '\t' || buf[end - 1] == '\r' || buf[end - 1] == '\n')) --end;
    memmove(buf, buf + start, end - start);
    buf[end - start] = '\0';
}

/* The read-back box: the current section's data-probes is a space-separated list of "id:property"; one line
 * "#id property: value" each. */
static void refresh_readout(void) {
    char section_id[32];
    char probes[512];
    char text[2048];
    char value[256];
    const char* cursor = probes;
    snprintf(section_id, sizeof section_id, "sec-%s", k_groups[g_current]);
    kuex_get_attr(g_doc, section_id, "data-probes", probes, sizeof probes);
    text[0] = '\0';
    while (*cursor) {
        const char* end = strchr(cursor, ' ');
        size_t length = end ? (size_t)(end - cursor) : strlen(cursor);
        char probe[128];
        char* colon;
        if (length > 0 && length < sizeof probe) {
            memcpy(probe, cursor, length);
            probe[length] = '\0';
            colon = strchr(probe, ':');
            if (colon) {
                size_t used = strlen(text);
                *colon = '\0';
                computed(probe, colon + 1, value, sizeof value);
                snprintf(text + used, sizeof text - used, "%s#%s %s: %s", used ? "\n" : "", probe, colon + 1, value);
            }
        }
        cursor += length;
        while (*cursor == ' ') ++cursor;
    }
    kuex_set_text(g_doc, "readout", text);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) (void)kui_element_set_attribute(element, "disabled", 0, "", 0);
    else (void)kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static void show_group(int index) {
    char id[32];
    char title[128];
    char status[192];
    int i;
    if (index < 0 || index >= KX_GROUP_COUNT) return;
    g_current = index;
    for (i = 0; i < KX_GROUP_COUNT; ++i) {
        const int on = i == index;
        snprintf(id, sizeof id, "nav-%s", k_groups[i]);
        kuex_set_class(g_doc, id, on ? "nav-item active" : "nav-item");
        snprintf(id, sizeof id, "sec-%s", k_groups[i]);
        kuex_set_class(g_doc, id, on ? "feature kx-card" : "feature kx-card kx-hidden");
    }
    snprintf(id, sizeof id, "sec-%s", k_groups[index]);
    kuex_get_attr(g_doc, id, "data-title", title, sizeof title);
    snprintf(status, sizeof status, "Group %d of %d " KX_DOT " %s", index + 1, KX_GROUP_COUNT, title);
    kuex_set_text(g_doc, "status", status);
    set_disabled("prevBtn", index == 0);
    set_disabled("nextBtn", index == KX_GROUP_COUNT - 1);
    refresh_readout();
}

/* Toggles `extra` on an element whose class is either `base` or `base extra`; returns whether it is on afterwards. */
static int toggle_class(const char* id, const char* base, const char* extra) {
    char current[64];
    char next[64];
    int on;
    kuex_get_attr(g_doc, id, "class", current, sizeof current);
    on = strcmp(current, base) == 0;
    if (on) snprintf(next, sizeof next, "%s %s", base, extra);
    else snprintf(next, sizeof next, "%s", base);
    kuex_set_class(g_doc, id, next);
    return on;
}

/* The navigation buttons get the group's index in k_groups through user_data. */
static void on_nav(KuiEvent* event, void* user_data) {
    (void)event;
    show_group((int)(intptr_t)user_data);
}

static void on_prev(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_group(g_current - 1);
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_group(g_current + 1);
}

/* Transitions: once the class changes, the three transitions (transform / background-color / width) run to the new values. */
static void on_transitions(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_text(g_doc, "trToggle", toggle_class("trStage", "track", "on") ? "Reverse transitions" : "Play transitions");
}

/* Animations: the paused class sets animation-play-state: paused, they stop on the current frame; clicking again resumes. */
static void on_animations(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_set_text(g_doc, "animToggle", toggle_class("animStage", "track", "paused") ? "Resume animations" : "Pause animations");
    refresh_readout();
}

/* Units: the slider's value (20 to 100) becomes the container's inline width in percent. */
static void on_width(KuiEvent* event, void* user_data) {
    char value[16];
    char text[24];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "widthRange", value, sizeof value);
    snprintf(text, sizeof text, "%s%%", value);
    kuex_set_style(g_doc, "unitsStage", "width", text);
    kuex_set_text(g_doc, "widthText", text);
    refresh_readout();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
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
    char id[32];
    int i;
    g_doc = host->document;
    for (i = 0; i < KX_GROUP_COUNT; ++i) {
        snprintf(id, sizeof id, "nav-%s", k_groups[i]);
        if (kuex_on(g_doc, id, "click", on_nav, (void*)(intptr_t)i)) return 1;
    }
    if (kuex_on(g_doc, "prevBtn", "click", on_prev, NULL)) return 1;
    if (kuex_on(g_doc, "nextBtn", "click", on_next, NULL)) return 1;
    if (kuex_on(g_doc, "trToggle", "click", on_transitions, NULL)) return 1;
    if (kuex_on(g_doc, "animToggle", "click", on_animations, NULL)) return 1;
    if (kuex_on(g_doc, "widthRange", "input", on_width, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;
    show_group(0);
    return 0;
}

static const KuiCExampleSpec k_example = {
    "kui_css_feature_demo",
    "KUI — CSS Feature Demo",
    800, 600,
    0,
    "apps/css_feature_demo/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
