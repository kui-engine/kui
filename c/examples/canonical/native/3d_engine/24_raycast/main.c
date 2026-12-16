/* native/3d_engine/24_raycast (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 同一条鼠标射线分别交给渲染侧 pickEntity 与物理侧 raycast，再加一束可转的物理「激光」。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 3, 9) 看 (0, 0.5, 0)，竖直视角 45 度；暗色天空、一盏方向光。地面 = 渲染盒子（缩放 (10, 0.1, 10)，顶面 y = 0）+ 同样大小的静态盒子碰撞体
 *          （不用无限大的平面碰撞体，两条路径才一致）；橙色盒子（中心 (2.2, 0.6, 0)，边长 1.2）+ 盒子碰撞体；蓝色球（中心 (0, 0.5, Sphere z)，半径 0.5）
 *          + 球碰撞体（linkRigidbody 链接渲染实体）；绿色圆柱（中心 (-2.2, 0.6, -1.5)，缩放 (0.8, 1.2, 0.8)）没有碰撞体；发射器（深色小盒子，
 *          中心 (-4.5, 0.5, 0)）。物理开着但一直暂停（setPhysicsPaused），只用来做射线查询。
 *   点画面 <kui-3d-view> 的 click：offsetX / offsetY -> （1）screenToWorldRay 得到射线起点与方向；（2）pickEntity 按精确形状求最近交点；
 *          （3）raycast(起点, 起点 + 100 x 方向) 按碰撞体求交。命中的物体换成高亮色（前一个换回原色），命中点放一个黄色小标记球；
 *          两条路径到相机的距离差写在 Pick vs physics。
 *   激光   从 (-4.35, 0.5, 0) 沿水平方向 (cos θ, 0, -sin θ)（θ = Angle）打 raycast(起点, 起点 + 20 x 方向)；红色细圆柱（缩放 (0.04, 长度, 0.04)，
 *          把 +Y 转到射线方向）画到命中点为止，没命中画满 20 米；命中点放一个橙色小标记球。Sphere z 用 setRigidbodyTransform 挪球
 *          （碰撞体与链接的渲染实体一起动），激光跟着重打一次。
 *   不可拾取 两个标记球与激光细圆柱建好后 setEntityPickable(false)：点到它们时 pickEntity 穿过去打后面的物体。
 *   读数   全部向扩展现读：Ray = screenToWorldRay；Pick = pickEntity（物体名由宿主按实体 id 查表）；Physics / Laser = raycast（物体名按刚体句柄查表，
 *          距离 = |命中点 - 相机位置|，相机位置读 getCameraInfo）；高亮色 = getMaterialProperties；Objects / Bodies = getSceneStats。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_NUM_CAP 32
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16
#define KX_THINGS 5

static const double k_pi = 3.14159265358979323846;
static const double k_laser_from[3] = {-4.35, 0.5, 0.0};
static const double k_laser_length = 20.0;
static const double k_highlight[3] = {1.0, 0.85, 0.25};
static const double k_identity[4] = {0.0, 0.0, 0.0, 1.0};

/* 场景里五个可拾取的物体：名字、原色、渲染实体、刚体句柄（圆柱没有刚体，句柄为 0）。 */
typedef struct {
    const char* name;
    double colour[3];
    long long entity;
    long long body;
} KxThing;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存，布尔结果另存一份。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    int flag[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static KxThing g_things[KX_THINGS] = {
    {"ground", {0.35, 0.37, 0.40}, 0, 0},
    {"box", {0.95, 0.55, 0.15}, 0, 0},
    {"sphere", {0.20, 0.45, 0.95}, 0, 0},
    {"cylinder", {0.25, 0.75, 0.35}, 0, 0},
    {"emitter", {0.15, 0.15, 0.18}, 0, 0},
};
static long long g_click_marker;
static long long g_beam;
static long long g_laser_marker;
static int g_highlighted = -1;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 滑块值 -> 物理量：Angle = 值 x 5 度，Sphere z = 值 x 0.5 米。 */
static double laser_deg(void) { return slider_value("angle") * 5.0; }
static double sphere_z(void) { return slider_value("sphereZ") * 0.5; }

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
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

static KuiCExtensionValue ext_flag(int on) {
    KuiCExtensionValue value;
    memset(&value, 0, sizeof value);
    value.type = KUI_C_EXT_BOOL;
    value.bool_value = on ? 1 : 0;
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
        kui_extension_result_get_count(result, &count);
        out->count = count < KX_RESULTS_CAP ? count : KX_RESULTS_CAP;
        for (i = 0; i < out->count; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) != KUI_OK) memset(&value, 0, sizeof value);
            out->integer[i] = (long long)value.int_value;
            out->number[i] = value.float_value != 0.0 ? value.float_value : (double)value.int_value;
            out->flag[i] = value.type == KUI_C_EXT_BOOL && value.bool_value != 0;
        }
    }
    kui_extension_result_release(result);
}

