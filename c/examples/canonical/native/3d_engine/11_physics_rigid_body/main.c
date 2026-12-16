/* native/3d_engine/11_physics_rigid_body (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 一个 Bullet 动态盒子（链接着渲染实体）：施加冲量、力、直接设线速度 / 角速度、刹车，看它怎么动。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (7, 3.5, 9) 看 (1.5, 1.5, 0)、夜空、一盏方向光、地面（createPlane 缩放 12，y = 0）、蓝色盒子（createBox，边长 1）。
 *   物理   enablePhysics(0, -9.81, 0)；静态平面刚体（形状 3、法线 (0, 1, 0)、y = 0、摩擦 0.5、恢复 0.4）；盒子刚体（形状 0、半边长 0.5、
 *          质量 = Mass、摩擦 0.5、恢复 0.4）链接到盒子的渲染实体。固定步长 1/60 秒：运行时每帧一步，暂停（setPhysicsPaused）后
 *          Step / Step x10 用 stepPhysics 精确走 1 / 10 步。
 *   操作   Reset body = setRigidbodyTransform 放回 (0, 2, 0) + 线速度 / 角速度清零；Impulse +X = applyImpulse(4, 2.4, 0)，Impulse up =
 *          applyImpulse(0, 6, 0)（立刻 Δv = 冲量 / 质量）；Force +X = applyForce(60, 0, 0)（只作用于下一步：Δv = 力 x 1/60 / 质量）；
 *          Velocity +Z = setLinearVelocity(0, 3.2, 3.5)；Spin = setAngularVelocity(0, 6, 0)；Brake = 线速度与角速度清零。
 *          Mass（1 / 2 / 4 kg）改了要销毁并重建刚体（再 linkRigidbody），重建后回到 Reset 的位置。
 *   读数   全部向扩展现读：Position / Velocity / Rotation = getRigidbodyPosition / getLinearVelocity / getRigidbodyRotation（两位小数、
 *          没有 -0.00），Speed 由读回的速度算出，Height 是读回位置的 y。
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
static long long g_body; /* 盒子的刚体句柄（Mass 改了会重建） */
static long long g_box;  /* 盒子的渲染实体 */
static int g_running = 1;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double control_number(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* Mass 下拉当前选的质量（千克）。 */
static double selected_mass(void) {
    return control_number("mass");
}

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

/* 第 index 个结果当数读（缺失给 0）。 */
static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

/* setEntityTransform(id, 位置, 四元数, 缩放)。 */
static void set_transform(long long entity, double x, double y, double z, const double q[4], double sx, double sy,
                          double sz) {
    const double values[10] = {x, y, z, q[0], q[1], q[2], q[3], sx, sy, sz};
    KxResults ignored;
    call_handle_numbers("setEntityTransform", entity, values, 10, KX_DEFAULT_RESULTS, &ignored);
}

/* 把扩展里的刚体状态读回来写到页面上。 */
static void refresh(void) {
    KxResults pos, vel, rot;
    char text[KX_TEXT_CAP];

    call_handle("getRigidbodyPosition", g_body, 3, &pos);
    call_handle("getLinearVelocity", g_body, 3, &vel);
    call_handle("getRigidbodyRotation", g_body, 4, &rot);
    if (pos.count >= 3) {
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&pos, 0)), clean2(res_num(&pos, 1)),
                 clean2(res_num(&pos, 2)));
        kuex_set_text(g_doc, "posInfo", text);
        snprintf(text, sizeof text, "%.2f", clean2(res_num(&pos, 1)));
        kuex_set_text(g_doc, "height", text);
    }
    if (vel.count >= 3) {
        const double vx = res_num(&vel, 0), vy = res_num(&vel, 1), vz = res_num(&vel, 2);
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(vx), clean2(vy), clean2(vz));
        kuex_set_text(g_doc, "velInfo", text);
        snprintf(text, sizeof text, "%.2f", sqrt(vx * vx + vy * vy + vz * vz));
        kuex_set_text(g_doc, "speed", text);
    }
    if (rot.count >= 4) {
        snprintf(text, sizeof text, "%.2f %.2f %.2f %.2f", clean2(res_num(&rot, 0)), clean2(res_num(&rot, 1)),
                 clean2(res_num(&rot, 2)), clean2(res_num(&rot, 3)));
        kuex_set_text(g_doc, "rotInfo", text);
    }
    snprintf(text, sizeof text, "%.0f kg", selected_mass());
    kuex_set_text(g_doc, "massVal", text);
}

