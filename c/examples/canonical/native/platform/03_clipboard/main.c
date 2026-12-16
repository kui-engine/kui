/* native/platform/03_clipboard (C version). Same page (examples/native/platform/03_clipboard/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the system clipboard through
 * kui_platform_set_clipboard_text / kui_platform_get_clipboard_text / kui_platform_has_clipboard_text. Copy puts the text of
 * the multi-line input on the clipboard and writes "Copied N characters" next to the button (an empty field does nothing to
 * the clipboard and says why); Paste reads the clipboard text into the result box and works out the character count (UTF-8
 * code points), the byte count and the line count; Paste into field puts the clipboard text back into the input (set
 * silently, no input event); the "Clipboard now" card on the right shows whether the clipboard holds text and a preview of
 * its first 60 characters, refreshed by the Refresh button and whenever the window gets focus again (the user has most
 * likely just copied something somewhere else); History lists what this window did (newest first, at most 6 lines). The
 * text that comes back is always written with set_text_content, never parsed as markup; an empty clipboard shows (empty).
 * Clipboard and input text can be of any length, so both are read into heap buffers (ask for the length first, then read).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>

#define KX_HISTORY_MAX 6
#define KX_PREVIEW_CHARS 60
#define KX_LINE_CAP 160  /* one history line */
#define KX_TEXT_CAP 128
#define KX_LABEL_CAP 48
#define KX_ELLIPSIS "\xE2\x80\xA6" /* U+2026 */

static KuiDocument* g_doc;
static char g_history[KX_HISTORY_MAX][KX_LINE_CAP]; /* newest first */
static int g_history_count;

/* UTF-8 code points: every byte that is not a continuation byte (10xxxxxx) counts as one character. */
static int count_chars(const char* text, size_t length) {
    int count = 0;
    size_t i;
    for (i = 0; i < length; ++i) {
        if (((unsigned char)text[i] & 0xC0) != 0x80) ++count;
    }
    return count;
}

/* Lines: 0 for the empty text, otherwise the number of line feeds, plus one when the text does not end with one
 * ("a\nb" is 2 lines, "a\n" is 1). */
static int count_lines(const char* text, size_t length) {
    int lines = 0;
    size_t i;
    if (length == 0) return 0;
    for (i = 0; i < length; ++i) {
        if (text[i] == '\n') ++lines;
    }
    if (text[length - 1] != '\n') ++lines;
    return lines;
}

static void characters_text(int n, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%d %s", n, n == 1 ? "character" : "characters");
}

static void lines_text(int n, char* buf, size_t capacity) {
    snprintf(buf, capacity, "%d %s", n, n == 1 ? "line" : "lines");
}

/* The first `limit` characters (code points, a multi-byte character is never cut), an ellipsis after them when there is more.
 * Returns a malloc'd string (free() it), or NULL when memory runs out. */
static char* preview_dup(const char* text, size_t length, int limit) {
    size_t cut = length;
    int truncated = 0;
    int count = 0;
    size_t i;
    char* out;
    for (i = 0; i < length; ++i) {
        if (((unsigned char)text[i] & 0xC0) != 0x80) {
            if (count == limit) {
                cut = i;
                truncated = 1;
                break;
            }
            ++count;
        }
    }
    out = (char*)malloc(cut + sizeof KX_ELLIPSIS);
    if (!out) return NULL;
    memcpy(out, text, cut);
    out[cut] = '\0';
    if (truncated) strcat(out, KX_ELLIPSIS);
    return out;
}

/* The clipboard text as a malloc'd string of any length (free() it); an empty string when there is no text or the read
 * fails. *out_length gets the byte count. NULL only when memory runs out. */
static char* clipboard_dup(size_t* out_length) {
    size_t length = 0;
    char* text;
    *out_length = 0;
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
    *out_length = length;
    return text;
}

/* Puts the line first, keeps at most KX_HISTORY_MAX lines and writes them all, joined by line feeds, into #history. */
static void push_history(const char* line) {
    char joined[KX_HISTORY_MAX * (KX_LINE_CAP + 1)];
    size_t used = 0;
    int i;
    if (g_history_count < KX_HISTORY_MAX) ++g_history_count;
    for (i = g_history_count - 1; i > 0; --i) memcpy(g_history[i], g_history[i - 1], KX_LINE_CAP);
    snprintf(g_history[0], KX_LINE_CAP, "%s", line);
    joined[0] = '\0';
    for (i = 0; i < g_history_count; ++i) {
        const int written = snprintf(joined + used, sizeof joined - used, "%s%s", i ? "\n" : "", g_history[i]);
        if (written < 0 || (size_t)written >= sizeof joined - used) break;
        used += (size_t)written;
    }
    kuex_set_text(g_doc, "history", joined);
}

