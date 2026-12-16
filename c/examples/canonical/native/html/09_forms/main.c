/* native/html/09_forms (C version). Same page (examples/native/html/09_forms/page.html, shared by every language) and the
 * same host logic as the C++ master (main.cpp next to that page): the page's #form holds a text box, an email box, a
 * password box (that can be switched to plain text), a drop-down, a slider, check boxes, radio buttons and a text area.
 * The host listens for input and change only on #form (the events bubble up from the controls), and after every event
 * writes what each control really holds right now (what the user just typed or picked: the control's own value /
 * checked, not the content attribute) into "Live values" and counts how many input / change events it has heard.
 * "Submit" checks the shape of the name and the email and answers in the output box, "Reset" puts every control back to
 * its initial state.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>

#define KX_LIST_CAP 32
#define KX_CLASS_CAP 16

/* The example's state (the page is the view): how many input / change events #form has seen. */
static KuiDocument* g_doc;
static int g_inputs;
static int g_changes;

/* Memory: an allocation failure ends the example (every string here is short). */
static void* kx_alloc(size_t size) {
    void* memory = malloc(size);
    if (!memory) {
        fputs("forms: out of memory\n", stderr);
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

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* The live value of a form control as a malloc'd string of any length ("" when the element is missing); free() it. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    return text ? text : kx_dup("");
}

/* Whether the check box / radio button with that id is checked right now. */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

/* Sets a check box / radio button (no change event). */
static void set_control_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_checked(element, checked ? 1 : 0);
    kui_element_release(element);
}

/* The "shape" of an address: something before the @, and after it a dot with something on both sides of it. */
static int looks_like_email(const char* text) {
    const char* at = strchr(text, '@');
    const char* dot;
    if (!at || at == text) return 0;
    dot = strchr(at + 1, '.');
    return dot && dot > at + 1 && dot[1] != '\0' && strchr(at + 1, '@') == NULL;
}

/* The number of characters (UTF-8 start bytes; continuation bytes are not counted). */
static int char_count(const char* text) {
    int count = 0;
    for (; *text; ++text) {
        if (((unsigned char)*text & 0xC0) != 0x80) ++count;
    }
    return count;
}

/* The ticked interests in the fixed order news, tips, beta, joined with ", "; "none" when there is none. */
static void interests_text(char* out, size_t capacity) {
    static const char* const k_ids[] = {"news", "tips", "beta"};
    size_t used = 0;
    size_t i;
    out[0] = '\0';
    for (i = 0; i < sizeof k_ids / sizeof k_ids[0]; ++i) {
        if (!control_checked(k_ids[i])) continue;
        used += (size_t)snprintf(out + used, capacity - used, "%s%s", used ? ", " : "", k_ids[i]);
    }
    if (out[0] == '\0') snprintf(out, capacity, "none");
}

static const char* contact_text(void) {
    if (control_checked("contactPhone")) return "phone";
    if (control_checked("contactNone")) return "none";
    return "email";
}

/* Reads every control as it is right now and writes it into "Live values". */
static void refresh(void) {
    char interests[KX_LIST_CAP];
    char* value;
    const char* p;
    int lines;

    value = control_value("name");
    kuex_set_text(g_doc, "vName", value[0] ? value : "(empty)");
    free(value);

    value = control_value("email");
    if (value[0]) {
        set_text_owned("vEmail", fmt_dup("%s%s", value, looks_like_email(value) ? " (ok)" : " (bad)"));
    } else {
        kuex_set_text(g_doc, "vEmail", "(empty)");
    }
    free(value);

    value = control_value("password");
    set_text_owned("vPassword", fmt_dup("%d chars", char_count(value)));
    free(value);

    value = control_value("plan");
    kuex_set_text(g_doc, "vPlan", value);
    free(value);

    value = control_value("age");
    kuex_set_text(g_doc, "vAge", value);
    kuex_set_text(g_doc, "ageValue", value);
    free(value);

    interests_text(interests, sizeof interests);
    kuex_set_text(g_doc, "vInterests", interests);
    kuex_set_text(g_doc, "vContact", contact_text());

    value = control_value("msg");
    lines = value[0] ? 1 : 0;
    for (p = value; *p; ++p) {
        if (*p == '\n') ++lines;
    }
    if (lines > 1) {
        set_text_owned("vMsg", fmt_dup("%d chars · %d lines", char_count(value), lines));
    } else {
        set_text_owned("vMsg", fmt_dup("%d chars", char_count(value)));
    }
    free(value);

    set_text_owned("vEvents", fmt_dup("input %d · change %d", g_inputs, g_changes));

    /* "Show password" ticked turns the password box into a plain text box (the value stays). */
    set_attr("password", "type", control_checked("showPw") ? "text" : "password");
}

/* Writes the text into the output box; the class is "out", "out ok" or "out bad". */
static void show_output(const char* text, const char* kind) {
    char class_name[KX_CLASS_CAP];
    kuex_set_text(g_doc, "output", text);
    if (kind[0]) snprintf(class_name, sizeof class_name, "out %s", kind);
    else snprintf(class_name, sizeof class_name, "out");
    kuex_set_class(g_doc, "output", class_name);
}

static void submit(void) {
    char* name = control_value("name");
    char* email = control_value("email");
    if (name[0] == '\0') {
        show_output("Please enter your name.", "bad");
    } else if (email[0] != '\0' && !looks_like_email(email)) {
        show_output("That email does not look like an address.", "bad");
    } else {
        char interests[KX_LIST_CAP];
        char* plan = control_value("plan");
        char* text;
        interests_text(interests, sizeof interests);
        text = fmt_dup("Hello, %s! Form submitted.\nPlan %s · contact %s · interests %s", name, plan, contact_text(),
                       interests);
        show_output(text, "ok");
        free(text);
        free(plan);
    }
    free(name);
    free(email);
}

/* Puts every control back to its initial state (silently: no input / change event), zeroes the counters. */
static void reset(void) {
    kuex_set_value(g_doc, "name", "");
    kuex_set_value(g_doc, "email", "");
    kuex_set_value(g_doc, "password", "");
    set_control_checked("showPw", 0);
    kuex_set_value(g_doc, "plan", "free");
    kuex_set_value(g_doc, "age", "50");
    set_control_checked("news", 0);
    set_control_checked("tips", 0);
    set_control_checked("beta", 0);
    set_control_checked("contactEmail", 1);
    kuex_set_value(g_doc, "msg", "");
    g_inputs = 0;
    g_changes = 0;
    show_output("Fill in the form and click Submit.", "");
    refresh();
}

/* Every input / change from the controls bubbles up to #form. */
static void on_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_inputs;
    refresh();
}

static void on_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    ++g_changes;
    refresh();
}

static void on_submit(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    submit();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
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
    g_doc = host->document;
    refresh();
    return kuex_on(g_doc, "form", "input", on_input, NULL) || kuex_on(g_doc, "form", "change", on_change, NULL) ||
           kuex_on(g_doc, "submitBtn", "click", on_submit, NULL) || kuex_on(g_doc, "resetBtn", "click", on_reset, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_09_forms",
    "KUI — Forms",
    800, 600,
    0,
    "native/html/09_forms/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
