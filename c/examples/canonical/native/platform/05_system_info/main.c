/* native/platform/05_system_info (C version). Same page (examples/native/platform/05_system_info/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the facts the platform can tell the
 * application are put on the page - the operating system (name + version), the KUI version, the window (title, CSS size,
 * screen position, state, DPR), the primary display (name, logical resolution, physical resolution, scale, number of displays;
 * the primary display comes from kui_platform_get_primary_monitor and kui_platform_get_primary_monitor_name) and the
 * "All displays" table (one row per display: name, position, size, scale, primary or not). The page holds no hard-coded
 * hardware or version value: the host asks the platform at run time. Every value is written with textContent and the table is
 * built element by element (createElement + appendChild), so a value that contains < or & is shown as text and never parsed
 * as markup (the test sets the window title to marked-up text and refreshes, and checks it is displayed as it is). Refresh,
 * and the window getting focus again (most likely the display settings were just changed), ask the platform again; the page
 * says how many times that happened. Every rounding goes through a double and rounds half up, so the three languages print
 * the same digits.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_TEXT_CAP 128
#define KX_LABEL_CAP 48
#define KX_TIMES "\xC3\x97" /* U+00D7 */

/* One display: what the platform says about it, and its name (malloc'd, never NULL). */
typedef struct {
    KuiCMonitorInfo info;
    char* name;
} KxMonitor;

/* Which text the two-call reader asks the platform for. */
typedef enum {
    KX_OS_NAME,
    KX_OS_VERSION,
    KX_WINDOW_TITLE,
    KX_MONITOR_NAME,
    KX_PRIMARY_MONITOR_NAME
} KxSource;

static KuiDocument* g_doc;
static KuiWindow* g_window;
static int g_queried;

static KuiStatus read_source(KxSource source, size_t index, KuiCMonitorInfo* monitor, char* buf, size_t capacity,
                             size_t* length) {
    switch (source) {
    case KX_OS_NAME:
        return kui_platform_get_os_name(buf, capacity, length);
    case KX_OS_VERSION:
        return kui_platform_get_os_version(buf, capacity, length);
    case KX_WINDOW_TITLE:
        return kui_window_get_title(g_window, buf, capacity, length);
    case KX_MONITOR_NAME:
        return kui_platform_get_monitor(index, monitor, buf, capacity, length);
    case KX_PRIMARY_MONITOR_NAME:
        return kui_platform_get_primary_monitor_name(buf, capacity, length);
    }
    return KUI_ERR_INVALID_ARG;
}

/* The two-call convention: ask for the length with an empty buffer, then read into a buffer that fits (a window title or a
 * display name can be any length). Returns a malloc'd string, or NULL when the call fails or memory runs out; free() it.
 * For KX_MONITOR_NAME `monitor` receives the display's numbers as well. */
