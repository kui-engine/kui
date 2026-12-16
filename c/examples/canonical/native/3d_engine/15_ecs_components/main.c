/* native/3d_engine/15_ecs_components (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 行为由「实体带了哪些组件、组件里的数据是什么」决定。运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上
 * （KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 2.4, 9) 看 (0, 0.8, 0)、夜空、一盏方向光、地面（createPlane 缩放 14，y = -1）。两个 ECS 实体：木箱（盒子，Transform (0, 1.2, 0) + Renderable，
 *          开局再挂 Spin：绕 Y 1.5 rad/s）与落球（球，Transform (4.4, 3.5, 0) + Renderable + RigidBody，绑定一个 Bullet 球，落到 y = -1 的静态平面上）。
 *   组件   勾选 = ecsAddComponent / ecsRemoveComponent（取复选框的实时勾选状态），改滑块 / 下拉 = 用新数据覆盖同名组件
 *          （Spin 的轴与角速度 = 滑块 x 0.5，Bob 的振幅 = x 0.1、频率 = x 0.25，Velocity 的 x 速度 = x 0.5，边界 +-3）；
 *          落球的 RigidBody 勾选是挂 / 摘组件（摘掉后刚体还在，只是 PhysicsSync 不再把它的位姿写进 Transform），Drop again 把刚体放回 y = 3.5 并清零速度。
 *   帧循环 宿主自己掌管：Bullet 一直暂停（setPhysicsPaused），每一帧先 stepPhysics(1) 再 ecsStep(1/60)（16 ms 一个定时器，Pause 时不走）；
 *          Pause 后 Step / Step x10 精确走 1 / 10 帧；Reset 销毁两个 ECS 实体（连带销毁绑定的渲染实体与刚体）后重建，控件回到初始值。
 *   读数   全部向扩展现读（每 100 ms 与每次改动后）：Crate = ecsHasComponent 逐个问出来的组件名，Transform / Spin / Bob / Velocity = ecsGetComponent 读回的组件数据，
 *          Ball（页面右侧 Ball 卡片里）= Transform 里的高度与刚体真实高度（getRigidbodyPosition）的对比。
 *   扩展没装上（或页面没有 #view3d）时，#state 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_FRAME_MS 16
#define KX_REFRESH_MS 100
#define KX_NUM_CAP 32
#define KX_TEXT_CAP 128
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16
#define KX_CRATE_Y 1.2

static const double k_dt = 1.0 / 60.0;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」「布尔」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    int flag[KX_RESULTS_CAP];
    char text[KX_TEXT_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_crate;  /* 木箱的 ECS 实体句柄（64 位，原样存） */
static long long g_ball;   /* 落球的 ECS 实体句柄 */
static long long g_body;   /* 落球绑定的 Bullet 刚体 id */
static long long g_frames;
static int g_running = 1;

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