/* "Clipboard now": whether the clipboard holds text right now, and its first 60 characters. */
static void refresh_now(void) {
    int has = 0;
    if (kui_platform_has_clipboard_text(&has) != KUI_OK) has = 0;
    kuex_set_text(g_doc, "hasText", has ? "Yes" : "No");
    if (has) {
        size_t length = 0;
        char* text = clipboard_dup(&length);
        char* shown = text ? preview_dup(text, length, KX_PREVIEW_CHARS) : NULL;
        kuex_set_text(g_doc, "preview", shown ? shown : "");
        free(shown);
        free(text);
    } else {
        kuex_set_text(g_doc, "preview", "(no text)");
    }
}

static void on_copy(KuiEvent* event, void* user_data) {
    KuiElement* input;
    char* value;
    char amount[KX_LABEL_CAP];
    char text[KX_TEXT_CAP];
    char line[KX_LINE_CAP];
    (void)event;
    (void)user_data;
    input = kuex_by_id(g_doc, "copyInput");
    value = kuex_value_dup(input);
    if (input) kui_element_release(input);
    if (!value || !value[0]) {
        free(value);
        kuex_set_text(g_doc, "copyStatus", "Nothing to copy: the field is empty.");
        push_history("Copy skipped: the field is empty");
        return;
    }
    kui_platform_set_clipboard_text(value, 0);
    characters_text(count_chars(value, strlen(value)), amount, sizeof amount);
    free(value);
    snprintf(text, sizeof text, "Copied %s to the clipboard.", amount);
    kuex_set_text(g_doc, "copyStatus", text);
    snprintf(line, sizeof line, "Copied %s", amount);
    push_history(line);
    refresh_now();
}

/* The pasted text, with its character, byte and line counts, into the result box and the three numbers. */
static void show_pasted(const char* text, size_t length) {
    char number[KX_LABEL_CAP];
    kuex_set_text(g_doc, "pasteResult", text);
    snprintf(number, sizeof number, "%d", count_chars(text, length));
    kuex_set_text(g_doc, "pasteChars", number);
    snprintf(number, sizeof number, "%lu", (unsigned long)length);
    kuex_set_text(g_doc, "pasteBytes", number);
    snprintf(number, sizeof number, "%d", count_lines(text, length));
    kuex_set_text(g_doc, "pasteLines", number);
}

static void on_paste(KuiEvent* event, void* user_data) {
    size_t length = 0;
    char* text;
    char amount[KX_LABEL_CAP];
    char line_count[KX_LABEL_CAP];
    char line[KX_LINE_CAP];
    (void)event;
    (void)user_data;
    text = clipboard_dup(&length);
    if (!text || length == 0) {
        free(text);
        show_pasted("(empty)", 7);
        kuex_set_text(g_doc, "pasteChars", "0");
        kuex_set_text(g_doc, "pasteBytes", "0");
        kuex_set_text(g_doc, "pasteLines", "0");
        push_history("Paste: the clipboard has no text");
        return;
    }
    show_pasted(text, length);
    characters_text(count_chars(text, length), amount, sizeof amount);
    lines_text(count_lines(text, length), line_count, sizeof line_count);
    free(text);
    snprintf(line, sizeof line, "Pasted %s (%s)", amount, line_count);
    push_history(line);
}

static void on_paste_into(KuiEvent* event, void* user_data) {
    size_t length = 0;
    char* text;
    char amount[KX_LABEL_CAP];
    char line[KX_LINE_CAP];
    (void)event;
    (void)user_data;
    text = clipboard_dup(&length);
    if (!text || length == 0) {
        free(text);
        push_history("Paste into field: the clipboard has no text");
        return;
    }
    kuex_set_value(g_doc, "copyInput", text);
    characters_text(count_chars(text, length), amount, sizeof amount);
    free(text);
    snprintf(line, sizeof line, "Pasted %s into the field", amount);
    push_history(line);
}

static void on_refresh(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh_now();
}

/* The window got focus again: the clipboard may have changed meanwhile. */
static void on_focus(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh_now();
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
    refresh_now();

    if (kuex_on(g_doc, "copyBtn", "click", on_copy, NULL)) return 1;
    if (kuex_on(g_doc, "pasteBtn", "click", on_paste, NULL)) return 1;
    if (kuex_on(g_doc, "pasteIntoBtn", "click", on_paste_into, NULL)) return 1;
    if (kuex_on(g_doc, "refreshBtn", "click", on_refresh, NULL)) return 1;
    if (kui_window_add_event_listener(host->window, "focus", 0, on_focus, NULL, 0, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_platform_03_clipboard",
    "KUI — Clipboard",
    800, 600,
    0,
    "native/platform/03_clipboard/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
