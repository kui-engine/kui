/* native/extension/08_chart_widget (C version). Same page (examples/native/extension/08_chart_widget/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): <kui-hello id="chart" mode="chart">
 * paints bars in its onPaint from its attributes - series (four waveforms: 0 triangle / 1 ramp / 2 pulse / 3 noise),
 * bars (3 to 16), phase (frame number 0 to 39), color, labels (true / false, the values under the bars) and name (the
 * title). The runner installs kui_ext_hello from the executable's directory after the window exists and before the page
 * loads (the KUI_C_EXAMPLE_EXTENSIONS flag), so #chart is already a <kui-hello>.
 *   Controls  #title (input) -> the name attribute; #series (change) -> series, then the readout; #bars (input) -> bars and
 *             #barsVal, then the readout; #phase (input) -> phase and #phaseVal, then the readout; #color (change) -> color;
 *             #labels (change) -> labels "true" / "false". Every attribute the host sets reaches the extension as
 *             attributeChanged and it repaints.
 *   Readout   another road to the same numbers: the host calls the extension's getSeries(series, phase, bars) (three integer
 *             arguments, at most 16 results) and writes #values as "v0, v1, ..." (comma and one space) and #stats as
 *             "min <lowest> · max <highest> · avg <average, one decimal, rounded half away from zero>"; both read an em dash
 *             while there is no value. It runs once at startup, after every control change and after every animation step.
 *   Animate   while the #animate checkbox is checked (its live state), a 200 ms timer moves phase on by one (back to 0 after
 *             39): #phase is set silently, #phaseVal, the phase attribute and the readout follow.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 200
#define KX_PHASES 40
#define KX_MAX_RESULTS 16
#define KX_ATTR_CAP 16
#define KX_NUM_CAP 32
#define KX_VALUES_CAP 512
#define KX_STATS_CAP 128

static KuiDocument* g_doc;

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

/* The live value of a slider or a list as an integer (atoi of its text). */
static int int_control(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* The live checked state of a checkbox. */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    return checked;
}

static void set_chart_attr(const char* name, const char* value) {
    KuiElement* chart = kuex_by_id(g_doc, "chart");
    if (!chart) return;
    kui_element_set_attribute(chart, name, 0, value, 0);
    kui_element_release(chart);
}

/* Calls getSeries(series, phase, bars) on #chart and reads the integers it returned (nothing when the call failed). */
static size_t read_series(long long* numbers) {
    KuiCExtensionValue args[3];
    KuiElement* chart = kuex_by_id(g_doc, "chart");
    KuiExtensionResult* result = NULL;
    size_t kept = 0;
    int status = -1;
    size_t i;
    memset(args, 0, sizeof args);
    args[0].type = KUI_C_EXT_INT;
    args[0].int_value = int_control("series");
    args[1].type = KUI_C_EXT_INT;
    args[1].int_value = int_control("phase");
    args[2].type = KUI_C_EXT_INT;
    args[2].int_value = int_control("bars");
    if (!chart) return 0;
    if (kui_document_extension_invoke(g_doc, chart, "getSeries", 0, args, 3, KX_MAX_RESULTS, &result) != KUI_OK ||
        !result) {
        kui_element_release(chart);
        return 0;
    }
    kui_element_release(chart);
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0) {
        size_t count = 0;
        kui_extension_result_get_count(result, &count);
        kept = count < KX_MAX_RESULTS ? count : KX_MAX_RESULTS;
        for (i = 0; i < kept; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) != KUI_OK) value.int_value = 0;
            numbers[i] = (long long)value.int_value;
        }
    }
    kui_extension_result_release(result);
    return kept;
}

/* The host's readout: the same numbers the chart shows, got by calling the extension's getSeries. */
static void refresh_values(void) {
    long long numbers[KX_MAX_RESULTS];
    char values[KX_VALUES_CAP];
    char stats[KX_STATS_CAP];
    char average[KX_NUM_CAP];
    long long sum = 0;
    long long low = 0;
    long long high = 0;
    size_t used = 0;
    size_t count;
    size_t i;

    count = read_series(numbers);
    values[0] = '\0';
    for (i = 0; i < count; ++i) {
        const long long v = numbers[i];
        used += (size_t)snprintf(values + used, sizeof values - used, "%s%lld", i ? ", " : "", v);
        if (i == 0 || v < low) low = v;
        if (i == 0 || v > high) high = v;
        sum += v;
    }
    kuex_set_text(g_doc, "values", count ? values : "—");
    if (count == 0) {
        kuex_set_text(g_doc, "stats", "—");
        return;
    }
    snprintf(average, sizeof average, "%.1f", round((double)sum / (double)count * 10.0) / 10.0);
    snprintf(stats, sizeof stats, "min %lld · max %lld · avg %s", low, high, average);
    kuex_set_text(g_doc, "stats", stats);
}

static void on_title(KuiEvent* event, void* user_data) {
    char* value = control_value("title");
    (void)event;
    (void)user_data;
    if (value) set_chart_attr("name", value);
    free(value);
}

static void on_series(KuiEvent* event, void* user_data) {
    char* value = control_value("series");
    (void)event;
    (void)user_data;
    if (value) set_chart_attr("series", value);
    free(value);
    refresh_values();
}

static void on_bars(KuiEvent* event, void* user_data) {
    char* value = control_value("bars");
    (void)event;
    (void)user_data;
    if (value) {
        kuex_set_text(g_doc, "barsVal", value);
        set_chart_attr("bars", value);
    }
    free(value);
    refresh_values();
}

static void on_phase(KuiEvent* event, void* user_data) {
    char* value = control_value("phase");
    (void)event;
    (void)user_data;
    if (value) {
        kuex_set_text(g_doc, "phaseVal", value);
        set_chart_attr("phase", value);
    }
    free(value);
    refresh_values();
}

static void on_color(KuiEvent* event, void* user_data) {
    char* value = control_value("color");
    (void)event;
    (void)user_data;
    if (value) set_chart_attr("color", value);
    free(value);
}

static void on_labels(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_chart_attr("labels", control_checked("labels") ? "true" : "false");
}

/* Animate: while it is checked, phase moves on by one (39 is followed by 0); the slider is set silently. */
static void on_tick(void* user_data) {
    char next[KX_NUM_CAP];
    (void)user_data;
    if (!control_checked("animate")) return;
    snprintf(next, sizeof next, "%d", (int_control("phase") + 1) % KX_PHASES);
    kuex_set_value(g_doc, "phase", next);
    kuex_set_text(g_doc, "phaseVal", next);
    set_chart_attr("phase", next);
    refresh_values();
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
    g_doc = host->document;

    if (kuex_on(g_doc, "title", "input", on_title, NULL)) return 1;
    if (kuex_on(g_doc, "series", "change", on_series, NULL)) return 1;
    if (kuex_on(g_doc, "bars", "input", on_bars, NULL)) return 1;
    if (kuex_on(g_doc, "phase", "input", on_phase, NULL)) return 1;
    if (kuex_on(g_doc, "color", "change", on_color, NULL)) return 1;
    if (kuex_on(g_doc, "labels", "change", on_labels, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    refresh_values();
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_extension_08_chart_widget",
    "KUI — Extension Chart",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/08_chart_widget/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
