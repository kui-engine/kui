/* native/3d_engine/06_multiple_objects (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 一个场景里管理多个物体（盒 / 球 / 圆柱）：宿主维护物体清单，每个物体是扩展里的一个渲染实体；增删、显隐、改色、缩放、抬高都走扩展的方法。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   夜空、一盏方向光、地面（createPlane）、选中标记（脚下的黄色圆盘，createCylinder）、9 个物体：槽位 0..8 排成 3 列 x 3 行
 *          （x = -2.4 + 2.4 x 列，z = -3.6 + 2.4 x 行），种类 = 序号 % 3（盒 / 球 / 圆柱），颜色 = 序号 % 6（红 / 橙 / 黄 / 绿 / 蓝 / 紫）。
 *          共 12 个槽位（第 4 行 9..11 初始为空）。
 *   增删   Add 把 New shape 选的种类建在第一个空槽位上并选中（颜色按「已建数 % 6」轮换，最多 12 个，满了 Add 禁用）；
 *          Remove 销毁选中的物体（destroyEntity），选中前一个；全部删光后选中项相关的控件整组禁用。
 *   编辑   Visible = addToScene / removeFromScene，Colour = setMaterialProperties，Scale（50～150 %）与 Lift（0～2，步 0.5）经 setEntityTransform：
 *          物体中心 y = -0.7 + 0.5 x 缩放 + 抬高（地面在 y = -0.7）。选中标记跟着选中的物体走。
 *   读数   Renderables / In scene / Frames = getSceneStats（Renderables = 物体数 + 地面 + 标记）；Kind / Position / Colour = getEntityKind /
 *          getEntityTransform / getMaterialProperties 读回选中物体的真实状态（Position / Colour 取两位小数且不出现 -0.00）；
 *          Objects 与「n / m」是宿主的清单。每 250 ms 与每次改动后都刷新一遍。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 250
#define KX_SLOTS 12
#define KX_INITIAL_OBJECTS 9
#define KX_COLOURS 6
#define KX_SHAPES 3
#define KX_NUM_CAP 64
#define KX_TEXT_CAP 128
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

typedef struct {
    const char* id;
    double r, g, b;
} KxColour;

static const KxColour k_colours[KX_COLOURS] = {
    {"red", 0.92, 0.24, 0.20},   {"orange", 0.98, 0.58, 0.16}, {"yellow", 0.95, 0.82, 0.22},
    {"green", 0.22, 0.78, 0.42}, {"blue", 0.18, 0.48, 0.95},   {"purple", 0.55, 0.30, 0.92},
};
static const char* const k_shape_ids[KX_SHAPES] = {"box", "sphere", "cylinder"};
static const char* const k_shape_methods[KX_SHAPES] = {"createBox", "createSphere", "createCylinder"};

typedef struct {
    long long id;
    int kind;      /* 0 盒 / 1 球 / 2 圆柱 */
    int slot;
    int colour;
    int scale_pct;
    int lift_step; /* 抬高 = 步数 x 0.5 */
    int visible;
} KxObj;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    char text[KX_NUM_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_marker;
static KxObj g_objs[KX_SLOTS];
static int g_count;
static int g_sel = -1;
static int g_created;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 复选框现在是否勾选（用户点过之后的状态）。 */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    return checked;
}

/* 写复选框的勾选状态（不派发 change 事件）。 */
static void set_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_checked(element, checked);
    kui_element_release(element);
}

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static KuiCExtensionValue ext_int(long long number) {
    KuiCExtensionValue value;
    memset(&value, 0, sizeof value);
    value.type = KUI_C_EXT_INT;
    value.int_value = number;
    return value;
}

static KuiCExtensionValue ext_num(double number) {
    KuiCExtensionValue value;
    memset(&value, 0, sizeof value);
    value.type = KUI_C_EXT_FLOAT;
    value.float_value = number;
    return value;
}

/* 调 #view3d 的一个扩展方法并取回全部结果；失败（方法不存在、参数个数不对……）得到空结果。
 * max_results 要不小于方法返回的值个数。 */
