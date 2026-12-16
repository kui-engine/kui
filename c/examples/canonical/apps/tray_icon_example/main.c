/* apps/tray_icon_example (C version). Same page (examples/apps/tray_icon_example/page.html, shared by every language) and the
 * same host logic as the C++ master (main.cpp next to that page): a system tray icon with a tooltip, a right-click menu,
 * balloons and the four tray events; the first close of the window hides it to the tray.
 *
 * The tray icon uses the application icon; its tooltip cycles through three texts and the icon can be hidden and shown. The
 * "Tray icon" card reads the tray (installed, icon shown) and the window (shown / hidden) back every time something changes.
 * On a desktop without a system tray the icon cannot be created: the page says so, the tray buttons are disabled and the
 * example keeps running. A click on the icon toggles the window, a double-click or a click on a balloon brings it back and
 * focuses it, a right-click opens the menu (the system pops it up); four counters count the events. The four "Tray events"
 * buttons fire the same handler through kui_window_tray_simulate_event. One command table builds both the tray's right-click
 * menu and the same-named buttons on the right of the page. The window's cancelable "close" event is vetoed the first time:
 * the window hides to the tray and a balloon says it is still running; the next close (or Quit) really exits. While the
 * window is visible a toast repeats what happened; the log keeps the newest 10 entries on top, each with the local time.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define KX_EN_DASH "\xE2\x80\x93"  /* U+2013 */
#define KX_EM_DASH "\xE2\x80\x94"  /* U+2014 */
#define KX_ELLIPSIS "\xE2\x80\xA6" /* U+2026 */
#define KX_CHECK "\xE2\x9C\x93"    /* U+2713 */

#define KX_MAX_LOG 10

static const char* const k_tooltips[3] = {"KUI Tray Icon Example " KX_EM_DASH " Idle",
                                          "KUI Tray Icon Example " KX_EM_DASH " Syncing" KX_ELLIPSIS,
                                          "KUI Tray Icon Example " KX_EM_DASH " All done " KX_CHECK};
static const char* const k_tooltip_labels[3] = {"Idle", "Busy", "OK"};

static KuiDocument* g_doc;
static KuiWindow* g_window;
static int g_tray_installed;
static int g_icon_shown = 1;
static int g_close_hinted; /* the first close already hid to the tray; the next one really exits */
static int g_tooltip;
static int g_counts[4]; /* click / double-click / right-click / balloon click */

