/* apps/scrollbar_overlay_demo (C version). Same page (examples/apps/scrollbar_overlay_demo/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): does the scrollbar take layout space, and
 * how to scroll from code.
 *
 * The five boxes on the left: -kui-scrollbar-overlay: overlay (the 8 px scrollbar floats over the content, which keeps its full
 * width), auto (the scrollbar reserves 8 px, the content gets narrower - the default for ordinary elements), a runtime switch
 * (the host flips the inline -kui-scrollbar-overlay between the two), a flex column with overflow:auto (reserves too) and
 * scrollbar-gutter: stable (reserves even when the content does not overflow). The line under each box is what the host reads
 * back, clientWidth and offsetWidth: the width the scrollbar takes = offsetWidth - clientWidth - the two borders (clientLeft * 2).
 * After a switch the width read back changes, and the tag says "overlays content" or "reserves N px" from that reading, not from
 * the switch's state. A window resize changes the box widths, so the readings are refreshed from the onResize callback too.
 *
 * The scroll zone on the right: Top / Bottom / Go to row N call the scroll-position setter (with scroll-behavior: smooth on it
 * animates there, with the checkbox off it lands at once); Fling starts an inertial scroll at the speed the slider gives. The
 * reading (scrollTop, the largest scroll offset, the first visible row) is refreshed from every scroll event.
 *
 * A fling needs a small timer: the engine's inertial scroll does not keep the window producing frames by itself (it only takes a
 * step when something else wakes the window), so a 16 ms timer refreshes the reading and rewrites the message text on every tick,
 * which keeps the window drawing until the momentum is over. The timer stops itself after 15 ticks (about 0.25 s) without the
 * scroll offset changing.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_ROW_HEIGHT 26
#define KX_ROW_COUNT 30
#define KX_FLING_TICK_MS 16
#define KX_FLING_IDLE_TICKS 15
#define KX_TEXT_CAP 128
#define KX_LABEL_CAP 64
#define KX_DOT "\xC2\xB7" /* U+00B7 */

static KuiDocument* g_doc;
static int g_overlay = 1;
/* The fling's reading timer (see start_fling_watch); 0 = not running. */
static KuiTimerId g_fling_timer;
static int g_fling_last_top = -1;
static int g_fling_idle_ticks;
static int g_fling_ticks;
static char g_fling_label[KX_LABEL_CAP];

/* Rounded to a whole number, halves away from zero. */
static int round_px(float value) {
    return (int)(value < 0 ? value - 0.5f : value + 0.5f);
}

/* Width the scrollbar takes from the box (whole px) = offsetWidth - clientWidth - 2 * clientLeft; the box's clientWidth
 * comes back through out_client_width when it is not NULL. */
static int measure_box(KuiElement* box, int* out_client_width) {
    float client_left = 0.0f;
    float client_width = 0.0f;
    float offset_width = 0.0f;
    (void)kui_element_get_client_metrics(box, &client_left, NULL, &client_width, NULL);
    (void)kui_element_get_offset_metrics(box, NULL, NULL, &offset_width, NULL);
    if (out_client_width) *out_client_width = round_px(client_width);
    return round_px(offset_width - client_width - 2.0f * client_left);
}

static void read_box(const char* box_id, const char* read_id) {
    KuiElement* box = kuex_by_id(g_doc, box_id);
    char text[KX_TEXT_CAP];
    int client_width = 0;
    int bar;
    if (!box) return;
    bar = measure_box(box, &client_width);
    kui_element_release(box);
    snprintf(text, sizeof text, "clientWidth %d\nscrollbar %d px", client_width, bar);
    kuex_set_text(g_doc, read_id, text);
}

static void refresh_boxes(void) {
    KuiElement* toggle;
    read_box("boxOverlay", "readOverlay");
    read_box("boxAuto", "readAuto");
    read_box("boxToggle", "readToggle");
    read_box("boxFlex", "readFlex");
    read_box("boxGutter", "readGutter");

    /* The runtime-switch box: the tag follows the width read back, not the switch's state. */
    toggle = kuex_by_id(g_doc, "boxToggle");
    if (toggle) {
        const int bar = measure_box(toggle, NULL);
        kui_element_release(toggle);
        if (bar == 0) {
            kuex_set_text(g_doc, "toggleState", "Scrollbar overlays content");
            kuex_set_class(g_doc, "toggleState", "kx-tag kx-tag-accent");
        } else {
            char text[KX_TEXT_CAP];
            snprintf(text, sizeof text, "Scrollbar reserves %d px", bar);
            kuex_set_text(g_doc, "toggleState", text);
            kuex_set_class(g_doc, "toggleState", "kx-tag kx-tag-warning");
        }
    }
}

