/* native/3d_engine/26_debug_draw (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 物理调试绘制：Bullet 把碰撞体线框、约束坐标轴、AABB、接触点画在 3D 画面上。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 3.2, 7.5) 看 (0, 0.9, 0)，竖直视角 45 度；暗色天空、一盏方向光。物理重力 (0, -9.81, 0)，一直暂停（setPhysicsPaused），帧循环归宿主。
 *          静态：地面（渲染盒子缩放 (6, 0.1, 6)，中心 y = -0.05，同尺寸盒子碰撞体）、平台（缩放 (1.6, 0.6, 1.4)，中心 (1.6, 0.3, 0)）、铰链的锚（边长 0.2，中心 (-2.2, 2.4, -1)）。
 *          静态刚体建好后不再动它（setRigidbodyTransform 会把静态刚体强制激活，它的线框从绿变白、之后不会再回到休眠色）。
 *          动态（质量 1）：盒子（边长 0.6，从 (1.6, 2.4, 0) 落到平台上）、球（半径 0.4，从 (-0.6, 2.0, 0.8) 落到地上）、胶囊（半径 0.2、柱长 0.8，
 *          躺成 X 方向，从 (-0.4, 1.5, -1.2) 落下，只有碰撞体、没有网格）、摆（边长 0.3，挂在锚下 0.8 米，createConstraintAxis 铰链、轴 (0, 0, 1)、不限位）。
 *          盒子、球、摆用 linkRigidbody 链接各自的网格。
 *   开关   Lines = setPhysicsDebugDraw；Constraint axes / AABB / Contacts = setPhysicsDebugMode（线框 1，加 2048 / 2 / 8）；
 *          Show meshes = 所有网格 removeFromScene / addToScene（只剩线框）；Collider mismatch = 球的网格放大到 1.4 倍、碰撞体不变（线框暴露网格与碰撞体不一致）。
 *   按钮   Play / Pause（运行时每 16 毫秒 stepPhysics(1)）；Step / Step x10；Drop = 动态体放回起始位置、速度清零（瞬移会唤醒它们）；
 *          Reset = Drop + 暂停 + 步数 0 + 开关回到初始。
 *   读数   全部向扩展现读：Lines = getPhysicsDebugLineCount；逐条 getPhysicsDebugLine 读颜色分组计数——白 (1, 1, 1) 活动、绿 (0, 1, 0) 休眠 / 静态、
 *          红 (1, 0, 0) AABB、约束坐标轴三色、黄 (1, 1, 0) 接触点；Mode = getPhysicsDebugMode；
 *          Box = 盒子的线框：两个端点都在盒心（getRigidbodyPosition）0.6 米以内的白 / 绿线的条数与端点范围；
 *          Sphere = 两个端点都在球心 0.6 米以内的白 / 绿线里端点到球心的最大距离（线框半径 = 碰撞半径，与网格缩放无关）。
 *          读数每 250 毫秒刷新一次，Step / Drop / 复选框改动后立刻刷新。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 16
#define KX_REFRESH_MS 250
#define KX_LINE_CAP 192
#define KX_MAX_ARGS 16
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16
#define KX_MESH_COUNT 6

static const double k_pi = 3.14159265358979323846;
static const double k_identity[4] = {0.0, 0.0, 0.0, 1.0};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

/* 一个动态刚体：刚体 / 渲染实体句柄、起始位置、起始朝向（四元数 x y z w）、渲染缩放。 */
typedef struct {
    long long body, entity;
    double home[3];
    double q[4];
    double scale;
} KxDynamic;

static KuiDocument* g_doc;
static KxDynamic g_box = {0, 0, {1.6, 2.4, 0.0}, {0.0, 0.0, 0.0, 1.0}, 0.6};
static KxDynamic g_sphere = {0, 0, {-0.6, 2.0, 0.8}, {0.0, 0.0, 0.0, 1.0}, 0.8};
static KxDynamic g_capsule = {0, 0, {-0.4, 1.5, -1.2}, {0.0, 0.0, 0.0, 1.0}, 1.0};
static KxDynamic g_bob = {0, 0, {-2.2, 1.6, -1.0}, {0.0, 0.0, 0.0, 1.0}, 0.3};
static long long g_meshes[KX_MESH_COUNT]; /* 地面、平台、锚、盒子、球、摆 */
static int g_frame;
static int g_running;