/* 滑块的实时数值（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 在 dst 末尾追加文字（放不下就截断）。 */
static void append_text(char* dst, size_t capacity, const char* value) {
    const size_t used = strlen(dst);
    if (used + 1 < capacity) snprintf(dst + used, capacity - used, "%s", value);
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

/* 字符串参数：value 要在调用结束前一直有效。 */
static KuiCExtensionValue ext_text(const char* value) {
    KuiCExtensionValue arg;
    memset(&arg, 0, sizeof arg);
    arg.type = KUI_C_EXT_STRING;
    arg.string_value = value;
    arg.string_len = strlen(value);
    return arg;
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
            out->flag[i] = value.bool_value != 0;
        }
        if (first_is_string &&
            kui_extension_result_get_string(result, 0, out->text, sizeof out->text, NULL) != KUI_OK) {
            out->text[0] = '\0';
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

/* 只带一个整数（实体句柄或步数）参数的调用。 */
static void call_handle(const char* method, long long handle, size_t result_cap, KxResults* out) {
    KuiCExtensionValue arg = ext_int(handle);
    call_view(method, &arg, 1, result_cap, out);
}

/* 带「实体句柄 + 组件名」两个参数的调用（ecsHasComponent / ecsRemoveComponent / ecsGetComponent）。 */
static void call_component(const char* method, long long entity, const char* name, size_t result_cap, KxResults* out) {
    KuiCExtensionValue args[2];
    args[0] = ext_int(entity);
    args[1] = ext_text(name);
    call_view(method, args, 2, result_cap, out);
}

/* 第 index 个结果当数读（浮点结果优先、否则整数；缺失给 0）。 */
static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

/* 给实体挂一个全是浮点参数的组件（Transform / Spin / Bob / Velocity）；同名组件再挂 = 覆盖。 */
static void add_numbers(long long entity, const char* component, const double* values, size_t count) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults ignored;
    size_t i;
    args[0] = ext_int(entity);
    args[1] = ext_text(component);
    for (i = 0; i < count && i + 2 < KX_MAX_ARGS; ++i) args[i + 2] = ext_num(values[i]);
    call_view("ecsAddComponent", args, i + 2, KX_DEFAULT_RESULTS, &ignored);
}

/* 给实体挂一个绑定整数 id 的组件（Renderable / RigidBody）。 */
static void add_handle(long long entity, const char* component, long long handle) {
    KuiCExtensionValue args[3];
    KxResults ignored;
    args[0] = ext_int(entity);
    args[1] = ext_text(component);
    args[2] = ext_int(handle);
    call_view("ecsAddComponent", args, 3, KX_DEFAULT_RESULTS, &ignored);
}

static void remove_component(long long entity, const char* component) {
    KxResults ignored;
    call_component("ecsRemoveComponent", entity, component, 1, &ignored);
}

static int has_comp(long long entity, const char* name) {
    KxResults results;
    call_component("ecsHasComponent", entity, name, 1, &results);
    return results.count > 0 && results.flag[0];
}

/* 控件值 -> 组件数据：Spin 角速度 = 滑块 x 0.5，Bob 振幅 = x 0.1、频率 = x 0.25，Velocity = x 0.5。 */
static double spin_speed(void) { return slider_value("spinSpeed") * 0.5; }
static double bob_amp(void) { return slider_value("bobAmp") * 0.1; }
static double bob_freq(void) { return slider_value("bobFreq") * 0.25; }
static double vel_x(void) { return slider_value("velX") * 0.5; }

static void apply_spin(void) {
    char axis[KX_NUM_CAP];
    double spin[4];
    kuex_get_value(g_doc, "spinAxis", axis, sizeof axis);
    spin[0] = strcmp(axis, "x") == 0 ? 1.0 : 0.0;
    spin[1] = strcmp(axis, "y") == 0 ? 1.0 : 0.0;
    spin[2] = strcmp(axis, "z") == 0 ? 1.0 : 0.0;
    spin[3] = spin_speed();
    add_numbers(g_crate, "Spin", spin, 4);
}

static void apply_bob(void) {
    double bob[3];
    bob[0] = bob_amp();
    bob[1] = bob_freq();
    bob[2] = KX_CRATE_Y;
    add_numbers(g_crate, "Bob", bob, 3);
}

static void apply_vel(void) {
    double velocity[4];
    velocity[0] = vel_x();
    velocity[1] = 0.0;
    velocity[2] = 0.0;
    velocity[3] = 3.0;
    add_numbers(g_crate, "Velocity", velocity, 4);
}

static void show_values(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%.1f r/s", spin_speed());
    kuex_set_text(g_doc, "spinSpeedVal", text);
    snprintf(text, sizeof text, "%.1f m", bob_amp());
    kuex_set_text(g_doc, "bobAmpVal", text);
    snprintf(text, sizeof text, "%.2f Hz", bob_freq());
    kuex_set_text(g_doc, "bobFreqVal", text);
    snprintf(text, sizeof text, "%.1f m/s", vel_x());
    kuex_set_text(g_doc, "velXVal", text);
}

static void build(void) {
    static const double crate_colour[3] = {0.98, 0.58, 0.16};
    static const double ball_colour[3] = {0.92, 0.24, 0.20};
    static const double crate_transform[10] = {0.0, KX_CRATE_Y, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    static const double ball_transform[10] = {4.4, 3.5, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    static const double ball_body[9] = {1.0, 4.4, 3.5, 0.0, 0.5, 0.5, 0.5, 0.5, 0.5};
    KuiCExtensionValue name_arg;
    KuiCExtensionValue zero;
    KxResults created;
    KxResults ignored;
    long long crate_render;
    long long ball_render;

    crate_render = call_id_numbers("createBox", crate_colour, 3);
    name_arg = ext_text("crate");
    call_view("ecsCreateEntity", &name_arg, 1, 1, &created);
    g_crate = created.count ? created.integer[0] : 0;
    add_numbers(g_crate, "Transform", crate_transform, 10);
    add_handle(g_crate, "Renderable", crate_render);

    ball_render = call_id_numbers("createSphere", ball_colour, 3);
    call_int_numbers("createRigidbody", 1, ball_body, 9, 1, &created);
    g_body = created.count ? created.integer[0] : 0;
    name_arg = ext_text("ball");
    call_view("ecsCreateEntity", &name_arg, 1, 1, &created);
    g_ball = created.count ? created.integer[0] : 0;
    add_numbers(g_ball, "Transform", ball_transform, 10);
    add_handle(g_ball, "Renderable", ball_render);
    add_handle(g_ball, "RigidBody", g_body);

    if (control_checked("chkSpin")) apply_spin();
    if (control_checked("chkBob")) apply_bob();
    if (control_checked("chkVel")) apply_vel();
    if (!control_checked("chkBody")) remove_component(g_ball, "RigidBody");
    zero = ext_num(0.0);
    call_view("ecsStep", &zero, 1, 1, &ignored); /* 开局把渲染实体放到 Transform 的位置上（dt = 0，不算一帧） */
}

static void step_frame(void) {
    KuiCExtensionValue dt = ext_num(k_dt);
    KxResults ignored;
    call_handle("stepPhysics", 1, 1, &ignored);
    call_view("ecsStep", &dt, 1, 1, &ignored);
    ++g_frames;
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    static const char* const names[5] = {"Transform", "Renderable", "Spin", "Bob", "Velocity"};
    KxResults t, spin, bob, vel, ball_t, body;
    char comps[KX_LINE_CAP];
    char text[KX_LINE_CAP];
    size_t i;

    comps[0] = '\0';
    for (i = 0; i < 5; ++i) {
        if (has_comp(g_crate, names[i])) {
            if (comps[0]) append_text(comps, sizeof comps, " ");
            append_text(comps, sizeof comps, names[i]);
        }
    }
    kuex_set_text(g_doc, "compInfo", comps[0] ? comps : "(none)");

    call_component("ecsGetComponent", g_crate, "Transform", 10, &t);
    if (t.count >= 7) {
        snprintf(text, sizeof text, "x %.2f · y %.2f · q %.2f, %.2f, %.2f, %.2f", clean2(res_num(&t, 0)),
                 clean2(res_num(&t, 1)), clean2(res_num(&t, 3)), clean2(res_num(&t, 4)), clean2(res_num(&t, 5)),
                 clean2(res_num(&t, 6)));
        kuex_set_text(g_doc, "posInfo", text);
    } else {
        kuex_set_text(g_doc, "posInfo", "none");
    }
    call_component("ecsGetComponent", g_crate, "Spin", 4, &spin);
    if (spin.count >= 4) {
        snprintf(text, sizeof text, "axis (%.0f, %.0f, %.0f) · %.2f rad/s", res_num(&spin, 0), res_num(&spin, 1),
                 res_num(&spin, 2), clean2(res_num(&spin, 3)));
        kuex_set_text(g_doc, "spinInfo", text);
    } else {
        kuex_set_text(g_doc, "spinInfo", "none");
    }
    call_component("ecsGetComponent", g_crate, "Bob", 4, &bob);
    if (bob.count >= 4) {
        snprintf(text, sizeof text, "A %.2f · f %.2f Hz · t %.2f s", clean2(res_num(&bob, 0)), clean2(res_num(&bob, 1)),
                 clean2(res_num(&bob, 3)));
        kuex_set_text(g_doc, "bobInfo", text);
    } else {
        kuex_set_text(g_doc, "bobInfo", "none");
    }
    call_component("ecsGetComponent", g_crate, "Velocity", 4, &vel);
    if (vel.count >= 4) {
        snprintf(text, sizeof text, "v (%.2f, %.2f, %.2f) · bounds %.1f", clean2(res_num(&vel, 0)),
                 clean2(res_num(&vel, 1)), clean2(res_num(&vel, 2)), res_num(&vel, 3));
        kuex_set_text(g_doc, "velInfo", text);
    } else {
        kuex_set_text(g_doc, "velInfo", "none");
    }

    call_component("ecsGetComponent", g_ball, "Transform", 10, &ball_t);
    call_handle("getRigidbodyPosition", g_body, 3, &body);
    if (ball_t.count >= 3 && body.count >= 3) {
        snprintf(text, sizeof text, "Transform y %.2f · body y %.2f", clean2(res_num(&ball_t, 1)),
                 clean2(res_num(&body, 1)));
        kuex_set_text(g_doc, "ballInfo", text);
    }
}

/* 销毁两个 ECS 实体（连带销毁绑定的渲染实体与刚体）。 */
static void clear_world(void) {
    KxResults ignored;
    call_handle("ecsDestroyEntity", g_crate, 1, &ignored);
    call_handle("ecsDestroyEntity", g_ball, 1, &ignored);
    g_crate = g_ball = g_body = 0;
}

static void set_running(int running) {
    g_running = running;
    kuex_set_text(g_doc, "toggle", running ? "Pause" : "Play");
    kuex_set_text(g_doc, "state", running ? "Running" : "Paused");
    kuex_set_class(g_doc, "state", running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("step", running);
    set_disabled("step10", running);
}

/* 控件回到初始值：只挂 Spin（绕 Y 1.5 rad/s），Bob 0.5 m / 1 Hz、Velocity 1 m/s 备好但没挂，落球挂着 RigidBody。 */
static void reset_controls(void) {
    set_checked("chkSpin", 1);
    set_checked("chkBob", 0);
    set_checked("chkVel", 0);
    set_checked("chkBody", 1);
    kuex_set_value(g_doc, "spinAxis", "y");
    kuex_set_value(g_doc, "spinSpeed", "3");
    kuex_set_value(g_doc, "bobAmp", "5");
    kuex_set_value(g_doc, "bobFreq", "4");
    kuex_set_value(g_doc, "velX", "2");
    show_values();
}

static void on_toggle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    step_frame();
    refresh();
}

static void on_step10(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < 10; ++i) step_frame();
    refresh();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    clear_world();
    g_frames = 0;
    reset_controls();
    build();
    refresh();
}

static void on_chk_spin(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (control_checked("chkSpin")) apply_spin();
    else remove_component(g_crate, "Spin");
    refresh();
}

static void on_chk_bob(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (control_checked("chkBob")) apply_bob();
    else remove_component(g_crate, "Bob");
    refresh();
}

static void on_chk_vel(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (control_checked("chkVel")) apply_vel();
    else remove_component(g_crate, "Velocity");
    refresh();
}

static void on_chk_body(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (control_checked("chkBody")) add_handle(g_ball, "RigidBody", g_body);
    else remove_component(g_ball, "RigidBody");
    refresh();
}

/* 改滑块 / 下拉：已经挂着的组件用新数据覆盖，没挂的只更新备用值。 */
static void on_spin_axis(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    if (control_checked("chkSpin")) apply_spin();
    refresh();
}

static void on_spin_speed(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    if (control_checked("chkSpin")) apply_spin();
    refresh();
}

static void on_bob_amp(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    if (control_checked("chkBob")) apply_bob();
    refresh();
}

static void on_bob_freq(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    if (control_checked("chkBob")) apply_bob();
    refresh();
}

static void on_vel_x(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    if (control_checked("chkVel")) apply_vel();
    refresh();
}

/* Drop again：刚体放回 (4.4, 3.5, 0)，线速度 / 角速度清零。 */
static void on_drop(KuiEvent* event, void* user_data) {
    static const double pose[10] = {4.4, 3.5, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    static const double zero3[3] = {0.0, 0.0, 0.0};
    KxResults ignored;
    (void)event;
    (void)user_data;
    call_int_numbers("setRigidbodyTransform", g_body, pose, 10, KX_DEFAULT_RESULTS, &ignored);
    call_int_numbers("setLinearVelocity", g_body, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
    call_int_numbers("setAngularVelocity", g_body, zero3, 3, KX_DEFAULT_RESULTS, &ignored);
    refresh();
}

static void on_frame_tick(void* user_data) {
    (void)user_data;
    if (g_running) step_frame();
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

    /* 搭场景：相机、夜空、一盏方向光、地面、物理（Bullet 一直暂停，帧循环归宿主）、静态平面刚体，再建 ECS 世界。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 2.4, 9.0, 0.0, 0.8, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double ground_colour[3] = {0.16, 0.20, 0.30};
        const double ground_transform[10] = {0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 14.0, 14.0, 14.0};
        const double gravity[3] = {0.0, -9.81, 0.0};
        const double plane[9] = {0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.5, 0.5};
        KuiCExtensionValue paused = ext_flag(1);
        KxResults ignored;
        long long ground;
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        ground = call_id_numbers("createPlane", ground_colour, 3);
        call_int_numbers("setEntityTransform", ground, ground_transform, 10, KX_DEFAULT_RESULTS, &ignored);
        call_numbers("enablePhysics", gravity, 3);
        call_view("setPhysicsPaused", &paused, 1, KX_DEFAULT_RESULTS, &ignored);
        call_int_numbers("createRigidbody", 3, plane, 9, KX_DEFAULT_RESULTS, &ignored);
    }
    build();
    show_values();
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "chkSpin", "change", on_chk_spin, NULL)) return 1;
    if (kuex_on(g_doc, "chkBob", "change", on_chk_bob, NULL)) return 1;
    if (kuex_on(g_doc, "chkVel", "change", on_chk_vel, NULL)) return 1;
    if (kuex_on(g_doc, "chkBody", "change", on_chk_body, NULL)) return 1;
    if (kuex_on(g_doc, "spinAxis", "change", on_spin_axis, NULL)) return 1;
    if (kuex_on(g_doc, "spinSpeed", "input", on_spin_speed, NULL)) return 1;
    if (kuex_on(g_doc, "bobAmp", "input", on_bob_amp, NULL)) return 1;
    if (kuex_on(g_doc, "bobFreq", "input", on_bob_freq, NULL)) return 1;
    if (kuex_on(g_doc, "velX", "input", on_vel_x, NULL)) return 1;
    if (kuex_on(g_doc, "drop", "click", on_drop, NULL)) return 1;
    if (kui_platform_set_interval(on_frame_tick, NULL, KX_FRAME_MS, NULL) != KUI_OK) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_15_ecs_components",
    "KUI — ECS Components",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/15_ecs_components/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
