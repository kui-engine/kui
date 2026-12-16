/* native/html/06_images (C version). Same page (examples/native/html/06_images/page.html, shared by every language) and
 * the same host logic as the C++ master (main.cpp next to that page): the page's #frame is a fixed-size box holding three
 * images (two SVGs, 300x200 landscape and 200x300 portrait, and a 96x64 bitmap PNG), of which one is shown at a time. The
 * controls on the right change object-fit (fill / contain / cover / none / scale-down), object-position (center / left
 * top / right bottom), the frame's size (wide / tall / square) and border-radius: 50% (a round frame). Every image has
 * four quadrants in four colours plus a white circle (block) in the middle, so how it is scaled, cropped or left out
 * shows in which corner has which colour. "natural size" is the laid-out size of three invisible, unsized twins of those
 * images (#probe...) - it exists only after the image has been decoded, so the host reads it again in their load events
 * - and "frame size" is #frame's bounding box; both are read back, not hard-coded.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_PICTURES 3
#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 96

static const char* const k_pictures[KX_PICTURES] = {"picL", "picP", "picB"};
static const char* const k_probes[KX_PICTURES] = {"probeL", "probeP", "probeB"};

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static char g_source[KX_VALUE_CAP] = "landscape";
static char g_fit[KX_VALUE_CAP] = "fill";
static char g_position[KX_VALUE_CAP] = "50% 50%";
static char g_shape[KX_VALUE_CAP] = "wide";
static int g_round = 0;

typedef struct {
    const char* id; /* the <select> */
    char* value;    /* the state field it fills */
} KxSelect;

static const KxSelect k_selects[] = {
    {"source", g_source},
    {"fit", g_fit},
    {"position", g_position},
    {"shape", g_shape},
};

static int rounded(float value) { return (int)lround((double)value); }

/* "<w> x <h>" with U+00D7 between the two numbers. */
static void size_text(char* buf, size_t capacity, float w, float h) {
    snprintf(buf, capacity, "%d \xC3\x97 %d", rounded(w), rounded(h));
}

static const char* fit_note(const char* fit) {
    if (strcmp(fit, "contain") == 0) return "scaled to fit inside the frame, aspect ratio kept (empty bars)";
    if (strcmp(fit, "cover") == 0) return "scaled to cover the frame, aspect ratio kept (edges cropped)";
    if (strcmp(fit, "none") == 0) return "shown at its natural size, cropped by the frame";
    if (strcmp(fit, "scale-down") == 0) return "the smaller of none and contain";
    return "stretched to fill the frame, aspect ratio ignored";
}

/* The picture shown now: its <img> (#pic...) and its invisible twin (#probe...). */
static const char* picture_id(void) {
    if (strcmp(g_source, "portrait") == 0) return "picP";
    if (strcmp(g_source, "bitmap") == 0) return "picB";
    return "picL";
}

static const char* probe_id(void) {
    if (strcmp(g_source, "portrait") == 0) return "probeP";
    if (strcmp(g_source, "bitmap") == 0) return "probeB";
    return "probeL";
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

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    (void)kui_element_get_bounding_rect(element, &rect);
    kui_element_release(element);
    return rect;
}

/* What the engine laid out: the natural size of the shown picture (its invisible twin's size) and the frame's size. */
static void measure(void) {
    const KuiRect natural = bounds_of(probe_id());
    const KuiRect frame = bounds_of("frame");
    char text[KX_TEXT_CAP];
    if (natural.width > 0) {
        size_text(text, sizeof text, natural.width, natural.height);
        kuex_set_text(g_doc, "naturalSize", text);
    } else {
        kuex_set_text(g_doc, "naturalSize", "-");
    }
    size_text(text, sizeof text, frame.width, frame.height);
    kuex_set_text(g_doc, "frameSize", text);
}

/* Writes the state as the frame's and the pictures' inline style. */
static void apply_all(void) {
    const char* shown = picture_id();
    const int wide = strcmp(g_shape, "wide") == 0;
    const int tall = strcmp(g_shape, "tall") == 0;
    char tag[KX_TEXT_CAP];
    int i;
    for (i = 0; i < KX_PICTURES; ++i) {
        kuex_set_class(g_doc, k_pictures[i], strcmp(k_pictures[i], shown) == 0 ? "on" : "");
        kuex_set_style(g_doc, k_pictures[i], "object-fit", g_fit);
        kuex_set_style(g_doc, k_pictures[i], "object-position", g_position);
    }
    kuex_set_style(g_doc, "frame", "width", wide ? "220px" : tall ? "140px" : "180px");
    kuex_set_style(g_doc, "frame", "height", wide ? "140px" : tall ? "220px" : "180px");
    kuex_set_style(g_doc, "frame", "border-radius", g_round ? "50%" : "0px");
    snprintf(tag, sizeof tag, "object-fit: %s", g_fit);
    kuex_set_text(g_doc, "fitTag", tag);
    kuex_set_text(g_doc, "fitNote", fit_note(g_fit));
    measure();
}

/* The four drop-downs: source, object-fit, object-position and frame size. */
static void on_select(KuiEvent* event, void* user_data) {
    const KxSelect* entry = (const KxSelect*)user_data;
    (void)event;
    kuex_get_value(g_doc, entry->id, entry->value, KX_VALUE_CAP);
    apply_all();
}

static void on_round(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_round = is_checked("round");
    apply_all();
}

/* The natural size exists only after the image has been decoded: read it again in the twins' load events. */
static void on_load(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    measure();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens and the
 * page's --im-bg token. */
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
    measure();
    for (i = 0; i < KX_PICTURES; ++i) {
        if (kuex_on(g_doc, k_probes[i], "load", on_load, NULL)) return 1;
    }
    for (i = 0; i < sizeof k_selects / sizeof k_selects[0]; ++i) {
        if (kuex_on(g_doc, k_selects[i].id, "change", on_select, (void*)&k_selects[i])) return 1;
    }
    return kuex_on(g_doc, "round", "change", on_round, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_06_images",
    "KUI — Images",
    800, 600,
    0,
    "native/html/06_images/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
