/* native/3d_engine/23_html_3d_overlay (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 转盘上的三个物体各有一个跟着走的 HTML 标签，被挡住时标签变暗；点标签或点画面选中物体。运行器在页面加载前先把可执行文件目录里的
 * kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, Height, 6) 看 (0, 0, 0)，竖直视角 = Field of view，近 0.1 远 50；暗色天空、一盏方向光、灰色地面（createPlane 缩放 30，y = -0.5）。
 *          三个物体（红球 createSphere、蓝盒 createBox、绿圆柱 createCylinder，都是单位尺寸、不旋转）在转盘上：第 k 个放在角度
 *          a = Angle + k x 120° 处，位置 (1.8 sin a, 0, 1.8 cos a)。
 *   转盘   16 毫秒的定时器：Play 时每一拍 Angle 加 1°；Step 15° 加 15°；Reset 回到 0°、暂停、相机与两个开关回到初始、清空选择。
 *   标签   每一拍对每个物体：getEntityTransform 读它的世界位置，锚点 = 位置 + (0, 0.75, 0)，worldToScreen 换成视图里的 CSS 像素 (px, py) 与视深；
 *          标签（110 x 32，锚点在底边中点）写 left = px - 55、top = py - 32；锚点不可见（出了视口）或 Labels 关着时 display: none。
 *          Occlusion 开着时再对物体中心的屏幕点调 pickEntity：先打到的是另一个物体，说明它被挡住了，标签加 occluded 类、名字后面写 · behind。
 *          只在文字 / 样式真的变了时才写 DOM（按「元素 id + 字段」记下上次写的值）。
 *   选中   点标签（DOM click）选中那个物体；点画面（<kui-3d-view> 的 click，offsetX / offsetY 交给 pickEntity）点到物体选中它，点到地面或天空清空选择。
 *          选中的物体底色换成高亮色（setMaterialProperties），标签加 selected 类；换选或清空时把原来那个的底色换回去。
 *   读数   全部向扩展现读：标签小字 worldToScreen；Turntable = 红球 getEntityTransform 的 x / z；Camera = getCameraInfo 的 eye y 与 fov；
 *          Selected = getEntityKind + getMaterialProperties；Labels shown / Behind = 这一拍显示出来的标签数 / 被挡住的物体数；
 *          Objects = getSceneStats 的渲染实体数。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 16
#define KX_NUM_CAP 64
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16
#define KX_CACHE_CAP 48
#define KX_KEY_CAP 64
#define KX_VALUE_CAP 160

static const double k_pi = 3.14159265358979323846;
static const double k_radius = 1.8;
static const char* const k_names[3] = {"Sphere", "Box", "Cylinder"};
static const char* const k_kinds[3] = {"sphere", "box", "cylinder"};
static const char* const k_create[3] = {"createSphere", "createBox", "createCylinder"};
static const char* const k_tag_ids[3] = {"tagSphere", "tagBox", "tagCylinder"};
static const char* const k_name_ids[3] = {"tagSphereName", "tagBoxName", "tagCylinderName"};
static const char* const k_xy_ids[3] = {"tagSphereXY", "tagBoxXY", "tagCylinderXY"};
static const int k_index[3] = {0, 1, 2};
static const double k_colours[3][3] = {{0.85, 0.20, 0.18}, {0.20, 0.40, 0.90}, {0.20, 0.70, 0.30}};
static const double k_highlight[3] = {1.0, 0.82, 0.25};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    char text[KX_NUM_CAP];
} KxResults;

/* 「元素 id + 字段」上次写进页面的值。 */
typedef struct {
    int used;
    char key[KX_KEY_CAP];
    char value[KX_VALUE_CAP];
} KxWritten;

static KuiDocument* g_doc;
static long long g_object[3];
static double g_angle = 0.0;
static int g_running = 1;
static int g_labels_on = 1;
static int g_occlusion_on = 1;
static int g_selected = -1;
static KxWritten g_written[KX_CACHE_CAP];

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

/* 滑块的实时数值（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 滑块值 -> 物理量：Height = 值 x 0.5 米，Field of view = 值 x 5 度。 */
static double cam_height(void) { return slider_value("camHeight") * 0.5; }
static double fov(void) { return slider_value("fov") * 5.0; }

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

