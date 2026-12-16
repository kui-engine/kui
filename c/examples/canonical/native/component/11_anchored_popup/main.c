/* native/component/11_anchored_popup (C version). Same page (examples/native/component/11_anchored_popup/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): anchored popup positioning,
 * i.e. Element::positionRelativeTo(anchor, placement, PositioningOptions), a one-shot method. The popup #popup is an ordinary
 * position: fixed element that starts at display: none. Clicking one of the five anchor buttons on the stage (four corners and
 * the middle) makes the host show the popup first (while it is display: none it has no layout box and the positioning is a
 * no-op), then call positionRelativeTo: the engine takes the placement ("<side>" or "<side>-<align>", side top / bottom /
 * left / right, align start / center / end, no align = center), writes left / top into its inline style, flips to the opposite
 * side when it does not fit (flip), then clamps it into the viewport (clamp, at least margin pixels from the edge), and keeps
 * offset pixels between anchor and popup. The right side switches side and align, turns flip and clamp on and off and drags
 * the offset and margin sliders; while the popup is open every change positions it again at once.
 * The Result card reads back what the engine really did, not what the host computed: the bounding boxes of the popup and the
 * anchor tell which side of the anchor the popup landed on (top / bottom / left / right, overlap when it touches none), whether
 * it was flipped (the side differs from the requested one) and its top-left corner. Clicking the same anchor again, Esc, or
 * clicking an empty spot of the stage closes it; the anchors, the popup and the control column (all with the keep class) do
 * not close it. The anchor buttons carry aria-haspopup / aria-expanded (true on the open one).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stdint.h>

#define KX_ID_CAP 16
#define KX_NAME_CAP 64
#define KX_PLACE_CAP 32 /* "<side>-<align>" */
#define KX_TEXT_CAP 64
#define KX_KEY_CAP 32
#define KX_ANCHOR_COUNT 5
#define KX_SIDE_COUNT 4
#define KX_ALIGN_COUNT 3

static const char* const k_anchors[KX_ANCHOR_COUNT] = {"aTL", "aTR", "aC", "aBL", "aBR"};
static const char* const k_side_ids[KX_SIDE_COUNT] = {"sideTop", "sideBottom", "sideLeft", "sideRight"};
static const char* const k_sides[KX_SIDE_COUNT] = {"top", "bottom", "left", "right"};
static const char* const k_align_ids[KX_ALIGN_COUNT] = {"alignStart", "alignCenter", "alignEnd"};
static const char* const k_aligns[KX_ALIGN_COUNT] = {"start", "center", "end"};

static KuiDocument* g_doc;
static char g_anchor[KX_ID_CAP]; /* id of the anchor button that is open now, "" = closed */
static char g_side[KX_ID_CAP] = "bottom";
static char g_align[KX_ID_CAP] = "start";
static int g_flip = 1;
static int g_clamp = 1;
static int g_offset = 6;
static int g_margin = 8;

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

/* Whether the check box with that id is ticked right now. */
static int is_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked;
}

/* The integer a range input holds right now (0 when it is empty). */
static int slider_value(const char* id) {
    char text[KX_TEXT_CAP];
    kuex_get_value(g_doc, id, text, sizeof text);
    return text[0] == '\0' ? 0 : (int)strtol(text, NULL, 10);
}

/* The element's bounding box (all zeroes when it cannot be read). */
static KuiRect rect_of(KuiElement* element) {
    KuiRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    if (kui_element_get_bounding_rect(element, &rect) != KUI_OK) {
        rect.x = rect.y = rect.width = rect.height = 0.0f;
    }
    return rect;
}

/* Omitting the align means center (the engine's default), so the Center align is written as the side alone. */
static void placement(char* buf, size_t capacity) {
    if (strcmp(g_align, "center") == 0) snprintf(buf, capacity, "%s", g_side);
    else snprintf(buf, capacity, "%s-%s", g_side, g_align);
}

static void show_result(KuiElement* anchor, KuiElement* popup, const char* place) {
    const KuiRect a = rect_of(anchor);
    const KuiRect p = rect_of(popup);
    const float eps = 1.0f;
    const char* landed = "overlap";
    char name[KX_NAME_CAP];
    char text[KX_TEXT_CAP];
    size_t length = 0;
    int has = 0;
    int flipped;
    if (p.y + p.height <= a.y + eps) landed = "top";
    else if (p.y >= a.y + a.height - eps) landed = "bottom";
    else if (p.x + p.width <= a.x + eps) landed = "left";
    else if (p.x >= a.x + a.width - eps) landed = "right";
    flipped = strcmp(landed, g_side) != 0 && strcmp(landed, "overlap") != 0;
    name[0] = '\0';
    if (kui_element_has_attribute(anchor, "data-name", 0, &has) == KUI_OK && has) {
        if (kui_element_get_attribute(anchor, "data-name", 0, name, sizeof name, &length) != KUI_OK) name[0] = '\0';
        name[sizeof name - 1] = '\0';
    }
    kuex_set_text(g_doc, "resAnchor", name);
    kuex_set_text(g_doc, "resPlace", place);
    snprintf(text, sizeof text, "%s%s", landed, flipped ? " (flipped)" : "");
    kuex_set_text(g_doc, "resSide", text);
    snprintf(text, sizeof text, "%ld, %ld", lroundf(p.x), lroundf(p.y));
    kuex_set_text(g_doc, "resPos", text);
}

