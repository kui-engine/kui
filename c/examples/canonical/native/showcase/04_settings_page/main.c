/* native/showcase/04_settings_page (C version). Same page (examples/native/showcase/04_settings_page/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): the host owns every setting (8
 * switches / check boxes, 7 drop-downs and 1 volume slider) and each control on the page is a mirror of that state: after
 * every change the host first changes the state and then apply() pushes the whole state back to the page - the switches
 * (buttons with role="switch": aria-checked is the state), the values of the drop-downs, the slider and the check box
 * (set silently, so they do not fire change again), the disabled state of the dependants (Auto-save off disables the
 * interval; Notifications off disables Sound and Digest; Sound or Notifications off disables Volume), the page theme (Dark
 * mode writes data-theme on the root element and the header button follows the same state), the accent colour (writes
 * --kx-accent / --kx-accent-soft into the root's inline style, Blue is the default and drops the override), the font size
 * (Small / Large write --kx-text-md on the root, Medium drops it), Density and Reduce motion (the compact / nomotion classes
 * on #app), the greeting preview of the language, the number next to the volume slider, the number of changes at the bottom
 * of the side bar and the 16-line summary of the current settings in the About panel. Reset all settings restores every
 * default. The side bar switches between the five panels (the hidden attribute); Clear history / Check for updates have
 * their own counters and do not count as changes.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_PANEL_COUNT 5
#define KX_SELECT_COUNT 7
#define KX_NAME_CAP 32
#define KX_SUMMARY_CAP 4096 /* the 16 summary lines are about 1.5 KB */

static const char* const k_interval_values[3] = {"1", "5", "10"};
static const char* const k_interval_labels[3] = {"1 min", "5 min", "10 min"};
static const char* const k_lang_values[3] = {"en", "es", "it"};
static const char* const k_lang_labels[3] = {"English", "Spanish", "Italian"};
static const char* const k_greetings[3] = {"Hello, welcome back!", "Hola, bienvenido de nuevo!", "Ciao, bentornato!"};
static const char* const k_accent_values[4] = {"blue", "green", "orange", "violet"};
static const char* const k_accent_labels[4] = {"Blue", "Green", "Orange", "Violet"};
static const char* const k_accent_colors[4] = {"", "#10b981", "#f97316", "#8b5cf6"}; /* Blue has no override */
static const char* const k_accent_softs[4] = {"", "rgba(16, 185, 129, 0.2)", "rgba(249, 115, 22, 0.2)",
                                              "rgba(139, 92, 246, 0.2)"};
static const char* const k_font_values[3] = {"small", "medium", "large"};
static const char* const k_font_labels[3] = {"Small", "Medium", "Large"};
static const char* const k_font_sizes[3] = {"13px", "", "16px"}; /* Medium has no override */
static const char* const k_density_values[2] = {"comfortable", "compact"};
static const char* const k_density_labels[2] = {"Comfortable", "Compact"};
static const char* const k_digest_values[3] = {"instant", "hourly", "daily"};
static const char* const k_digest_labels[3] = {"Instant", "Hourly", "Daily"};
static const char* const k_retention_values[3] = {"30", "90", "365"};
static const char* const k_retention_labels[3] = {"30 days", "90 days", "1 year"};
static const char* const k_panels[KX_PANEL_COUNT] = {"general", "appearance", "notifications", "privacy", "about"};
static const char* const k_panel_ids[KX_PANEL_COUNT] = {"panelGeneral", "panelAppearance", "panelNotifications",
                                                        "panelPrivacy", "panelAbout"};
static const char* const k_nav_ids[KX_PANEL_COUNT] = {"navGeneral", "navAppearance", "navNotifications", "navPrivacy",
                                                      "navAbout"};

/* The switches and the check box are 0 / 1, the drop-downs are indexes into the tables above. */
typedef struct {
    int email;
    int autosave;
    int dark;
    int motion;
    int notify;
    int sound;
    int analytics;
    int crash;
    int interval;
    int lang;
    int accent;
    int font;
    int density;
    int digest;
    int retention;
    int volume;
} KxSettings;

static const KxSettings k_defaults = {
    1, 1, 1, 0, 1, 1, 0, 1, /* email, autosave, dark, motion, notify, sound, analytics, crash */
    1, 0, 0, 1, 0, 0, 1,    /* interval, lang, accent, font, density, digest, retention */
    60                      /* volume */
};