static char* fetch_string(KxSource source, size_t index, KuiCMonitorInfo* monitor) {
    size_t length = 0;
    char* text;
    if (read_source(source, index, monitor, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (read_source(source, index, monitor, text, length + 1, &length) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* Writes a fetched string into element #id (empty when it could not be fetched) and frees it. */
static void set_fetched(const char* id, char* text) {
    kuex_set_text(g_doc, id, text ? text : "");
    free(text);
}

/* Rounds half up to two decimals: double(value) * 100 + 0.5, truncated (1.25 -> "1.25", 2 -> "2.00"). */
static void two_decimals(float value, char* buf, size_t capacity) {
    const double scaled = (double)value * 100.0;
    const int hundredths = (int)(scaled + 0.5);
    const int fraction = hundredths % 100;
    snprintf(buf, capacity, "%d.%s%d", hundredths / 100, fraction < 10 ? "0" : "", fraction);
}

/* "<width> x <height>" with U+00D7, the fractions cut off. */
static void size_text(float width, float height, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%d " KX_TIMES " %d", (int)width, (int)height);
}

/* The scale with two decimals and a trailing U+00D7. */
static void scale_text(float scale, char* buf, size_t capacity) {
    char digits[KX_LABEL_CAP];
    two_decimals(scale, digits, sizeof digits);
    snprintf(buf, capacity, "%s" KX_TIMES, digits);
}

/* Appends one row to #monitors: one td per cell, the text written with textContent. */
static void add_monitor_row(KuiElement* body, const KxMonitor* monitor) {
    KuiElement* row = NULL;
    char position[KX_LABEL_CAP];
    char size[KX_LABEL_CAP];
    char scale[KX_LABEL_CAP];
    const char* cells[5];
    int i;
    if (kui_document_create_element(g_doc, "tr", 0, &row) != KUI_OK || !row) return;
    kui_element_set_class_name(row, monitor->info.is_primary ? "primary" : "", 0);
    snprintf(position, sizeof position, "%d, %d", (int)monitor->info.bounds_x, (int)monitor->info.bounds_y);
    size_text(monitor->info.bounds_width, monitor->info.bounds_height, size, sizeof size);
    scale_text(monitor->info.scale, scale, sizeof scale);
    cells[0] = monitor->name;
    cells[1] = position;
    cells[2] = size;
    cells[3] = scale;
    cells[4] = monitor->info.is_primary ? "Yes" : "-";
    for (i = 0; i < 5; ++i) {
        KuiElement* cell = NULL;
        if (kui_document_create_element(g_doc, "td", 0, &cell) != KUI_OK || !cell) continue;
        kui_element_set_text_content(cell, cells[i], 0);
        kui_element_append_child(row, cell);
        kui_element_release(cell);
    }
    kui_element_append_child(body, row);
    kui_element_release(row);
}

/* "<operating system name> <version>". */
static void write_os_line(void) {
    char* name = fetch_string(KX_OS_NAME, 0, NULL);
    char* version = fetch_string(KX_OS_VERSION, 0, NULL);
    const char* name_text = name ? name : "";
    const char* version_text = version ? version : "";
    const int needed = snprintf(NULL, 0, "%s %s", name_text, version_text);
    char* line = needed >= 0 ? (char*)malloc((size_t)needed + 1) : NULL;
    if (line) {
        snprintf(line, (size_t)needed + 1, "%s %s", name_text, version_text);
        kuex_set_text(g_doc, "osName", line);
        free(line);
    }
    free(name);
    free(version);
}

/* Minimized wins over maximized; anything else is Normal. */
static const char* window_state(void) {
    int flag = 0;
    if (kui_window_is_minimized(g_window, &flag) == KUI_OK && flag) return "Minimized";
    flag = 0;
    if (kui_window_is_maximized(g_window, &flag) == KUI_OK && flag) return "Maximized";
    return "Normal";
}

/* Asks the platform again and writes every value back to the page. */
static void query(void) {
    const KuiVersion version = kui_get_version();
    char text[KX_TEXT_CAP];
    char scale[KX_LABEL_CAP];
    int width = 0;
    int height = 0;
    int x = 0;
    int y = 0;
    float dpr = 1.0f;
    float physical_width = 0.0f;
    float physical_height = 0.0f;
    size_t count = 0;
    size_t loaded = 0;
    size_t i;
    KxMonitor* monitors = NULL;
    KuiCMonitorInfo primary_info;
    char* primary_name = NULL;
    KuiElement* body;

    ++g_queried;
    write_os_line();
    snprintf(text, sizeof text, "%d.%d.%d", version.major, version.minor, version.patch);
    kuex_set_text(g_doc, "kuiVersion", text);

    set_fetched("winTitle", fetch_string(KX_WINDOW_TITLE, 0, NULL));
    if (kui_window_get_size(g_window, &width, &height) != KUI_OK) {
        width = 0;
        height = 0;
    }
    snprintf(text, sizeof text, "%d " KX_TIMES " %d", width, height);
    kuex_set_text(g_doc, "winSize", text);
    if (kui_window_get_position(g_window, &x, &y) != KUI_OK) {
        x = 0;
        y = 0;
    }
    snprintf(text, sizeof text, "%d, %d", x, y);
    kuex_set_text(g_doc, "winPos", text);
    kuex_set_text(g_doc, "winState", window_state());
    if (kui_window_get_device_pixel_ratio(g_window, &dpr) != KUI_OK) dpr = 1.0f;
    two_decimals(dpr, text, sizeof text);
    kuex_set_text(g_doc, "winDpr", text);

    if (kui_platform_get_primary_monitor_physical_size(&physical_width, &physical_height) != KUI_OK) {
        physical_width = 0.0f;
        physical_height = 0.0f;
    }
    if (kui_platform_get_monitor_count(&count) == KUI_OK && count > 0) {
        monitors = (KxMonitor*)calloc(count, sizeof *monitors);
    }
    if (monitors) {
        for (i = 0; i < count; ++i) {
            KxMonitor* slot = &monitors[loaded];
            memset(&slot->info, 0, sizeof slot->info);
            slot->name = fetch_string(KX_MONITOR_NAME, i, &slot->info);
            if (slot->name) ++loaded; /* a display that cannot be read is left out, the slot is reused */
        }
    }
    /* The primary display: kui_platform_get_primary_monitor for the numbers and kui_platform_get_primary_monitor_name for the
     * name. No display at all: a dash. */
    memset(&primary_info, 0, sizeof primary_info);
    if (loaded > 0 && kui_platform_get_primary_monitor(&primary_info) == KUI_OK) {
        primary_name = fetch_string(KX_PRIMARY_MONITOR_NAME, 0, NULL);
    }

    kuex_set_text(g_doc, "priName", primary_name ? primary_name : "-");
    if (primary_name) size_text(primary_info.bounds_width, primary_info.bounds_height, text, sizeof text);
    else snprintf(text, sizeof text, "-");
    kuex_set_text(g_doc, "priLogical", text);
    size_text(physical_width, physical_height, text, sizeof text);
    kuex_set_text(g_doc, "priPhysical", text);
    if (primary_name) scale_text(primary_info.scale, scale, sizeof scale);
    else snprintf(scale, sizeof scale, "-");
    kuex_set_text(g_doc, "priScale", scale);
    snprintf(text, sizeof text, "%lu", (unsigned long)loaded);
    kuex_set_text(g_doc, "monCount", text);

    body = kuex_by_id(g_doc, "monitors");
    if (body) {
        kui_element_set_inner_html(body, "", 0); /* clears the old rows (no run-time value in it) */
        for (i = 0; i < loaded; ++i) add_monitor_row(body, &monitors[i]);
        kui_element_release(body);
    }
    for (i = 0; i < loaded; ++i) free(monitors[i].name);
    free(monitors);
    free(primary_name);

    snprintf(text, sizeof text, "%d", g_queried);
    kuex_set_text(g_doc, "queried", text);
}

static void on_refresh(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    query();
}

/* The window got focus again: the display settings may have changed meanwhile. */
static void on_focus(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    query();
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
    g_window = host->window;
    query();

    if (kuex_on(g_doc, "refreshBtn", "click", on_refresh, NULL)) return 1;
    if (kui_window_add_event_listener(g_window, "focus", 0, on_focus, NULL, 0, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_05_system_info",
    "KUI — System Info",
    800, 600,
    0,
    "native/platform/05_system_info/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