/* 复选框的实时勾选状态。 */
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
        }
    }
    kui_extension_result_release(result);
}

/* 参数全是浮点数的调用（结果不要）。 */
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

/* 第一个参数是整数（句柄、实体、形状编号或步数）、其余是浮点数的调用，result_cap 是最多取回的结果个数。 */
static void call_int_numbers(const char* method, long long first, const double* rest, size_t count, size_t result_cap,
                             KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    args[0] = ext_int(first);
    for (i = 0; i < count && i + 1 < KX_MAX_ARGS; ++i) args[i + 1] = ext_num(rest[i]);
    call_view(method, args, i + 1, result_cap, out);
}

/* 只带一个整数（句柄、实体、线序号、模式位或步数）参数的调用。 */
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
    const double values[10] = {x, y, z, q[0], q[1], q[2], q[3], sx, sy, sz};
    KxResults ignored;
    call_int_numbers("setEntityTransform", entity, values, 10, KX_DEFAULT_RESULTS, &ignored);
}

/* 句柄 -> 三个浮点结果（getRigidbodyPosition）。 */
static void vec3(const char* method, long long body, double out[3]) {
    KxResults values;
    size_t i;
    call_handle(method, body, 3, &values);
    for (i = 0; i < 3; ++i) out[i] = res_num(&values, i);
}

/* 绕单位轴 (ax, ay, az) 转 angle 弧度的四元数（x y z w）。 */
static void axis_angle(double ax, double ay, double az, double angle, double out[4]) {
    const double len = sqrt(ax * ax + ay * ay + az * az);
    const double s = len > 0.0 ? sin(angle * 0.5) / len : 0.0;
    out[0] = ax * s;
    out[1] = ay * s;
    out[2] = az * s;
    out[3] = len > 0.0 ? cos(angle * 0.5) : 1.0;
}

/* 当前调试模式位：线框 1，加坐标轴 2048 / AABB 2 / 接触点 8。 */
static int debug_mode(void) {
    return 1 + (control_checked("axesOn") ? 2048 : 0) + (control_checked("aabbOn") ? 2 : 0) +
           (control_checked("contactsOn") ? 8 : 0);
}

/* 球的网格缩放：Collider mismatch 勾上时放大到 1.4 倍，碰撞体不变。 */
static double sphere_scale(void) { return g_sphere.scale * (control_checked("mismatchOn") ? 1.4 : 1.0); }

/* createRigidbody(形状, 质量, 位置 xyz, 半尺寸 abc)：返回刚体句柄（失败是 0）。 */
static long long create_rigidbody(long long shape, double mass, double px, double py, double pz, double a, double b,
                                  double c) {
    const double rest[7] = {mass, px, py, pz, a, b, c};
    KxResults created;
    call_int_numbers("createRigidbody", shape, rest, 7, 1, &created);
    return created.count ? created.integer[0] : 0;
}

/* 实体在不在场景里：按需 addToScene / removeFromScene。 */
static void show(long long id, int visible) {
    KxResults state, ignored;
    int in_scene;
    call_handle("isEntityInScene", id, 1, &state);
    in_scene = res_int(&state, 0) != 0;
    if (visible && !in_scene) call_handle("addToScene", id, KX_DEFAULT_RESULTS, &ignored);
    if (!visible && in_scene) call_handle("removeFromScene", id, KX_DEFAULT_RESULTS, &ignored);
}

