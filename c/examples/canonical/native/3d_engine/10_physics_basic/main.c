/* native/3d_engine/10_physics_basic (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 一个球在重力下落到一块静态平面上（Bullet）。球是一个刚体（createRigidbody）链接着一个渲染实体（linkRigidbody），物理每步把位姿写回渲染实体。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (7, 3.5, 9) 看 (0, 2, 0)、夜空、一盏方向光、地面（createPlane 缩放 10，y = 0）、红球（createSphere，半径 0.5）。
 *   物理   enablePhysics(0, -9.81, 0)；静态平面刚体（createRigidbody 形状 3、质量 0、法线 (0, 1, 0)、位置 y = 0）；球刚体（形状 1 球、质量 1、半径 0.5、
 *          起始 (0, Height, 0)、摩擦 0.5、恢复 0），linkRigidbody 把球刚体链接到球的渲染实体。扩展里的物理按固定步长 1/60 秒推进：运行时每帧一步，
 *          暂停（setPhysicsPaused）后 Step / Step x10 用 stepPhysics(1 / 10) 精确走 1 / 10 步。Drop again = setRigidbodyTransform 放回 Height 高度
 *          + 线速度 / 角速度清零；Gravity 下拉 = setGravity(0, -g, 0)。Pause / Play 同时切换 Step / Step x10 的 disabled。
 *   读数   全部向扩展现读：Height / Velocity = getRigidbodyPosition / getLinearVelocity 的 y（两位小数、没有 -0.00），Status 由读回的速度与接触数判
 *          （有接触且 |vy| < 0.02 为 Settled，vy < -0.02 为 Falling，vy > 0.02 为 Rising，否则 Resting），Gravity = getGravity，
 *          Physics = getPhysicsStats（刚体数 / 接触流形数 / 累计碰撞次数），Render = 链接的渲染实体的世界位置 y（getEntityTransform），应与刚体高度一致。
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
static long long g_body; /* 球的刚体句柄 */
static long long g_ball; /* 球的渲染实体 */
static int g_running = 1;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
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
    const double values[10] = {x, y, z, q[0], q[1], q[2], q[3], sx, sy, sz};
    KxResults ignored;
    call_handle_numbers("setEntityTransform", entity, values, 10, KX_DEFAULT_RESULTS, &ignored);
}

/* 三个下拉值对应的重力加速度（米 / 秒²，取不到、不认识时是地球的 9.81）。 */
static double gravity_of(const char* id) {
    if (strcmp(id, "moon") == 0) return 1.62;
    if (strcmp(id, "jupiter") == 0) return 24.79;
    if (strcmp(id, "zero") == 0) return 0.0;
    return 9.81;
}

/* 把扩展里的物理状态读回来写到页面上。 */
static void refresh(void) {
    KxResults pos, vel, stats, grav, xf;
    KuiCExtensionValue arg;
    char text[KX_TEXT_CAP];

    arg = ext_int(g_body);
    call_view("getRigidbodyPosition", &arg, 1, 3, &pos);
    call_view("getLinearVelocity", &arg, 1, 3, &vel);
    call_view("getPhysicsStats", NULL, 0, 4, &stats);
    call_view("getGravity", NULL, 0, 3, &grav);
    arg = ext_int(g_ball);
    call_view("getEntityTransform", &arg, 1, 10, &xf);

    if (pos.count >= 3 && vel.count >= 3 && stats.count >= 3) {
        const double vy = res_num(&vel, 1);
        const int contact = res_int(&stats, 1) > 0;
        const char* phase = contact && fabs(vy) < 0.02 ? "Settled" : (vy < -0.02 ? "Falling" : (vy > 0.02 ? "Rising" : "Resting"));
        snprintf(text, sizeof text, "%.2f", clean2(res_num(&pos, 1)));
        kuex_set_text(g_doc, "posY", text);
        snprintf(text, sizeof text, "%.2f", clean2(vy));
        kuex_set_text(g_doc, "velY", text);
        kuex_set_text(g_doc, "phase", phase);
        snprintf(text, sizeof text, "bodies %d · contacts %d · collisions %d", (int)res_int(&stats, 0), (int)res_int(&stats, 1),
                 (int)res_int(&stats, 2));
        kuex_set_text(g_doc, "statsInfo", text);
    }
    if (grav.count >= 3) {
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&grav, 0)), clean2(res_num(&grav, 1)), clean2(res_num(&grav, 2)));
        kuex_set_text(g_doc, "gravityInfo", text);
    }
    if (xf.count >= 10) {
        snprintf(text, sizeof text, "y %.2f", clean2(res_num(&xf, 1)));
        kuex_set_text(g_doc, "renderInfo", text);
    }
    snprintf(text, sizeof text, "%.1f m", slider_value("height"));
    kuex_set_text(g_doc, "heightVal", text);
}

