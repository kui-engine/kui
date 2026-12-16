/* native/3d_engine/14_ecs_systems (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 扩展 kui_ext_3d 里的 ECS 按固定顺序跑五个内置系统（Spin、Bob、Move、PhysicsSync、RenderSync），各自只处理带有它所需组件的实体。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 1.4, 9) 看 (0, 0.6, 0)、夜空、一盏方向光、地面（createPlane 缩放 14，y = -1.6）。9 个 ECS 实体，每个都是 Transform + Renderable：
 *          3 个盒子加 Spin（绕 Y / X / Z 转，1.2 / 1.8 / 2.4 弧度每秒，y = 2.4）、3 个球加 Bob（振幅 0.35 / 0.45 / 0.55、频率 0.5 / 0.75 / 1 Hz，基准 y = 0.9）、
 *          2 个扁盒加 Velocity（沿 x 以 +2.4 / -1.5 米每秒滑动，边界 +-3 反弹，y = -0.8）、1 个球加 RigidBody（Bullet 球，起点 (4.2, 3.2, 0)，
 *          落到 y = -1.6 的静态平面上，由 PhysicsSync 把位姿写回 Transform）。
 *   帧循环 宿主自己掌管：Bullet 一直暂停（setPhysicsPaused），每一帧先 stepPhysics(1) 再 ecsStep(1/60)；Pause / Play 决定宿主是否继续推帧（16 ms 一个定时器），
 *          Step / Step x10 精确走 1 / 10 帧，Reset world 销毁全部 ECS 实体（连带销毁绑定的渲染实体与刚体）后重建、帧数清零。
 *          五个复选框取实时勾选状态调 ecsSetSystemEnabled，勾掉的系统不再被 ecsStep 调用。
 *   读数   每 100 ms 与每次改动后向扩展现读一遍：每个系统的 Matched / Runs 来自 ecsGetSystemStats，系统顺序是 ecsSystemOrder；
 *          Spin = 第一个盒子的 Transform 四元数，Bob = 第二个球的 Transform 高度与 Bob 组件的累计时间，Move = 第一个滑块的 Transform x 与 Velocity vx，
 *          Ball = 落球的 Transform 高度与刚体的真实高度（getRigidbodyPosition）；Frames 是宿主自己推过的帧数与时间。
 *   扩展没装上（或页面没有 #view3d）时，#state 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_FRAME_MS 16
#define KX_REFRESH_MS 100
#define KX_SYSTEMS 5
#define KX_ENTITIES 9
#define KX_NAME_CAP 32
#define KX_TEXT_CAP 128
#define KX_LINE_CAP 256
#define KX_ORDER_CAP 512
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_dt = 1.0 / 60.0;

typedef struct {
    const char* name;    /* 扩展里的系统名 */
    const char* check;   /* 复选框 id */
    const char* label;   /* 复选框外面的标签 id */
    const char* matched; /* Matched 读数 id */
    const char* runs;    /* Runs 读数 id */
} KxSystem;