/* 参数全是浮点数的调用，取回结果。 */
static void call_numbers_result(const char* method, const double* numbers, size_t count, size_t max_results,
                                KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, max_results, out);
}

/* 参数全是浮点数、不关心结果的调用。 */
static void call_numbers(const char* method, const double* numbers, size_t count) {
    KxResults ignored;
    call_numbers_result(method, numbers, count, KX_DEFAULT_RESULTS, &ignored);
}

/* 创建类方法（参数全是浮点数）：返回的整数 id（失败是 0）。 */
static long long call_id_numbers(const char* method, const double* numbers, size_t count) {
    KxResults results;
    call_numbers_result(method, numbers, count, 1, &results);
    return results.count ? results.integer[0] : 0;
}

/* 只带一个整数（实体 id）参数的调用，result_cap 是最多取回的结果个数。 */
static void call_handle(const char* method, long long handle, size_t result_cap, KxResults* out) {
    KuiCExtensionValue arg = ext_int(handle);
    call_view(method, &arg, 1, result_cap, out);
}

/* 第 index 个结果当整数 / 数读（缺失给 0）。 */
static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

/* setEntityTransform(id, 位置, 四元数 x y z w, 缩放)。 */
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

/* 记下「元素 id + 字段」这次要写的值：与上次写的相同返回 0（不用再写），不同返回 1。 */
static int note_written(const char* id, const char* field, const char* value) {
    char key[KX_KEY_CAP];
    KxWritten* slot = NULL;
    size_t i;
    snprintf(key, sizeof key, "%s#%s", id, field);
    for (i = 0; i < KX_CACHE_CAP; ++i) {
        if (g_written[i].used && strcmp(g_written[i].key, key) == 0) {
            slot = &g_written[i];
            break;
        }
    }
    if (!slot) {
        for (i = 0; i < KX_CACHE_CAP; ++i) {
            if (!g_written[i].used) {
                slot = &g_written[i];
                slot->used = 1;
                snprintf(slot->key, sizeof slot->key, "%s", key);
                slot->value[0] = '\0';
                break;
            }
        }
    }
    if (!slot) return 1;
    if (strcmp(slot->value, value) == 0) return 0;
    snprintf(slot->value, sizeof slot->value, "%s", value);
    return 1;
}

/* 只在值变了时写：文字、style 属性、class。 */
static void put_text(const char* id, const char* value) {
    if (note_written(id, "text", value)) kuex_set_text(g_doc, id, value);
}