static void call_view(const char* method, const KuiCExtensionValue* args, size_t arg_count, size_t max_results,
                      KxResults* out) {
    KuiElement* view = kuex_by_id(g_doc, "view3d");
    KuiExtensionResult* result = NULL;
    KuiStatus invoked;
    int status = -1;
    memset(out, 0, sizeof *out);
    if (!view) return;
    invoked = kui_document_extension_invoke(g_doc, view, method, 0, args, arg_count, max_results, &result);
    kui_element_release(view);
    if (invoked != KUI_OK || !result) return;
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0) {
        size_t count = 0;
        size_t i;
        int first_is_string = 0;
        kui_extension_result_get_count(result, &count);
        out->count = count < KX_RESULTS_CAP ? count : KX_RESULTS_CAP;
        for (i = 0; i < out->count; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) != KUI_OK) memset(&value, 0, sizeof value);
            if (i == 0 && value.type == KUI_C_EXT_STRING) first_is_string = 1;
            out->integer[i] = (long long)value.int_value;
            out->number[i] = value.float_value != 0.0 ? value.float_value : (double)value.int_value;
        }
        if (first_is_string &&
            kui_extension_result_get_string(result, 0, out->text, sizeof out->text, NULL) != KUI_OK) {
            out->text[0] = '\0';
        }
    }
    kui_extension_result_release(result);
}

/* 参数全是浮点数的调用。 */
static void call_numbers(const char* method, const double* numbers, size_t count, KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, KX_DEFAULT_RESULTS, out);
}

/* 只带一个实体编号的调用（addToScene / removeFromScene / destroyEntity）。 */
static void call_entity(const char* method, long long entity) {
    KuiCExtensionValue arg = ext_int(entity);
    KxResults ignored;
    call_view(method, &arg, 1, KX_DEFAULT_RESULTS, &ignored);
}

/* 创建类方法：返回的实体 id（失败是 0）。 */
static long long create_entity(const char* method, const double* numbers, size_t count) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults results;
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, 1, &results);
    return results.count ? results.integer[0] : 0;
}

/* 第 index 个结果当整数 / 数读（缺失给 0）。 */
static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

/* setEntityTransform(id, 位置, 四元数, 缩放)。 */
static void set_transform(long long entity, double x, double y, double z, const double q[4], double sx, double sy,
                          double sz) {
    KuiCExtensionValue args[11];
    KxResults ignored;
    args[0] = ext_int(entity);
    args[1] = ext_num(x);
    args[2] = ext_num(y);
    args[3] = ext_num(z);
    args[4] = ext_num(q[0]);
    args[5] = ext_num(q[1]);
    args[6] = ext_num(q[2]);
    args[7] = ext_num(q[3]);
    args[8] = ext_num(sx);
    args[9] = ext_num(sy);
    args[10] = ext_num(sz);
    call_view("setEntityTransform", args, 11, KX_DEFAULT_RESULTS, &ignored);
}

static double slot_x(int slot) {
    return -2.4 + 2.4 * (slot % 3);
}

static double slot_z(int slot) {
    return -3.6 + 2.4 * (slot / 3);
}

/* 把一个物体的位置 / 缩放写给扩展。 */
static void place(const KxObj* o) {
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    const double s = o->scale_pct / 100.0;
    set_transform(o->id, slot_x(o->slot), -0.7 + 0.5 * s + o->lift_step * 0.5, slot_z(o->slot), identity, s, s, s);
}

static void apply_colour(const KxObj* o) {
    const KxColour* c = &k_colours[o->colour];
    KuiCExtensionValue args[6];
    KxResults ignored;
    args[0] = ext_int(o->id);
    args[1] = ext_num(c->r);
    args[2] = ext_num(c->g);
    args[3] = ext_num(c->b);
    args[4] = ext_num(0.0);
    args[5] = ext_num(0.5);
    call_view("setMaterialProperties", args, 6, KX_DEFAULT_RESULTS, &ignored);
}

/* 选中标记（脚下的黄色圆盘）跟着选中的物体走；没有选中的就摘出场景。 */
static void place_marker(void) {
    const KxObj* o;
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    double d;
    if (g_sel < 0) {
        call_entity("removeFromScene", g_marker);
        return;
    }
    o = &g_objs[g_sel];
    d = 1.8 * o->scale_pct / 100.0;
    set_transform(g_marker, slot_x(o->slot), -0.69, slot_z(o->slot), identity, d, 0.02, d);
    call_entity("addToScene", g_marker);
}

static int colour_index(const char* id) {
    int i;
    for (i = 0; i < KX_COLOURS; ++i) {
        if (strcmp(id, k_colours[i].id) == 0) return i;
    }
    return 0;
}