/* 线速度、角速度清零。 */
static void stop_body(void) {
    const double zero3[3] = {0.0, 0.0, 0.0};
    KxResults ignored;
    call_handle_numbers("setLinearVelocity", g_body, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setAngularVelocity", g_body, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
}

/* Reset body：盒子放回 (0, 2, 0)、朝向复位，线速度 / 角速度清零。 */
static void reset_body(void) {
    const double pose[10] = {0.0, 2.0, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    KxResults ignored;
    call_handle_numbers("setRigidbodyTransform", g_body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
    stop_body();
}

/* 按当前 Mass 重建刚体（质量是创建参数），链接回盒子的渲染实体，放回起点。 */
static void make_body(void) {
    KuiCExtensionValue link[2];
    KxResults ignored;
    if (g_body) call_handle("destroyRigidbody", g_body, KX_DEFAULT_RESULTS, &ignored);
    g_body = create_rigidbody(0, selected_mass(), 0.0, 2.0, 0.0, 0.5, 0.5, 0.5, 0.5, 0.4);
    link[0] = ext_int(g_body);
    link[1] = ext_int(g_box);
    call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);
    reset_body();
}

/* 对盒子的刚体调一个「句柄 + 三个浮点数」的方法（applyImpulse / applyForce / setLinearVelocity / setAngularVelocity）。 */
static void push_body(const char* method, double x, double y, double z) {
    const double values[3] = {x, y, z};
    KxResults ignored;
    call_handle_numbers(method, g_body, values, 3, KX_DEFAULT_RESULTS, &ignored);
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
    reset_body();
    refresh();
}

static void on_brake(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    stop_body();
    refresh();
}

static void on_impulse_x(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_body("applyImpulse", 4.0, 2.4, 0.0);
    refresh();
}

static void on_impulse_up(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_body("applyImpulse", 0.0, 6.0, 0.0);
    refresh();
}

static void on_force_x(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_body("applyForce", 60.0, 0.0, 0.0);
    refresh();
}

static void on_velocity_z(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_body("setLinearVelocity", 0.0, 3.2, 3.5);
    refresh();
}

static void on_spin(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    push_body("setAngularVelocity", 0.0, 6.0, 0.0);
    refresh();
}

static void on_mass(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    make_body();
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

    /* 搭场景：相机、夜空、一盏方向光、地面、蓝色盒子。 */
    {
        const double projection[3] = {55.0, 0.1, 300.0};
        const double look_at[6] = {7.0, 3.5, 9.0, 1.5, 1.5, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double plane[3] = {0.16, 0.20, 0.30};
        const double box_colour[3] = {0.18, 0.55, 0.95};
        const double gravity[3] = {0.0, -9.81, 0.0};
        long long ground;
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("createDirectionalLight", sun, 7, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, 0.0, 0.0, identity, 12.0, 12.0, 12.0);
        g_box = create_entity("createBox", box_colour, 3);
        call_numbers("enablePhysics", gravity, 3, &ignored);
    }

    /* 物理：静态平面刚体（形状 3、质量 0、位置 (0, 0, 0)、法线 (0, 1, 0)、摩擦 0.5、恢复 0.4），再是盒子刚体。 */
    create_rigidbody(3, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.5, 0.4);
    make_body();
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "brake", "click", on_brake, NULL)) return 1;
    if (kuex_on(g_doc, "impulseX", "click", on_impulse_x, NULL)) return 1;
    if (kuex_on(g_doc, "impulseUp", "click", on_impulse_up, NULL)) return 1;
    if (kuex_on(g_doc, "forceX", "click", on_force_x, NULL)) return 1;
    if (kuex_on(g_doc, "velocityZ", "click", on_velocity_z, NULL)) return 1;
    if (kuex_on(g_doc, "spin", "click", on_spin, NULL)) return 1;
    if (kuex_on(g_doc, "mass", "change", on_mass, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_11_physics_rigid_body",
    "KUI — Rigid Body",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/11_physics_rigid_body/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
