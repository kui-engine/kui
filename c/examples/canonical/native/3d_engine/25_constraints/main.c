/* native/3d_engine/25_constraints (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 物理约束三个工位，各把一个动态刚体按轴连到一个静态锚上。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 1.8, 8.5) 看 (0, 1.5, 0)，竖直视角 45 度；暗色天空、一盏方向光，没有地面。物理开着、重力 (0, -9.81, 0)，一直暂停
 *          （setPhysicsPaused），帧循环归宿主：定时器每 16 毫秒在运行时 stepPhysics(1)。
 *   Hinge  锚 = 静态小盒（中心 (-3, 2.6, 0)，边长 0.3）；摆锤 = 球（半径 0.3，质量 1，初始在锚下方 1.5 米）；
 *          createConstraintAxis(锚, 摆锤, 0 铰链, 锚上 (0, 0, 0), 摆锤上 (0, 1.5, 0), 轴 (0, 0, 1), 限位)，
 *          限位下拉：No limit（下限 1 > 上限 -1，即不限位）/ ±30 度 / ±60 度（弧度）。Kick = applyImpulse(摆锤, 3.5, 0, 0)。灰色细杆从锚画到摆锤。
 *   Slider 锚 = 静态横杆（中心 (0, 2.3, 0)，尺寸 3.6 x 0.1 x 0.1）；滑块 = 盒子（边长 0.5，质量 1，中心 (0, 1.6, 0)）；
 *          createConstraintAxis(横杆, 滑块, 1 滑轨, 横杆上 (0, -0.7, 0), 滑块上 (0, 0, 0), 轴 (1, 0, 0), ±限位)，限位下拉 ±1.0 / ±1.5 米。
 *          Kick = applyImpulse(滑块, 2, 0, 0)。
 *   Spring 锚 = 静态小盒（中心 (3, 2.6, 0)）；重物 = 盒子（边长 0.5，质量 1），先放在 (3, 1.4, 0) 建 createConstraintAxis(锚, 重物, 2 弹簧,
 *          (0, 0, 0), (0, 1.2, 0), 轴 (0, 1, 0), 不限位, 刚度 k, 阻尼 0.5)，平衡点 = 创建时的相对位置；再把重物挪到平衡伸长处
 *          y = 1.4 - 9.81 / k。刚度下拉 25 / 50 / 100 N/m。Kick = applyImpulse(重物, 0, -2, 0)。橙色细杆从锚画到重物顶面。
 *   按钮   Play / Pause；Step / x10 = stepPhysics(1 / 10)；Reset = 回到第 0 步、暂停、下拉回初始、三个工位全部重建。每个工位：Break =
 *          destroyConstraint（刚体从此自由落体，细杆藏起来），Rejoin = 把刚体放回初始位置、速度清零、再建一次约束；改限位 / 刚度也会这样重建这个工位。
 *   读数   全部向扩展现读：铰链角 / 滑块位移 / 弹簧伸长 = getConstraintInfo 的 value；臂长与 y = getRigidbodyPosition；速度 = getLinearVelocity；
 *          Bodies / Constraints = getSceneStats；Step 是宿主推过的步数。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 16
#define KX_NUM_CAP 32
#define KX_LINE_CAP 192
#define KX_MAX_ARGS 16
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_pi = 3.14159265358979323846;
static const double k_gravity = 9.81;
static const double k_identity[4] = {0.0, 0.0, 0.0, 1.0};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

/* 一个工位：Break 按钮 id、静态锚 / 动态刚体 / 细杆实体 / 约束的句柄、刚体初始位置、锚点（细杆上端）、渲染缩放、重建这个工位的函数。 */
typedef struct {
    const char* break_id;
    long long anchor_body, body, rod, joint;
    double home[3];
    double anchor[3];
    double scale;
    void (*rebuild)(void);
} KxStation;

static void rebuild_hinge(void);
static void rebuild_slider(void);
static void rebuild_spring(void);