/* 把动态刚体（与链接的渲染实体，按给定缩放）放回起始位置与朝向、速度清零。 */
static void place(const KxDynamic* d, double scale) {
    const double pose[10] = {d->home[0], d->home[1], d->home[2], d->q[0], d->q[1], d->q[2], d->q[3], scale, scale, scale};
    const double zero[3] = {0.0, 0.0, 0.0};
    KxResults ignored;
    call_int_numbers("setRigidbodyTransform", d->body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
    call_int_numbers("setLinearVelocity", d->body, zero, 3, KX_DEFAULT_RESULTS, &ignored);
    call_int_numbers("setAngularVelocity", d->body, zero, 3, KX_DEFAULT_RESULTS, &ignored);
}

/* Drop：四个动态体放回起始位置、速度清零（瞬移会唤醒它们）。 */
static void drop_bodies(void) {
    place(&g_box, g_box.scale);
    place(&g_sphere, sphere_scale());
    place(&g_capsule, 1.0);
    place(&g_bob, g_bob.scale);
}

/* 按六个复选框把线框开关、调试模式和网格显隐推给扩展。 */
static void apply_checks(void) {
    KuiCExtensionValue draw;
    KxResults ignored;
    const int meshes_on = control_checked("meshesOn");
    int i;
    draw = ext_flag(control_checked("debugOn"));
    call_view("setPhysicsDebugDraw", &draw, 1, KX_DEFAULT_RESULTS, &ignored);
    call_handle("setPhysicsDebugMode", debug_mode(), KX_DEFAULT_RESULTS, &ignored);
    for (i = 0; i < KX_MESH_COUNT; ++i) show(g_meshes[i], meshes_on);
}

/* 球的网格缩放：碰撞体不变，只改链接的渲染实体（setRigidbodyTransform 带上新缩放、位置与朝向取当前值）。 */
static void apply_mismatch(void) {
    double p[3];
    KxResults rotation, ignored;
    double s;
    double pose[10];
    vec3("getRigidbodyPosition", g_sphere.body, p);
    call_handle("getRigidbodyRotation", g_sphere.body, 4, &rotation);
    s = sphere_scale();
    pose[0] = p[0];
    pose[1] = p[1];
    pose[2] = p[2];
    pose[3] = res_num(&rotation, 0);
    pose[4] = res_num(&rotation, 1);
    pose[5] = res_num(&rotation, 2);
    pose[6] = rotation.count >= 4 ? res_num(&rotation, 3) : 1.0;
    pose[7] = s;
    pose[8] = s;
    pose[9] = s;
    call_int_numbers("setRigidbodyTransform", g_sphere.body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
}

static int approx_eq(double v, double target) { return fabs(v - target) < 0.05; }

/* 两位小数取整，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

/* 把扩展里的状态读回来写到页面上：逐条读调试线，按颜色分组计数，并量盒子线框与球线框。 */
static void refresh(void) {
    KxResults count_result, mode_result, line;
    double centre[3], box_centre[3];
    double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
    double wire = 0.0;
    int count, mode, i, k;
    int white = 0, green = 0, red = 0, axes = 0, contacts = 0, box_edges = 0;
    char text[KX_LINE_CAP];
    char parts[64];

    snprintf(text, sizeof text, "Step %d", g_frame);
    kuex_set_text(g_doc, "frame", text);

    call_view("getPhysicsDebugLineCount", NULL, 0, 1, &count_result);
    count = (int)res_int(&count_result, 0);
    vec3("getRigidbodyPosition", g_sphere.body, centre);
    vec3("getRigidbodyPosition", g_box.body, box_centre);

    for (i = 0; i < count; ++i) {
        double cr, cg, cb;
        double da = 0.0, db = 0.0, ea = 0.0, eb = 0.0;
        int body;
        call_handle("getPhysicsDebugLine", i, 9, &line);
        cr = res_num(&line, 6);
        cg = res_num(&line, 7);
        cb = res_num(&line, 8);
        body = (approx_eq(cr, 1) && approx_eq(cg, 1) && approx_eq(cb, 1)) ||
               (approx_eq(cr, 0) && approx_eq(cg, 1) && approx_eq(cb, 0));
        if (approx_eq(cr, 1) && approx_eq(cg, 1) && approx_eq(cb, 1)) ++white;
        else if (approx_eq(cr, 0) && approx_eq(cg, 1) && approx_eq(cb, 0)) ++green;
        else if (approx_eq(cr, 1) && approx_eq(cg, 0) && approx_eq(cb, 0)) ++red;
        else if (approx_eq(cr, 1) && approx_eq(cg, 1) && approx_eq(cb, 0)) ++contacts;
        else ++axes;
        for (k = 0; k < 3; ++k) {
            da += (res_num(&line, k) - centre[k]) * (res_num(&line, k) - centre[k]);
            db += (res_num(&line, k + 3) - centre[k]) * (res_num(&line, k + 3) - centre[k]);
        }
        if (body && da < 0.36 && db < 0.36) wire = fmax(wire, sqrt(fmax(da, db)));
        for (k = 0; k < 3; ++k) {
            ea += (res_num(&line, k) - box_centre[k]) * (res_num(&line, k) - box_centre[k]);
            eb += (res_num(&line, k + 3) - box_centre[k]) * (res_num(&line, k + 3) - box_centre[k]);
        }
        if (body && ea < 0.36 && eb < 0.36) {
            ++box_edges;
            for (k = 0; k < 3; ++k) {
                lo[k] = fmin(lo[k], fmin(res_num(&line, k), res_num(&line, k + 3)));
                hi[k] = fmax(hi[k], fmax(res_num(&line, k), res_num(&line, k + 3)));
            }
        }
    }

    snprintf(text, sizeof text, "%d", count);
    kuex_set_text(g_doc, "lines", text);
    snprintf(text, sizeof text, "%d", white);
    kuex_set_text(g_doc, "active", text);
    snprintf(text, sizeof text, "%d", green);
    kuex_set_text(g_doc, "sleeping", text);

    call_view("getPhysicsDebugMode", NULL, 0, 1, &mode_result);
    mode = (int)res_int(&mode_result, 0);
    snprintf(parts, sizeof parts, "%s", "wireframe");
    if (mode & 2048) strcat(parts, " + axes");
    if (mode & 2) strcat(parts, " + AABB");
    if (mode & 8) strcat(parts, " + contacts");
    snprintf(text, sizeof text, "%d · %s", mode, parts);
    kuex_set_text(g_doc, "modeInfo", text);
    snprintf(text, sizeof text, "AABB %d · axes %d · contacts %d", red, axes, contacts);
    kuex_set_text(g_doc, "extraInfo", text);
    snprintf(text, sizeof text, "wire radius %.2f m · mesh x%.1f", wire, control_checked("mismatchOn") ? 1.4 : 1.0);
    kuex_set_text(g_doc, "sphereInfo", text);
    if (box_edges > 0) {
        snprintf(text, sizeof text, "%d edges · x %.2f to %.2f · y %.2f to %.2f", box_edges, clean2(lo[0]), clean2(hi[0]),
                 clean2(lo[1]), clean2(hi[1]));
        kuex_set_text(g_doc, "boxInfo", text);
    } else {
        kuex_set_text(g_doc, "boxInfo", "no wireframe");
    }
}

/* 暂停时精确走 steps 步（每步 1/60 秒），再把读数写一遍。 */
static void advance(int steps) {
    KxResults ignored;
    call_handle("stepPhysics", steps, KX_DEFAULT_RESULTS, &ignored);
    g_frame += steps;
    refresh();
}

static void set_running(int running) {
    g_running = running;
    kuex_set_text(g_doc, "play", running ? "Pause" : "Play");
}

/* Reset：暂停、第 0 步、六个复选框回初始、重新应用、动态体放回起始位置。 */
static void reset(void) {
    set_running(0);
    g_frame = 0;
    set_checked("debugOn", 1);
    set_checked("axesOn", 1);
    set_checked("aabbOn", 0);
    set_checked("contactsOn", 0);
    set_checked("meshesOn", 1);
    set_checked("mismatchOn", 0);
    apply_checks();
    drop_bodies();
    refresh();
}

/* 静态盒子：渲染实体 + 质量 0 的盒子刚体（半尺寸 = 尺寸的一半），渲染实体记进 g_meshes[slot]，返回刚体句柄。 */
static long long static_box(int slot, double x, double y, double z, double sx, double sy, double sz, double r, double g,
                            double b) {
    const double colour[3] = {r, g, b};
    g_meshes[slot] = call_id_numbers("createBox", colour, 3);
    set_transform(g_meshes[slot], x, y, z, k_identity, sx, sy, sz);
    return create_rigidbody(0, 0.0, x, y, z, sx / 2.0, sy / 2.0, sz / 2.0);
}

static void on_check(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_checks();
    refresh();
}

static void on_mismatch(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_mismatch();
    refresh();
}

static void on_play(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
    refresh();
}

static void on_step1(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    advance(1);
}

static void on_step10(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    advance(10);
}

static void on_drop(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    drop_bodies();
    refresh();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
}

/* 16 毫秒一拍：运行时推一步物理、帧号加一，读数由 250 毫秒的刷新负责。 */
static void on_tick(void* user_data) {
    (void)user_data;
    if (g_running) {
        KxResults ignored;
        call_handle("stepPhysics", 1, KX_DEFAULT_RESULTS, &ignored);
        ++g_frame;
    }
}

static void on_refresh_tick(void* user_data) {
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
    static const char* const check_ids[5] = {"debugOn", "axesOn", "aabbOn", "contactsOn", "meshesOn"};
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

    /* 搭场景：相机、暗色天空、一盏方向光，物理开着（重力向下）但一直暂停，帧循环归宿主。 */
    {
        const double projection[3] = {45.0, 0.1, 100.0};
        const double look_at[6] = {0.0, 3.2, 7.5, 0.0, 0.9, 0.0};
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

    /* 三个静态盒子（地面、平台、铰链的锚）、四个动态刚体（盒子、球、只有碰撞体的胶囊、摆）。 */
    {
        long long anchor;
        const double box_colour[3] = {0.95, 0.55, 0.15};
        const double sphere_colour[3] = {0.20, 0.45, 0.95};
        const double bob_colour[3] = {0.30, 0.80, 0.40};
        KxDynamic* const linked[3] = {&g_box, &g_sphere, &g_bob};

        static_box(0, 0.0, -0.05, 0.0, 6.0, 0.1, 6.0, 0.30, 0.32, 0.36);
        static_box(1, 1.6, 0.3, 0.0, 1.6, 0.6, 1.4, 0.45, 0.40, 0.34);
        anchor = static_box(2, -2.2, 2.4, -1.0, 0.2, 0.2, 0.2, 0.30, 0.32, 0.38);

        g_box.entity = g_meshes[3] = call_id_numbers("createBox", box_colour, 3);
        g_box.body = create_rigidbody(0, 1.0, 1.6, 2.4, 0.0, 0.3, 0.3, 0.3);
        g_sphere.entity = g_meshes[4] = call_id_numbers("createSphere", sphere_colour, 3);
        g_sphere.body = create_rigidbody(1, 1.0, -0.6, 2.0, 0.8, 0.4, 0.4, 0.4);
        axis_angle(0.0, 0.0, 1.0, k_pi / 2.0, g_capsule.q); /* 胶囊的轴是局部 Y，转到 X 方向躺着 */
        g_capsule.body = create_rigidbody(2, 1.0, -0.4, 1.5, -1.2, 0.2, 0.8, 0.0);
        g_bob.entity = g_meshes[5] = call_id_numbers("createBox", bob_colour, 3);
        g_bob.body = create_rigidbody(0, 1.0, -2.2, 1.6, -1.0, 0.15, 0.15, 0.15);
        for (i = 0; i < 3; ++i) {
            KuiCExtensionValue link[2];
            KxResults ignored;
            link[0] = ext_int(linked[i]->body);
            link[1] = ext_int(linked[i]->entity);
            call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);
        }
        drop_bodies();

        /* 摆挂在锚下 0.8 米：铰链、轴 (0, 0, 1)、不限位（下限 1 > 上限 -1）。 */
        {
            KuiCExtensionValue args[14];
            KxResults ignored;
            args[0] = ext_int(anchor);
            args[1] = ext_int(g_bob.body);
            args[2] = ext_int(0);
            args[3] = ext_num(0.0);
            args[4] = ext_num(0.0);
            args[5] = ext_num(0.0);
            args[6] = ext_num(0.0);
            args[7] = ext_num(0.8);
            args[8] = ext_num(0.0);
            args[9] = ext_num(0.0);
            args[10] = ext_num(0.0);
            args[11] = ext_num(1.0);
            args[12] = ext_num(1.0);
            args[13] = ext_num(-1.0);
            call_view("createConstraintAxis", args, 14, 1, &ignored);
        }
    }
    reset();

    for (i = 0; i < 5; ++i) {
        if (kuex_on(g_doc, check_ids[i], "change", on_check, NULL)) return 1;
    }
    if (kuex_on(g_doc, "mismatchOn", "change", on_mismatch, NULL)) return 1;
    if (kuex_on(g_doc, "play", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "step1", "click", on_step1, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "drop", "click", on_drop, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_26_debug_draw",
    "KUI — Debug Draw",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/26_debug_draw/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