/* 参数全是浮点数的调用。 */
static void call_numbers(const char* method, const double* numbers, size_t count) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults ignored;
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, KX_DEFAULT_RESULTS, &ignored);
}

/* 创建类方法（参数全是浮点数）：返回的整数 id（失败是 0）。 */
static long long call_id_numbers(const char* method, const double* numbers, size_t count) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults results;
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, 1, &results);
    return results.count ? results.integer[0] : 0;
}

/* 第一个参数是整数、其余是浮点数的调用，result_cap 是最多取回的结果个数。 */
static void call_int_numbers(const char* method, long long first, const double* rest, size_t count, size_t result_cap,
                             KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    args[0] = ext_int(first);
    for (i = 0; i < count && i + 1 < KX_MAX_ARGS; ++i) args[i + 1] = ext_num(rest[i]);
    call_view(method, args, i + 1, result_cap, out);
}

/* 只带一个整数（实体句柄）参数的调用。 */
static void call_handle(const char* method, long long handle, size_t result_cap, KxResults* out) {
    KuiCExtensionValue arg = ext_int(handle);
    call_view(method, &arg, 1, result_cap, out);
}

/* 第 index 个结果当整数 / 数 / 布尔读（缺失给 0）。 */
static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

static int res_flag(const KxResults* results, size_t index) {
    return index < results->count && results->flag[index];
}

/* setEntityTransform(id, 位置, 四元数 x y z w, 缩放)。 */
static void set_transform(long long entity, double x, double y, double z, const double q[4], double sx, double sy,
                          double sz) {
    const double values[10] = {x, y, z, q[0], q[1], q[2], q[3], sx, sy, sz};
    KxResults ignored;
    call_int_numbers("setEntityTransform", entity, values, 10, KX_DEFAULT_RESULTS, &ignored);
}

/* createRigidbody(形状, 质量, 位置, 尺寸)：返回刚体句柄（失败是 0）。 */
static long long create_rigidbody(long long shape, double mass, double px, double py, double pz, double sx, double sy,
                                  double sz) {
    KuiCExtensionValue args[8];
    KxResults created;
    args[0] = ext_int(shape);
    args[1] = ext_num(mass);
    args[2] = ext_num(px);
    args[3] = ext_num(py);
    args[4] = ext_num(pz);
    args[5] = ext_num(sx);
    args[6] = ext_num(sy);
    args[7] = ext_num(sz);
    call_view("createRigidbody", args, 8, 1, &created);
    return created.count ? created.integer[0] : 0;
}

/* 按渲染实体 id / 刚体句柄查物体名，查不到是 "?"。 */
static const char* name_of_entity(long long id) {
    int i;
    for (i = 0; i < KX_THINGS; ++i) {
        if (id != 0 && g_things[i].entity == id) return g_things[i].name;
    }
    return "?";
}

static const char* name_of_body(long long handle) {
    int i;
    for (i = 0; i < KX_THINGS; ++i) {
        if (handle != 0 && g_things[i].body == handle) return g_things[i].name;
    }
    return "?";
}

static int index_of_entity(long long id) {
    int i;
    for (i = 0; i < KX_THINGS; ++i) {
        if (id != 0 && g_things[i].entity == id) return i;
    }
    return -1;
}

/* setMaterialProperties(物体, 原色或高亮色, 金属度 0, 粗糙度 0.5)。 */
static void paint(int i, int highlighted) {
    const double* c = highlighted ? k_highlight : g_things[i].colour;
    const double rest[5] = {c[0], c[1], c[2], 0.0, 0.5};
    KxResults ignored;
    call_int_numbers("setMaterialProperties", g_things[i].entity, rest, 5, KX_DEFAULT_RESULTS, &ignored);
}

