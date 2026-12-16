/* native/3d_engine/02_rotating_cube (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 宿主每一帧把「绕某根轴转了多少度」换成四元数，经扩展方法 setEntityTransform 写给 <kui-3d-view> 里的立方体（createBox）。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (3.2, 2.4, 4.4) 看原点、夜空、一盏方向光、地面（createPlane，下移 1.3、放大 8 倍）、立方体（createBox）；
 *          Colour 下拉在蓝 / 橙 / 绿三种颜色间切换，经 setMaterialProperties 写材质（metallic 0、roughness 0.45）。
 *   旋转   33 ms 一帧：用单调时钟（kui_platform_now）算出距上一帧的秒数 dt（最多按 0.1 秒算），角度 += Speed x dt（度 / 秒，
 *          超过 360 回绕并数一圈）。Pause 之后 Angle 滑块可以手动拨角度、Step 15 度一步；Axis 选 Y / X / Z / 对角线 (1, 1, 1)；
 *          Reset 回到 0 度；Size 滑块是立方体的缩放（滑块值 / 100）。Pause / Play 时重置计时起点，并切换 Step 与 Angle 的 disabled。
 *   读数   Angle / Full turns 是宿主自己的角度与圈数；Quaternion 是向扩展读回的世界变换（getEntityTransform 的第 3 到 6 个值，
 *          两位小数）——宿主写进去的是 (轴 x sin(角/2), cos(角/2))，读回的是扩展实际存的值；Frames 来自 getSceneStats 的第 7 个值
 *          （扩展已渲染的帧数，一直涨）。每个 33 ms 的 tick 不管是否在转都会写一遍读数。
 *   扩展没装上（或页面没有 #view3d）时，#state 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 33
#define KX_MAX_DT 0.1
#define KX_PI 3.14159265358979323846
#define KX_NUM_CAP 64
#define KX_TEXT_CAP 128
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 12
#define KX_DEFAULT_RESULTS 16

typedef struct {
    const char* id;
    double r, g, b;
} KxColour;

static const KxColour k_colours[] = {{"blue", 0.18, 0.55, 0.95}, {"orange", 0.95, 0.5, 0.15}, {"green", 0.2, 0.75, 0.35}};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_cube;
static double g_angle;   /* 度，[0, 360) */
static long g_turns;
static int g_running = 1;
static double g_last_ms; /* 上一帧的单调时钟读数（毫秒） */

/* 平台的单调时钟（毫秒；读不到时给 0）。 */
static double now_ms(void) {
    double now = 0.0;
    if (kui_platform_now(&now) != KUI_OK) return 0.0;
    return now;
}

/* 滑块当前值（atof 语义，取不到是 0）。 */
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

/* 创建类方法：返回的实体 id（失败是 0）。 */
static long long create_entity(const char* method, const double* numbers, size_t count) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults results;
    size_t i;
    for (i = 0; i < count && i < KX_MAX_ARGS; ++i) args[i] = ext_num(numbers[i]);
    call_view(method, args, i, 1, &results);
    return results.count ? results.integer[0] : 0;
}

/* 绕单位轴转 angle 弧度的四元数（x y z w）。 */
static void axis_angle(double ax, double ay, double az, double angle, double out[4]) {
    const double len = sqrt(ax * ax + ay * ay + az * az);
    const double s = len > 0 ? sin(angle * 0.5) / len : 0.0;
    out[0] = ax * s;
    out[1] = ay * s;
    out[2] = az * s;
    out[3] = len > 0 ? cos(angle * 0.5) : 1.0;
}

/* setEntityTransform(id, 位置, 四元数, 缩放)。 */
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

static void axis_vector(double out[3]) {
    char axis[KX_NUM_CAP];
    kuex_get_value(g_doc, "axis", axis, sizeof axis);
    out[0] = strcmp(axis, "x") == 0 || strcmp(axis, "d") == 0 ? 1.0 : 0.0;
    out[1] = strcmp(axis, "y") == 0 || strcmp(axis, "d") == 0 ? 1.0 : 0.0;
    out[2] = strcmp(axis, "z") == 0 || strcmp(axis, "d") == 0 ? 1.0 : 0.0;
}