/* scrollTop and the largest scroll offset (scrollHeight - clientHeight) of the zone, whole px; 0 when the page has no #zone. */
static int read_zone(int* out_top, int* out_max) {
    KuiElement* zone = kuex_by_id(g_doc, "zone");
    float scroll_top = 0.0f;
    float scroll_height = 0.0f;
    float client_height = 0.0f;
    if (!zone) return 0;
    (void)kui_element_get_scroll_metrics(zone, NULL, &scroll_top, NULL, &scroll_height);
    (void)kui_element_get_client_metrics(zone, NULL, NULL, NULL, &client_height);
    kui_element_release(zone);
    *out_top = round_px(scroll_top);
    *out_max = round_px(scroll_height - client_height);
    return 1;
}

static void refresh_zone(void) {
    char text[KX_TEXT_CAP];
    int top = 0;
    int max = 0;
    if (!read_zone(&top, &max)) return;
    snprintf(text, sizeof text, "top %d of %d " KX_DOT " row %d", top, max, top / KX_ROW_HEIGHT + 1);
    kuex_set_text(g_doc, "readZone", text);
}

/* One tick of the fling's timer: refresh the reading and the "tick N" message; after 15 ticks in a row with the same scroll
 * offset the timer clears itself and the message says "stopped". */
static void on_fling_tick(void* user_data) {
    char text[KX_TEXT_CAP];
    int top = 0;
    int max = 0;
    (void)user_data;
    refresh_zone();
    ++g_fling_ticks;
    (void)read_zone(&top, &max);
    g_fling_idle_ticks = top == g_fling_last_top ? g_fling_idle_ticks + 1 : 0;
    g_fling_last_top = top;
    if (g_fling_idle_ticks >= KX_FLING_IDLE_TICKS) {
        (void)kui_platform_clear_timer(g_fling_timer);
        g_fling_timer = 0;
        snprintf(text, sizeof text, "%s " KX_DOT " stopped", g_fling_label);
    } else {
        snprintf(text, sizeof text, "%s " KX_DOT " tick %d", g_fling_label, g_fling_ticks);
    }
    kuex_set_text(g_doc, "zoneMsg", text);
}

/* Starts (or restarts the counting of) the fling's reading timer; a timer that is already running is kept. */
static void start_fling_watch(const char* label) {
    KuiTimerId id = 0;
    snprintf(g_fling_label, sizeof g_fling_label, "%s", label);
    g_fling_last_top = -1;
    g_fling_idle_ticks = 0;
    g_fling_ticks = 0;
    if (g_fling_timer != 0) return;
    if (kui_platform_set_interval(on_fling_tick, NULL, KX_FLING_TICK_MS, &id) == KUI_OK) g_fling_timer = id;
}

/* The slider holds 1..6, the speed is the value / 2 px/ms; a value that does not parse counts as 3. */
static int speed_halves(void) {
    char text[KX_LABEL_CAP];
    char* end = NULL;
    long value;
    kuex_get_value(g_doc, "speed", text, sizeof text);
    value = strtol(text, &end, 10);
    if (end == text) value = 3;
    return value < 1 ? 1 : value > 6 ? 6 : (int)value;
}

/* The speed with one decimal, written from integers. */
static void speed_text(int halves, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%d%s px/ms", halves / 2, halves % 2 ? ".5" : ".0");
}

/* The "row" box accepts a whole number from 1 to 30 only (blanks around it are ignored); anything else gives 0. */
static int parse_row(const char* text) {
    const char* first = text;
    const char* end;
    int row = 0;
    while (*first == ' ') ++first;
    if (*first == '\0') return 0;
    end = first + strlen(first);
    while (end > first && end[-1] == ' ') --end;
    for (; first < end; ++first) {
        if (*first < '0' || *first > '9') return 0;
        row = row * 10 + (*first - '0');
        if (row > 1000) return 0;
    }
    return row >= 1 && row <= KX_ROW_COUNT ? row : 0;
}

/* The checkbox's live state (what the user just did). */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    return checked;
}

static void scroll_zone_to(float top) {
    KuiElement* zone = kuex_by_id(g_doc, "zone");
    if (!zone) return;
    (void)kui_element_set_scroll_position(zone, 0.0f, top);
    kui_element_release(zone);
}