/* 标记 / 激光在不在场景里：按需 addToScene / removeFromScene。 */
static void show(long long id, int visible) {
    KxResults state, ignored;
    int in_scene;
    call_handle("isEntityInScene", id, 1, &state);
    in_scene = res_int(&state, 0) != 0;
    if (visible && !in_scene) call_handle("addToScene", id, KX_DEFAULT_RESULTS, &ignored);
    if (!visible && in_scene) call_handle("removeFromScene", id, KX_DEFAULT_RESULTS, &ignored);
}

static void place_marker(long long id, double x, double y, double z, double size) {
    set_transform(id, x, y, z, k_identity, size, size, size);
    show(id, 1);
}

/* 点 (x, y, z) 到相机位置的距离（相机位置读 getCameraInfo 的前三个值）。 */
static double distance_from_eye(double x, double y, double z) {
    KxResults cam;
    double dx, dy, dz;
    call_view("getCameraInfo", NULL, 0, 12, &cam);
    dx = x - res_num(&cam, 0);
    dy = y - res_num(&cam, 1);
    dz = z - res_num(&cam, 2);
    return sqrt(dx * dx + dy * dy + dz * dz);
}

static void refresh_stats(void) {
    KxResults stats;
    char text[KX_LINE_CAP];
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "objects", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 4));
    kuex_set_text(g_doc, "bodies", text);
    if (g_highlighted < 0) {
        kuex_set_text(g_doc, "selInfo", "nothing highlighted");
    } else {
        KxResults mat;
        call_handle("getMaterialProperties", g_things[g_highlighted].entity, 5, &mat);
        snprintf(text, sizeof text, "%s highlighted · rgb %.2f %.2f %.2f", g_things[g_highlighted].name,
                 res_num(&mat, 0), res_num(&mat, 1), res_num(&mat, 2));
        kuex_set_text(g_doc, "selInfo", text);
    }
}

/* 换高亮的物体：前一个换回原色，新的换成高亮色（-1 = 都不高亮）。 */
static void highlight(int i) {
    if (g_highlighted >= 0) paint(g_highlighted, 0);
    g_highlighted = i;
    if (i >= 0) paint(i, 1);
}

/* 从发射器沿水平方向打一次物理 raycast，细圆柱画到命中点（没命中画满 20 米），命中点放标记球，再写读数。 */
static void update_laser(void) {
    const double a = laser_deg() * k_pi / 180.0;
    const double d[3] = {cos(a), 0.0, -sin(a)};
    const double ray[6] = {k_laser_from[0],
                           k_laser_from[1],
                           k_laser_from[2],
                           k_laser_from[0] + k_laser_length * d[0],
                           k_laser_from[1] + k_laser_length * d[1],
                           k_laser_from[2] + k_laser_length * d[2]};
    KuiCExtensionValue args[6];
    KxResults hit;
    char text[KX_LINE_CAP];
    int any;
    double length;
    double s;
    double q[4];
    size_t i;

    for (i = 0; i < 6; ++i) args[i] = ext_num(ray[i]);
    call_view("raycast", args, 6, 9, &hit);
    any = res_flag(&hit, 0);
    length = any ? res_num(&hit, 8) * k_laser_length : k_laser_length;
    /* 把细圆柱的 +Y 转到射线方向：绕 (dz, 0, -dx) 转 90 度。 */
    s = sqrt(0.5);
    q[0] = d[2] * s;
    q[1] = 0.0;
    q[2] = -d[0] * s;
    q[3] = s;
    set_transform(g_beam, k_laser_from[0] + d[0] * length / 2.0, k_laser_from[1], k_laser_from[2] + d[2] * length / 2.0, q, 0.04,
                  length, 0.04);
    if (any) {
        place_marker(g_laser_marker, res_num(&hit, 2), res_num(&hit, 3), res_num(&hit, 4), 0.14);
        snprintf(text, sizeof text, "%s · %.2f m · n %.2f %.2f %.2f", name_of_body(res_int(&hit, 1)), length,
                 clean2(res_num(&hit, 5)), clean2(res_num(&hit, 6)), clean2(res_num(&hit, 7)));
        kuex_set_text(g_doc, "laserInfo", text);
    } else {
        show(g_laser_marker, 0);
        kuex_set_text(g_doc, "laserInfo", "no hit (20 m beam)");
    }
    snprintf(text, sizeof text, "%.0f°", laser_deg());
    kuex_set_text(g_doc, "angleVal", text);
    snprintf(text, sizeof text, "%.1f m", clean2(sphere_z()));
    kuex_set_text(g_doc, "sphereZVal", text);
}