/* Local wall-clock time as "HH:MM:SS.mmm". */
static void time_stamp(char* out, size_t capacity) {
#ifdef _WIN32
    SYSTEMTIME now;
    GetLocalTime(&now);
    snprintf(out, capacity, "%02d:%02d:%02d.%03d", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
#else
    struct timespec now;
    struct tm local;
    clock_gettime(CLOCK_REALTIME, &now);
    localtime_r(&now.tv_sec, &local);
    snprintf(out, capacity, "%02d:%02d:%02d.%03d", local.tm_hour, local.tm_min, local.tm_sec,
             (int)(now.tv_nsec / 1000000L));
#endif
}

/* Log: the new entry goes on top, beyond 10 entries the oldest is removed. */
static void log_line(const char* message) {
    KuiElement* list = kuex_by_id(g_doc, "log");
    KuiElement* item;
    KuiElement* first = NULL;
    char stamp[32];
    char line[256];
    size_t count = 0;
    if (!list) return;
    time_stamp(stamp, sizeof stamp);
    snprintf(line, sizeof line, "%s  %s", stamp, message);
    item = kuex_make_element(g_doc, "li", line, NULL);
    if (item) {
        (void)kui_element_first_child(list, &first); /* NULL when the list is empty: insert_before then appends */
        (void)kui_element_insert_before(list, item, first);
        if (first) kui_element_release(first);
        kui_element_release(item);
    }
    while (kui_element_child_count(list, &count) == KUI_OK && count > KX_MAX_LOG) {
        KuiElement* last = NULL;
        if (kui_element_last_child(list, &last) != KUI_OK || !last) break;
        (void)kui_element_remove_child(list, last);
        kui_element_release(last);
    }
    kui_element_release(list);
}

static int window_visible(void) {
    int visible = 0;
    (void)kui_window_is_visible(g_window, &visible);
    return visible;
}

/* The "Tray icon" card: what the tray and the window are right now. */
static void read_state(void) {
    int active = 0;
    int icon_visible = 0;
    KuiElement* item;
    (void)kui_window_tray_is_active(g_window, &active);
    if (active) (void)kui_window_tray_is_visible(g_window, &icon_visible);
    kuex_set_text(g_doc, "trayActive", active ? "Yes" : "No " KX_EM_DASH " this desktop has no system tray");
    kuex_set_text(g_doc, "trayVisible", !active ? KX_EN_DASH : (icon_visible ? "Shown" : "Hidden"));
    kuex_set_text(g_doc, "tooltipText", k_tooltip_labels[g_tooltip]);
    kuex_set_text(g_doc, "menuState", g_tray_installed ? "6 commands" : KX_EN_DASH);
    kuex_set_text(g_doc, "windowState", window_visible() ? "Shown" : "Hidden");
    item = kuex_by_id(g_doc, "trayActive");
    if (item) {
        (void)kui_element_set_attribute(item, "class", 0, active ? "" : "off", 0);
        kui_element_release(item);
    }
}

static void toast_if_visible(KuiCToastLevel level, const char* message) {
    KuiCToastOptions options;
    if (!window_visible()) return;
    memset(&options, 0, sizeof options);
    options.message = message;
    options.level = level;
    options.position = "bottom-left";
    options.duration_ms = 2500;
    (void)kui_document_show_toast(g_doc, &options, NULL);
}

static void show_window(void) {
    (void)kui_window_show(g_window);
    (void)kui_window_focus(g_window);
    read_state();
}

static void hide_window(void) {
    (void)kui_window_hide(g_window);
    read_state();
}

static void bump_counter(int index, const char* id) {
    char text[16];
    snprintf(text, sizeof text, "%d", ++g_counts[index]);
    kuex_set_text(g_doc, id, text);
}

/* ---- Tray events (the real tray and kui_window_tray_simulate_event come through the same handler) ---- */
static void on_tray_event(KuiCTrayEvent event, void* user_data) {
    (void)user_data;
    switch (event) {
        case KUI_C_TRAY_CLICK:
            bump_counter(0, "cntClick");
            log_line("[tray] click");
            toast_if_visible(KUI_C_TOAST_INFO, "Tray: click");
            if (window_visible()) hide_window();
            else show_window();
            break;
        case KUI_C_TRAY_DOUBLE_CLICK:
            bump_counter(1, "cntDouble");
            log_line("[tray] double-click");
            show_window();
            toast_if_visible(KUI_C_TOAST_SUCCESS, "Window restored");
            break;
        case KUI_C_TRAY_RIGHT_CLICK:
            bump_counter(2, "cntRight");
            log_line("[tray] right-click");
            break;
        case KUI_C_TRAY_BALLOON_CLICK:
            bump_counter(3, "cntBalloon");
            log_line("[tray] balloon click");
            show_window();
            toast_if_visible(KUI_C_TOAST_INFO, "Balloon clicked");
            break;
    }
}

/* ---- Menu commands (shared by the tray's right-click menu and the buttons on the right of the page) ---- */
static void cmd_toggle_window(void) {
    if (window_visible()) {
        log_line("[menu] hide window");
        hide_window();
    } else {
        log_line("[menu] show window");
        show_window();
    }
}

static void cmd_balloon(int icon_type, const char* title, const char* body) {
    char line[128];
    snprintf(line, sizeof line, "[menu] balloon: %s", title);
    log_line(line);
    (void)kui_window_tray_show_balloon(g_window, title, 0, body, 0, icon_type, 4000);
}

static void cmd_info(void) { cmd_balloon(1, "Info", "Hello from the system tray."); }
static void cmd_warn(void) { cmd_balloon(2, "Warning", "Something may need attention."); }
static void cmd_error(void) { cmd_balloon(3, "Error", "An example error has occurred."); }

static void cmd_about(void) {
    log_line("[menu] about");
    (void)kui_window_tray_show_balloon(g_window, "About Tray Icon Example", 0,
                                       "A KUI system tray icon: tooltip, context menu, balloons.", 0, 1, 5000);
}

static void cmd_quit(void) {
    log_line("[menu] quit");
    (void)kui_window_tray_destroy(g_window);
    (void)kui_window_close(g_window);
    (void)kui_platform_quit(0);
}

typedef struct Command {
    const char* button_id; /* the same-named button on the page; NULL = separator */
    const char* label;
    void (*run)(void);
} Command;

static const Command k_commands[] = {
    {"menuToggle", "Show / Hide Window", cmd_toggle_window},
    {NULL, NULL, NULL},
    {"menuInfo", "Send Info Balloon", cmd_info},
    {"menuWarn", "Send Warning Balloon", cmd_warn},
    {"menuError", "Send Error Balloon", cmd_error},
    {NULL, NULL, NULL},
    {"menuAbout", "About" KX_ELLIPSIS, cmd_about},
    {NULL, NULL, NULL},
    {"menuQuit", "Quit", cmd_quit},
};
#define KX_COMMAND_COUNT (sizeof k_commands / sizeof k_commands[0])

/* Tray menu items carry their index in k_commands plus one as the id. */
static void on_tray_menu(uint32_t id, void* user_data) {
    (void)user_data;
    if (id >= 1 && id <= KX_COMMAND_COUNT && k_commands[id - 1].run) k_commands[id - 1].run();
}

/* Page buttons get the command through user_data. */
static void on_command_button(KuiEvent* event, void* user_data) {
    (void)event;
    ((const Command*)user_data)->run();
}

static int install_tray(void) {
    KuiCMenuItem items[KX_COMMAND_COUNT];
    size_t i;
    if (kui_window_tray_create(g_window, "", 0, k_tooltips[0], 0, 1) != KUI_OK) return 0; /* "" = application icon */
    (void)kui_window_tray_set_event_callback(g_window, on_tray_event, NULL);
    memset(items, 0, sizeof items);
    for (i = 0; i < KX_COMMAND_COUNT; ++i) {
        if (!k_commands[i].button_id) {
            items[i].separator = 1;
        } else {
            items[i].text = k_commands[i].label;
            items[i].id = (uint32_t)(i + 1);
        }
    }
    (void)kui_window_tray_set_context_menu(g_window, items, KX_COMMAND_COUNT, on_tray_menu, NULL);
    return 1;
}

/* ---- Page buttons ---- */
static void on_tooltip(KuiEvent* event, void* user_data) {
    char line[64];
    (void)event;
    (void)user_data;
    g_tooltip = (g_tooltip + 1) % 3;
    (void)kui_window_tray_set_tooltip(g_window, k_tooltips[g_tooltip], 0);
    snprintf(line, sizeof line, "[ui] tooltip: %s", k_tooltip_labels[g_tooltip]);
    log_line(line);
    read_state();
}

static void on_icon(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_icon_shown = !g_icon_shown;
    (void)kui_window_tray_set_visible(g_window, g_icon_shown);
    kuex_set_text(g_doc, "btnIcon", g_icon_shown ? "Hide icon" : "Show icon");
    log_line(g_icon_shown ? "[ui] icon shown" : "[ui] icon hidden");
    read_state();
}

static void on_hide(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    log_line("[ui] hidden to tray");
    hide_window();
}

/* The four "Tray events" buttons get the event through user_data. */
static void on_simulate(KuiEvent* event, void* user_data) {
    (void)event;
    (void)kui_window_tray_simulate_event(g_window, (KuiCTrayEvent)(intptr_t)user_data);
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
        (void)kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
        kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
    }
    kui_element_release(root);
}

