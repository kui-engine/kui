/* native/3d_engine/18_animation_skeletal (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 一根带 5 个关节的蒙皮圆管（createSkinnedTube），关节层级驱动网格顶点。运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上
 * （KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 1.2, 9.5) 看 (0, 0.4, 0)、夜空、一盏方向光、地面（createPlane 缩放 14，y = -1.6）、蒙皮管（5 个关节、每段 6 圈、长 4、半径 0.35，橙色，
 *          立在地面上：实体位置 (0, -1.6, 0)）。关节 k（k = 0..4）在 y = 0.8 x k 处，关节 k 的父关节是 k-1。
 *   动画   第 k 个关节（k = 1..4）的角度 = Bias + Amplitude x sin(2π x Frequency x t - k x Lag)（度；t = 帧数 / 60 秒），每一帧用 setJointTransform
 *          把它写成「平移 (0, 0.8, 0) + 绕 Z 转这个角度」的局部变换（setJointTransform 是替换不是叠加，所以每次都带上平移）。关节 0 不动。
 *          滑块值到物理量：Bias = 值 x 10 度，Amplitude = 值 x 10 度，Frequency = 值 x 0.25 Hz，Lag = 值 x 15 度。
 *   预设   Straight（偏置 0、振幅 0）/ Curl（偏置 30 度、振幅 0）/ Wave（偏置 0、振幅 30 度）只是把滑块一次摆好。
 *   帧循环 宿主自己掌管：Run / Pause 决定是否继续推帧（16 ms 一个定时器，每帧 t 加 1/60 秒），Step / Step x10 精确走 1 / 10 帧，
 *          Reset 回到第 0 帧并让四个滑块回到初始值；改滑块立刻重新摆一次姿势。
 *   读数   全部向扩展现读（每 100 ms 与每次改动后）：标签「skinned · 5 joints」= getEntityKind + getJointCount，
 *          Joint 1～4 = getJointWorldPosition（世界位置，含整根管子的位置和关节层级一路累乘的结果），Frames 是宿主推过的帧数与时间。
 *   扩展没装上（或页面没有 #view3d）时，#state 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_FRAME_MS 16
#define KX_REFRESH_MS 100
#define KX_JOINTS 5
#define KX_SEGMENTS 6
#define KX_LENGTH 4.0
#define KX_SPACING (KX_LENGTH / KX_JOINTS)
#define KX_NUM_CAP 32
#define KX_TEXT_CAP 128
#define KX_LINE_CAP 128
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_pi = 3.14159265358979323846;
static const double k_dt = 1.0 / 60.0;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    char text[KX_TEXT_CAP];
} KxResults;

/* 一个预设：Bias / Amplitude 两个滑块的值（字符串，原样写进控件）。 */
typedef struct {
    const char* bias;
    const char* amp;
} KxPreset;

static const KxPreset k_preset_straight = {"0", "0"};
static const KxPreset k_preset_curl = {"3", "0"};
static const KxPreset k_preset_wave = {"0", "3"};

static KuiDocument* g_doc;
static long long g_tube; /* 蒙皮管的实体 id */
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

/* 滑块的实时数值（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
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

/* 滑块值 -> 物理量：Bias = 值 x 10 度，Amplitude = 值 x 10 度，Frequency = 值 x 0.25 Hz，Lag = 值 x 15 度。 */
static double bias_deg(void) { return slider_value("bias") * 10.0; }
static double amp_deg(void) { return slider_value("amp") * 10.0; }
static double freq_hz(void) { return slider_value("freq") * 0.25; }
static double lag_deg(void) { return slider_value("lag") * 15.0; }

static void show_values(void) {
    char text[KX_LINE_CAP];
    snprintf(text, sizeof text, "%.0f°", bias_deg());
    kuex_set_text(g_doc, "biasVal", text);
    snprintf(text, sizeof text, "%.0f°", amp_deg());
    kuex_set_text(g_doc, "ampVal", text);
    snprintf(text, sizeof text, "%.2f Hz", freq_hz());
    kuex_set_text(g_doc, "freqVal", text);
    snprintf(text, sizeof text, "%.0f°", lag_deg());
    kuex_set_text(g_doc, "lagVal", text);
}

