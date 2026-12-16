/* native/3d_engine/05_camera_orbit (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 相机绕一个点转圈，宿主每帧把「方位角、半径、高度」换成眼睛位置，经扩展方法 setCameraLookAt 写给 <kui-3d-view>，视野经 setCameraProjection。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   夜空、一盏方向光、地面（createPlane，下移 0.7、放大 8 倍）、红球 (1.4, 0.05, 0)、蓝盒 (-1.4, -0.075, 0)、绿圆柱 (0, -0.1, -2.2)。
 *   环绕   眼睛 = 中心 + (半径 x sin 方位角, 高度, 半径 x cos 方位角)，相机始终看向中心；中心由 Orbit around 选：原点 / 红球 / 蓝盒。
 *          33 ms 一帧：用单调时钟（kui_platform_now）算出距上一帧的秒数 dt（最多按 0.1 秒算），转动中方位角 += Speed x dt
 *          （度 / 秒，超过 360 回绕）；Pause 之后 Azimuth 滑块可以手动拨、Step 15 度一步；Reset 方位角回 0 度。
 *          Pause / Play 时重置计时起点，并切换 Step 与 Azimuth 的 disabled。
 *   读数   Eye / Target / Lens / Distance 全是向扩展读回的相机状态（getCameraInfo：眼睛 xyz、目标 xyz、up、fov、near、far），
 *          Eye / Target 取两位小数且不出现 -0.00；Distance 由读回的眼睛与目标算出；Azimuth 是宿主自己的角度；
 *          Frames 来自 getSceneStats 的第 7 个值（扩展已渲染的帧数，一直涨）。每个 33 ms 的 tick 不管是否在转都会写一遍读数。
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
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

typedef struct {
    const char* id;
    double x, y, z;
} KxCenter;

static const KxCenter k_centers[] = {{"origin", 0.0, 0.0, 0.0}, {"sphere", 1.4, 0.05, 0.0}, {"box", -1.4, -0.075, 0.0}};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static double g_azimuth;  /* 度，[0, 360) */
static int g_running = 1;
static double g_last_ms;  /* 上一帧的单调时钟读数（毫秒） */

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

/* Orbit around 下拉当前选的中心；认不出时是原点。 */
static const KxCenter* current_center(void) {
    char chosen[KX_NUM_CAP];
    size_t i;
    kuex_get_value(g_doc, "center", chosen, sizeof chosen);
    for (i = 0; i < sizeof k_centers / sizeof k_centers[0]; ++i) {
        if (strcmp(chosen, k_centers[i].id) == 0) return &k_centers[i];
    }
    return &k_centers[0];
}

