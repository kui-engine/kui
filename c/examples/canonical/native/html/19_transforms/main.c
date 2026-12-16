/* native/html/19_transforms (C version). Same page (examples/native/html/19_transforms/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): #box is an 80 x 80 square in the
 * middle of the stage (a small colour patch #mark in its top-left corner shows its orientation once it is turned), and
 * the dashed frame #ghost is where it sits without a transform. The sliders and drop-downs on the right write
 * translate / rotate / scale / skewX, the 3D perspective + rotateY, transform-origin and the order of the transform
 * functions as the inline transform and transform-origin of #box; the host reads the real result back once the engine
 * has applied it: the bounding box of #box (getBoundingClientRect includes the transform, relative to the top-left
 * corner of the dashed frame), the centers of the corner patch and of the center dot, and the transform string it just
 * wrote, shown as it is.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>

#define KX_VALUE_CAP 32
#define KX_TEXT_CAP 256

/* The example's state (the page is the view). */
static KuiDocument* g_doc;
static int g_tx = 0;
static int g_ty = 0;
static int g_rot = 0;
static int g_scale = 100; /* percent: 50 .. 200, step 25 */
static int g_skew = 0;
static int g_rot_y = 0;
static char g_origin[KX_VALUE_CAP] = "center";
static char g_order[KX_VALUE_CAP] = "forward";

static int rounded(float value) { return (int)lround((double)value); }

/* The bounding rect of the element with that id (all zero when it is missing). */
static KuiRect bounds_of(const char* id) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return rect;
    (void)kui_element_get_bounding_rect(element, &rect);
    kui_element_release(element);
    return rect;
}

/* The integer a slider currently shows (negative numbers included). */
static int slider_value(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atoi(value);
}

/* How the scale shows: 50 -> 0.5, 75 -> 0.75, 100 -> 1, 125 -> 1.25, 150 -> 1.5, 175 -> 1.75, 200 -> 2. */
static const char* scale_text(int percent) {
    switch (percent) {
        case 50: return "0.5";
        case 75: return "0.75";
        case 100: return "1";
        case 125: return "1.25";
        case 150: return "1.5";
        case 175: return "1.75";
        default: return "2";
    }
}

/* Writes the transform the state stands for into out. */
static void transform_text(char* out, size_t capacity) {
    char translate[64];
    char rotate[32];
    char scale[32];
    char skew[32];
    size_t used = 0;
    out[0] = '\0';
    if (g_rot_y != 0) {
        used = (size_t)snprintf(out, capacity, "perspective(240px) rotateY(%ddeg) ", g_rot_y);
    }
    snprintf(translate, sizeof translate, "translate(%dpx, %dpx)", g_tx, g_ty);
    snprintf(rotate, sizeof rotate, "rotate(%ddeg)", g_rot);
    snprintf(scale, sizeof scale, "scale(%s)", scale_text(g_scale));
    snprintf(skew, sizeof skew, "skewX(%ddeg)", g_skew);
    if (used >= capacity) return;
    if (strcmp(g_order, "forward") == 0) {
        snprintf(out + used, capacity - used, "%s %s %s %s", translate, rotate, scale, skew);
    } else {
        snprintf(out + used, capacity - used, "%s %s %s %s", skew, scale, rotate, translate);
    }
}

/* "x, y": where the center of rect is, relative to the top-left corner of the dashed frame, rounded. */
static void center_text(char* out, size_t capacity, KuiRect rect, KuiRect ghost) {
    snprintf(out, capacity, "%d, %d", rounded(rect.x + rect.width / 2 - ghost.x),
             rounded(rect.y + rect.height / 2 - ghost.y));
}

