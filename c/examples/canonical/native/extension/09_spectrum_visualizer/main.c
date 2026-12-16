/* native/extension/09_spectrum_visualizer (C version). Same page (examples/native/extension/09_spectrum_visualizer/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): <kui-hello id="spectrum"
 * mode="spectrum"> advances its own frame number by `speed` steps on every tick and asks for a repaint (onTick +
 * scheduleRepaint), onPaint draws the LED cells and the peak caps from the frame number; onNeedsTick answers "no tick" while
 * the paused attribute is true, so the page can sleep. The runner installs kui_ext_hello from the executable's directory
 * after the window exists and before the page loads (the KUI_C_EXAMPLE_EXTENSIONS flag), so #spectrum is already a <kui-hello>.
 *   Playback #run: running -> sets paused="true", the button reads Resume and #state reads Paused; paused -> sets
 *            paused="false", the button reads Pause and #state reads Running.
 *            #step: pauses first (as above), then calls the extension's setFrame(current frame + 1) (the fourth result of
 *            getElementStats is the current frame; setFrame sets this element's frame number inside the extension and asks
 *            for a repaint).
 *            #reset: pauses first, then calls setFrame(0) (the frame number goes back to 0).
 *   Controls #speed (input) -> the speed attribute and #speedVal; #bands (input) -> the bands attribute and #bandsVal;
 *            #color (change) -> the color attribute; #peak (change) -> the peak attribute "true" / "false".
 *   Readout  every 250 ms: #frame = the fourth result of getElementStats (the frame number), #ticks = the second (the ticks
 *            the extension counted for this element), #paints = the first (how many times it painted); #levels =
 *            getSpectrum(frame, the value of #bands) (two integer arguments, at most 24 results), the levels of the bands as
 *            "v0, v1, ..." joined by a comma and a space ("—" when there are none). After a pause Ticks stops growing (the
 *            extension no longer asks for ticks); every action also refreshes the readout at once.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 250
#define KX_MAX_STATS 8   /* getElementStats: paints, ticks, attrChanges, frame */
#define KX_MAX_LEVELS 24 /* getSpectrum: one level per band, 24 bands at most */
#define KX_NUM_CAP 32
#define KX_LEVELS_CAP 640 /* 24 levels of up to 20 digits, each followed by ", " */

static KuiDocument* g_doc;
static int g_paused;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static KuiCExtensionValue int_arg(long long number) {
    KuiCExtensionValue value;
    memset(&value, 0, sizeof value);
    value.type = KUI_C_EXT_INT;
    value.int_value = number;
    return value;
}

/* Calls an extension method on #spectrum and reads its results as integers into `ints` (room for max_results; the ones
 * the call did not give stay 0). Returns how many results came back, 0 when the call failed. */
static size_t invoke_spectrum(const char* method, const KuiCExtensionValue* args, size_t arg_count, size_t max_results,
                              long long* ints) {
    KuiElement* element = kuex_by_id(g_doc, "spectrum");
    KuiExtensionResult* result = NULL;
    int status = -1;
    size_t count = 0;
    size_t i;
    KuiStatus invoked;
    for (i = 0; i < max_results; ++i) ints[i] = 0;
    if (!element) return 0;
    invoked = kui_document_extension_invoke(g_doc, element, method, 0, args, arg_count, max_results, &result);
    kui_element_release(element);
    if (invoked != KUI_OK || !result) return 0;
    if (kui_extension_result_get_status(result, &status) != KUI_OK) status = -1;
    if (status == 0) {
        kui_extension_result_get_count(result, &count);
        if (count > max_results) count = max_results;
        for (i = 0; i < count; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) == KUI_OK) ints[i] = (long long)value.int_value;
        }
    }
    kui_extension_result_release(result);
    return status == 0 ? count : 0;
}

/* The frame number: the fourth result of getElementStats (the extension's count of paints, ticks, attribute changes, frame). */
static long long current_frame(void) {
    long long stats[KX_MAX_STATS];
    invoke_spectrum("getElementStats", NULL, 0, KX_MAX_STATS, stats);
    return stats[3];
}