static KuiDocument* g_doc;
static KxSettings g_s;
static int g_changes;
static int g_clears;
static int g_updates;
static char g_panel[KX_NAME_CAP];

/* One drop-down: its id, the values of its options and the setting that holds the index of the chosen one. */
typedef struct {
    const char* id;
    const char* const* values;
    int count;
    int* field;
} KxSelect;

static const KxSelect k_selects[KX_SELECT_COUNT] = {
    {"selInterval", k_interval_values, 3, &g_s.interval},
    {"selLang", k_lang_values, 3, &g_s.lang},
    {"selAccent", k_accent_values, 4, &g_s.accent},
    {"selFont", k_font_values, 3, &g_s.font},
    {"selDensity", k_density_values, 2, &g_s.density},
    {"selDigest", k_digest_values, 3, &g_s.digest},
    {"selRetention", k_retention_values, 3, &g_s.retention},
};

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(const char* id, const char* name) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    if (disabled) set_attr(id, "disabled", "");
    else remove_attr(id, "disabled");
}

static void set_switch(const char* id, int on) {
    set_attr(id, "aria-checked", on ? "true" : "false");
}

/* Sets a check box (no change event). */
static void set_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_checked(element, checked ? 1 : 0);
    kui_element_release(element);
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

/* The index of `value` in the table; 0 when it is not there. */
static int index_of(const char* const* values, int count, const char* value) {
    int i;
    for (i = 0; i < count; ++i) {
        if (strcmp(value, values[i]) == 0) return i;
    }
    return 0;
}

static const char* on_off(int on) {
    return on ? "on" : "off";
}

/* Appends one line of the summary (every piece is measured by snprintf; when the buffer is full the rest is dropped). */
static void add_kv(char* html, size_t capacity, size_t* used, const char* key, const char* value) {
    int written;
    if (*used >= capacity) return;
    written = snprintf(html + *used, capacity - *used, "<div class=\"kv\"><span class=\"k\">%s</span><span class=\"v\">%s</span></div>",
                       key, value);
    if (written < 0) return;
    if ((size_t)written >= capacity - *used) *used = capacity;
    else *used += (size_t)written;
}

