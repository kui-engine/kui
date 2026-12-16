/* native/component/12_tooltip_and_tabindex (C version). Same page (examples/native/component/12_tooltip_and_tabindex/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): two things the engine does
 * by itself. (1) Title tooltips: any element with a title attribute shows a native tooltip after a short hover (an element
 * without one looks up its ancestors), and the host writes none of it; it only lets the Set A / Set B / Remove buttons change
 * or remove #dyn's title attribute and reads it back (hasAttribute / getAttribute, "(none)" when there is none). (2) tabindex
 * decides the Tab / Shift+Tab order: positive values first from small to large (cards A=1, B=2, C=3), then 0 and the
 * focusable-by-default elements (theme button, card D, the buttons on the right) in document order; -1 (card E) is skipped by
 * Tab but a click focuses it; the :focus ring is page style. The host listens for focus / blur on every card (they do not
 * bubble, so one pair each) and for keydown of Tab on the root element (the engine moves the focus only after that, so the
 * [keydown] line always sits above the [blur] / [focus] lines), keeps them as a log (newest on top, six lines kept) and the
 * Focused row reads back the card that has the focus.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_CARD_COUNT 5
#define KX_NAME_CAP 64 /* the cards' data-name ("Card A (tabindex=1)") */
#define KX_LOG_LINES 6
#define KX_LINE_CAP 96   /* "[focus] " / "[blur]  " + a name */
#define KX_LOG_CAP 1024  /* six lines and five newlines */
#define KX_ATTR_CAP 64
#define KX_KEY_CAP 32

/* One per card: its id, and its data-name read once at start-up; the listeners get a pointer to it as user_data. */
typedef struct {
    const char* id;
    char name[KX_NAME_CAP];
} KxCard;

static KxCard g_cards[KX_CARD_COUNT] = {
    {"cardA", {0}}, {"cardB", {0}}, {"cardC", {0}}, {"cardD", {0}}, {"cardE", {0}}
};

static KuiDocument* g_doc;
static char g_lines[KX_LOG_LINES][KX_LINE_CAP]; /* newest first */
static int g_line_count;

/* Puts the new line on top (the oldest of six falls off) and writes the whole list, joined by newlines, into #log. */
static void log_line(const char* line) {
    char text[KX_LOG_CAP];
    size_t pos = 0;
    int i;
    if (g_line_count < KX_LOG_LINES) g_line_count++;
    for (i = g_line_count - 1; i > 0; --i) memcpy(g_lines[i], g_lines[i - 1], sizeof g_lines[i]);
    snprintf(g_lines[0], sizeof g_lines[0], "%s", line);
    text[0] = '\0';
    for (i = 0; i < g_line_count; ++i) {
        const int written = snprintf(text + pos, sizeof text - pos, "%s%s", i ? "\n" : "", g_lines[i]);
        if (written < 0) break;
        pos += (size_t)written;
        if (pos >= sizeof text) {
            pos = sizeof text - 1;
            break;
        }
    }
    kuex_set_text(g_doc, "log", text);
}

/* #dyn's title attribute read back: its text when it has one, (none) when it has not. */
static void show_title(void) {
    KuiElement* dynamic = kuex_by_id(g_doc, "dyn");
    char title[KX_ATTR_CAP];
    size_t length = 0;
    int has = 0;
    if (!dynamic) return;
    title[0] = '\0';
    if (kui_element_has_attribute(dynamic, "title", 0, &has) != KUI_OK) has = 0;
    if (has && kui_element_get_attribute(dynamic, "title", 0, title, sizeof title, &length) != KUI_OK) title[0] = '\0';
    title[sizeof title - 1] = '\0';
    kui_element_release(dynamic);
    kuex_set_text(g_doc, "titleNow", has ? title : "(none)");
}

/* focus / blur do not bubble: each card has its own pair, and user_data is that card. */
static void on_focus(KuiEvent* event, void* user_data) {
    const KxCard* card = (const KxCard*)user_data;
    char line[KX_LINE_CAP];
    (void)event;
    snprintf(line, sizeof line, "[focus] %s", card->name);
    log_line(line);
    kuex_set_text(g_doc, "focused", card->name);
}

static void on_blur(KuiEvent* event, void* user_data) {
    const KxCard* card = (const KxCard*)user_data;
    char line[KX_LINE_CAP];
    (void)event;
    snprintf(line, sizeof line, "[blur]  %s", card->name);
    log_line(line);
    kuex_set_text(g_doc, "focused", "-");
}

/* The keydown of Tab reaches the page first (it bubbles to the root); the engine moves the focus afterwards. */
static void on_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    int shift = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Tab") != 0) return;
    if (kui_event_key_get_modifiers(event, NULL, &shift, NULL, NULL) != KUI_OK) shift = 0;
    log_line(shift ? "[keydown] Shift+Tab -> focus moves back" : "[keydown] Tab -> focus advances");
}

/* Set A / Set B / Remove: user_data is the new title text, NULL removes the attribute. */
static void on_set_title(KuiEvent* event, void* user_data) {
    KuiElement* dynamic = kuex_by_id(g_doc, "dyn");
    (void)event;
    if (dynamic) {
        if (user_data) kui_element_set_attribute(dynamic, "title", 0, (const char*)user_data, 0);
        else kui_element_remove_attribute(dynamic, "title", 0);
        kui_element_release(dynamic);
    }
    show_title();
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

/* The Tab listener sits on the root element. */
static int listen_on_root(void) {
    KuiElement* root = NULL;
    KuiStatus status;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 1;
    status = kui_element_add_event_listener(root, "keydown", 0, on_key_down, NULL, NULL);
    kui_element_release(root);
    return status == KUI_OK ? 0 : 1;
}

static int ready(const KuiCExampleHost* host) {
    int i;
    g_doc = host->document;

    /* Element-level focus / blur do not bubble: one pair on each card, in the order A to E. */
    for (i = 0; i < KX_CARD_COUNT; ++i) {
        KuiElement* card = kuex_by_id(g_doc, g_cards[i].id);
        KuiStatus focus_status;
        KuiStatus blur_status;
        size_t length = 0;
        if (!card) {
            fprintf(stderr, "example port: no element with id '%s'\n", g_cards[i].id);
            return 1;
        }
        g_cards[i].name[0] = '\0';
        if (kui_element_get_attribute(card, "data-name", 0, g_cards[i].name, sizeof g_cards[i].name, &length) != KUI_OK) {
            g_cards[i].name[0] = '\0';
        }
        g_cards[i].name[sizeof g_cards[i].name - 1] = '\0';
        focus_status = kui_element_add_event_listener(card, "focus", 0, on_focus, &g_cards[i], NULL);
        blur_status = kui_element_add_event_listener(card, "blur", 0, on_blur, &g_cards[i], NULL);
        kui_element_release(card);
        if (focus_status != KUI_OK || blur_status != KUI_OK) return 1;
    }

    return listen_on_root() || kuex_on(g_doc, "titleA", "click", on_set_title, (void*)"First tooltip text") ||
           kuex_on(g_doc, "titleB", "click", on_set_title, (void*)"Second tooltip text") ||
           kuex_on(g_doc, "titleOff", "click", on_set_title, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_12_tooltip_and_tabindex",
    "KUI — Tooltip and Tabindex",
    800, 600,
    0,
    "native/component/12_tooltip_and_tabindex/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
