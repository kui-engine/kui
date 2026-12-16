/* native/a11y/04_keyboard_nav (C version). Same page (examples/native/a11y/04_keyboard_nav/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #menu (role=menu, five role=menuitem)
 * uses a roving tabindex - the whole group has one Tab stop (the item with tabindex=0) - and the keydown listener on #menu
 * implements the keyboard: Up / Down move (wrapping), Home / End jump to the ends, a letter key jumps to the next item that
 * starts with it (type-ahead, wrapping), Enter / Space open the current item (#opened reads "Opened: <item>", the item
 * carries aria-current="true") and Esc closes; a click on an item also focuses and opens it (event delegation + closest).
 * The keydown listener on the root element does two things: the global shortcuts "/" and Ctrl+K focus the filter box (when
 * the focus is already in the filter box "/" is typed as usual), and the Key monitor - it shows the last key (key / code),
 * lights the four modifier chips and highlights the matching row of the shortcut table (the hit class). In the filter box
 * Esc or Down goes back to the menu's current item. #tabstop reads from the DOM which item has tabindex=0; the log is
 * newest first, 6 lines.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <ctype.h>

#define KX_ITEM_COUNT 5
#define KX_LOG_LINES 6
#define KX_LOG_LEN 96
#define KX_KEY_CAP 64 /* key / code names are short; a longer one is cut by the ABI (it still writes a truncated string) */
#define KX_ATTR_CAP 32

typedef struct {
    const char* key; /* data-key */
    const char* label;
} KxItem;

static const KxItem k_items[KX_ITEM_COUNT] = {
    {"dashboard", "Dashboard"}, {"projects", "Projects"}, {"team", "Team Members"}, {"settings", "Settings"}, {"help", "Help"},
};

/* What a keydown said: key, code and the four modifiers. */
typedef struct {
    char key[KX_KEY_CAP];
    char code[KX_KEY_CAP];
    int ctrl;
    int shift;
    int alt;
    int meta;
} KxKey;

static KuiDocument* g_doc;
static int g_current;                 /* where the roving tabindex stands (which item) */
static int g_seq = 1;                 /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;
static char g_hit_row[KX_ATTR_CAP];   /* id of the shortcut-table row that is lit ("" when none) */

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* line) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, line);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* The menu item <index>: querySelector('#menu [data-key="..."]'). Retained element or NULL; release it. */
static KuiElement* item(int index) {
    char selector[64];
    KuiElement* element = NULL;
    snprintf(selector, sizeof selector, "#menu [data-key=\"%s\"]", k_items[index].key);
    if (kui_document_query_selector(g_doc, selector, 0, &element) != KUI_OK) return NULL;
    return element;
}

