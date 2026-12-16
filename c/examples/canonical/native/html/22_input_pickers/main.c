/* native/html/22_input_pickers (C version). Same page (examples/native/html/22_input_pickers/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the picker-type controls (type=date,
 * type=time, type=datetime-local, type=color, type=file). Clicking a box (or its calendar / clock icon) opens the
 * engine's own picker, and once something is picked the control fires real input and change events. The host listens for
 * input and change only on #grid, reads what the event's target control really holds right now, and writes it into the
 * card's read-out ("(empty)" for an empty value), the "input N · change M" event counter and the event log at the bottom
 * right (newest first, six lines kept); the colour card's swatch follows the control's value. Nothing is hard-coded.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>

#define KX_LOG_LINES 6
#define KX_ID_CAP 64

/* One picker control: its id, the name used in the log, the read-out and counter ids, and how many input / change events
 * it has fired. */
typedef struct {
    const char* id;
    const char* name;
    const char* out;
    const char* cnt;
    int inputs;
    int changes;
} Field;

static Field g_fields[] = {
    {"dateIn", "date", "dateOut", "dateCnt", 0, 0},
    {"timeIn", "time", "timeOut", "timeCnt", 0, 0},
    {"dtIn", "datetime", "dtOut", "dtCnt", 0, 0},
    {"colorIn", "color", "colorOut", "colorCnt", 0, 0},
    {"fileIn", "file", "fileOut", "fileCnt", 0, 0},
};

#define KX_FIELD_COUNT (sizeof g_fields / sizeof g_fields[0])

/* The example's state (the page is the view): the event log, newest first, lines joined with '\n'. */
static KuiDocument* g_doc;
static char* g_log;

/* Memory: an allocation failure ends the example (every string here is short). */
static void* kx_alloc(size_t size) {
    void* memory = malloc(size);
    if (!memory) {
        fputs("input_pickers: out of memory\n", stderr);
        exit(1);
    }
    return memory;
}

static char* kx_dup(const char* text) {
    const size_t size = strlen(text) + 1;
    char* copy = (char*)kx_alloc(size);
    memcpy(copy, text, size);
    return copy;
}

/* printf into a malloc'd string of the right length; free() it. */
static char* fmt_dup(const char* format, ...) {
    va_list args;
    va_list measure;
    int length;
    char* out;
    va_start(args, format);
    va_copy(measure, args);
    length = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (length < 0) length = 0;
    out = (char*)kx_alloc((size_t)length + 1);
    vsnprintf(out, (size_t)length + 1, format, args);
    va_end(args);
    return out;
}

/* Sets the text and frees it. */
static void set_text_owned(const char* id, char* text) {
    kuex_set_text(g_doc, id, text);
    free(text);
}

/* The live value of a control as a malloc'd string of any length ("" when the element is missing); free() it. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    return text ? text : kx_dup("");
}

/* What the control holds right now; "(empty)" when it holds nothing. Malloc'd, free() it. */
static char* value_text(const Field* field) {
    char* value = control_value(field->id);
    if (value[0]) return value;
    free(value);
    return kx_dup("(empty)");
}

/* Writes what one control really holds right now into its read-out (the colour card also colours the swatch) and its
 * counter. */
static void show(const Field* field) {
    set_text_owned(field->out, value_text(field));
    set_text_owned(field->cnt, fmt_dup("input %d · change %d", field->inputs, field->changes));
    if (strcmp(field->id, "colorIn") == 0) {
        char* value = control_value(field->id);
        if (value[0]) kuex_set_style(g_doc, "swatch", "background-color", value);
        free(value);
    }
}

/* Puts a line on top of the log and keeps only the newest KX_LOG_LINES lines. */
static void push_log(const char* line) {
    const size_t line_length = strlen(line);
    const size_t old_length = g_log ? strlen(g_log) : 0;
    char* joined = (char*)kx_alloc(line_length + 1 + old_length + 1);
    char* position;
    int i;
    memcpy(joined, line, line_length);
    if (old_length) {
        joined[line_length] = '\n';
        memcpy(joined + line_length + 1, g_log, old_length);
        joined[line_length + 1 + old_length] = '\0';
    } else {
        joined[line_length] = '\0';
    }
    free(g_log);
    g_log = joined;
    position = g_log;
    for (i = 0; i < KX_LOG_LINES; ++i) {
        char* newline = strchr(position, '\n');
        if (!newline) {
            kuex_set_text(g_doc, "log", g_log);
            return;
        }
        position = newline + 1;
    }
    /* The newline that ends the last kept line and everything after it go. */
    g_log[position - g_log - 1] = '\0';
    kuex_set_text(g_doc, "log", g_log);
}

/* One input / change event from a control: count it for that control, show it, log it. */
static void on_pick(KuiEvent* event, int is_change) {
    KuiElement* target = NULL;
    char id[KX_ID_CAP];
    size_t length = 0;
    size_t i;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    id[0] = '\0';
    if (kui_element_get_attribute(target, "id", 0, id, sizeof id, &length) != KUI_OK) id[0] = '\0';
    id[sizeof id - 1] = '\0';
    kui_element_release(target);
    for (i = 0; i < KX_FIELD_COUNT; ++i) {
        Field* field = &g_fields[i];
        char* value;
        char* line;
        if (strcmp(id, field->id) != 0) continue;
        if (is_change) field->changes += 1;
        else field->inputs += 1;
        show(field);
        value = value_text(field);
        line = fmt_dup("%s%s%s", field->name, is_change ? " change " : " input ", value);
        push_log(line);
        free(line);
        free(value);
        return;
    }
}

static void on_input(KuiEvent* event, void* user_data) {
    (void)user_data;
    on_pick(event, 0);
}

static void on_change(KuiEvent* event, void* user_data) {
    (void)user_data;
    on_pick(event, 1);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int dark;
    (void)event;
    (void)user_data;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    dark = strcmp(current, "light") != 0;
    kui_element_set_attribute(root, "data-theme", 0, dark ? "light" : "dark", 0);
    kui_element_release(root);
    kuex_set_text(g_doc, "themeBtn", dark ? "Dark theme" : "Light theme");
}

static int ready(const KuiCExampleHost* host) {
    size_t i;
    g_doc = host->document;
    for (i = 0; i < KX_FIELD_COUNT; ++i) show(&g_fields[i]);
    kuex_set_text(g_doc, "log", "");
    return kuex_on(g_doc, "grid", "input", on_input, NULL) || kuex_on(g_doc, "grid", "change", on_change, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_22_input_pickers",
    "KUI — Input Pickers",
    800, 600,
    0,
    "native/html/22_input_pickers/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
