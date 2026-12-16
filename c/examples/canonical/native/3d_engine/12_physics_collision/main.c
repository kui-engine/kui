/* native/3d_engine/12_physics_collision (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 失重环境里两个球迎面相撞（Bullet）。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 2.5, 9) 看 (0, 0, 0)、夜空、一盏方向光、地面作参照（createPlane 缩放 14，y = -1，不参与物理）、橙色球 A 与蓝色球 B（createSphere）。
 *   物理   enablePhysics(0, 0, 0)（失重）；球 A：质量 1、半径 0.5、起点 (-3, 0, 0)、线速度 (+Speed, 0, 0)、摩擦 0、恢复系数 = Bounce 选的 e；
 *          球 B：质量 = Ball B 选的（1 或 3 kg）、半径 0.5（质量 1）/ 0.72（质量 3，体积是 3 倍）、起点 (3, 0, 0)、线速度 (-Speed, 0, 0)、摩擦 0、恢复系数 1。
 *          Bullet 取两个物体恢复系数的乘积，所以碰撞的恢复系数 = e。两个球都链接各自的渲染实体（linkRigidbody，Reset 时按半径设渲染缩放 = 直径）。
 *          固定步长 1/60 秒：运行时每帧一步，暂停（setPhysicsPaused）后 Step / Step x10 用 stepPhysics 精确走 1 / 10 步。
 *          Bounce / Ball B 改了要销毁并重建两个刚体；Speed 改了放回起点并按新速度重新对冲。
 *   读数   全部向扩展现读：Ball A / Ball B = getRigidbodyPosition 的 x 与 getLinearVelocity 的 x，Collisions / Contacts = getPhysicsStats
 *          （累计碰撞次数、接触流形数、刚体数），Momentum = m_A v_A + m_B v_B、Energy = 1/2 m_A |v_A|^2 + 1/2 m_B |v_B|^2，由读回的速度算出
 *          （动量总守恒；动能只在 e = 1 时守恒）。
 *   扩展没装上（或页面没有 #view3d）时，#state 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 33
#define KX_NUM_CAP 64
#define KX_TEXT_CAP 128
#define KX_MAX_ARGS 16
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_entity_a, g_entity_b; /* 两个球的渲染实体 */
static long long g_body_a, g_body_b;     /* 两个球的刚体句柄（Bounce / Ball B 改了会重建） */
static int g_running = 1;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double control_number(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

/* 球 B 的质量（Ball B 下拉当前选的）与半径（质量 3 时体积是 3 倍，半径 0.72）。 */
static double mass_b(void) {
    return control_number("mass");
}

static double radius_b(void) {
    return mass_b() > 1.5 ? 0.72 : 0.5;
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

/* 参数全是浮点数的调用。 */
static void call_numbers(const char* method, const double* numbers, size_t count, KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, KX_DEFAULT_RESULTS, out);
}

/* 第一个参数是整数句柄、其后全是浮点数的调用（setLinearVelocity 等），result_cap 是最多取回的结果个数。 */
static void call_handle_numbers(const char* method, long long handle, const double* numbers, size_t count,
                                size_t result_cap, KxResults* out) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    size_t i;
    args[0] = ext_int(handle);
    for (i = 0; i < count && i + 1 < KX_MAX_ARGS; ++i) args[i + 1] = ext_num(numbers[i]);
    call_view(method, args, i + 1, result_cap, out);
}