/* Pushes the whole state back to the page. */
static void apply(void) {
    const KxSettings* s = &g_s;
    KuiElement* root = NULL;
    char text[96];
    char classes[48];
    char volume[16];
    char html[KX_SUMMARY_CAP];
    size_t used = 0;

    set_switch("swEmail", s->email);
    set_switch("swAutosave", s->autosave);
    set_switch("swDark", s->dark);
    set_switch("swMotion", s->motion);
    set_switch("swNotify", s->notify);
    set_switch("swSound", s->sound);
    set_switch("swAnalytics", s->analytics);
    set_checked("chkCrash", s->crash);
    snprintf(volume, sizeof volume, "%d", s->volume);
    kuex_set_value(g_doc, "selInterval", k_interval_values[s->interval]);
    kuex_set_value(g_doc, "selLang", k_lang_values[s->lang]);
    kuex_set_value(g_doc, "selAccent", k_accent_values[s->accent]);
    kuex_set_value(g_doc, "selFont", k_font_values[s->font]);
    kuex_set_value(g_doc, "selDensity", k_density_values[s->density]);
    kuex_set_value(g_doc, "selDigest", k_digest_values[s->digest]);
    kuex_set_value(g_doc, "selRetention", k_retention_values[s->retention]);
    kuex_set_value(g_doc, "rngVolume", volume);

    /* The dependants. */
    set_disabled("selInterval", !s->autosave);
    set_disabled("swSound", !s->notify);
    set_disabled("selDigest", !s->notify);
    set_disabled("rngVolume", !s->notify || !s->sound);

    /* Theme, accent colour and font size all live on the root element. */
    if (kui_document_root(g_doc, &root) == KUI_OK && root) {
        kui_element_set_attribute(root, "data-theme", 0, s->dark ? "dark" : "light", 0);
        kuex_set_text(g_doc, "themeBtn", s->dark ? "Light theme" : "Dark theme");
        if (s->accent == 0) {
            kui_element_remove_style_property(root, "--kx-accent", 0);
            kui_element_remove_style_property(root, "--kx-accent-soft", 0);
        } else {
            kui_element_set_style_property(root, "--kx-accent", 0, k_accent_colors[s->accent], 0, 0);
            kui_element_set_style_property(root, "--kx-accent-soft", 0, k_accent_softs[s->accent], 0, 0);
        }
        if (s->font == 1) {
            kui_element_remove_style_property(root, "--kx-text-md", 0);
        } else {
            kui_element_set_style_property(root, "--kx-text-md", 0, k_font_sizes[s->font], 0, 0);
        }
        kui_element_release(root);
    }
    snprintf(classes, sizeof classes, "app kx-card%s%s", s->density == 1 ? " compact" : "", s->motion ? " nomotion" : "");
    kuex_set_class(g_doc, "app", classes);

    snprintf(text, sizeof text, "Greeting preview: %s", k_greetings[s->lang]);
    kuex_set_text(g_doc, "greeting", text);
    snprintf(text, sizeof text, "%d%%", s->volume);
    kuex_set_text(g_doc, "volumeVal", text);
    if (g_changes == 0) snprintf(text, sizeof text, "No changes yet");
    else snprintf(text, sizeof text, "%d %s", g_changes, g_changes == 1 ? "change" : "changes");
    kuex_set_text(g_doc, "changes", text);

    html[0] = '\0';
    add_kv(html, sizeof html, &used, "email", on_off(s->email));
    add_kv(html, sizeof html, &used, "auto-save", on_off(s->autosave));
    add_kv(html, sizeof html, &used, "interval", k_interval_labels[s->interval]);
    add_kv(html, sizeof html, &used, "language", k_lang_labels[s->lang]);
    add_kv(html, sizeof html, &used, "dark mode", on_off(s->dark));
    add_kv(html, sizeof html, &used, "accent", k_accent_labels[s->accent]);
    add_kv(html, sizeof html, &used, "font size", k_font_labels[s->font]);
    add_kv(html, sizeof html, &used, "density", k_density_labels[s->density]);
    add_kv(html, sizeof html, &used, "reduce motion", on_off(s->motion));
    add_kv(html, sizeof html, &used, "notifications", on_off(s->notify));
    add_kv(html, sizeof html, &used, "sound", on_off(s->sound));
    snprintf(text, sizeof text, "%d%%", s->volume);
    add_kv(html, sizeof html, &used, "volume", text);
    add_kv(html, sizeof html, &used, "digest", k_digest_labels[s->digest]);
    add_kv(html, sizeof html, &used, "analytics", on_off(s->analytics));
    add_kv(html, sizeof html, &used, "crash reports", on_off(s->crash));
    add_kv(html, sizeof html, &used, "retention", k_retention_labels[s->retention]);
    kuex_set_inner_html(g_doc, "summary", html);
}

/* The named panel is shown (no hidden attribute), the others are hidden; the side bar button of the shown one is
 * aria-current="page". */
static void show_panel(const char* name) {
    int i;
    snprintf(g_panel, sizeof g_panel, "%s", name);
    for (i = 0; i < KX_PANEL_COUNT; ++i) {
        const int current = strcmp(name, k_panels[i]) == 0;
        if (current) remove_attr(k_panel_ids[i], "hidden");
        else set_attr(k_panel_ids[i], "hidden", "");
        set_attr(k_nav_ids[i], "aria-current", current ? "page" : "false");
    }
}

/* A user change: counts it and draws the page again. */
static void changed(void) {
    ++g_changes;
    apply();
}

/* The switch a data-key names; NULL for an unknown key. */
static int* flag_of(const char* key) {
    if (strcmp(key, "email") == 0) return &g_s.email;
    if (strcmp(key, "autosave") == 0) return &g_s.autosave;
    if (strcmp(key, "dark") == 0) return &g_s.dark;
    if (strcmp(key, "motion") == 0) return &g_s.motion;
    if (strcmp(key, "notify") == 0) return &g_s.notify;
    if (strcmp(key, "sound") == 0) return &g_s.sound;
    if (strcmp(key, "analytics") == 0) return &g_s.analytics;
    return NULL;
}

/* Event delegation: copies the attribute `name` of the target's nearest ancestor (or itself) that matches `selector`.
 * Returns 0 when there is none or it has no such attribute. The handles are released before the caller draws again. */
static int closest_attr(KuiEvent* event, const char* selector, const char* name, char* value, size_t capacity) {
    KuiElement* target = NULL;
    KuiElement* hit = NULL;
    size_t length = 0;
    int has = 0;
    int found = 0;
    if (capacity == 0 || kui_event_get_target(event, &target) != KUI_OK || !target) return 0;
    if (kui_element_closest(target, selector, 0, &hit) == KUI_OK && hit) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit, name, 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit, name, 0, value, capacity, &length) == KUI_OK) {
            value[capacity - 1] = '\0';
            found = 1;
        }
        kui_element_release(hit);
    }
    kui_element_release(target);
    return found;
}