static KuiDocument* g_doc;
static KxStation g_hinge = {"hingeBreak", 0, 0, 0, 0, {-3.0, 1.1, 0.0}, {-3.0, 2.6, 0.0}, 0.6, rebuild_hinge};
static KxStation g_slider = {"sliderBreak", 0, 0, 0, 0, {0.0, 1.6, 0.0}, {0.0, 2.3, 0.0}, 0.5, rebuild_slider};
static KxStation g_spring = {"springBreak", 0, 0, 0, 0, {3.0, 1.4, 0.0}, {3.0, 2.6, 0.0}, 0.5, rebuild_spring};
static int g_frame;
static int g_running;

/* 下拉当前选的值当浮点数读（atof 语义，取不到是 0）。 */
static double select_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 按 scale 取整（10 = 一位小数，100 = 两位小数），-0 并成 +0。 */
static double clean(double v, double scale) {
    v = round(v * scale) / scale;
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

/* 第一个参数是整数（句柄、实体或形状编号）、其余是浮点数的调用，result_cap 是最多取回的结果个数。 */
static void call_int_numbers(const char* method, long long first, const double* rest, size_t count, size_t result_cap,
                             KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    args[0] = ext_int(first);
    for (i = 0; i < count && i + 1 < KX_MAX_ARGS; ++i) args[i + 1] = ext_num(rest[i]);
    call_view(method, args, i + 1, result_cap, out);
}

/* 只带一个整数（句柄、实体或步数）参数的调用。 */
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

/* createRigidbody(形状, 质量, 位置 xyz, 半尺寸 abc)：返回刚体句柄（失败是 0）。 */
static long long create_rigidbody(long long shape, double mass, double px, double py, double pz, double a, double b,
                                  double c) {
    const double rest[7] = {mass, px, py, pz, a, b, c};
    KxResults created;
    call_int_numbers("createRigidbody", shape, rest, 7, 1, &created);
    return created.count ? created.integer[0] : 0;
}

/* createConstraintAxis(刚体 A, 刚体 B, 类型, A 上的支点, B 上的支点, 轴, 下限, 上限 [, 刚度, 阻尼])：返回约束句柄（失败是 0）。
 * 刚体与类型是整数，其余是浮点数；铰链与滑轨 14 个参数，弹簧 16 个。 */
static long long create_axis(long long anchor_body, long long body, long long type, const double pivot_a[3],
                             const double pivot_b[3], const double axis[3], double lower, double upper,
                             const double* extra, size_t extra_count) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults created;
    size_t n = 0;
    size_t i;
    args[n++] = ext_int(anchor_body);
    args[n++] = ext_int(body);
    args[n++] = ext_int(type);
    for (i = 0; i < 3; ++i) args[n++] = ext_num(pivot_a[i]);
    for (i = 0; i < 3; ++i) args[n++] = ext_num(pivot_b[i]);
    for (i = 0; i < 3; ++i) args[n++] = ext_num(axis[i]);
    args[n++] = ext_num(lower);
    args[n++] = ext_num(upper);
    for (i = 0; i < extra_count && n < KX_MAX_ARGS; ++i) args[n++] = ext_num(extra[i]);
    call_view("createConstraintAxis", args, n, 1, &created);
    return created.count ? created.integer[0] : 0;
}

/* 句柄 -> 三个浮点结果（getRigidbodyPosition / getLinearVelocity）。 */
static void vec3(const char* method, long long body, double out[3]) {
    KxResults values;
    size_t i;
    call_handle(method, body, 3, &values);
    for (i = 0; i < 3; ++i) out[i] = res_num(&values, i);
}

/* 细杆在不在场景里：按需 addToScene / removeFromScene。 */
static void show(long long id, int visible) {
    KxResults state, ignored;
    int in_scene;
    call_handle("isEntityInScene", id, 1, &state);
    in_scene = res_int(&state, 0) != 0;
    if (visible && !in_scene) call_handle("addToScene", id, KX_DEFAULT_RESULTS, &ignored);
    if (!visible && in_scene) call_handle("removeFromScene", id, KX_DEFAULT_RESULTS, &ignored);
}