static int shape_index(const char* id) {
    int i;
    for (i = 0; i < KX_SHAPES; ++i) {
        if (strcmp(id, k_shape_ids[i]) == 0) return i;
    }
    return 0;
}

/* 控件跟着选中的物体走；没有物体时整组禁用。 */
static void sync_controls(void) {
    static const char* const selected_controls[] = {"prev", "next", "remove", "visible", "colour", "scale", "lift"};
    const int any = g_sel >= 0;
    char text[KX_NUM_CAP];
    size_t i;
    for (i = 0; i < sizeof selected_controls / sizeof selected_controls[0]; ++i) set_disabled(selected_controls[i], !any);
    set_disabled("add", g_count >= KX_SLOTS);
    if (!any) return;
    set_checked("visible", g_objs[g_sel].visible);
    kuex_set_value(g_doc, "colour", k_colours[g_objs[g_sel].colour].id);
    snprintf(text, sizeof text, "%d", g_objs[g_sel].scale_pct);
    kuex_set_value(g_doc, "scale", text);
    snprintf(text, sizeof text, "%d", g_objs[g_sel].lift_step);
    kuex_set_value(g_doc, "lift", text);
}

static void refresh(void) {
    KxResults stats;
    char text[KX_TEXT_CAP];
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%d", g_count);
    kuex_set_text(g_doc, "objects", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "renderables", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 1));
    kuex_set_text(g_doc, "inScene", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 7));
    kuex_set_text(g_doc, "frames", text);
    if (g_sel < 0) {
        kuex_set_text(g_doc, "selLabel", "— / 0");
        kuex_set_text(g_doc, "kindInfo", "—");
        kuex_set_text(g_doc, "posInfo", "—");
        kuex_set_text(g_doc, "colInfo", "—");
        kuex_set_text(g_doc, "scaleVal", "—");
        kuex_set_text(g_doc, "liftVal", "—");
        return;
    }
    {
        const KxObj* o = &g_objs[g_sel];
        KuiCExtensionValue id_arg = ext_int(o->id);
        KxResults xf;
        KxResults mat;
        KxResults kind;
        snprintf(text, sizeof text, "%d / %d", g_sel + 1, g_count);
        kuex_set_text(g_doc, "selLabel", text);
        call_view("getEntityTransform", &id_arg, 1, 10, &xf);
        call_view("getMaterialProperties", &id_arg, 1, 5, &mat);
        call_view("getEntityKind", &id_arg, 1, 1, &kind);
        if (xf.count >= 10) {
            snprintf(text, sizeof text, "%s · scale %.2f", kind.count ? kind.text : "", res_num(&xf, 7));
            kuex_set_text(g_doc, "kindInfo", text);
            snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&xf, 0)), clean2(res_num(&xf, 1)),
                     clean2(res_num(&xf, 2)));
            kuex_set_text(g_doc, "posInfo", text);
        }
        if (mat.count >= 5) {
            snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&mat, 0)), clean2(res_num(&mat, 1)),
                     clean2(res_num(&mat, 2)));
            kuex_set_text(g_doc, "colInfo", text);
        }
        snprintf(text, sizeof text, "%.2f", o->scale_pct / 100.0);
        kuex_set_text(g_doc, "scaleVal", text);
        snprintf(text, sizeof text, "%.1f", o->lift_step * 0.5);
        kuex_set_text(g_doc, "liftVal", text);
    }
}

/* 选中变了（或物体清单变了）：标记、控件、读数一起更新。 */
static void selection_changed(void) {
    place_marker();
    sync_controls();
    refresh();
}

static KxObj make_object(int kind, int slot) {
    const double size[3] = {1.0, 1.0, 1.0};
    KxObj o;
    memset(&o, 0, sizeof o);
    o.kind = kind;
    o.slot = slot;
    o.colour = g_created % KX_COLOURS;
    ++g_created;
    o.scale_pct = 100;
    o.lift_step = 0;
    o.visible = 1;
    o.id = create_entity(k_shape_methods[kind], size, 3);
    apply_colour(&o);
    place(&o);
    return o;
}

static int first_free_slot(void) {
    int slot;
    int i;
    for (slot = 0; slot < KX_SLOTS; ++slot) {
        int used = 0;
        for (i = 0; i < g_count; ++i) used = used || g_objs[i].slot == slot;
        if (!used) return slot;
    }
    return -1;
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    g_sel = (g_sel + 1) % g_count;
    selection_changed();
}