/* 点 <kui-3d-view>：同一条鼠标射线走 pickEntity 与 raycast 两条路，读数各写一行。 */
static void on_pick(KuiEvent* event, void* user_data) {
    float fx = 0.0f, fy = 0.0f;
    double px, py;
    double o[3], d[3];
    double pick_distance = -1.0;
    double phys_distance = -1.0;
    KuiCExtensionValue args[6];
    KxResults ray, pick, phys;
    long long entity;
    char text[KX_LINE_CAP];
    int i;
    (void)user_data;
    if (kui_event_mouse_get_offset_xy(event, &fx, &fy) != KUI_OK) return;
    px = (double)fx;
    py = (double)fy;
    snprintf(text, sizeof text, "offset %.0f, %.0f", px, py);
    kuex_set_text(g_doc, "clickInfo", text);

    args[0] = ext_num(px);
    args[1] = ext_num(py);
    call_view("screenToWorldRay", args, 2, 6, &ray);
    for (i = 0; i < 3; ++i) {
        o[i] = res_num(&ray, (size_t)i);
        d[i] = res_num(&ray, (size_t)i + 3);
    }
    snprintf(text, sizeof text, "from %.2f %.2f %.2f · dir %.2f %.2f %.2f", clean2(o[0]), clean2(o[1]), clean2(o[2]),
             clean2(d[0]), clean2(d[1]), clean2(d[2]));
    kuex_set_text(g_doc, "rayInfo", text);

    call_view("pickEntity", args, 2, 5, &pick);
    entity = res_int(&pick, 0);
    if (entity != 0) {
        pick_distance = res_num(&pick, 1);
        snprintf(text, sizeof text, "%s · %.2f m · at %.2f %.2f %.2f", name_of_entity(entity), pick_distance,
                 clean2(res_num(&pick, 2)), clean2(res_num(&pick, 3)), clean2(res_num(&pick, 4)));
        kuex_set_text(g_doc, "pickInfo", text);
        place_marker(g_click_marker, res_num(&pick, 2), res_num(&pick, 3), res_num(&pick, 4), 0.16);
    } else {
        kuex_set_text(g_doc, "pickInfo", "no hit");
        show(g_click_marker, 0);
    }
    highlight(index_of_entity(entity));

    args[0] = ext_num(o[0]);
    args[1] = ext_num(o[1]);
    args[2] = ext_num(o[2]);
    args[3] = ext_num(o[0] + 100.0 * d[0]);
    args[4] = ext_num(o[1] + 100.0 * d[1]);
    args[5] = ext_num(o[2] + 100.0 * d[2]);
    call_view("raycast", args, 6, 9, &phys);
    if (res_flag(&phys, 0)) {
        phys_distance = distance_from_eye(res_num(&phys, 2), res_num(&phys, 3), res_num(&phys, 4));
        snprintf(text, sizeof text, "%s · %.2f m · n %.2f %.2f %.2f", name_of_body(res_int(&phys, 1)), phys_distance,
                 clean2(res_num(&phys, 5)), clean2(res_num(&phys, 6)), clean2(res_num(&phys, 7)));
        kuex_set_text(g_doc, "physInfo", text);
    } else {
        kuex_set_text(g_doc, "physInfo", "no hit");
    }
    if (pick_distance >= 0.0 && phys_distance >= 0.0) {
        snprintf(text, sizeof text, "%.2f m", fabs(pick_distance - phys_distance));
        kuex_set_text(g_doc, "gap", text);
    } else {
        kuex_set_text(g_doc, "gap", "—");
    }
    refresh_stats();
}

static void clear_pick(void) {
    highlight(-1);
    show(g_click_marker, 0);
    kuex_set_text(g_doc, "clickInfo", "Click anywhere in the scene.");
    kuex_set_text(g_doc, "rayInfo", "—");
    kuex_set_text(g_doc, "pickInfo", "—");
    kuex_set_text(g_doc, "physInfo", "—");
    kuex_set_text(g_doc, "gap", "—");
    refresh_stats();
}