/* The item's attribute value now (empty when it is not set). */
static void item_attr(int index, const char* name, char* buf, size_t capacity) {
    KuiElement* element = item(index);
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (!element) return;
    if (kui_element_get_attribute(element, name, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
    kui_element_release(element);
}

static void item_set_attr(int index, const char* name, const char* value) {
    KuiElement* element = item(index);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void item_remove_attr(int index, const char* name) {
    KuiElement* element = item(index);
    if (!element) return;
    kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

static void item_focus(int index) {
    KuiElement* element = item(index);
    if (!element) return;
    kui_element_focus(element);
    kui_element_release(element);
}

/* Adds or removes one class token on the element with that id. */
static void set_class(const char* id, const char* token, int on) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (on) kui_element_class_list_add(element, token, 0);
    else kui_element_class_list_remove(element, token, 0);
    kui_element_release(element);
}

/* #tabstop: read from the DOM which item is the Tab stop now (tabindex="0"). */
static void show_tab_stop(void) {
    const char* label = "none";
    char value[8];
    char text[48];
    int i;
    for (i = 0; i < KX_ITEM_COUNT; ++i) {
        item_attr(i, "tabindex", value, sizeof value);
        if (strcmp(value, "0") == 0) label = k_items[i].label;
    }
    snprintf(text, sizeof text, "Tab stop: %s", label);
    kuex_set_text(g_doc, "tabstop", text);
}

/* Roving tabindex: only the target item has tabindex=0, the others -1; with focus set the keyboard focus goes there too. */
static void move_to(int index, int focus) {
    int i;
    g_current = index;
    for (i = 0; i < KX_ITEM_COUNT; ++i) item_set_attr(i, "tabindex", i == index ? "0" : "-1");
    if (focus) item_focus(index);
    show_tab_stop();
}

static void activate(int index) {
    char text[48];
    int i;
    for (i = 0; i < KX_ITEM_COUNT; ++i) {
        if (i == index) item_set_attr(i, "aria-current", "true");
        else item_remove_attr(i, "aria-current");
    }
    snprintf(text, sizeof text, "Opened: %s", k_items[index].label);
    kuex_set_text(g_doc, "opened", text);
}

static void close_menu(void) {
    int i;
    for (i = 0; i < KX_ITEM_COUNT; ++i) item_remove_attr(i, "aria-current");
    kuex_set_text(g_doc, "opened", "Opened: none");
}

/* The key name as the page shows it: the space key is written Space. */
static const char* key_name(const char* key) { return strcmp(key, " ") == 0 ? "Space" : key; }

/* A single ASCII letter key. */
static int is_letter(const char* key) { return key[0] != '\0' && key[1] == '\0' && isalpha((unsigned char)key[0]); }

/* Which row of the shortcut table this key belongs to (NULL when none). */
static const char* row_for(const char* key, int ctrl) {
    if (strcmp(key, "Tab") == 0) return "rowTab";
    if (strcmp(key, "ArrowUp") == 0 || strcmp(key, "ArrowDown") == 0) return "rowArrows";
    if (strcmp(key, "Home") == 0 || strcmp(key, "End") == 0) return "rowHome";
    if (strcmp(key, "Enter") == 0 || strcmp(key, " ") == 0) return "rowEnter";
    if (strcmp(key, "Escape") == 0) return "rowEsc";
    if (strcmp(key, "/") == 0 || (ctrl && (strcmp(key, "k") == 0 || strcmp(key, "K") == 0))) return "rowSlash";
    if (is_letter(key) && !ctrl) return "rowType";
    return NULL;
}

/* Reads key, code and the modifiers of a keydown. */
static void read_key(KuiEvent* event, KxKey* out) {
    size_t length = 0;
    out->key[0] = '\0';
    out->code[0] = '\0';
    out->ctrl = out->shift = out->alt = out->meta = 0;
    if (kui_event_key_get_key(event, out->key, sizeof out->key, &length) != KUI_OK) out->key[0] = '\0';
    out->key[sizeof out->key - 1] = '\0';
    if (kui_event_key_get_code(event, out->code, sizeof out->code, &length) != KUI_OK) out->code[0] = '\0';
    out->code[sizeof out->code - 1] = '\0';
    if (kui_event_key_get_modifiers(event, &out->ctrl, &out->shift, &out->alt, &out->meta) != KUI_OK) {
        out->ctrl = out->shift = out->alt = out->meta = 0;
    }
}

/* Key monitor: the last key, the four modifier chips, the lit row of the shortcut table. */
static void monitor(const KxKey* key) {
    char text[2 * KX_KEY_CAP + 24];
    const char* row;
    snprintf(text, sizeof text, "key: %s | code: %s", key_name(key->key), key->code);
    kuex_set_text(g_doc, "lastKey", text);
    set_class("modCtrl", "on", key->ctrl);
    set_class("modShift", "on", key->shift);
    set_class("modAlt", "on", key->alt);
    set_class("modMeta", "on", key->meta);
    if (g_hit_row[0]) set_class(g_hit_row, "hit", 0);
    row = row_for(key->key, key->ctrl);
    snprintf(g_hit_row, sizeof g_hit_row, "%s", row ? row : "");
    if (g_hit_row[0]) set_class(g_hit_row, "hit", 1);
}

static void focus_filter(const char* how) {
    char line[48];
    KuiElement* filter = kuex_by_id(g_doc, "filter");
    if (filter) {
        kui_element_focus(filter);
        kui_element_release(filter);
    }
    snprintf(line, sizeof line, "%s -> filter", how);
    push_log(line);
}

/* The menu's keyboard: Up / Down / Home / End / letter type-ahead / Enter / Space / Esc. Ctrl / Alt / Meta chords are not
 * handled here. */
static void on_menu_key_down(KuiEvent* event, void* user_data) {
    KxKey key;
    char line[KX_LOG_LEN];
    int target = -1;
    (void)user_data;
    read_key(event, &key);
    if (key.ctrl || key.alt || key.meta) return;
    if (strcmp(key.key, "ArrowDown") == 0) target = (g_current + 1) % KX_ITEM_COUNT;
    else if (strcmp(key.key, "ArrowUp") == 0) target = (g_current + KX_ITEM_COUNT - 1) % KX_ITEM_COUNT;
    else if (strcmp(key.key, "Home") == 0) target = 0;
    else if (strcmp(key.key, "End") == 0) target = KX_ITEM_COUNT - 1;
    else if (is_letter(key.key)) {
        const int wanted = tolower((unsigned char)key.key[0]);
        int step;
        for (step = 1; step <= KX_ITEM_COUNT && target < 0; ++step) {
            const int index = (g_current + step) % KX_ITEM_COUNT;
            if (tolower((unsigned char)k_items[index].label[0]) == wanted) target = index;
        }
        if (target < 0) return; /* no item starts with this letter: do nothing */
    }
    if (target >= 0) {
        kui_event_prevent_default(event);
        move_to(target, 1);
        snprintf(line, sizeof line, "%s -> %s", key.key, k_items[target].label);
        push_log(line);
    } else if (strcmp(key.key, "Enter") == 0 || strcmp(key.key, " ") == 0) {
        kui_event_prevent_default(event);
        activate(g_current);
        snprintf(line, sizeof line, "%s -> open %s", key_name(key.key), k_items[g_current].label);
        push_log(line);
    } else if (strcmp(key.key, "Escape") == 0) {
        kui_event_prevent_default(event);
        close_menu();
        push_log("Escape -> close");
    }
}

/* A click on an item: focus and open it (event delegation: one listener on #menu, the target's nearest .mi is the item). */
static void on_menu_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* row = NULL;
    char key[KX_ATTR_CAP];
    char line[KX_LOG_LEN];
    size_t length = 0;
    int i;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, ".mi", 0, &row) != KUI_OK || !row) {
        kui_element_release(target);
        return;
    }
    key[0] = '\0';
    if (kui_element_get_attribute(row, "data-key", 0, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    kui_element_release(row);
    kui_element_release(target);
    for (i = 0; i < KX_ITEM_COUNT; ++i) {
        if (strcmp(key, k_items[i].key) == 0) {
            move_to(i, 1);
            activate(i);
            snprintf(line, sizeof line, "click -> open %s", k_items[i].label);
            push_log(line);
        }
    }
}

/* Filter box: Esc or Down goes back to the menu's current item. */
static void on_filter_key_down(KuiEvent* event, void* user_data) {
    KxKey key;
    char line[KX_LOG_LEN];
    (void)user_data;
    read_key(event, &key);
    if (strcmp(key.key, "Escape") == 0 || strcmp(key.key, "ArrowDown") == 0) {
        kui_event_prevent_default(event);
        move_to(g_current, 1);
        snprintf(line, sizeof line, "%s -> menu", key.key);
        push_log(line);
    }
}

/* keydown on the root element: update the Key monitor first, then the global shortcuts ("/" and Ctrl+K focus the filter
 * box; when the focus is already in the filter box "/" is typed as usual). */
static void on_root_key_down(KuiEvent* event, void* user_data) {
    KxKey key;
    KuiElement* target = NULL;
    char id[KX_ATTR_CAP];
    size_t length = 0;
    int in_filter = 0;
    (void)user_data;
    read_key(event, &key);
    monitor(&key);
    if (kui_event_get_target(event, &target) == KUI_OK && target) {
        id[0] = '\0';
        if (kui_element_get_attribute(target, "id", 0, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
        id[sizeof id - 1] = '\0';
        in_filter = strcmp(id, "filter") == 0;
        kui_element_release(target);
    }
    if (strcmp(key.key, "/") == 0 && !key.ctrl && !in_filter) {
        kui_event_prevent_default(event);
        focus_filter("/");
    } else if ((strcmp(key.key, "k") == 0 || strcmp(key.key, "K") == 0) && key.ctrl) {
        kui_event_prevent_default(event);
        focus_filter("Ctrl+K");
    }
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

/* Registers the keydown listener on the root element (<html>). Returns 0 on success. */
static int on_root(KuiEventListenerFn fn) {
    KuiElement* root = NULL;
    KuiStatus status;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) {
        fprintf(stderr, "example port: the document has no root element\n");
        return 1;
    }
    status = kui_element_add_event_listener(root, "keydown", 0, fn, NULL, NULL);
    kui_element_release(root);
    return status == KUI_OK ? 0 : 1;
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    show_tab_stop();
    return kuex_on(g_doc, "menu", "keydown", on_menu_key_down, NULL) ||
           kuex_on(g_doc, "menu", "click", on_menu_click, NULL) ||
           kuex_on(g_doc, "filter", "keydown", on_filter_key_down, NULL) ||
           on_root(on_root_key_down) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_a11y_04_keyboard_nav",
    "KUI — Keyboard Navigation",
    800, 600,
    0,
    "native/a11y/04_keyboard_nav/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
