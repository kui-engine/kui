/* native/extension/05_toolbar (C version). Same page (examples/native/extension/05_toolbar/page.html, shared by every language)
 * and the same host logic as the C++ master (main.cpp next to that page): extension methods are typed, their arguments and
 * results are integer / float / string / bool / nil. The runner installs kui_ext_hello from the executable's directory after
 * the window exists and before the page loads (the KUI_C_EXAMPLE_EXTENSIONS flag), so #target is already a <kui-hello>.
 *   Toolbar  each button calls one method of #target; the arguments come from the three inputs and the checkbox (their live
 *            values, not the value attributes):
 *              greet(text)  add(A, B)  describe(text)  describe(A)  upper(text)  reverse(text)  repeat(text, B)
 *              wordCount(text)  toggle(flag)
 *              add(A) (one argument short on purpose)  noSuchMethod() (a method that does not exist, on purpose)
 *            text is a string, flag is a bool. A / B are trimmed (spaces and tabs) first: when the whole text is [-]digits
 *            the argument is an integer, else when the whole text parses as a floating-point number it is a float, else it is
 *            nil (an empty input is nil too).
 *   Result   Call = the call as written (a string in double quotes, a float as %.3f: add(20, 22), upper("kui"),
 *            add(1.500, 2)); Arguments = every argument as "<type> <value>" (int 20, float 1.500, string "kui", bool false;
 *            nil is just nil), "(none)" without arguments; Status = Success (class ok) or "Failed: <the host's error text>"
 *            (class bad) - "invalid argument count for kui-hello.add" or "extension method not found:
 *            kui-hello.noSuchMethod", both refused by the host from the plugin's registered argument counts before the call
 *            enters the extension (read with kui_extension_result_get_status / get_error); Results = every result as
 *            "<type> <value>", "(none)" when the call failed or returned nothing. The type of a result is the one the call
 *            gave back (KuiCExtensionValue.type).
 *   History  #history has one line per call: "<call> -> <results>" (the values without their types, joined by ", ", "(none)"
 *            without results) or "<call> -> failed"; six lines at most, newest last.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_MAX_LOG 6
#define KX_MAX_ARGS 2
#define KX_MAX_RESULTS 8
#define KX_ATTR_CAP 16

/* One extension value together with the ways it is written on the page. */
typedef struct {
    const char* type_name;     /* int / float / string / bool / nil (a literal) */
    KuiCExtensionValue value;  /* what the extension takes or gave; a string's bytes are in `text` */
    char* text;                /* a string value's bytes (malloc'd; NULL for the other types) */
    char* shown;               /* the value as written: 20, 1.500, "kui", false, nil (malloc'd) */
    char* label;               /* "<type> <shown>", or just nil for nil (malloc'd) */
} KxTyped;

/* What one extension call gave back. */
typedef struct {
    int ok;                              /* the call succeeded (status 0) */
    char* error;                         /* the host's error text when it did not (malloc'd) */
    size_t count;                        /* results kept (at most KX_MAX_RESULTS) */
    KxTyped values[KX_MAX_RESULTS];
} KxOutcome;

/* A toolbar button: its id, the method it calls and where each argument comes from, one letter per argument:
 * t = the string in #text, a / b = the number in #a / #b, f = the bool of #flag. */
typedef struct {
    const char* id;
    const char* method;
    const char* args;
} KxButton;

static const KxButton k_buttons[] = {
    {"bGreet", "greet", "t"},
    {"bAdd", "add", "ab"},
    {"bDescribeText", "describe", "t"},
    {"bDescribeA", "describe", "a"},
    {"bUpper", "upper", "t"},
    {"bReverse", "reverse", "t"},
    {"bRepeat", "repeat", "tb"},
    {"bWords", "wordCount", "t"},
    {"bToggle", "toggle", "f"},
    {"bBadArgs", "add", "a"},        /* add takes 2 arguments: the host refuses by the registered count */
    {"bMissing", "noSuchMethod", ""} /* there is no such method */
};

static KuiDocument* g_doc;
static char* g_log[KX_MAX_LOG]; /* the history lines, oldest first, owned here */
static size_t g_log_count;

static const char* or_empty(const char* text) {
    return text ? text : "";
}