/* Close request (the title bar's X, Alt+F4, the task bar): the first one is vetoed, the window hides to the tray and a
 * balloon says so; the next one really exits. Without a tray nothing is vetoed. */
static void on_close(KuiEvent* event, void* user_data) {
    (void)user_data;
    if (g_tray_installed && !g_close_hinted) {
        g_close_hinted = 1;
        (void)kui_event_prevent_default(event);
        log_line("[close] hidden to tray");
        hide_window();
        (void)kui_window_tray_show_balloon(g_window, "Still running", 0,
                                           "Tray Icon Example is in the system tray. Double-click the icon to bring it back, "
                                           "or right-click for Quit.",
                                           0, 1, 5000);
        return;
    }
    if (g_tray_installed) (void)kui_window_tray_destroy(g_window);
}

static int ready(const KuiCExampleHost* host) {
    static const char* const k_tray_buttons[] = {"btnTooltip", "btnIcon",   "btnHide",  "simClick",
                                                 "simDouble",  "simRight",  "simBalloon", "menuInfo",
                                                 "menuWarn",   "menuError", "menuAbout"};
    size_t i;
    g_doc = host->document;
    g_window = host->window;

    g_tray_installed = install_tray();
    if (g_tray_installed) {
        log_line("[init] tray icon installed");
    } else {
        fprintf(stderr, "[tray_icon_example] failed to register the tray icon - this desktop may have no system tray.\n");
        log_line("[init] no system tray on this desktop");
        for (i = 0; i < sizeof k_tray_buttons / sizeof k_tray_buttons[0]; ++i) {
            KuiElement* button = kuex_by_id(g_doc, k_tray_buttons[i]);
            if (!button) continue;
            (void)kui_element_set_attribute(button, "disabled", 0, "", 0);
            kui_element_release(button);
        }
    }

    if (kuex_on(g_doc, "btnTooltip", "click", on_tooltip, NULL)) return 1;
    if (kuex_on(g_doc, "btnIcon", "click", on_icon, NULL)) return 1;
    if (kuex_on(g_doc, "btnHide", "click", on_hide, NULL)) return 1;
    if (kuex_on(g_doc, "simClick", "click", on_simulate, (void*)(intptr_t)KUI_C_TRAY_CLICK)) return 1;
    if (kuex_on(g_doc, "simDouble", "click", on_simulate, (void*)(intptr_t)KUI_C_TRAY_DOUBLE_CLICK)) return 1;
    if (kuex_on(g_doc, "simRight", "click", on_simulate, (void*)(intptr_t)KUI_C_TRAY_RIGHT_CLICK)) return 1;
    if (kuex_on(g_doc, "simBalloon", "click", on_simulate, (void*)(intptr_t)KUI_C_TRAY_BALLOON_CLICK)) return 1;
    for (i = 0; i < KX_COMMAND_COUNT; ++i) {
        if (!k_commands[i].button_id) continue;
        if (kuex_on(g_doc, k_commands[i].button_id, "click", on_command_button, (void*)&k_commands[i])) return 1;
    }
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    if (kui_window_add_event_listener(g_window, "close", 0, on_close, NULL, 0, NULL) != KUI_OK) return 1;

    read_state();
    log_line("[init] ready");
    return 0;
}

static const KuiCExampleSpec k_example = {
    "kui_tray_icon_example",
    "KUI " KX_EM_DASH " Tray Icon Example",
    800, 600,
    0,
    "apps/tray_icon_example/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