/* 按当前控件算出眼睛，写给扩展的相机，再把扩展读回的相机状态写到页面上。 */
static void apply(void) {
    const KxCenter* center = current_center();
    const double radius = slider_value("radius");
    const double height = slider_value("height");
    const double az = g_azimuth * KX_PI / 180.0;
    const double fov = slider_value("fov");
    double projection[3];
    double look_at[6];
    KxResults ignored;
    KxResults cam;
    KxResults stats;
    char text[KX_TEXT_CAP];

    projection[0] = fov;
    projection[1] = 0.1;
    projection[2] = 300.0;
    call_numbers("setCameraProjection", projection, 3, &ignored);
    look_at[0] = center->x + radius * sin(az);
    look_at[1] = center->y + height;
    look_at[2] = center->z + radius * cos(az);
    look_at[3] = center->x;
    look_at[4] = center->y;
    look_at[5] = center->z;
    call_numbers("setCameraLookAt", look_at, 6, &ignored);

    call_view("getCameraInfo", NULL, 0, 12, &cam);
    if (cam.count >= 12) {
        const double dx = cam.number[0] - cam.number[3];
        const double dy = cam.number[1] - cam.number[4];
        const double dz = cam.number[2] - cam.number[5];
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(cam.number[0]), clean2(cam.number[1]), clean2(cam.number[2]));
        kuex_set_text(g_doc, "eye", text);
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(cam.number[3]), clean2(cam.number[4]), clean2(cam.number[5]));
        kuex_set_text(g_doc, "target", text);
        snprintf(text, sizeof text, "fov %.0f° · near %.1f · far %.0f", cam.number[9], cam.number[10], cam.number[11]);
        kuex_set_text(g_doc, "lens", text);
        snprintf(text, sizeof text, "%.2f", sqrt(dx * dx + dy * dy + dz * dz));
        kuex_set_text(g_doc, "distance", text);
    }
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", stats.count > 7 ? stats.integer[7] : 0LL);
    kuex_set_text(g_doc, "frames", text);
    snprintf(text, sizeof text, "%.0f°", g_azimuth);
    kuex_set_text(g_doc, "azimuth", text);
    kuex_set_text(g_doc, "azimuthVal", text);
    snprintf(text, sizeof text, "%.1f", radius);
    kuex_set_text(g_doc, "radiusVal", text);
    snprintf(text, sizeof text, "%.1f", height);
    kuex_set_text(g_doc, "heightVal", text);
    snprintf(text, sizeof text, "%.0f°", slider_value("fov"));
    kuex_set_text(g_doc, "fovVal", text);
    snprintf(text, sizeof text, "%d", (int)lround(g_azimuth) % 360);
    kuex_set_value(g_doc, "azimuthRange", text);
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
    kuex_set_text(g_doc, "state", running ? "Orbiting" : "Paused");
    kuex_set_class(g_doc, "state", running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("step", running);
    set_disabled("azimuthRange", running);
}

static void advance(double degrees) {
    g_azimuth = fmod(g_azimuth + degrees, 360.0);
    if (g_azimuth < 0.0) g_azimuth += 360.0;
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
    g_azimuth = 0.0;
    apply();
}

static void on_azimuth(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_azimuth = slider_value("azimuthRange");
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

/* 33 ms 一帧：转动中按经过的时间推进方位角，然后把读数写一遍。 */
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
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    long long ground;
    long long sphere;
    long long box;
    long long cylinder;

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

    /* 搭场景：天空、灯、地面、三个物体；相机由 apply() 每帧写。 */
    {
        const double sky[3] = {0.02, 0.035, 0.08};
        const double light[7] = {1.0, 0.95, 0.88, 70000.0, -0.8, -1.0, -0.5};
        const double plane[3] = {0.18, 0.22, 0.3};
        const double ball[3] = {0.9, 0.35, 0.18};
        const double cube[3] = {0.2, 0.55, 0.95};
        const double tube[3] = {0.2, 0.75, 0.35};
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("createDirectionalLight", light, 7, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, -0.7, 0.0, identity, 8.0, 8.0, 8.0);
        sphere = create_entity("createSphere", ball, 3);
        set_transform(sphere, 1.4, 0.05, 0.0, identity, 1.5, 1.5, 1.5);
        box = create_entity("createBox", cube, 3);
        set_transform(box, -1.4, -0.075, 0.0, identity, 1.25, 1.25, 1.25);
        cylinder = create_entity("createCylinder", tube, 3);
        set_transform(cylinder, 0.0, -0.1, -2.2, identity, 1.0, 1.2, 1.0);
    }
    g_last_ms = now_ms();
    apply();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kuex_on(g_doc, "azimuthRange", "input", on_azimuth, NULL)) return 1;
    if (kuex_on(g_doc, "speed", "input", on_speed, NULL)) return 1;
    if (kuex_on(g_doc, "center", "change", on_redraw, NULL)) return 1;
    if (kuex_on(g_doc, "radius", "input", on_redraw, NULL)) return 1;
    if (kuex_on(g_doc, "height", "input", on_redraw, NULL)) return 1;
    if (kuex_on(g_doc, "fov", "input", on_redraw, NULL)) return 1;
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_05_camera_orbit",
    "KUI — Camera Orbit",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/05_camera_orbit/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