static void on_toggle(KuiEvent* event, void* user_data) {
    const char* mode;
    (void)event;
    (void)user_data;
    g_overlay = !g_overlay;
    mode = g_overlay ? "overlay" : "auto";
    kuex_set_style(g_doc, "boxToggle", "-kui-scrollbar-overlay", mode);
    {
        char text[KX_LABEL_CAP];
        snprintf(text, sizeof text, "runtime: %s", mode);
        kuex_set_text(g_doc, "toggleCap", text);
    }
    kuex_set_text(g_doc, "toggleBtn", g_overlay ? "Switch to auto" : "Switch to overlay");
    refresh_boxes();
}

static void on_zone_scroll(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh_zone();
}

static void on_top(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    scroll_zone_to(0.0f);
    kuex_set_text(g_doc, "zoneMsg", "Scrolled to the top");
    refresh_zone();
}

static void on_bottom(KuiEvent* event, void* user_data) {
    KuiElement* zone = kuex_by_id(g_doc, "zone");
    float scroll_height = 0.0f;
    (void)event;
    (void)user_data;
    if (zone) {
        (void)kui_element_get_scroll_metrics(zone, NULL, NULL, NULL, &scroll_height);
        kui_element_release(zone);
    }
    scroll_zone_to(scroll_height);
    kuex_set_text(g_doc, "zoneMsg", "Scrolled to the bottom");
    refresh_zone();
}

static void on_go(KuiEvent* event, void* user_data) {
    KuiElement* input = kuex_by_id(g_doc, "rowInput");
    char* text = kuex_value_dup(input);
    int row;
    (void)event;
    (void)user_data;
    row = parse_row(text ? text : "");
    free(text);
    if (input) kui_element_release(input);
    if (row == 0) {
        kuex_set_text(g_doc, "zoneMsg", "Enter a row from 1 to 30");
        return;
    }
    scroll_zone_to((float)((row - 1) * KX_ROW_HEIGHT));
    {
        char message[KX_LABEL_CAP];
        snprintf(message, sizeof message, "Scrolled to row %d", row);
        kuex_set_text(g_doc, "zoneMsg", message);
    }
    refresh_zone();
}

static void on_smooth(KuiEvent* event, void* user_data) {
    const int smooth = control_checked("smoothBox");
    (void)event;
    (void)user_data;
    kuex_set_class(g_doc, "zone", smooth ? "zone smooth" : "zone");
    kuex_set_text(g_doc, "zoneMsg", smooth ? "Smooth scrolling is on" : "Smooth scrolling is off");
}

static void on_speed_input(KuiEvent* event, void* user_data) {
    char text[KX_LABEL_CAP];
    (void)event;
    (void)user_data;
    speed_text(speed_halves(), text, sizeof text);
    kuex_set_text(g_doc, "speedRead", text);
}

static void on_fling(KuiEvent* event, void* user_data) {
    const int halves = speed_halves();
    KuiElement* zone = kuex_by_id(g_doc, "zone");
    char speed[KX_LABEL_CAP];
    char label[KX_LABEL_CAP];
    (void)event;
    (void)user_data;
    if (zone) {
        (void)kui_element_start_momentum_scroll(zone, 0.0f, (float)halves * 0.5f);
        kui_element_release(zone);
    }
    speed_text(halves, speed, sizeof speed);
    snprintf(label, sizeof label, "Fling at %s", speed);
    kuex_set_text(g_doc, "zoneMsg", label);
    start_fling_watch(label);
}

/* A window resize makes the boxes wider or narrower; the readings follow. */
static void on_resize(uint32_t width, uint32_t height, void* user_data) {
    (void)width;
    (void)height;
    (void)user_data;
    refresh_boxes();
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
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;

    /* The runtime-switch box starts at overlay (an inline style; the switch rewrites the same inline property). */
    kuex_set_style(g_doc, "boxToggle", "-kui-scrollbar-overlay", "overlay");
    refresh_boxes();
    refresh_zone();

    if (kuex_on(g_doc, "toggleBtn", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "zone", "scroll", on_zone_scroll, NULL)) return 1;
    if (kuex_on(g_doc, "topBtn", "click", on_top, NULL)) return 1;
    if (kuex_on(g_doc, "bottomBtn", "click", on_bottom, NULL)) return 1;
    if (kuex_on(g_doc, "goBtn", "click", on_go, NULL)) return 1;
    if (kuex_on(g_doc, "smoothBox", "change", on_smooth, NULL)) return 1;
    if (kuex_on(g_doc, "speed", "input", on_speed_input, NULL)) return 1;
    if (kuex_on(g_doc, "flingBtn", "click", on_fling, NULL)) return 1;
    if (kui_window_on_resize(host->window, on_resize, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_scrollbar_overlay_demo",
    "KUI — Scrollbar Overlay Demo",
    800, 600,
    0,
    "apps/scrollbar_overlay_demo/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