/* Open / position again: show first (positionRelativeTo is a no-op while display: none), then position, then read back. */
static void reposition(void) {
    KuiElement* anchor;
    KuiElement* popup;
    KuiCPositioningOptions options;
    char place[KX_PLACE_CAP];
    if (g_anchor[0] == '\0') return;
    anchor = kuex_by_id(g_doc, g_anchor);
    popup = kuex_by_id(g_doc, "popup");
    if (anchor && popup) {
        kui_element_set_style_property(popup, "display", 0, "block", 0, 0);
        options.flip = g_flip;
        options.clamp_to_viewport = g_clamp;
        options.offset = (float)g_offset;
        options.viewport_margin = (float)g_margin;
        placement(place, sizeof place);
        kui_element_position_relative_to(popup, anchor, place, 0, &options);
        kuex_set_text(g_doc, "ppPlace", place);
        show_result(anchor, popup, place);
    }
    if (anchor) kui_element_release(anchor);
    if (popup) kui_element_release(popup);
}

static void close_popup(void) {
    static const char* const k_read_backs[] = {"resAnchor", "resPlace", "resSide", "resPos"};
    size_t i;
    g_anchor[0] = '\0';
    kuex_set_style(g_doc, "popup", "display", "none");
    for (i = 0; i < KX_ANCHOR_COUNT; ++i) set_attr(k_anchors[i], "aria-expanded", "false");
    for (i = 0; i < sizeof k_read_backs / sizeof k_read_backs[0]; ++i) kuex_set_text(g_doc, k_read_backs[i], "-");
}

static void open_at(const char* id) {
    int i;
    if (strcmp(g_anchor, id) == 0) { /* the same anchor again: close */
        close_popup();
        return;
    }
    for (i = 0; i < KX_ANCHOR_COUNT; ++i) set_attr(k_anchors[i], "aria-expanded", strcmp(id, k_anchors[i]) == 0 ? "true" : "false");
    snprintf(g_anchor, sizeof g_anchor, "%s", id);
    reposition();
}

/* aria-pressed on the seven side / align buttons follows the current values. */
static void refresh_controls(void) {
    int i;
    for (i = 0; i < KX_SIDE_COUNT; ++i) set_attr(k_side_ids[i], "aria-pressed", strcmp(g_side, k_sides[i]) == 0 ? "true" : "false");
    for (i = 0; i < KX_ALIGN_COUNT; ++i) set_attr(k_align_ids[i], "aria-pressed", strcmp(g_align, k_aligns[i]) == 0 ? "true" : "false");
}

static void on_anchor(KuiEvent* event, void* user_data) {
    (void)event;
    open_at(k_anchors[(int)(intptr_t)user_data]);
}

static void on_side(KuiEvent* event, void* user_data) {
    (void)event;
    snprintf(g_side, sizeof g_side, "%s", k_sides[(int)(intptr_t)user_data]);
    refresh_controls();
    reposition();
}

static void on_align(KuiEvent* event, void* user_data) {
    (void)event;
    snprintf(g_align, sizeof g_align, "%s", k_aligns[(int)(intptr_t)user_data]);
    refresh_controls();
    reposition();
}

static void on_flip(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_flip = is_checked("flip");
    reposition();
}

static void on_clamp(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_clamp = is_checked("clamp");
    reposition();
}

static void on_offset(KuiEvent* event, void* user_data) {
    char text[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    g_offset = slider_value("offset");
    snprintf(text, sizeof text, "%d", g_offset);
    kuex_set_text(g_doc, "offsetVal", text);
    reposition();
}

static void on_margin(KuiEvent* event, void* user_data) {
    char text[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    g_margin = slider_value("margin");
    snprintf(text, sizeof text, "%d", g_margin);
    kuex_set_text(g_doc, "marginVal", text);
    reposition();
}

/* A click anywhere but the anchors, the popup and the control column (all .keep) closes the popup. The target handle is
 * released before the popup is closed. */
static void on_root_click(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    (void)user_data;
    if (g_anchor[0] == '\0') return;
    if (kui_event_get_target(event, &target) == KUI_OK && target) {
        KuiElement* keep = NULL;
        const int inside = kui_element_closest(target, ".keep", 0, &keep) == KUI_OK && keep;
        if (keep) kui_element_release(keep);
        kui_element_release(target);
        if (inside) return;
    }
    close_popup();
}

/* Esc closes the open popup (keydown on the root element: heard wherever the focus is, or when there is none). */
static void on_root_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    if (g_anchor[0] == '\0') return;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Escape") == 0) close_popup();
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

/* The click and keydown listeners sit on the root element. */
static int listen_on_root(void) {
    KuiElement* root = NULL;
    KuiStatus click;
    KuiStatus key;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 1;
    click = kui_element_add_event_listener(root, "click", 0, on_root_click, NULL, NULL);
    key = kui_element_add_event_listener(root, "keydown", 0, on_root_key, NULL, NULL);
    kui_element_release(root);
    return click == KUI_OK && key == KUI_OK ? 0 : 1;
}

static int ready(const KuiCExampleHost* host) {
    int i;
    g_doc = host->document;

    for (i = 0; i < KX_ANCHOR_COUNT; ++i) {
        if (kuex_on(g_doc, k_anchors[i], "click", on_anchor, (void*)(intptr_t)i)) return 1;
    }
    for (i = 0; i < KX_SIDE_COUNT; ++i) {
        if (kuex_on(g_doc, k_side_ids[i], "click", on_side, (void*)(intptr_t)i)) return 1;
    }
    for (i = 0; i < KX_ALIGN_COUNT; ++i) {
        if (kuex_on(g_doc, k_align_ids[i], "click", on_align, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "flip", "change", on_flip, NULL) || kuex_on(g_doc, "clamp", "change", on_clamp, NULL) ||
           kuex_on(g_doc, "offset", "input", on_offset, NULL) || kuex_on(g_doc, "margin", "input", on_margin, NULL) ||
           listen_on_root() || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_component_11_anchored_popup",
    "KUI — Anchored Popup",
    800, 600,
    0,
    "native/component/11_anchored_popup/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
