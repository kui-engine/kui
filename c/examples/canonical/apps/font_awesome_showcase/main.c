/* apps/font_awesome_showcase (C version). Same page (examples/apps/font_awesome_showcase/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): an icon font is an ordinary @font-face plus a ::before
 * pseudo-element. The page ships Font Awesome Free 6.5.1 as it is (css/all.min.css and webfonts/ next to the page; at run time
 * they keep the same relative paths under assets/apps/font_awesome_showcase/); all.min.css declares the Solid / Regular / Brands
 * faces with url(../webfonts/fa-*.ttf).
 *
 * The grid is static markup: every icon button carries its name (data-name), its code point (data-code) and the styles it exists
 * in (data-styles). The host filters it by the search text (blanks around it dropped, lower case, "the name contains it") and by
 * style, gives every <i> the class of the current style (fa-solid / fa-regular / fa-brands), changes the icon size through the
 * CSS variable --icon-size (the 16..48 slider), and writes "shown of total icons" in the toolbar. Clicking an icon (one click
 * listener on the grid, the target walked up to its .icon) shows its name, class, code point (U+XXXX) and styles on the right;
 * "Copy class" puts the class on the system clipboard and shows what the clipboard hands back.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_STYLE_CAP 16   /* "solid", "regular", "brands" */
#define KX_NAME_CAP 128   /* data-name, data-code */
#define KX_STYLES_CAP 128 /* data-styles: a space separated list */
#define KX_CLASS_CAP 320  /* "fa-<style> fa-<name>" */
#define KX_TEXT_CAP 160

static const char* const k_styles[] = {"solid", "regular", "brands"};
static const char* const k_style_ids[] = {"styleSolid", "styleRegular", "styleBrands"};
#define KX_STYLE_COUNT (sizeof k_styles / sizeof k_styles[0])

static KuiDocument* g_doc;
static char g_style[KX_STYLE_CAP] = "solid";
static char g_selected[KX_NAME_CAP]; /* name of the selected icon (empty = none) */

/* An attribute of an element into buf (always NUL-terminated); empty when absent. */
static void read_attr(KuiElement* element, const char* name, char* buf, size_t capacity) {
    size_t length = 0;
    if (capacity == 0) return;
    buf[0] = '\0';
    if (kui_element_get_attribute(element, name, 0, buf, capacity, &length) != KUI_OK) buf[0] = '\0';
    buf[capacity - 1] = '\0';
}

/* data-styles is a space separated list of style names ("solid regular", "brands"): is `style` one of the words? */
static int has_style(const char* styles, const char* style) {
    char haystack[KX_STYLES_CAP + 3];
    char needle[KX_STYLE_CAP + 3];
    snprintf(haystack, sizeof haystack, " %s ", styles);
    snprintf(needle, sizeof needle, " %s ", style);
    return strstr(haystack, needle) != NULL;
}

/* The text before the first space (the whole text when there is none). */
static void first_style(const char* styles, char* out, size_t capacity) {
    size_t length = strcspn(styles, " ");
    if (capacity == 0) return;
    if (length > capacity - 1) length = capacity - 1;
    memcpy(out, styles, length);
    out[length] = '\0';
}

/* What the user has typed in the search box, with the blanks around it dropped (only ' ') and A-Z turned into a-z, as a
 * malloc'd string of any length. NULL only when memory runs out; free() the result. */
static char* search_query(void) {
    KuiElement* box = kuex_by_id(g_doc, "search");
    char* text = kuex_value_dup(box);
    char* first;
    char* end;
    size_t length;
    size_t i;
    if (box) kui_element_release(box);
    if (!text) {
        text = (char*)malloc(1);
        if (!text) return NULL;
        text[0] = '\0';
    }
    first = text;
    while (*first == ' ') ++first;
    end = first + strlen(first);
    while (end > first && end[-1] == ' ') --end;
    length = (size_t)(end - first);
    memmove(text, first, length);
    text[length] = '\0';
    for (i = 0; i < length; ++i) {
        if (text[i] >= 'A' && text[i] <= 'Z') text[i] = (char)(text[i] - 'A' + 'a');
    }
    return text;
}

/* Every .icon button in #grid as a calloc'd array of retained elements (release each one, then free() the array); *out_count
 * gets how many. NULL when the grid is missing or empty. */