/* printf into a fresh malloc'd string; NULL when memory runs out. */
static char* format_alloc(const char* format, ...) {
    va_list args;
    va_list again;
    int needed;
    char* text;
    va_start(args, format);
    va_copy(again, args);
    needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed < 0) {
        va_end(again);
        return NULL;
    }
    text = (char*)malloc((size_t)needed + 1);
    if (text) vsnprintf(text, (size_t)needed + 1, format, again);
    va_end(again);
    return text;
}

/* The parts joined by `separator` as a malloc'd string ("" without parts); NULL when memory runs out. */
static char* join_alloc(const char* const* parts, size_t count, const char* separator) {
    const size_t separator_length = strlen(separator);
    size_t total = 1;
    size_t i;
    char* text;
    char* at;
    for (i = 0; i < count; ++i) total += strlen(parts[i]) + (i ? separator_length : 0);
    text = (char*)malloc(total);
    if (!text) return NULL;
    at = text;
    for (i = 0; i < count; ++i) {
        const size_t length = strlen(parts[i]);
        if (i) {
            memcpy(at, separator, separator_length);
            at += separator_length;
        }
        memcpy(at, parts[i], length);
        at += length;
    }
    *at = '\0';
    return text;
}

/* The live value of a form control as a malloc'd string ("" when it has none); NULL only when memory runs out. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* value = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    if (!value) {
        value = (char*)malloc(1);
        if (value) value[0] = '\0';
    }
    return value;
}

/* A copy of the text without leading and trailing spaces and tabs ("" when nothing is left); NULL when memory runs out. */
static char* trimmed_dup(const char* text) {
    const char* begin = text + strspn(text, " \t");
    size_t length = strlen(begin);
    char* copy;
    while (length > 0 && (begin[length - 1] == ' ' || begin[length - 1] == '\t')) --length;
    copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, begin, length);
    copy[length] = '\0';
    return copy;
}

/* ---- Typed values -------------------------------------------------------------------------------------------------- */

static void typed_free(KxTyped* typed) {
    free(typed->text);
    free(typed->shown);
    free(typed->label);
    memset(typed, 0, sizeof *typed);
}

/* Finishes `out` once its value is set: takes `shown` (malloc'd) and writes the label. */
static void typed_finish(KxTyped* out, const char* type_name, char* shown) {
    out->type_name = type_name;
    out->shown = shown;
    out->label = strcmp(type_name, "nil") == 0 ? format_alloc("nil") : format_alloc("%s %s", type_name, or_empty(shown));
}

static void typed_nil(KxTyped* out) {
    memset(out, 0, sizeof *out);
    out->value.type = KUI_C_EXT_NIL;
    typed_finish(out, "nil", format_alloc("nil"));
}

static void typed_int(KxTyped* out, long long number) {
    memset(out, 0, sizeof *out);
    out->value.type = KUI_C_EXT_INT;
    out->value.int_value = number;
    typed_finish(out, "int", format_alloc("%lld", number));
}

static void typed_float(KxTyped* out, double number) {
    memset(out, 0, sizeof *out);
    out->value.type = KUI_C_EXT_FLOAT;
    out->value.float_value = number;
    typed_finish(out, "float", format_alloc("%.3f", number));
}

/* Takes `text` (malloc'd; NULL when memory ran out, which reads as the empty string). */
static void typed_string(KxTyped* out, char* text) {
    memset(out, 0, sizeof *out);
    out->text = text;
    out->value.type = KUI_C_EXT_STRING;
    out->value.string_value = or_empty(text);
    out->value.string_len = strlen(out->value.string_value);
    typed_finish(out, "string", format_alloc("\"%s\"", or_empty(text)));
}

static void typed_bool(KxTyped* out, int flag) {
    memset(out, 0, sizeof *out);
    out->value.type = KUI_C_EXT_BOOL;
    out->value.bool_value = flag ? 1 : 0;
    typed_finish(out, "bool", format_alloc("%s", flag ? "true" : "false"));
}

/* The text of #text, as a string argument. */
static void typed_text(KxTyped* out) {
    typed_string(out, control_value("text"));
}

/* The number in input #id: an integer when the whole (trimmed) text is [-]digits, a float when the whole text parses as one,
 * nil otherwise (an empty input too). */