/* Reads the real result the engine applied (relative to the top-left corner of the dashed frame #ghost). */
static void refresh(void) {
    char text[96];
    KuiRect ghost;
    KuiRect box;
    KuiRect mark;
    KuiRect core;
    /* Working around an engine defect (registered as
     * T-BUG-GET-BOUNDING-CLIENT-RECT-IGNORES-THE-WHOLE-TRANSFORM-WHEN-IT-CONTAINS-PERSPECTIVE): with a perspective in the
     * transform the bounding box reads back as the untransformed one, so with a 3D transform (rotateY not 0) the three
     * readouts say n/a, and the picture is compared with Chrome by the pixel points in the test case. */
    if (g_rot_y != 0) {
        kuex_set_text(g_doc, "rBounds", "n/a (3D)");
        kuex_set_text(g_doc, "rMark", "n/a (3D)");
        kuex_set_text(g_doc, "rCore", "n/a (3D)");
        return;
    }
    ghost = bounds_of("ghost");
    box = bounds_of("box");
    mark = bounds_of("mark");
    core = bounds_of("core");
    snprintf(text, sizeof text, "%d, %d · %d × %d", rounded(box.x - ghost.x), rounded(box.y - ghost.y),
             rounded(box.width), rounded(box.height));
    kuex_set_text(g_doc, "rBounds", text);
    center_text(text, sizeof text, mark, ghost);
    kuex_set_text(g_doc, "rMark", text);
    center_text(text, sizeof text, core, ghost);
    kuex_set_text(g_doc, "rCore", text);
}

/* Writes the state as #box's transform and transform-origin, then reads the result back. */
static void update(void) {
    char transform[KX_TEXT_CAP];
    char css[KX_TEXT_CAP + KX_VALUE_CAP + 32];
    transform_text(transform, sizeof transform);
    kuex_set_style(g_doc, "box", "transform", transform);
    kuex_set_style(g_doc, "box", "transform-origin", g_origin);
    snprintf(css, sizeof css, "transform: %s; transform-origin: %s", transform, g_origin);
    kuex_set_text(g_doc, "css", css);
    refresh();
}

static void on_tx(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_tx = slider_value("tx");
    snprintf(text, sizeof text, "%dpx", g_tx);
    kuex_set_text(g_doc, "txValue", text);
    update();
}

static void on_ty(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_ty = slider_value("ty");
    snprintf(text, sizeof text, "%dpx", g_ty);
    kuex_set_text(g_doc, "tyValue", text);
    update();
}

static void on_rot(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_rot = slider_value("rot");
    snprintf(text, sizeof text, "%ddeg", g_rot);
    kuex_set_text(g_doc, "rotValue", text);
    update();
}

static void on_scale(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_scale = slider_value("scale");
    kuex_set_text(g_doc, "scaleValue", scale_text(g_scale));
    update();
}

static void on_skew(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_skew = slider_value("skew");
    snprintf(text, sizeof text, "%ddeg", g_skew);
    kuex_set_text(g_doc, "skewValue", text);
    update();
}

static void on_rot_y(KuiEvent* event, void* user_data) {
    char text[KX_VALUE_CAP];
    (void)event;
    (void)user_data;
    g_rot_y = slider_value("rotY");
    snprintf(text, sizeof text, "%ddeg", g_rot_y);
    kuex_set_text(g_doc, "rotYValue", text);
    update();
}

static void on_origin(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "origin", g_origin, sizeof g_origin);
    update();
}

static void on_order(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "order", g_order, sizeof g_order);
    update();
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
    update();
    return kuex_on(g_doc, "tx", "input", on_tx, NULL) ||
           kuex_on(g_doc, "ty", "input", on_ty, NULL) ||
           kuex_on(g_doc, "rot", "input", on_rot, NULL) ||
           kuex_on(g_doc, "scale", "input", on_scale, NULL) ||
           kuex_on(g_doc, "skew", "input", on_skew, NULL) ||
           kuex_on(g_doc, "rotY", "input", on_rot_y, NULL) ||
           kuex_on(g_doc, "origin", "change", on_origin, NULL) ||
           kuex_on(g_doc, "order", "change", on_order, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_html_19_transforms",
    "KUI — Transforms",
    800, 600,
    0,
    "native/html/19_transforms/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