/* 按当前帧数与滑块把关节 1..4 摆好。 */
static void apply_pose(void) {
    const double t = (double)g_frames * k_dt;
    int k;
    for (k = 1; k < KX_JOINTS; ++k) {
        const double deg = bias_deg() + amp_deg() * sin(2.0 * k_pi * freq_hz() * t - k * lag_deg() * k_pi / 180.0);
        const double half = deg * k_pi / 180.0 * 0.5;
        KuiCExtensionValue args[9];
        KxResults ignored;
        args[0] = ext_int(g_tube);
        args[1] = ext_int(k);
        args[2] = ext_num(0.0);
        args[3] = ext_num(KX_SPACING);
        args[4] = ext_num(0.0);
        args[5] = ext_num(0.0);
        args[6] = ext_num(0.0);
        args[7] = ext_num(sin(half));
        args[8] = ext_num(cos(half));
        call_view("setJointTransform", args, 9, KX_DEFAULT_RESULTS, &ignored);
    }
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults kind, count;
    char text[KX_LINE_CAP];
    int k;

    snprintf(text, sizeof text, "%lld · %.2f s", g_frames, (double)g_frames * k_dt);
    kuex_set_text(g_doc, "framesInfo", text);
    call_handle("getEntityKind", g_tube, 1, &kind);
    call_handle("getJointCount", g_tube, 1, &count);
    snprintf(text, sizeof text, "%s · %d joints", kind.text, (int)res_int(&count, 0));
    kuex_set_text(g_doc, "skinInfo", text);
    for (k = 1; k < KX_JOINTS; ++k) {
        KuiCExtensionValue args[2];
        KxResults p;
        char id[16];
        args[0] = ext_int(g_tube);
        args[1] = ext_int(k);
        call_view("getJointWorldPosition", args, 2, 3, &p);
        if (p.count >= 3) {
            snprintf(id, sizeof id, "j%dInfo", k);
            snprintf(text, sizeof text, "x %.2f · y %.2f", clean2(res_num(&p, 0)), clean2(res_num(&p, 1)));
            kuex_set_text(g_doc, id, text);
        }
    }
}

static void step_frame(void) {
    ++g_frames;
    apply_pose();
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
    g_frames = 0;
    kuex_set_value(g_doc, "bias", "0");
    kuex_set_value(g_doc, "amp", "3");
    kuex_set_value(g_doc, "freq", "4");
    kuex_set_value(g_doc, "lag", "2");
    show_values();
    apply_pose();
    refresh();
}

/* 三个预设只是把滑块一次摆好（user_data 是 KxPreset）：Straight = 偏置 0、振幅 0（站直），
 * Curl = 偏置 30 度、振幅 0（每个关节都弯 30 度，卷起来），Wave = 回到初始的行波。 */
static void on_preset(KuiEvent* event, void* user_data) {
    const KxPreset* preset = (const KxPreset*)user_data;
    (void)event;
    kuex_set_value(g_doc, "bias", preset->bias);
    kuex_set_value(g_doc, "amp", preset->amp);
    show_values();
    apply_pose();
    refresh();
}

/* 四个滑块：改动后立刻刷新标签、重新摆一次姿势。 */
static void on_slider(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_pose();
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
    static const char* const slider_ids[4] = {"bias", "amp", "freq", "lag"};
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

    /* 搭场景：相机、夜空、一盏方向光、地面、蒙皮管（立在地面上）。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 1.2, 9.5, 0.0, 0.4, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double ground_colour[3] = {0.16, 0.20, 0.30};
        const double identity[4] = {0.0, 0.0, 0.0, 1.0};
        KuiCExtensionValue tube_args[7];
        KxResults created;
        long long ground;
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        ground = call_id_numbers("createPlane", ground_colour, 3);
        set_transform(ground, 0.0, -1.6, 0.0, identity, 14.0, 14.0, 14.0);
        tube_args[0] = ext_int(KX_JOINTS);
        tube_args[1] = ext_int(KX_SEGMENTS);
        tube_args[2] = ext_num(KX_LENGTH);
        tube_args[3] = ext_num(0.35);
        tube_args[4] = ext_num(0.98);
        tube_args[5] = ext_num(0.58);
        tube_args[6] = ext_num(0.16);
        call_view("createSkinnedTube", tube_args, 7, 1, &created);
        g_tube = created.count ? created.integer[0] : 0;
        set_transform(g_tube, 0.0, -1.6, 0.0, identity, 1.0, 1.0, 1.0);
    }
    show_values();
    apply_pose();
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "presetStraight", "click", on_preset, (void*)&k_preset_straight)) return 1;
    if (kuex_on(g_doc, "presetCurl", "click", on_preset, (void*)&k_preset_curl)) return 1;
    if (kuex_on(g_doc, "presetWave", "click", on_preset, (void*)&k_preset_wave)) return 1;
    for (i = 0; i < 4; ++i) {
        if (kuex_on(g_doc, slider_ids[i], "input", on_slider, NULL)) return 1;
    }
    if (kui_platform_set_interval(on_frame_tick, NULL, KX_FRAME_MS, NULL) != KUI_OK) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_18_animation_skeletal",
    "KUI — Skeletal Animation",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/18_animation_skeletal/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