static void typed_number(KxTyped* out, const char* id) {
    char* raw = control_value(id);
    char* text = raw ? trimmed_dup(raw) : NULL;
    int typed = 0;
    if (text && text[0]) {
        char* end = NULL;
        const long long integer = strtoll(text, &end, 10);
        if (end && *end == '\0') {
            typed_int(out, integer);
            typed = 1;
        } else {
            double number;
            end = NULL;
            number = strtod(text, &end);
            if (end && *end == '\0') {
                typed_float(out, number);
                typed = 1;
            }
        }
    }
    if (!typed) typed_nil(out);
    free(text);
    free(raw);
}

/* The live checked state of #flag, as a bool argument. */
static void typed_flag(KxTyped* out) {
    KuiElement* element = kuex_by_id(g_doc, "flag");
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    typed_bool(out, checked);
}

/* A string result of any length, malloc'd; NULL when it is not a string or memory runs out. */
static char* result_string(KuiExtensionResult* result, size_t index) {
    size_t length = 0;
    char* text;
    if (kui_extension_result_get_string(result, index, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_extension_result_get_string(result, index, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* The error text of a call whose status is not 0, malloc'd; NULL when there is none or memory runs out. */
static char* result_error(KuiExtensionResult* result) {
    size_t length = 0;
    char* text;
    if (kui_extension_result_get_error(result, NULL, 0, &length) != KUI_OK) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_extension_result_get_error(result, text, length + 1, NULL) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* A result value: the type is the one the call gave back. */
static void typed_from_result(KxTyped* out, KuiExtensionResult* result, size_t index) {
    KuiCExtensionValue value;
    memset(&value, 0, sizeof value);
    if (kui_extension_result_get_value(result, index, &value) != KUI_OK) value.type = KUI_C_EXT_NIL;
    switch (value.type) {
    case KUI_C_EXT_INT:
        typed_int(out, (long long)value.int_value);
        break;
    case KUI_C_EXT_FLOAT:
        typed_float(out, value.float_value);
        break;
    case KUI_C_EXT_STRING:
        typed_string(out, result_string(result, index));
        break;
    case KUI_C_EXT_BOOL:
        typed_bool(out, value.bool_value != 0);
        break;
    default:
        typed_nil(out);
        break;
    }
}

/* ---- The call ------------------------------------------------------------------------------------------------------ */

static void outcome_free(KxOutcome* outcome) {
    size_t i;
    for (i = 0; i < outcome->count; ++i) typed_free(&outcome->values[i]);
    free(outcome->error);
    memset(outcome, 0, sizeof *outcome);
}

/* Calls an extension method on #target: the typed results, or (status other than 0) the host's own error text. */
static void invoke_target(const char* method, const KuiCExtensionValue* args, size_t arg_count, KxOutcome* out) {
    KuiElement* target = kuex_by_id(g_doc, "target");
    KuiExtensionResult* result = NULL;
    KuiStatus invoked;
    int status = -1;
    size_t i;
    memset(out, 0, sizeof *out);
    if (!target) {
        out->error = format_alloc("page has no #target");
        return;
    }
    invoked = kui_document_extension_invoke(g_doc, target, method, 0, args, arg_count, KX_MAX_RESULTS, &result);
    kui_element_release(target);
    if (invoked != KUI_OK || !result) {
        out->error = format_alloc("kui_document_extension_invoke failed (%d)", (int)invoked);
        return;
    }
    if (kui_extension_result_get_status(result, &status) != KUI_OK) status = -1;
    if (status == 0) {
        size_t count = 0;
        out->ok = 1;
        kui_extension_result_get_count(result, &count);
        out->count = count < KX_MAX_RESULTS ? count : KX_MAX_RESULTS;
        for (i = 0; i < out->count; ++i) typed_from_result(&out->values[i], result, i);
    } else {
        out->error = result_error(result);
    }
    kui_extension_result_release(result);
}

/* The history is the last KX_MAX_LOG lines joined by "\n", written as one text. Takes ownership of `line`. */
static void history_line(char* line) {
    size_t total = 1;
    size_t i;
    char* text;
    char* at;
    if (!line) return;
    if (g_log_count == KX_MAX_LOG) {
        free(g_log[0]);
        memmove(&g_log[0], &g_log[1], (KX_MAX_LOG - 1) * sizeof g_log[0]);
        --g_log_count;
    }
    g_log[g_log_count++] = line;
    for (i = 0; i < g_log_count; ++i) total += strlen(g_log[i]) + 1;
    text = (char*)malloc(total);
    if (!text) return;
    at = text;
    for (i = 0; i < g_log_count; ++i) {
        const size_t length = strlen(g_log[i]);
        if (i) *at++ = '\n';
        memcpy(at, g_log[i], length);
        at += length;
    }
    *at = '\0';
    kuex_set_text(g_doc, "history", text);
    free(text);
}

/* Calls one method and lists this call as it happened in the result area. Frees the arguments' memory. */
static void call(const char* method, KxTyped* args, size_t arg_count) {
    const char* shown[KX_MAX_RESULTS];
    const char* labels[KX_MAX_RESULTS];
    KuiCExtensionValue values[KX_MAX_ARGS];
    KxOutcome outcome;
    char* shown_text;
    char* call_text;
    size_t i;

    for (i = 0; i < arg_count; ++i) {
        values[i] = args[i].value;
        shown[i] = or_empty(args[i].shown);
        labels[i] = or_empty(args[i].label);
    }
    shown_text = join_alloc(shown, arg_count, ", ");
    call_text = format_alloc("%s(%s)", method, or_empty(shown_text));
    invoke_target(method, values, arg_count, &outcome);

    kuex_set_text(g_doc, "rCall", or_empty(call_text));
    if (arg_count == 0) {
        kuex_set_text(g_doc, "rArgs", "(none)");
    } else {
        char* label_text = join_alloc(labels, arg_count, ", ");
        kuex_set_text(g_doc, "rArgs", or_empty(label_text));
        free(label_text);
    }

    if (outcome.ok) {
        char* label_text = NULL;
        char* result_text = NULL;
        for (i = 0; i < outcome.count; ++i) {
            shown[i] = or_empty(outcome.values[i].shown);
            labels[i] = or_empty(outcome.values[i].label);
        }
        if (outcome.count) {
            label_text = join_alloc(labels, outcome.count, ", ");
            result_text = join_alloc(shown, outcome.count, ", ");
        }
        kuex_set_class(g_doc, "rStatus", "ok");
        kuex_set_text(g_doc, "rStatus", "Success");
        kuex_set_text(g_doc, "rResults", outcome.count ? or_empty(label_text) : "(none)");
        history_line(format_alloc("%s -> %s", or_empty(call_text), outcome.count ? or_empty(result_text) : "(none)"));
        free(label_text);
        free(result_text);
    } else {
        char* status_text = format_alloc("Failed: %s", or_empty(outcome.error));
        kuex_set_class(g_doc, "rStatus", "bad");
        kuex_set_text(g_doc, "rStatus", or_empty(status_text));
        kuex_set_text(g_doc, "rResults", "(none)");
        history_line(format_alloc("%s -> failed", or_empty(call_text)));
        free(status_text);
    }

    outcome_free(&outcome);
    free(shown_text);
    free(call_text);
    for (i = 0; i < arg_count; ++i) typed_free(&args[i]);
}

/* A toolbar click: reads the arguments' live values and calls the button's method. */
static void on_button(KuiEvent* event, void* user_data) {
    const KxButton* button = (const KxButton*)user_data;
    KxTyped args[KX_MAX_ARGS];
    size_t count = 0;
    const char* source;
    (void)event;
    for (source = button->args; *source && count < KX_MAX_ARGS; ++source) {
        switch (*source) {
        case 't':
            typed_text(&args[count]);
            break;
        case 'a':
            typed_number(&args[count], "a");
            break;
        case 'b':
            typed_number(&args[count], "b");
            break;
        case 'f':
            typed_flag(&args[count]);
            break;
        default:
            typed_nil(&args[count]);
            break;
        }
        ++count;
    }
    call(button->method, args, count);
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[KX_ATTR_CAP];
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

    for (i = 0; i < sizeof k_buttons / sizeof k_buttons[0]; ++i) {
        if (kuex_on(g_doc, k_buttons[i].id, "click", on_button, (void*)&k_buttons[i])) return 1;
    }
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_extension_05_toolbar",
    "KUI — Extension Toolbar",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/05_toolbar/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