static KuiElement** retain_icons(size_t* out_count) {
    KuiElement* grid = kuex_by_id(g_doc, "grid");
    KuiElement** icons = NULL;
    size_t count = 0;
    *out_count = 0;
    if (!grid) return NULL;
    if (kui_element_query_selector_all(grid, ".icon", 0, NULL, 0, &count) == KUI_OK && count > 0) {
        icons = (KuiElement**)calloc(count, sizeof *icons);
        if (icons && kui_element_query_selector_all(grid, ".icon", 0, icons, count, &count) != KUI_OK) {
            free(icons);
            icons = NULL;
            count = 0;
        }
    }
    kui_element_release(grid);
    *out_count = icons ? count : 0;
    return icons;
}

/* The icon button with that data-name as a retained element (release it), or NULL. */
static KuiElement* find_icon(const char* wanted) {
    size_t count = 0;
    KuiElement** icons = retain_icons(&count);
    KuiElement* found = NULL;
    char name[KX_NAME_CAP];
    size_t i;
    for (i = 0; icons && i < count; ++i) {
        if (!found) {
            read_attr(icons[i], "data-name", name, sizeof name);
            if (strcmp(name, wanted) == 0) {
                found = icons[i];
                continue;
            }
        }
        kui_element_release(icons[i]);
    }
    free(icons);
    return found;
}

/* Details: the class uses the current style (an icon without it uses its own first style). */
static void render_detail(void) {
    char styles[KX_STYLES_CAP];
    char style[KX_STYLE_CAP];
    char code[KX_NAME_CAP];
    char shown_code[KX_NAME_CAP + 8];
    char cls[KX_CLASS_CAP];
    char list[KX_STYLES_CAP * 2];
    KuiElement* icon;
    size_t used = 0;
    size_t i;
    if (g_selected[0] == '\0') return;
    icon = find_icon(g_selected);
    if (!icon) return;
    read_attr(icon, "data-styles", styles, sizeof styles);
    read_attr(icon, "data-code", code, sizeof code);
    kui_element_release(icon);

    if (has_style(styles, g_style)) snprintf(style, sizeof style, "%s", g_style);
    else first_style(styles, style, sizeof style);
    snprintf(cls, sizeof cls, "fa-%s fa-%s", style, g_selected);

    for (i = 0; code[i] != '\0'; ++i) {
        if (code[i] >= 'a' && code[i] <= 'f') code[i] = (char)(code[i] - 'a' + 'A');
    }
    snprintf(shown_code, sizeof shown_code, "U+%s", code);

    /* "solid regular" -> "solid, regular" */
    for (i = 0; styles[i] != '\0' && used + 2 < sizeof list; ++i) {
        if (styles[i] == ' ') {
            list[used++] = ',';
            list[used++] = ' ';
        } else {
            list[used++] = styles[i];
        }
    }
    list[used] = '\0';

    kuex_set_text(g_doc, "detailName", g_selected);
    kuex_set_text(g_doc, "detailClass", cls);
    kuex_set_text(g_doc, "detailCode", shown_code);
    kuex_set_text(g_doc, "detailStyles", list);
    kuex_set_class(g_doc, "previewIcon", cls);
}

/* Search + style filter: an icon that does not match gets the class off, the selected one the class selected, and every icon
 * that exists in the current style gets that style's class on its <i>; the toolbar says "shown of total icons". */
static void apply_filter(void) {
    char* query = search_query();
    size_t count = 0;
    KuiElement** icons;
    char name[KX_NAME_CAP];
    char styles[KX_STYLES_CAP];
    char cls[KX_CLASS_CAP];
    char text[KX_TEXT_CAP];
    int shown = 0;
    size_t i;
    if (!query) return;
    icons = retain_icons(&count);
    for (i = 0; icons && i < count; ++i) {
        int available;
        int match;
        read_attr(icons[i], "data-name", name, sizeof name);
        read_attr(icons[i], "data-styles", styles, sizeof styles);
        available = has_style(styles, g_style);
        match = available && (query[0] == '\0' || strstr(name, query) != NULL);
        if (match) ++shown;
        snprintf(cls, sizeof cls, "icon%s%s", match ? "" : " off", strcmp(name, g_selected) == 0 ? " selected" : "");
        (void)kui_element_set_class_name(icons[i], cls, 0);
        if (available) {
            KuiElement* glyph = NULL;
            if (kui_element_query_selector(icons[i], "i", 0, &glyph) == KUI_OK && glyph) {
                snprintf(cls, sizeof cls, "fa-%s fa-%s", g_style, name);
                (void)kui_element_set_class_name(glyph, cls, 0);
                kui_element_release(glyph);
            }
        }
        kui_element_release(icons[i]);
    }
    free(icons);
    free(query);
    snprintf(text, sizeof text, "%d of %d icons", shown, (int)count);
    kuex_set_text(g_doc, "count", text);
}