/* 把刚体（与链接的渲染实体，按渲染缩放）放到 (x, y, z)、不转、速度清零。 */
static void place(const KxStation* s, double x, double y, double z) {
    const double pose[10] = {x, y, z, 0.0, 0.0, 0.0, 1.0, s->scale, s->scale, s->scale};
    const double zero[3] = {0.0, 0.0, 0.0};
    KxResults ignored;
    call_int_numbers("setRigidbodyTransform", s->body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
    call_int_numbers("setLinearVelocity", s->body, zero, 3, KX_DEFAULT_RESULTS, &ignored);
    call_int_numbers("setAngularVelocity", s->body, zero, 3, KX_DEFAULT_RESULTS, &ignored);
}

/* 细杆：从锚画到点 b（XY 平面里，绕 Z 转）。 */
static void draw_rod(const KxStation* s, const double b[3]) {
    const double dx = s->anchor[0] - b[0], dy = s->anchor[1] - b[1];
    const double length = sqrt(dx * dx + dy * dy);
    const double angle = atan2(-dx, dy);
    const double q[4] = {0.0, 0.0, sin(angle * 0.5), cos(angle * 0.5)};
    set_transform(s->rod, (s->anchor[0] + b[0]) / 2.0, (s->anchor[1] + b[1]) / 2.0, 0.0, q, 0.05, length, 0.05);
}

static void rebuild_hinge(void) {
    const double zero[3] = {0.0, 0.0, 0.0};
    const double pivot_b[3] = {0.0, 1.5, 0.0};
    const double axis[3] = {0.0, 0.0, 1.0};
    double limit;
    if (g_hinge.joint) {
        KxResults ignored;
        call_handle("destroyConstraint", g_hinge.joint, KX_DEFAULT_RESULTS, &ignored);
    }
    place(&g_hinge, g_hinge.home[0], g_hinge.home[1], g_hinge.home[2]);
    limit = select_value("hingeLimit") * k_pi / 180.0;
    g_hinge.joint = create_axis(g_hinge.anchor_body, g_hinge.body, 0, zero, pivot_b, axis, limit > 0.0 ? -limit : 1.0,
                                limit > 0.0 ? limit : -1.0, NULL, 0);
    kuex_set_text(g_doc, "hingeBreak", "Break");
}

static void rebuild_slider(void) {
    const double pivot_a[3] = {0.0, -0.7, 0.0};
    const double zero[3] = {0.0, 0.0, 0.0};
    const double axis[3] = {1.0, 0.0, 0.0};
    double limit;
    if (g_slider.joint) {
        KxResults ignored;
        call_handle("destroyConstraint", g_slider.joint, KX_DEFAULT_RESULTS, &ignored);
    }
    place(&g_slider, g_slider.home[0], g_slider.home[1], g_slider.home[2]);
    limit = select_value("sliderLimit") * 0.1;
    g_slider.joint = create_axis(g_slider.anchor_body, g_slider.body, 1, pivot_a, zero, axis, -limit, limit, NULL, 0);
    kuex_set_text(g_doc, "sliderBreak", "Break");
}

static void rebuild_spring(void) {
    const double zero[3] = {0.0, 0.0, 0.0};
    const double pivot_b[3] = {0.0, 1.2, 0.0};
    const double axis[3] = {0.0, 1.0, 0.0};
    double extra[2];
    double k;
    if (g_spring.joint) {
        KxResults ignored;
        call_handle("destroyConstraint", g_spring.joint, KX_DEFAULT_RESULTS, &ignored);
    }
    place(&g_spring, g_spring.home[0], g_spring.home[1], g_spring.home[2]);
    k = select_value("springK");
    extra[0] = k;
    extra[1] = 0.5;
    g_spring.joint = create_axis(g_spring.anchor_body, g_spring.body, 2, zero, pivot_b, axis, 1.0, -1.0, extra, 2);
    /* 平衡点是创建时的相对位置；把重物挪到平衡伸长处，静止时弹簧力正好抵消重力。 */
    place(&g_spring, g_spring.home[0], g_spring.home[1] - k_gravity / k, g_spring.home[2]);
    kuex_set_text(g_doc, "springBreak", "Break");
}

static void break_joint(KxStation* s) {
    if (s->joint) {
        KxResults ignored;
        call_handle("destroyConstraint", s->joint, KX_DEFAULT_RESULTS, &ignored);
        s->joint = 0;
        kuex_set_text(g_doc, s->break_id, "Rejoin");
    }
}

/* getConstraintInfo 的第 4 个结果（value）：铰链角（弧度）/ 滑块位移 / 弹簧伸长。 */
static double joint_value(const KxStation* s) {
    KxResults info;
    call_handle("getConstraintInfo", s->joint, 6, &info);
    return res_num(&info, 3);
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults stats;
    double p[3], v[3];
    double arm;
    char text[KX_LINE_CAP];

    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 4));
    kuex_set_text(g_doc, "bodies", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 5));
    kuex_set_text(g_doc, "joints", text);
    snprintf(text, sizeof text, "%d", g_frame);
    kuex_set_text(g_doc, "frame", text);

    vec3("getRigidbodyPosition", g_hinge.body, p);
    arm = sqrt((p[0] - g_hinge.anchor[0]) * (p[0] - g_hinge.anchor[0]) + (p[1] - g_hinge.anchor[1]) * (p[1] - g_hinge.anchor[1]) +
               (p[2] - g_hinge.anchor[2]) * (p[2] - g_hinge.anchor[2]));
    if (g_hinge.joint) {
        snprintf(text, sizeof text, "angle %.1f° · arm %.2f m · bob y %.2f", clean(joint_value(&g_hinge) * 180.0 / k_pi, 10.0),
                 arm, clean(p[1], 100.0));
        kuex_set_text(g_doc, "hingeInfo", text);
        draw_rod(&g_hinge, p);
    } else {
        snprintf(text, sizeof text, "broken · arm %.2f m · bob y %.2f", arm, clean(p[1], 100.0));
        kuex_set_text(g_doc, "hingeInfo", text);
    }
    show(g_hinge.rod, g_hinge.joint != 0);

    vec3("getRigidbodyPosition", g_slider.body, p);
    vec3("getLinearVelocity", g_slider.body, v);
    if (g_slider.joint) {
        snprintf(text, sizeof text, "offset %.2f m · vx %.2f m/s", clean(joint_value(&g_slider), 100.0), clean(v[0], 100.0));
    } else {
        snprintf(text, sizeof text, "broken · y %.2f m · vx %.2f m/s", clean(p[1], 100.0), clean(v[0], 100.0));
    }
    kuex_set_text(g_doc, "sliderInfo", text);

    vec3("getRigidbodyPosition", g_spring.body, p);
    vec3("getLinearVelocity", g_spring.body, v);
    if (g_spring.joint) {
        double top[3];
        snprintf(text, sizeof text, "stretch %.2f m · vy %.2f m/s", clean(joint_value(&g_spring), 100.0), clean(v[1], 100.0));
        kuex_set_text(g_doc, "springInfo", text);
        top[0] = p[0];
        top[1] = p[1] + 0.25;
        top[2] = p[2];
        draw_rod(&g_spring, top);
    } else {
        snprintf(text, sizeof text, "broken · y %.2f m · vy %.2f m/s", clean(p[1], 100.0), clean(v[1], 100.0));
        kuex_set_text(g_doc, "springInfo", text);
    }
    show(g_spring.rod, g_spring.joint != 0);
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