/* Drop again：球放回 Height 高度，线速度 / 角速度清零。 */
static void drop(void) {
    const double zero3[3] = {0.0, 0.0, 0.0};
    double pose[10];
    KxResults ignored;
    pose[0] = 0.0;
    pose[1] = slider_value("height");
    pose[2] = 0.0;
    pose[3] = 0.0;
    pose[4] = 0.0;
    pose[5] = 0.0;
    pose[6] = 1.0;
    pose[7] = 1.0;
    pose[8] = 1.0;
    pose[9] = 1.0;
    call_handle_numbers("setRigidbodyTransform", g_body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setLinearVelocity", g_body, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
    call_handle_numbers("setAngularVelocity", g_body, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
    refresh();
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
    KuiCExtensionValue arg = ext_int(steps);
    KxResults ignored;
    call_view("stepPhysics", &arg, 1, 1, &ignored);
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

static void on_drop(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    drop();
}

static void on_height(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh();
}

static void on_gravity(KuiEvent* event, void* user_data) {
    char chosen[KX_NUM_CAP];
    double values[3];
    KxResults ignored;
    (void)event;
    (void)user_data;
    kuex_get_value(g_doc, "gravity", chosen, sizeof chosen);
    values[0] = 0.0;
    values[1] = -gravity_of(chosen);
    values[2] = 0.0;
    call_numbers("setGravity", values, 3, &ignored);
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

    /* 搭场景：相机、夜空、一盏方向光、地面、红球。 */
    {
        const double projection[3] = {55.0, 0.1, 300.0};
        const double look_at[6] = {7.0, 3.5, 9.0, 0.0, 2.0, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double plane[3] = {0.16, 0.20, 0.30};
        const double sphere_colour[3] = {0.95, 0.35, 0.18};
        const double gravity[3] = {0.0, -9.81, 0.0};
        long long ground;
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("createDirectionalLight", sun, 7, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, 0.0, 0.0, identity, 10.0, 10.0, 10.0);
        g_ball = create_entity("createSphere", sphere_colour, 3);
        call_numbers("enablePhysics", gravity, 3, &ignored);
    }

    /* 物理：静态平面刚体（形状 3、质量 0、位置 (0, 0, 0)、法线 (0, 1, 0)、摩擦 0.5、恢复 0），再是球刚体并链接到球的渲染实体。 */
    {
        KuiCExtensionValue args[10];
        KuiCExtensionValue link[2];
        KxResults created;
        args[0] = ext_int(3);
        args[1] = ext_num(0.0);
        args[2] = ext_num(0.0);
        args[3] = ext_num(0.0);
        args[4] = ext_num(0.0);
        args[5] = ext_num(0.0);
        args[6] = ext_num(1.0);
        args[7] = ext_num(0.0);
        args[8] = ext_num(0.5);
        args[9] = ext_num(0.0);
        call_view("createRigidbody", args, 10, KX_DEFAULT_RESULTS, &ignored);

        args[0] = ext_int(1);
        args[1] = ext_num(1.0);
        args[2] = ext_num(0.0);
        args[3] = ext_num(slider_value("height"));
        args[4] = ext_num(0.0);
        args[5] = ext_num(0.5);
        args[6] = ext_num(0.5);
        args[7] = ext_num(0.5);
        args[8] = ext_num(0.5);
        args[9] = ext_num(0.0);
        call_view("createRigidbody", args, 10, 1, &created);
        g_body = created.count ? created.integer[0] : 0;

        link[0] = ext_int(g_body);
        link[1] = ext_int(g_ball);
        call_view("linkRigidbody", link, 2, KX_DEFAULT_RESULTS, &ignored);
    }
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "drop", "click", on_drop, NULL)) return 1;
    if (kuex_on(g_doc, "height", "input", on_height, NULL)) return 1;
    if (kuex_on(g_doc, "gravity", "change", on_gravity, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_10_physics_basic",
    "KUI — Basic Physics",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/10_physics_basic/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