static void on_prev(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    g_sel = (g_sel + g_count - 1) % g_count;
    selection_changed();
}

static void on_add(KuiEvent* event, void* user_data) {
    char chosen[KX_NUM_CAP];
    int slot = first_free_slot();
    (void)event;
    (void)user_data;
    if (slot < 0 || g_count >= KX_SLOTS) return;
    kuex_get_value(g_doc, "shape", chosen, sizeof chosen);
    g_objs[g_count] = make_object(shape_index(chosen), slot);
    ++g_count;
    g_sel = g_count - 1;
    selection_changed();
}

static void on_remove(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    call_entity("destroyEntity", g_objs[g_sel].id);
    for (i = g_sel; i + 1 < g_count; ++i) g_objs[i] = g_objs[i + 1];
    --g_count;
    g_sel = g_count == 0 ? -1 : (g_sel > 0 ? g_sel - 1 : 0);
    selection_changed();
}

static void on_visible(KuiEvent* event, void* user_data) {
    KxObj* o;
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    o = &g_objs[g_sel];
    o->visible = control_checked("visible");
    call_entity(o->visible ? "addToScene" : "removeFromScene", o->id);
    refresh();
}

static void on_colour(KuiEvent* event, void* user_data) {
    char chosen[KX_NUM_CAP];
    KxObj* o;
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    o = &g_objs[g_sel];
    kuex_get_value(g_doc, "colour", chosen, sizeof chosen);
    o->colour = colour_index(chosen);
    apply_colour(o);
    refresh();
}

static void on_scale(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    g_objs[g_sel].scale_pct = (int)slider_value("scale");
    place(&g_objs[g_sel]);
    place_marker();
    refresh();
}

static void on_lift(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (g_sel < 0) return;
    g_objs[g_sel].lift_step = (int)slider_value("lift");
    place(&g_objs[g_sel]);
    refresh();
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh();
}

/* 明暗两套主题只差根元素上的 data-theme，颜色全部经共享样式里的 --kx-* 取值。 */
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
    KuiElement* view;
    int loaded = 0;
    int i;
    KxResults ignored;
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    long long ground;

    g_doc = host->document;

    view = kuex_by_id(g_doc, "view3d");
    if (kui_document_extension_is_loaded(g_doc, "kui-3d-view", 0, &loaded) != KUI_OK) loaded = 0;
    if (!loaded || !view) {
        if (view) kui_element_release(view);
        kuex_set_class(g_doc, "status", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "status", "Not loaded");
        return 0;
    }
    kui_element_release(view);

    /* 搭场景：相机、天空、灯、地面、选中标记、9 个物体。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {4.5, 7.5, 8.0, 0.0, -0.2, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double light[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double plane[3] = {0.18, 0.22, 0.3};
        const double disc[3] = {1.0, 0.85, 0.1};
        const double marker_material[5] = {1.0, 0.85, 0.1, 0.0, 0.6};
        KuiCExtensionValue material[6];
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("createDirectionalLight", light, 7, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, -0.7, 0.0, identity, 12.0, 12.0, 12.0);
        g_marker = create_entity("createCylinder", disc, 3);
        material[0] = ext_int(g_marker);
        for (i = 0; i < 5; ++i) material[i + 1] = ext_num(marker_material[i]);
        call_view("setMaterialProperties", material, 6, KX_DEFAULT_RESULTS, &ignored);
    }
    for (i = 0; i < KX_INITIAL_OBJECTS; ++i) {
        g_objs[g_count] = make_object(i % KX_SHAPES, i);
        ++g_count;
    }
    g_sel = 0;
    selection_changed();

    if (kuex_on(g_doc, "next", "click", on_next, NULL)) return 1;
    if (kuex_on(g_doc, "prev", "click", on_prev, NULL)) return 1;
    if (kuex_on(g_doc, "add", "click", on_add, NULL)) return 1;
    if (kuex_on(g_doc, "remove", "click", on_remove, NULL)) return 1;
    if (kuex_on(g_doc, "visible", "change", on_visible, NULL)) return 1;
    if (kuex_on(g_doc, "colour", "change", on_colour, NULL)) return 1;
    if (kuex_on(g_doc, "scale", "input", on_scale, NULL)) return 1;
    if (kuex_on(g_doc, "lift", "input", on_lift, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_06_multiple_objects",
    "KUI — Multiple Objects",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/06_multiple_objects/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