/* Reset：暂停、第 0 步、三个下拉回初始值、三个工位重建。 */
static void reset(void) {
    set_running(0);
    g_frame = 0;
    kuex_set_value(g_doc, "hingeLimit", "0");
    kuex_set_value(g_doc, "sliderLimit", "10");
    kuex_set_value(g_doc, "springK", "50");
    rebuild_hinge();
    rebuild_slider();
    rebuild_spring();
    refresh();
}

/* 静态盒子：渲染实体（灰蓝）+ 质量 0 的盒子刚体（半尺寸 = 尺寸的一半），返回刚体句柄。 */
static long long static_box(double x, double y, double z, double sx, double sy, double sz) {
    const double colour[3] = {0.30, 0.32, 0.38};
    const long long entity = call_id_numbers("createBox", colour, 3);
    set_transform(entity, x, y, z, k_identity, sx, sy, sz);
    return create_rigidbody(0, 0.0, x, y, z, sx / 2.0, sy / 2.0, sz / 2.0);
}

/* 动态刚体（质量 1）：球或盒子，刚体链接到渲染实体。 */
static void dynamic_body(KxStation* s, int sphere, double r, double g, double b) {
    const double colour[3] = {r, g, b};
    const double half = s->scale / 2.0;
    const long long entity = call_id_numbers(sphere ? "createSphere" : "createBox", colour, 3);
    KuiCExtensionValue link[2];
    KxResults ignored;
    s->body = create_rigidbody(sphere ? 1 : 0, 1.0, s->home[0], s->home[1], s->home[2], half, half, half);
    link[0] = ext_int(s->body);
    link[1] = ext_int(entity);
    call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);
}