/* 只带一个整数句柄（或步数）参数的调用。 */
static void call_handle(const char* method, long long handle, size_t result_cap, KxResults* out) {
    KuiCExtensionValue arg = ext_int(handle);
    call_view(method, &arg, 1, result_cap, out);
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

/* createRigidbody(形状, 质量, 位置 xyz, 形状参数 abc, 摩擦, 恢复)：返回刚体句柄（失败是 0）。 */
static long long create_rigidbody(long long shape, double mass, double px, double py, double pz, double a, double b,
                                  double c, double friction, double restitution) {
    const double rest[9] = {mass, px, py, pz, a, b, c, friction, restitution};
    KuiCExtensionValue args[10];
    KxResults created;
    size_t i;
    args[0] = ext_int(shape);
    for (i = 0; i < 9; ++i) args[i + 1] = ext_num(rest[i]);
    call_view("createRigidbody", args, 10, 1, &created);
    return created.count ? created.integer[0] : 0;
}

/* 第 index 个结果当数 / 整数读（缺失给 0）。 */
static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

/* setEntityTransform(id, 位置, 四元数, 缩放)。 */
static void set_transform(long long entity, double x, double y, double z, const double q[4], double sx, double sy,
                          double sz) {
    const double values[10] = {x, y, z, q[0], q[1], q[2], q[3], sx, sy, sz};
    KxResults ignored;
    call_handle_numbers("setEntityTransform", entity, values, 10, KX_DEFAULT_RESULTS, &ignored);
}

/* 把扩展里的碰撞状态读回来写到页面上。 */
static void refresh(void) {
    KxResults pos_a, pos_b, vel_a, vel_b, stats;
    char text[KX_TEXT_CAP];

    call_handle("getRigidbodyPosition", g_body_a, 3, &pos_a);
    call_handle("getRigidbodyPosition", g_body_b, 3, &pos_b);
    call_handle("getLinearVelocity", g_body_a, 3, &vel_a);
    call_handle("getLinearVelocity", g_body_b, 3, &vel_b);
    call_view("getPhysicsStats", NULL, 0, 4, &stats);
    if (pos_a.count >= 3 && vel_a.count >= 3) {
        snprintf(text, sizeof text, "x %.2f · vx %.2f", clean2(res_num(&pos_a, 0)), clean2(res_num(&vel_a, 0)));
        kuex_set_text(g_doc, "aInfo", text);
    }
    if (pos_b.count >= 3 && vel_b.count >= 3) {
        snprintf(text, sizeof text, "x %.2f · vx %.2f", clean2(res_num(&pos_b, 0)), clean2(res_num(&vel_b, 0)));
        kuex_set_text(g_doc, "bInfo", text);
    }
    if (vel_a.count >= 3 && vel_b.count >= 3) {
        const double m_b = mass_b();
        const double ax = res_num(&vel_a, 0), ay = res_num(&vel_a, 1), az = res_num(&vel_a, 2);
        const double bx = res_num(&vel_b, 0), by = res_num(&vel_b, 1), bz = res_num(&vel_b, 2);
        snprintf(text, sizeof text, "%.2f", clean2(1.0 * ax + m_b * bx));
        kuex_set_text(g_doc, "momentum", text);
        snprintf(text, sizeof text, "%.2f",
                 clean2(0.5 * (ax * ax + ay * ay + az * az) + 0.5 * m_b * (bx * bx + by * by + bz * bz)));
        kuex_set_text(g_doc, "energy", text);
    }
    if (stats.count >= 3) {
        snprintf(text, sizeof text, "%lld", res_int(&stats, 2));
        kuex_set_text(g_doc, "collisions", text);
        snprintf(text, sizeof text, "contacts %d · bodies %d", (int)res_int(&stats, 1), (int)res_int(&stats, 0));
        kuex_set_text(g_doc, "contactInfo", text);
    }
    snprintf(text, sizeof text, "%.0f m/s", control_number("speed"));
    kuex_set_text(g_doc, "speedVal", text);
}

/* 两个球放回起点、速度设成迎面对冲，渲染缩放 = 直径。 */
static void reset_balls(void) {
    const double speed = control_number("speed");
    const double radius = radius_b();
    const double zero3[3] = {0.0, 0.0, 0.0};
    const double pose_a[10] = {-3.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    const double pose_b[10] = {3.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 2.0 * radius, 2.0 * radius, 2.0 * radius};
    const double vel_a[3] = {speed, 0.0, 0.0};
    const double vel_b[3] = {-speed, 0.0, 0.0};
    KxResults ignored;
    call_handle_numbers("setRigidbodyTransform", g_body_a, pose_a, 10, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setRigidbodyTransform", g_body_b, pose_b, 10, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setLinearVelocity", g_body_a, vel_a, 3, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setLinearVelocity", g_body_b, vel_b, 3, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setAngularVelocity", g_body_a, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setAngularVelocity", g_body_b, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
}

/* 按当前 Bounce / Ball B 重建两个刚体（质量、半径、恢复系数都是创建参数），链接回渲染实体，再 Reset。 */
static void make_bodies(void) {
    const double radius = radius_b();
    KuiCExtensionValue link[2];
    KxResults ignored;
    if (g_body_a) call_handle("destroyRigidbody", g_body_a, KX_DEFAULT_RESULTS, &ignored);
    if (g_body_b) call_handle("destroyRigidbody", g_body_b, KX_DEFAULT_RESULTS, &ignored);
    g_body_a = create_rigidbody(1, 1.0, -3.0, 0.0, 0.0, 0.5, 0.5, 0.5, 0.0, control_number("bounce"));
    g_body_b = create_rigidbody(1, mass_b(), 3.0, 0.0, 0.0, radius, radius, radius, 0.0, 1.0);
    link[0] = ext_int(g_body_a);
    link[1] = ext_int(g_entity_a);
    call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);
    link[0] = ext_int(g_body_b);
    link[1] = ext_int(g_entity_b);
    call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);
    reset_balls();
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static void set_running(int running) {
    KuiCExtensionValue arg;
    KxResults ignored;
    g_running = running;
    arg = ext_flag(!running);
    call_view("setPhysicsPaused", &arg, 1, KX_DEFAULT_RESULTS, &ignored);
    kuex_set_text(g_doc, "toggle", running ? "Pause" : "Play");
    kuex_set_text(g_doc, "state", running ? "Running" : "Paused");
    kuex_set_class(g_doc, "state", running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("step", running);
    set_disabled("step10", running);
}

/* 暂停时精确走 steps 步（每步 1/60 秒），再把读数写一遍。 */
static void step_physics(long long steps) {
    KxResults ignored;
    call_handle("stepPhysics", steps, 1, &ignored);
    refresh();
}

static void on_toggle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    step_physics(1);
}

static void on_step10(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    step_physics(10);
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset_balls();
    refresh();
}

/* Bounce / Ball B 改了：销毁并重建两个刚体。 */
static void on_rebuild(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    make_bodies();
    refresh();
}

/* Speed 滑块拖动：放回起点并按新速度重新对冲。 */
static void on_speed(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset_balls();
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
    KxResults ignored;
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};

    g_doc = host->document;

    view = kuex_by_id(g_doc, "view3d");
    if (kui_document_extension_is_loaded(g_doc, "kui-3d-view", 0, &loaded) != KUI_OK) loaded = 0;
    if (!loaded || !view) {
        if (view) kui_element_release(view);
        kuex_set_class(g_doc, "state", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "state", "Not loaded");
        return 0;
    }
    kui_element_release(view);

    /* 搭场景：相机、夜空、一盏方向光、地面作参照、橙色球 A 与蓝色球 B。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 2.5, 9.0, 0.0, 0.0, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double plane[3] = {0.16, 0.20, 0.30};
        const double colour_a[3] = {0.95, 0.45, 0.18};
        const double colour_b[3] = {0.18, 0.62, 0.98};
        const double gravity[3] = {0.0, 0.0, 0.0};
        long long ground;
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("createDirectionalLight", sun, 7, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, -1.0, 0.0, identity, 14.0, 14.0, 14.0);
        g_entity_a = create_entity("createSphere", colour_a, 3);
        g_entity_b = create_entity("createSphere", colour_b, 3);
        call_numbers("enablePhysics", gravity, 3, &ignored);
    }
    make_bodies();
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "bounce", "change", on_rebuild, NULL)) return 1;
    if (kuex_on(g_doc, "mass", "change", on_rebuild, NULL)) return 1;
    if (kuex_on(g_doc, "speed", "input", on_speed, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_12_physics_collision",
    "KUI — Collisions",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/12_physics_collision/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