/* The readout: Frame / Ticks / Paints from getElementStats, Levels from getSpectrum(frame, bands). */
static void refresh(void) {
    long long stats[KX_MAX_STATS];
    long long levels[KX_MAX_LEVELS];
    KuiCExtensionValue args[2];
    char text[KX_NUM_CAP];
    char value[KX_NUM_CAP];
    char levels_text[KX_LEVELS_CAP];
    size_t level_count;
    size_t used = 0;
    size_t i;
    long long frame;
    int bands;

    invoke_spectrum("getElementStats", NULL, 0, KX_MAX_STATS, stats);
    frame = stats[3];
    snprintf(text, sizeof text, "%lld", frame);
    kuex_set_text(g_doc, "frame", text);
    snprintf(text, sizeof text, "%lld", stats[1]);
    kuex_set_text(g_doc, "ticks", text);
    snprintf(text, sizeof text, "%lld", stats[0]);
    kuex_set_text(g_doc, "paints", text);

    kuex_get_value(g_doc, "bands", value, sizeof value);
    bands = atoi(value);
    args[0] = int_arg(frame);
    args[1] = int_arg(bands);
    level_count = invoke_spectrum("getSpectrum", args, 2, KX_MAX_LEVELS, levels);
    levels_text[0] = '\0';
    for (i = 0; i < level_count; ++i) {
        const int written = snprintf(levels_text + used, sizeof levels_text - used, "%s%lld", i ? ", " : "", levels[i]);
        if (written < 0 || (size_t)written >= sizeof levels_text - used) break;
        used += (size_t)written;
    }
    kuex_set_text(g_doc, "levels", levels_text[0] ? levels_text : "—");
}

/* Paused: the paused attribute, the button label and the state line follow the flag. */
static void set_paused(int paused) {
    g_paused = paused;
    set_attr("spectrum", "paused", paused ? "true" : "false");
    kuex_set_text(g_doc, "run", paused ? "Resume" : "Pause");
    kuex_set_text(g_doc, "state", paused ? "Paused" : "Running");
}

/* setFrame(frame): the extension sets this element's frame number and asks for a repaint (no results). */
static void set_frame(long long frame) {
    KuiCExtensionValue arg = int_arg(frame);
    long long ignored[1];
    invoke_spectrum("setFrame", &arg, 1, 1, ignored);
}

static void on_run(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_paused(!g_paused);
    refresh();
}

/* Step: pause, then one frame forward. */
static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_paused(1);
    set_frame(current_frame() + 1);
    refresh();
}

/* Reset: pause, then back to frame 0. */
static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_paused(1);
    set_frame(0);
    refresh();
}

static void on_speed(KuiEvent* event, void* user_data) {
    char value[KX_NUM_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "speed", value, sizeof value);
    kuex_set_text(g_doc, "speedVal", value);
    set_attr("spectrum", "speed", value);
}

static void on_bands(KuiEvent* event, void* user_data) {
    char value[KX_NUM_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "bands", value, sizeof value);
    kuex_set_text(g_doc, "bandsVal", value);
    set_attr("spectrum", "bands", value);
    refresh();
}

static void on_color(KuiEvent* event, void* user_data) {
    char value[KX_NUM_CAP];
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "color", value, sizeof value);
    set_attr("spectrum", "color", value);
}

/* The live checked state of #peak decides the peak attribute. */
static void on_peak(KuiEvent* event, void* user_data) {
    KuiElement* element = kuex_by_id(g_doc, "peak");
    int checked = 0;
    (void)event;
    (void)user_data;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    set_attr("spectrum", "peak", checked ? "true" : "false");
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[KX_NUM_CAP];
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

static void on_tick(void* user_data) {
    (void)user_data;
    refresh();
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;

    if (kuex_on(g_doc, "run", "click", on_run, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "speed", "input", on_speed, NULL)) return 1;
    if (kuex_on(g_doc, "bands", "input", on_bands, NULL)) return 1;
    if (kuex_on(g_doc, "color", "change", on_color, NULL)) return 1;
    if (kuex_on(g_doc, "peak", "change", on_peak, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;

    refresh();
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_extension_09_spectrum_visualizer",
    "KUI — Spectrum Visualizer",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/extension/09_spectrum_visualizer/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