/* 一个工位的 Break / Rejoin 按钮：有约束就拆掉，没有就重建。 */
static void on_break(KuiEvent* event, void* user_data) {
    KxStation* s = (KxStation*)user_data;
    (void)event;
    if (s->joint) break_joint(s);
    else s->rebuild();
    refresh();
}

/* Kick：对动态刚体一个冲量。 */
static void kick(const KxStation* s, double x, double y, double z) {
    const double impulse[3] = {x, y, z};
    KxResults ignored;
    call_int_numbers("applyImpulse", s->body, impulse, 3, KX_DEFAULT_RESULTS, &ignored);
    refresh();
}

static void on_hinge_kick(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kick(&g_hinge, 3.5, 0.0, 0.0);
}

static void on_slider_kick(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kick(&g_slider, 2.0, 0.0, 0.0);
}

static void on_spring_kick(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    kick(&g_spring, 0.0, -2.0, 0.0);
}

/* 改限位 / 刚度：重建这个工位。 */
static void on_hinge_limit(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    rebuild_hinge();
    refresh();
}

static void on_slider_limit(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    rebuild_slider();
    refresh();
}

static void on_spring_k(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    rebuild_spring();
    refresh();
}

static void on_play(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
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

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
}

static void on_tick(void* user_data) {
    (void)user_data;
    if (g_running) advance(1);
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
        const double look_at[6] = {0.0, 1.8, 8.5, 0.0, 1.5, 0.0};
        const double sky[3] = {0.04, 0.06, 0.11};
        const double sun[7] = {1.0, 0.96, 0.9, 70000.0, -0.4, -0.8, -0.6};
        const double gravity[3] = {0.0, -k_gravity, 0.0};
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

    /* 三个静态锚、三个动态刚体（摆锤是球，滑块与重物是盒子）、铰链与弹簧的细杆（细圆柱）。 */
    {
        const double rod_grey[3] = {0.70, 0.72, 0.76};
        const double rod_orange[3] = {1.0, 0.6, 0.15};
        g_hinge.anchor_body = static_box(-3.0, 2.6, 0.0, 0.3, 0.3, 0.3);
        g_slider.anchor_body = static_box(0.0, 2.3, 0.0, 3.6, 0.1, 0.1);
        g_spring.anchor_body = static_box(3.0, 2.6, 0.0, 0.3, 0.3, 0.3);
        dynamic_body(&g_hinge, 1, 0.95, 0.35, 0.25);
        dynamic_body(&g_slider, 0, 0.25, 0.55, 0.95);
        dynamic_body(&g_spring, 0, 0.30, 0.80, 0.40);
        g_hinge.rod = call_id_numbers("createCylinder", rod_grey, 3);
        g_spring.rod = call_id_numbers("createCylinder", rod_orange, 3);
    }
    reset();

    if (kuex_on(g_doc, "play", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "step1", "click", on_step1, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "hingeLimit", "change", on_hinge_limit, NULL)) return 1;
    if (kuex_on(g_doc, "sliderLimit", "change", on_slider_limit, NULL)) return 1;
    if (kuex_on(g_doc, "springK", "change", on_spring_k, NULL)) return 1;
    if (kuex_on(g_doc, "hingeKick", "click", on_hinge_kick, NULL)) return 1;
    if (kuex_on(g_doc, "sliderKick", "click", on_slider_kick, NULL)) return 1;
    if (kuex_on(g_doc, "springKick", "click", on_spring_kick, NULL)) return 1;
    if (kuex_on(g_doc, "hingeBreak", "click", on_break, &g_hinge)) return 1;
    if (kuex_on(g_doc, "sliderBreak", "click", on_break, &g_slider)) return 1;
    if (kuex_on(g_doc, "springBreak", "click", on_break, &g_spring)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_25_constraints",
    "KUI — Constraints",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/25_constraints/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