static void set_style(const char* style) {
    size_t i;
    snprintf(g_style, sizeof g_style, "%s", style);
    for (i = 0; i < KX_STYLE_COUNT; ++i) {
        kuex_set_class(g_doc, k_style_ids[i], strcmp(g_style, k_styles[i]) == 0 ? "kx-btn kx-btn-sm on" : "kx-btn kx-btn-sm");
    }
    apply_filter();
    render_detail();
}

/* The clipboard text as a malloc'd string of any length (free() it); an empty string when there is no text or the read fails.
 * NULL only when memory runs out. */
static char* clipboard_dup(void) {
    size_t length = 0;
    char* text;
    if (kui_platform_get_clipboard_text(NULL, 0, &length) != KUI_OK) length = 0;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    text[0] = '\0';
    if (length > 0) {
        if (kui_platform_get_clipboard_text(text, length + 1, &length) != KUI_OK) {
            text[0] = '\0';
            length = 0;
        }
    }
    text[length] = '\0';
    return text;
}

static void on_search(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_filter();
}

/* The click callbacks of the three style buttons get the style's index in k_styles through user_data. */
static void on_style(KuiEvent* event, void* user_data) {
    (void)event;
    set_style(k_styles[(size_t)(intptr_t)user_data]);
}

static void on_size(KuiEvent* event, void* user_data) {
    char value[KX_TEXT_CAP];
    char px[KX_TEXT_CAP + 4];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "size", value, sizeof value);
    snprintf(px, sizeof px, "%spx", value);
    kuex_set_style(g_doc, "grid", "--icon-size", px);
    kuex_set_text(g_doc, "sizeRead", px);
}

/* Click on an icon: one listener on the grid, the target walked up to its .icon (event delegation). */
static void on_grid_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* icon = NULL;
    KuiElement* copy;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, ".icon", 0, &icon) != KUI_OK || !icon) {
        kui_element_release(target);
        return;
    }
    read_attr(icon, "data-name", g_selected, sizeof g_selected);
    kui_element_release(icon);
    kui_element_release(target);
    apply_filter();
    render_detail();
    copy = kuex_by_id(g_doc, "copyBtn");
    if (copy) {
        (void)kui_element_remove_attribute(copy, "disabled", 0);
        kui_element_release(copy);
    }
    kuex_set_text(g_doc, "copyRead", "Ready to copy");
}

/* Copy class: write the class into the system clipboard, then read the clipboard back and show it (what another program gets
 * when it pastes). */
static void on_copy(KuiEvent* event, void* user_data) {
    char cls[KX_CLASS_CAP];
    char* clipboard;
    char* line;
    size_t line_capacity;
    (void)event;
    (void)user_data;
    if (g_selected[0] == '\0') return;
    kuex_get_text(g_doc, "detailClass", cls, sizeof cls);
    (void)kui_platform_set_clipboard_text(cls, 0);
    clipboard = clipboard_dup();
    if (!clipboard) return;
    line_capacity = strlen(clipboard) + sizeof "Clipboard: ";
    line = (char*)malloc(line_capacity);
    if (line) {
        snprintf(line, line_capacity, "Clipboard: %s", clipboard);
        kuex_set_text(g_doc, "copyRead", line);
        free(line);
    }
    free(clipboard);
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
    size_t i;
    g_doc = host->document;
    apply_filter();

    if (kuex_on(g_doc, "search", "input", on_search, NULL)) return 1;
    for (i = 0; i < KX_STYLE_COUNT; ++i) {
        if (kuex_on(g_doc, k_style_ids[i], "click", on_style, (void*)(intptr_t)i)) return 1;
    }
    if (kuex_on(g_doc, "size", "input", on_size, NULL)) return 1;
    if (kuex_on(g_doc, "grid", "click", on_grid_click, NULL)) return 1;
    if (kuex_on(g_doc, "copyBtn", "click", on_copy, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_font_awesome_showcase",
    "KUI — Font Awesome Showcase",
    800, 600,
    0,
    "apps/font_awesome_showcase/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