/* A click on the side bar: the nearest .nav-item says which panel to show in data-panel. */
static void on_nav_click(KuiEvent* event, void* user_data) {
    char panel[KX_NAME_CAP];
    (void)user_data;
    if (!closest_attr(event, ".nav-item", "data-panel", panel, sizeof panel)) return;
    show_panel(panel);
}

/* A click inside the panels (event delegation): the nearest button.sw is a switch, its data-key says which setting it flips;
 * a switch without a data-key or a disabled one does nothing. */
static void on_panels_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* button = NULL;
    char key[KX_NAME_CAP];
    size_t length = 0;
    int has_key = 0;
    int disabled = 0;
    int* flag;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    key[0] = '\0';
    if (kui_element_closest(target, "button.sw", 0, &button) == KUI_OK && button) {
        if (kui_element_has_attribute(button, "data-key", 0, &has_key) != KUI_OK) has_key = 0;
        if (has_key && kui_element_get_attribute(button, "data-key", 0, key, sizeof key, &length) != KUI_OK) has_key = 0;
        key[sizeof key - 1] = '\0';
        if (kui_element_has_attribute(button, "disabled", 0, &disabled) != KUI_OK) disabled = 0;
        kui_element_release(button);
    }
    kui_element_release(target);
    if (!has_key || disabled) return;
    flag = flag_of(key);
    if (!flag) return;
    *flag = !*flag;
    changed();
}

/* The header button is the same state as the Dark mode switch. */
static void on_theme_button(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_s.dark = !g_s.dark;
    changed();
}

static void on_crash_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_s.crash = is_checked("chkCrash");
    changed();
}

/* user_data is the drop-down's entry in k_selects; the index of the chosen value goes into the setting (0 when it is not in
 * the table). */
static void on_select_change(KuiEvent* event, void* user_data) {
    const KxSelect* select = (const KxSelect*)user_data;
    char value[KX_NAME_CAP];
    (void)event;
    kuex_get_value(g_doc, select->id, value, sizeof value);
    *select->field = index_of(select->values, select->count, value);
    changed();
}

static void on_volume_input(KuiEvent* event, void* user_data) {
    char value[KX_NAME_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "rngVolume", value, sizeof value);
    g_s.volume = atoi(value);
    changed();
}

/* Clear history and Check for updates only count themselves; they are not settings. */
static void on_clear(KuiEvent* event, void* user_data) {
    char note[KX_NAME_CAP * 2];
    (void)event;
    (void)user_data;
    ++g_clears;
    snprintf(note, sizeof note, "History cleared (%d)", g_clears);
    kuex_set_text(g_doc, "clearNote", note);
}

static void on_update(KuiEvent* event, void* user_data) {
    char note[KX_NAME_CAP * 2];
    (void)event;
    (void)user_data;
    ++g_updates;
    snprintf(note, sizeof note, "Up to date (checked %d %s)", g_updates, g_updates == 1 ? "time" : "times");
    kuex_set_text(g_doc, "updateNote", note);
}

/* Reset: every setting back to its default and the change counter to 0 (the counters of Clear / Update and the shown panel
 * stay). */
static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_s = k_defaults;
    g_changes = 0;
    apply();
}

static int ready(const KuiCExampleHost* host) {
    int i;
    g_doc = host->document;
    g_s = k_defaults;
    apply();
    show_panel("general");
    if (kuex_on(g_doc, "nav", "click", on_nav_click, NULL) || kuex_on(g_doc, "panels", "click", on_panels_click, NULL) ||
        kuex_on(g_doc, "themeBtn", "click", on_theme_button, NULL) ||
        kuex_on(g_doc, "chkCrash", "change", on_crash_change, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_SELECT_COUNT; ++i) {
        if (kuex_on(g_doc, k_selects[i].id, "change", on_select_change, (void*)&k_selects[i])) return 1;
    }
    return kuex_on(g_doc, "rngVolume", "input", on_volume_input, NULL) || kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "updateBtn", "click", on_update, NULL) || kuex_on(g_doc, "resetBtn", "click", on_reset, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_showcase_04_settings_page",
    "KUI — Settings Page",
    800, 600,
    0,
    "native/showcase/04_settings_page/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