/* 把当前角度 / 轴 / 大小写给扩展，再把扩展读回的状态写到页面上。 */
static void apply(void) {
    double axis[3];
    double q[4];
    double size;
    KuiCExtensionValue args[1];
    KxResults xf;
    KxResults stats;
    char text[KX_TEXT_CAP];

    axis_vector(axis);
    axis_angle(axis[0], axis[1], axis[2], g_angle * KX_PI / 180.0, q);
    size = slider_value("size") / 100.0;
    set_transform(g_cube, 0.0, 0.0, 0.0, q, size, size, size);

    args[0] = ext_int(g_cube);
    call_view("getEntityTransform", args, 1, 10, &xf);
    if (xf.count >= 10) {
        snprintf(text, sizeof text, "%.2f %.2f %.2f %.2f", xf.number[3], xf.number[4], xf.number[5], xf.number[6]);
        kuex_set_text(g_doc, "quat", text);
    }
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", stats.count > 7 ? stats.integer[7] : 0LL);
    kuex_set_text(g_doc, "frames", text);
    snprintf(text, sizeof text, "%.0f°", g_angle);
    kuex_set_text(g_doc, "angle", text);
    snprintf(text, sizeof text, "%ld", g_turns);
    kuex_set_text(g_doc, "turns", text);
    snprintf(text, sizeof text, "%.0f°", g_angle);
    kuex_set_text(g_doc, "angleVal", text);
    snprintf(text, sizeof text, "%.2f", size);
    kuex_set_text(g_doc, "sizeVal", text);
    snprintf(text, sizeof text, "%d", (int)(g_angle + 0.5));
    kuex_set_value(g_doc, "angleRange", text);
}

/* Colour 下拉当前选的颜色写进立方体材质。 */
static void apply_colour(void) {
    char chosen[KX_NUM_CAP];
    size_t i;
    kuex_get_value(g_doc, "color", chosen, sizeof chosen);
    for (i = 0; i < sizeof k_colours / sizeof k_colours[0]; ++i) {
        if (strcmp(chosen, k_colours[i].id) == 0) {
            KuiCExtensionValue args[6];
            KxResults ignored;
            args[0] = ext_int(g_cube);
            args[1] = ext_num(k_colours[i].r);
            args[2] = ext_num(k_colours[i].g);
            args[3] = ext_num(k_colours[i].b);
            args[4] = ext_num(0.0);
            args[5] = ext_num(0.45);
            call_view("setMaterialProperties", args, 6, KX_DEFAULT_RESULTS, &ignored);
        }
    }
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static void set_running(int running) {
    g_running = running;
    g_last_ms = now_ms();
    kuex_set_text(g_doc, "toggle", running ? "Pause" : "Play");
    kuex_set_text(g_doc, "state", running ? "Rotating" : "Paused");
    kuex_set_class(g_doc, "state", running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("step", running);
    set_disabled("angleRange", running);
}

static void advance(double degrees) {
    g_angle += degrees;
    while (g_angle >= 360.0) {
        g_angle -= 360.0;
        ++g_turns;
    }
    while (g_angle < 0.0) g_angle += 360.0;
}

static void on_toggle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    advance(15.0);
    apply();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_angle = 0.0;
    g_turns = 0;
    apply();
}

static void on_angle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_angle = slider_value("angleRange");
    apply();
}

static void on_speed(KuiEvent* event, void* user_data) {
    char text[KX_TEXT_CAP];
    (void)event;
    (void)user_data;
    snprintf(text, sizeof text, "%.0f°/s", slider_value("speed"));
    kuex_set_text(g_doc, "speedVal", text);
}

static void on_redraw(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply();
}

static void on_colour(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_colour();
}

/* 33 ms 一帧：转动中按经过的时间推进角度，然后把读数写一遍。 */
static void on_tick(void* user_data) {
    const double now = now_ms();
    double dt = (now - g_last_ms) / 1000.0;
    (void)user_data;
    g_last_ms = now;
    if (dt > KX_MAX_DT) dt = KX_MAX_DT;
    if (g_running) advance(slider_value("speed") * dt);
    apply();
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
    double ground_xf[4] = {0.0, 0.0, 0.0, 1.0};
    long long ground;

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

    /* 搭场景：相机、天空、灯、地面、立方体。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {3.2, 2.4, 4.4, 0.0, 0.0, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double light[7] = {1.0, 0.95, 0.88, 60000.0, -0.8, -1.0, -0.5};
        const double plane[3] = {0.08, 0.1, 0.16};
        const double box[3] = {0.18, 0.55, 0.95};
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("createDirectionalLight", light, 7, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, -1.3, 0.0, ground_xf, 8.0, 8.0, 8.0);
        g_cube = create_entity("createBox", box, 3);
    }
    apply_colour();
    g_last_ms = now_ms();
    apply();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "angleRange", "input", on_angle, NULL)) return 1;
    if (kuex_on(g_doc, "speed", "input", on_speed, NULL)) return 1;
    if (kuex_on(g_doc, "axis", "change", on_redraw, NULL)) return 1;
    if (kuex_on(g_doc, "size", "input", on_redraw, NULL)) return 1;
    if (kuex_on(g_doc, "color", "change", on_colour, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_02_rotating_cube",
    "KUI — Rotating Cube",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/02_rotating_cube/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