static const KxSystem k_systems[KX_SYSTEMS] = {
    {"SpinSystem", "sysSpin", "lblSpin", "mSpin", "rSpin"},
    {"BobSystem", "sysBob", "lblBob", "mBob", "rBob"},
    {"MoveSystem", "sysMove", "lblMove", "mMove", "rMove"},
    {"PhysicsSyncSystem", "sysPhysics", "lblPhysics", "mPhysics", "rPhysics"},
    {"RenderSyncSystem", "sysRender", "lblRender", "mRender", "rRender"},
};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」「布尔」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    int flag[KX_RESULTS_CAP];
    char text[KX_TEXT_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_ents[KX_ENTITIES]; /* 0..2 转盒子，3..5 浮动球，6..7 滑块，8 落球（64 位实体句柄，原样存） */
static size_t g_ent_count;
static long long g_ball_body;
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

/* 带「实体句柄 + 组件名」两个参数的调用（ecsGetComponent）。 */
static void call_component(const char* method, long long entity, const char* name, size_t result_cap, KxResults* out) {
    KuiCExtensionValue args[2];
    args[0] = ext_int(entity);
    args[1] = ext_text(name);
    call_view(method, args, 2, result_cap, out);
}

/* 第 index 个结果当整数 / 数读（缺失给 0）。 */
static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

/* 给实体挂一个全是浮点参数的组件（Transform / Spin / Bob / Velocity）。 */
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

/* 建一个 ECS 实体：渲染实体（形状 + 颜色）、名字、Transform（位置 + 缩放）与 Renderable。 */
static long long spawn(const char* name, const char* shape, double r, double g, double b, double x, double y, double z,
                       double sx, double sy, double sz) {
    const double colour[3] = {r, g, b};
    double transform[10];
    KuiCExtensionValue name_arg = ext_text(name);
    KxResults created;
    long long render;
    long long entity;
    transform[0] = x;
    transform[1] = y;
    transform[2] = z;
    transform[3] = 0.0;
    transform[4] = 0.0;
    transform[5] = 0.0;
    transform[6] = 1.0;
    transform[7] = sx;
    transform[8] = sy;
    transform[9] = sz;
    render = call_id_numbers(shape, colour, 3);
    call_view("ecsCreateEntity", &name_arg, 1, 1, &created);
    entity = created.count ? created.integer[0] : 0;
    add_numbers(entity, "Transform", transform, 10);
    add_handle(entity, "Renderable", render);
    if (g_ent_count < KX_ENTITIES) g_ents[g_ent_count++] = entity;
    return entity;
}

static void build(void) {
    static const double spin_axes[3][3] = {{0.0, 1.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}};
    static const double spin_speeds[3] = {1.2, 1.8, 2.4};
    static const double spin_colours[3][3] = {{0.98, 0.58, 0.16}, {0.95, 0.82, 0.22}, {0.22, 0.78, 0.42}};
    static const double bob_amp[3] = {0.35, 0.45, 0.55};
    static const double bob_freq[3] = {0.5, 0.75, 1.0};
    static const double bob_colours[3][3] = {{0.18, 0.48, 0.95}, {0.55, 0.30, 0.92}, {0.90, 0.35, 0.65}};
    static const double move_speeds[2] = {2.4, -1.5};
    static const double move_start[2] = {-2.5, 2.5};
    static const double ball_body[9] = {1.0, 4.2, 3.2, 0.0, 0.5, 0.5, 0.5, 0.5, 0.8};
    KxResults created;
    KxResults ignored;
    char name[KX_NAME_CAP];
    int i;

    for (i = 0; i < 3; ++i) {
        double spin[4];
        long long e;
        snprintf(name, sizeof name, "spin-%d", i + 1);
        e = spawn(name, "createBox", spin_colours[i][0], spin_colours[i][1], spin_colours[i][2], -3.2 + 1.6 * i, 2.4, 0.0,
                  0.9, 0.9, 0.9);
        spin[0] = spin_axes[i][0];
        spin[1] = spin_axes[i][1];
        spin[2] = spin_axes[i][2];
        spin[3] = spin_speeds[i];
        add_numbers(e, "Spin", spin, 4);
    }
    for (i = 0; i < 3; ++i) {
        double bob[3];
        long long e;
        snprintf(name, sizeof name, "bob-%d", i + 1);
        e = spawn(name, "createSphere", bob_colours[i][0], bob_colours[i][1], bob_colours[i][2], -3.2 + 1.6 * i, 0.9, 0.0,
                  0.8, 0.8, 0.8);
        bob[0] = bob_amp[i];
        bob[1] = bob_freq[i];
        bob[2] = 0.9;
        add_numbers(e, "Bob", bob, 3);
    }
    for (i = 0; i < 2; ++i) {
        double velocity[4];
        long long e;
        snprintf(name, sizeof name, "slide-%d", i + 1);
        e = spawn(name, "createBox", 0.15, 0.72, 0.72, move_start[i], -0.8, 0.8 * i, 0.9, 0.5, 0.9);
        velocity[0] = move_speeds[i];
        velocity[1] = 0.0;
        velocity[2] = 0.0;
        velocity[3] = 3.0;
        add_numbers(e, "Velocity", velocity, 4);
    }
    {
        const long long ball = spawn("ball", "createSphere", 0.92, 0.24, 0.20, 4.2, 3.2, 0.0, 1.0, 1.0, 1.0);
        call_int_numbers("createRigidbody", 1, ball_body, 9, 1, &created);
        g_ball_body = created.count ? created.integer[0] : 0;
        add_handle(ball, "RigidBody", g_ball_body);
    }
    {
        KuiCExtensionValue zero = ext_num(0.0);
        call_view("ecsStep", &zero, 1, 1, &ignored); /* 开局把渲染实体放到 Transform 的位置上（dt = 0，不算一帧） */
    }
}

/* 销毁全部 ECS 实体（连带销毁绑定的渲染实体与刚体）。 */
static void clear_world(void) {
    KxResults ignored;
    size_t i;
    for (i = 0; i < g_ent_count; ++i) call_handle("ecsDestroyEntity", g_ents[i], 1, &ignored);
    g_ent_count = 0;
    g_ball_body = 0;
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
    KxResults order, spin, bob_t, bob, move_t, move, ball_t, body;
    char text[KX_LINE_CAP];
    char arrows[KX_ORDER_CAP];
    const char* p;
    size_t i;

    for (i = 0; i < KX_SYSTEMS; ++i) {
        KxResults stats;
        KuiCExtensionValue name = ext_text(k_systems[i].name);
        call_view("ecsGetSystemStats", &name, 1, 3, &stats);
        snprintf(text, sizeof text, "%lld", res_int(&stats, 1));
        kuex_set_text(g_doc, k_systems[i].matched, text);
        snprintf(text, sizeof text, "%lld", res_int(&stats, 2));
        kuex_set_text(g_doc, k_systems[i].runs, text);
        kuex_set_class(g_doc, k_systems[i].label, res_int(&stats, 0) ? "kx-check" : "kx-check off");
    }
    call_view("ecsSystemOrder", NULL, 0, 1, &order);
    snprintf(arrows, sizeof arrows, "Order: ");
    for (p = order.text; *p; ++p) {
        if (*p == ',') {
            append_text(arrows, sizeof arrows, " → ");
        } else {
            char one[2];
            one[0] = *p;
            one[1] = '\0';
            append_text(arrows, sizeof arrows, one);
        }
    }
    kuex_set_text(g_doc, "orderInfo", arrows);

    snprintf(text, sizeof text, "%lld · %.2f s", g_frames, (double)g_frames * k_dt);
    kuex_set_text(g_doc, "framesInfo", text);
    if (g_ent_count < KX_ENTITIES) return;

    call_component("ecsGetComponent", g_ents[0], "Transform", 10, &spin);
    if (spin.count >= 7) {
        snprintf(text, sizeof text, "q %.2f, %.2f, %.2f, %.2f", clean2(res_num(&spin, 3)), clean2(res_num(&spin, 4)),
                 clean2(res_num(&spin, 5)), clean2(res_num(&spin, 6)));
        kuex_set_text(g_doc, "spinInfo", text);
    }
    call_component("ecsGetComponent", g_ents[4], "Transform", 10, &bob_t);
    call_component("ecsGetComponent", g_ents[4], "Bob", 4, &bob);
    if (bob_t.count >= 3 && bob.count >= 4) {
        snprintf(text, sizeof text, "y %.2f · time %.2f s", clean2(res_num(&bob_t, 1)), clean2(res_num(&bob, 3)));
        kuex_set_text(g_doc, "bobInfo", text);
    }
    call_component("ecsGetComponent", g_ents[6], "Transform", 10, &move_t);
    call_component("ecsGetComponent", g_ents[6], "Velocity", 4, &move);
    if (move_t.count >= 3 && move.count >= 4) {
        snprintf(text, sizeof text, "x %.2f · vx %.2f", clean2(res_num(&move_t, 0)), clean2(res_num(&move, 0)));
        kuex_set_text(g_doc, "moveInfo", text);
    }
    call_component("ecsGetComponent", g_ents[8], "Transform", 10, &ball_t);
    call_handle("getRigidbodyPosition", g_ball_body, 3, &body);
    if (ball_t.count >= 3 && body.count >= 3) {
        snprintf(text, sizeof text, "Transform y %.2f · body y %.2f", clean2(res_num(&ball_t, 1)),
                 clean2(res_num(&body, 1)));
        kuex_set_text(g_doc, "ballInfo", text);
    }
}

static void set_running(int running) {
    g_running = running;
    kuex_set_text(g_doc, "toggle", running ? "Pause" : "Play");
    kuex_set_text(g_doc, "state", running ? "Running" : "Paused");
    kuex_set_class(g_doc, "state", running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("step", running);
    set_disabled("step10", running);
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
    build();
    refresh();
}

/* 五个系统复选框（user_data 是系统序号）：取实时勾选状态调 ecsSetSystemEnabled。 */
static void on_system(KuiEvent* event, void* user_data) {
    const KxSystem* sys = &k_systems[(size_t)(intptr_t)user_data];
    KuiCExtensionValue args[2];
    KxResults ignored;
    (void)event;
    args[0] = ext_text(sys->name);
    args[1] = ext_flag(control_checked(sys->check));
    call_view("ecsSetSystemEnabled", args, 2, 1, &ignored);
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
    size_t i;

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
        const double look_at[6] = {0.0, 1.4, 9.0, 0.0, 0.6, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double ground_colour[3] = {0.16, 0.20, 0.30};
        const double ground_transform[10] = {0.0, -1.6, 0.0, 0.0, 0.0, 0.0, 1.0, 14.0, 14.0, 14.0};
        const double gravity[3] = {0.0, -9.81, 0.0};
        const double plane[9] = {0.0, 0.0, -1.6, 0.0, 0.0, 1.0, 0.0, 0.5, 0.5};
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
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    for (i = 0; i < KX_SYSTEMS; ++i) {
        if (kuex_on(g_doc, k_systems[i].check, "change", on_system, (void*)(intptr_t)i)) return 1;
    }
    if (kui_platform_set_interval(on_frame_tick, NULL, KX_FRAME_MS, NULL) != KUI_OK) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_14_ecs_systems",
    "KUI — ECS Systems",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/14_ecs_systems/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