static void put_attr(const char* id, const char* name, const char* value) {
    KuiElement* element;
    if (!note_written(id, name, value)) return;
    element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void apply_camera(void) {
    char text[KX_NUM_CAP];
    const double projection[3] = {fov(), 0.1, 50.0};
    const double look_at[6] = {0.0, cam_height(), 6.0, 0.0, 0.0, 0.0};
    call_numbers("setCameraProjection", projection, 3);
    call_numbers("setCameraLookAt", look_at, 6);
    snprintf(text, sizeof text, "%.1f m", cam_height());
    kuex_set_text(g_doc, "camHeightVal", text);
    snprintf(text, sizeof text, "%.0f°", fov());
    kuex_set_text(g_doc, "fovVal", text);
}

static void place_objects(void) {
    int k;
    for (k = 0; k < 3; ++k) {
        const double a = (g_angle + 120.0 * k) * k_pi / 180.0;
        KuiCExtensionValue args[4];
        KxResults ignored;
        args[0] = ext_int(g_object[k]);
        args[1] = ext_num(k_radius * sin(a));
        args[2] = ext_num(0.0);
        args[3] = ext_num(k_radius * cos(a));
        call_view("setEntityPosition", args, 4, KX_DEFAULT_RESULTS, &ignored);
    }
}

/* 物体的底色：高亮色或它自己的颜色。 */
static void paint(int k, int highlighted) {
    const double* c = highlighted ? k_highlight : k_colours[k];
    KuiCExtensionValue args[6];
    KxResults ignored;
    args[0] = ext_int(g_object[k]);
    args[1] = ext_num(c[0]);
    args[2] = ext_num(c[1]);
    args[3] = ext_num(c[2]);
    args[4] = ext_num(0.0);
    args[5] = ext_num(0.5);
    call_view("setMaterialProperties", args, 6, KX_DEFAULT_RESULTS, &ignored);
}

/* 每一拍：标签跟着物体走、判遮挡、刷新读数。 */
static void update(void) {
    int shown = 0, behind = 0;
    char text[KX_LINE_CAP];
    KxResults stats, sphere, cam;
    int k;

    for (k = 0; k < 3; ++k) {
        KxResults transform, anchor, centre;
        double x, y, z, px, py;
        double above[3], at[3];
        int occluded = 0;
        int visible;

        call_handle("getEntityTransform", g_object[k], 10, &transform);
        x = res_num(&transform, 0);
        y = res_num(&transform, 1);
        z = res_num(&transform, 2);
        above[0] = x;
        above[1] = y + 0.75;
        above[2] = z;
        call_numbers_result("worldToScreen", above, 3, 4, &anchor);
        at[0] = x;
        at[1] = y;
        at[2] = z;
        call_numbers_result("worldToScreen", at, 3, 4, &centre);
        if (g_occlusion_on) {
            KxResults hit;
            double point[2];
            long long id;
            point[0] = res_num(&centre, 0);
            point[1] = res_num(&centre, 1);
            call_numbers_result("pickEntity", point, 2, 5, &hit);
            id = res_int(&hit, 0);
            occluded = id != 0 && id != g_object[k];
        }
        if (occluded) ++behind;
        visible = g_labels_on && res_int(&anchor, 3) != 0;
        if (visible) ++shown;
        px = res_num(&anchor, 0);
        py = res_num(&anchor, 1);

        if (visible) snprintf(text, sizeof text, "left: %.1fpx; top: %.1fpx;", px - 55.0, py - 32.0);
        else snprintf(text, sizeof text, "display: none;");
        put_attr(k_tag_ids[k], "style", text);
        snprintf(text, sizeof text, "tag%s%s", occluded ? " occluded" : "", g_selected == k ? " selected" : "");
        put_attr(k_tag_ids[k], "class", text);
        if (occluded) snprintf(text, sizeof text, "%s · behind", k_names[k]);
        else snprintf(text, sizeof text, "%s", k_names[k]);
        put_text(k_name_ids[k], text);
        snprintf(text, sizeof text, "%.0f, %.0f · %.2f", px, py, res_num(&anchor, 2));
        put_text(k_xy_ids[k], text);
    }

    snprintf(text, sizeof text, "%d", shown);
    put_text("shown", text);
    snprintf(text, sizeof text, "%d", behind);
    put_text("behind", text);
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    put_text("objects", text);
    snprintf(text, sizeof text, "Angle %.0f°", g_angle);
    put_text("angle", text);
    call_handle("getEntityTransform", g_object[0], 10, &sphere);
    snprintf(text, sizeof text, "angle %.0f° · sphere x %.2f z %.2f", g_angle, clean2(res_num(&sphere, 0)),
             clean2(res_num(&sphere, 2)));
    put_text("turnInfo", text);
    call_view("getCameraInfo", NULL, 0, 12, &cam);
    snprintf(text, sizeof text, "eye y %.2f m · fov %.0f°", res_num(&cam, 1), res_num(&cam, 9));
    put_text("camInfo", text);
    if (g_selected < 0) {
        put_text("selInfo", "none");
    } else {
        KxResults kind, mat;
        call_handle("getEntityKind", g_object[g_selected], 1, &kind);
        call_handle("getMaterialProperties", g_object[g_selected], 5, &mat);
        snprintf(text, sizeof text, "%s · rgb %.2f %.2f %.2f", kind.text, res_num(&mat, 0), res_num(&mat, 1),
                 res_num(&mat, 2));
        put_text("selInfo", text);
    }
}

/* 选中第 k 个物体（k < 0 是清空选择）：原来那个的底色换回去，新的换成高亮色。 */
static void select_object(int k, const char* message) {
    if (g_selected >= 0) paint(g_selected, 0);
    g_selected = k;
    if (k >= 0) paint(k, 1);
    kuex_set_text(g_doc, "msg", message);
    update();
}

static void set_running(int running) {
    g_running = running;
    kuex_set_text(g_doc, "play", running ? "Pause" : "Play");
}

static void reset(void) {
    g_angle = 0.0;
    set_running(0);
    kuex_set_value(g_doc, "camHeight", "4");
    kuex_set_value(g_doc, "fov", "9");
    g_labels_on = 1;
    g_occlusion_on = 1;
    kuex_set_text(g_doc, "labelsBtn", "Labels on");
    kuex_set_text(g_doc, "occlusionBtn", "Occlusion on");
    apply_camera();
    place_objects();
    select_object(-1, "Click a label or an object to select it.");
}

/* 点标签：选中那个物体。 */
static void on_tag(KuiEvent* event, void* user_data) {
    const int k = *(const int*)user_data;
    char message[KX_LINE_CAP];
    (void)event;
    snprintf(message, sizeof message, "Selected the %s from its label.", k_kinds[k]);
    select_object(k, message);
}

/* 点 <kui-3d-view>：click 的 offsetX / offsetY 交给 pickEntity，点到物体选中它，点到地面或天空清空选择。 */
static void on_pick(KuiEvent* event, void* user_data) {
    float x = 0.0f, y = 0.0f;
    double point[2];
    KxResults hit;
    long long id;
    int k;
    (void)user_data;
    if (kui_event_mouse_get_offset_xy(event, &x, &y) != KUI_OK) return;
    point[0] = (double)x;
    point[1] = (double)y;
    call_numbers_result("pickEntity", point, 2, 5, &hit);
    id = res_int(&hit, 0);
    for (k = 0; k < 3; ++k) {
        if (id != 0 && id == g_object[k]) {
            char message[KX_LINE_CAP];
            snprintf(message, sizeof message, "Picked the %s in the scene.", k_kinds[k]);
            select_object(k, message);
            return;
        }
    }
    select_object(-1, "Nothing picked: selection cleared.");
}

static void on_labels(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_labels_on = !g_labels_on;
    kuex_set_text(g_doc, "labelsBtn", g_labels_on ? "Labels on" : "Labels off");
    update();
}

static void on_occlusion(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_occlusion_on = !g_occlusion_on;
    kuex_set_text(g_doc, "occlusionBtn", g_occlusion_on ? "Occlusion on" : "Occlusion off");
    update();
}

static void on_play(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_angle = fmod(g_angle + 15.0, 360.0);
    place_objects();
    update();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
}

static void on_camera(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_camera();
    update();
}

static void on_tick(void* user_data) {
    (void)user_data;
    if (g_running) {
        g_angle = fmod(g_angle + 1.0, 360.0);
        place_objects();
    }
    update();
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
    int k;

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

    /* 搭场景：天空、方向光、地面，再依次建红球、蓝盒、绿圆柱。 */
    {
        const double sky[3] = {0.05, 0.07, 0.12};
        const double sun[7] = {1.0, 0.96, 0.9, 70000.0, -0.4, -1.0, -0.5};
        const double ground_colour[3] = {0.32, 0.34, 0.38};
        const double identity[4] = {0.0, 0.0, 0.0, 1.0};
        long long ground;
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        ground = call_id_numbers("createPlane", ground_colour, 3);
        set_transform(ground, 0.0, -0.5, 0.0, identity, 30.0, 1.0, 30.0);
        for (k = 0; k < 3; ++k) g_object[k] = call_id_numbers(k_create[k], k_colours[k], 3);
    }
    for (k = 0; k < 3; ++k) paint(k, 0);
    apply_camera();
    place_objects();
    set_running(1);
    update();

    for (k = 0; k < 3; ++k) {
        if (kuex_on(g_doc, k_tag_ids[k], "click", on_tag, (void*)&k_index[k])) return 1;
    }
    if (kuex_on(g_doc, "view3d", "click", on_pick, NULL)) return 1;
    if (kuex_on(g_doc, "labelsBtn", "click", on_labels, NULL)) return 1;
    if (kuex_on(g_doc, "occlusionBtn", "click", on_occlusion, NULL)) return 1;
    if (kuex_on(g_doc, "play", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "camHeight", "input", on_camera, NULL)) return 1;
    if (kuex_on(g_doc, "fov", "input", on_camera, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_23_html_3d_overlay",
    "KUI — HTML over 3D",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/23_html_3d_overlay/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
