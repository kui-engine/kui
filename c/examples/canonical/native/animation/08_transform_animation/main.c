/* native/animation/08_transform_animation (C version). Same page (examples/native/animation/08_transform_animation/
 * page.html, shared by every language) and the same host logic as the C++ master (main.cpp next to that page): one
 * @keyframes moves (translateX), spins (rotate) and scales a box at once. Three check boxes choose which transforms take
 * part (the host sets data-combo on the stage: r / s / t / rs / rt / st / rst, one keyframes set each); the left Live box
 * keeps playing back and forth, the right Frame box is born paused and the Frame slider changes its negative
 * animation-delay to park it at a chosen point of the pass; three readouts show the value of each transform at that frame.
 * Every change is logged and the theme button flips data-theme on <html>.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_PASS_MS 2400   /* one pass, as in the page's animation-duration */
#define KX_LOG_LINES 6

static KuiDocument* g_doc;
static int g_rotate = 1;
static int g_scale = 1;
static int g_translate = 1;
static int g_frame = 25;     /* the Frame box is parked at this percent of one pass */
static int g_seq = 1;        /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][64];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * 64 + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* The chosen transforms -> data-combo on the stage (a combination of r / s / t, none when nothing is chosen) and the tag. */
static void apply_combo(void) {
    char combo[8];
    char label[48];
    KuiElement* lab;
    combo[0] = '\0';
    label[0] = '\0';
    if (g_rotate) {
        strcat(combo, "r");
        strcat(label, "rotate");
    }
    if (g_scale) {
        strcat(combo, "s");
        strcat(label, label[0] ? " + scale" : "scale");
    }
    if (g_translate) {
        strcat(combo, "t");
        strcat(label, label[0] ? " + translate" : "translate");
    }
    if (!combo[0]) {
        strcpy(combo, "none");
        strcpy(label, "none");
    }
    lab = kuex_by_id(g_doc, "lab");
    if (lab) {
        kui_element_set_attribute(lab, "data-combo", 0, combo, 0);
        kui_element_release(lab);
    }
    kuex_set_text(g_doc, "combo", label);
}

/* The Frame box's progress: a negative animation-delay parks the paused animation at frame% of one pass; the readouts are
 * the value of each transform at that frame (translateX -40 -> 40 px, rotate 0 -> 360 deg, scale 0.8 -> 1.2, linear;
 * a transform that is not chosen reads "off"). */
static void apply_frame(void) {
    char text[48];
    int hundredths;
    snprintf(text, sizeof text, "-%dms", g_frame * KX_PASS_MS / 100);
    kuex_set_style(g_doc, "frameBox", "animation-delay", text);
    snprintf(text, sizeof text, "%d%%", g_frame);
    kuex_set_text(g_doc, "frameValue", text);
    snprintf(text, sizeof text, "Frame at %d%%", g_frame);
    kuex_set_text(g_doc, "frameLabel", text);
    if (g_translate) snprintf(text, sizeof text, "%d px", -40 + g_frame * 4 / 5);
    else snprintf(text, sizeof text, "off");
    kuex_set_text(g_doc, "rowTranslate", text);
    if (g_rotate) snprintf(text, sizeof text, "%d deg", g_frame * 18 / 5);
    else snprintf(text, sizeof text, "off");
    kuex_set_text(g_doc, "rowRotate", text);
    hundredths = 80 + g_frame * 2 / 5;
    if (g_scale) snprintf(text, sizeof text, "%d.%02d", hundredths / 100, hundredths % 100);
    else snprintf(text, sizeof text, "off");
    kuex_set_text(g_doc, "rowScale", text);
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

/* A check box changed: read it, update the page's combination, log one line. */
static void toggled(const char* id, const char* name, int* flag) {
    char reason[64];
    *flag = is_checked(id);
    apply_combo();
    apply_frame();
    snprintf(reason, sizeof reason, "%s: %s", name, *flag ? "on" : "off");
    push_log(reason);
}

static void on_rotate(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggled("chkRotate", "rotate", &g_rotate);
}

static void on_scale(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggled("chkScale", "scale", &g_scale);
}

static void on_translate(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    toggled("chkTranslate", "translate", &g_translate);
}

static void on_frame(KuiEvent* event, void* user_data) {
    char value[32];
    char reason[64];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "frame", value, sizeof value);
    g_frame = atoi(value);
    apply_frame();
    snprintf(reason, sizeof reason, "frame: %d%%", g_frame);
    push_log(reason);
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
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    return kuex_on(g_doc, "chkRotate", "change", on_rotate, NULL) ||
           kuex_on(g_doc, "chkScale", "change", on_scale, NULL) ||
           kuex_on(g_doc, "chkTranslate", "change", on_translate, NULL) ||
           kuex_on(g_doc, "frame", "input", on_frame, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_animation_08_transform_animation",
    "KUI — Transform Animation",
    800, 600,
    0,
    "native/animation/08_transform_animation/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