/* setRigidbodyTransform 挪球（碰撞体与链接的渲染实体一起动），激光跟着重打一次。 */
static void move_sphere(void) {
    const double pose[10] = {0.0, 0.5, sphere_z(), 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    KxResults ignored;
    call_int_numbers("setRigidbodyTransform", g_things[2].body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
    update_laser();
    refresh_stats();
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    clear_pick();
}

static void on_angle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    update_laser();
    refresh_stats();
}

static void on_sphere_z(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    move_sphere();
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

    /* 搭场景：相机、暗色天空、一盏方向光，物理开着但一直暂停（只用来做射线查询）。 */
    {
        const double projection[3] = {45.0, 0.1, 100.0};
        const double look_at[6] = {0.0, 3.0, 9.0, 0.0, 0.5, 0.0};
        const double sky[3] = {0.04, 0.06, 0.11};
        const double sun[7] = {1.0, 0.96, 0.9, 70000.0, -0.4, -1.0, -0.6};
        const double gravity[3] = {0.0, -9.81, 0.0};
        KuiCExtensionValue paused[1];
        KxResults ignored;
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        call_numbers("enablePhysics", gravity, 3);
        paused[0] = ext_flag(1);
        call_view("setPhysicsPaused", paused, 1, KX_DEFAULT_RESULTS, &ignored);
    }

    /* 五个物体：地面与盒子、球有碰撞体（球的碰撞体链接渲染实体），圆柱没有，发射器只是个小盒子。 */
    {
        KxThing* ground = &g_things[0];
        KxThing* box = &g_things[1];
        KxThing* sphere = &g_things[2];
        KxThing* cylinder = &g_things[3];
        KxThing* emitter = &g_things[4];
        KuiCExtensionValue link[2];
        KxResults ignored;

        ground->entity = call_id_numbers("createBox", ground->colour, 3);
        set_transform(ground->entity, 0.0, -0.05, 0.0, k_identity, 10.0, 0.1, 10.0);
        ground->body = create_rigidbody(0, 0.0, 0.0, -0.05, 0.0, 5.0, 0.05, 5.0);

        box->entity = call_id_numbers("createBox", box->colour, 3);
        set_transform(box->entity, 2.2, 0.6, 0.0, k_identity, 1.2, 1.2, 1.2);
        box->body = create_rigidbody(0, 0.0, 2.2, 0.6, 0.0, 0.6, 0.6, 0.6);

        sphere->entity = call_id_numbers("createSphere", sphere->colour, 3);
        sphere->body = create_rigidbody(1, 0.0, 0.0, 0.5, 0.0, 0.5, 0.5, 0.5);
        link[0] = ext_int(sphere->body);
        link[1] = ext_int(sphere->entity);
        call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);

        cylinder->entity = call_id_numbers("createCylinder", cylinder->colour, 3);
        set_transform(cylinder->entity, -2.2, 0.6, -1.5, k_identity, 0.8, 1.2, 0.8);

        emitter->entity = call_id_numbers("createBox", emitter->colour, 3);
        set_transform(emitter->entity, -4.5, 0.5, 0.0, k_identity, 0.3, 0.3, 0.3);
        for (i = 0; i < KX_THINGS; ++i) paint(i, 0);
    }

    /* 命中点标记、激光细圆柱：建好后设成不可拾取，点到它们时 pickEntity 穿过去。 */
    {
        const double click_colour[3] = {1.0, 0.9, 0.2};
        const double beam_colour[3] = {1.0, 0.15, 0.1};
        const double laser_colour[3] = {1.0, 0.5, 0.1};
        long long ids[3];
        KuiCExtensionValue args[2];
        KxResults ignored;
        g_click_marker = call_id_numbers("createSphere", click_colour, 3);
        g_beam = call_id_numbers("createCylinder", beam_colour, 3);
        g_laser_marker = call_id_numbers("createSphere", laser_colour, 3);
        ids[0] = g_click_marker;
        ids[1] = g_beam;
        ids[2] = g_laser_marker;
        for (i = 0; i < 3; ++i) {
            args[0] = ext_int(ids[i]);
            args[1] = ext_flag(0);
            call_view("setEntityPickable", args, 2, KX_DEFAULT_RESULTS, &ignored);
        }
    }
    show(g_click_marker, 0);
    move_sphere();
    clear_pick();

    if (kuex_on(g_doc, "view3d", "click", on_pick, NULL)) return 1;
    if (kuex_on(g_doc, "clear", "click", on_clear, NULL)) return 1;
    if (kuex_on(g_doc, "angle", "input", on_angle, NULL)) return 1;
    if (kuex_on(g_doc, "sphereZ", "input", on_sphere_z, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_24_raycast",
    "KUI — Raycast",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/24_raycast/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
