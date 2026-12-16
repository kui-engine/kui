/* native/3d_engine/01_hello_triangle（C 版）。页面是 C++ 母版（同目录 main.cpp）旁边各语言共用的 page.html，宿主逻辑与母版一致：
 * 一台相机、一盏方向光、一个程序化三角形，全部经 <kui-3d-view>（扩展 kui_ext_3d，Filament 渲染）的方法搭起来。
 * 运行器在页面加载之前先装好可执行文件目录里的 kui_ext_*（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   搭场景   setCameraProjection / setCameraLookAt（眼睛在 (0, 0.2, 距离)、看原点）、setSkyboxColor、createDirectionalLight、
 *            createTriangle（返回实体 id）、setMaterialProperties、setEntityTransform。
 *   控件     #visible = addToScene / removeFromScene；#red / #green / #blue（值 / 100）= setMaterialProperties 的颜色；
 *            #scale（值 / 100）= setEntityTransform 的缩放；#distance / #fov = 相机；#sky = setSkyboxColor（night / dusk / day）；
 *            #light = createDirectionalLight / destroyEntity；#reset 全部回到初始值。控件取值用实时值，复选框用实时勾选状态。
 *   读数     页面上所有数都是向扩展现读的真实状态，不是宿主记的账：getSceneStats（#renderables / #inScene / #lights / #frames）、
 *            getCameraInfo（#camera）、getEntityTransform + getMaterialProperties（#triangle）。启动时读一次，每 250 ms 读一次，
 *            改了设置也立刻读一次。
 *   未加载   kui_ext_3d 不在可执行文件旁时，#status 变成红色的 "Not loaded"，其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）来自共享运行器（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 250
#define KX_MAX_RESULTS 16
#define KX_MAX_ARGS 12
#define KX_TEXT_CAP 128
#define KX_VALUE_CAP 32
#define KX_TAG "kui-3d-view"

/* 初始值（Reset scene 回到这里）。 */
static const double k_red = 0.15;
static const double k_green = 0.65;
static const double k_blue = 1.0;
static const double k_scale = 1.25;
static const double k_distance = 4.0;
static const double k_fov = 55.0;

typedef struct {
    const char* id;
    double r, g, b;
} KxSky;

static const KxSky k_skies[] = {{"night", 0.02, 0.035, 0.08}, {"dusk", 0.32, 0.12, 0.2}, {"day", 0.3, 0.55, 0.9}};

static KuiDocument* g_doc;
static int64_t g_triangle; /* createTriangle 返回的实体 id */
static int64_t g_light;    /* 方向光的实体 id，0 = 没有灯 */

/* ---- 控件 --------------------------------------------------------------------------------------------------------- */

/* 滑块当前的值（atof）。 */
static double slider_value(const char* id) {
    char value[KX_VALUE_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 复选框当前的勾选状态。 */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    return checked;
}

static void set_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_checked(element, checked);
    kui_element_release(element);
}

static void set_integer_text(const char* id, long long number) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%lld", number);
    kuex_set_text(g_doc, id, text);
}

/* ---- 扩展调用 ------------------------------------------------------------------------------------------------------ */

/* 调 #view3d 的一个扩展方法：参数是可选的一个整数（实体 id）加 float_count 个浮点数。取回的结果最多 max_results 个写进 out
 * （out 至少放得下 max_results 个；不关心结果时给 NULL），返回写进去的个数；调用失败（方法不存在、参数个数不对……）得到 0。 */
static size_t call_view(const char* method, int with_entity, int64_t entity, const double* floats, size_t float_count,
                        KuiCExtensionValue* out, size_t max_results) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KuiElement* view;
    KuiExtensionResult* result = NULL;
    KuiStatus invoked;
    size_t arg_count = 0;
    size_t kept = 0;
    size_t i;
    int status = -1;

    memset(args, 0, sizeof args);
    if (with_entity) {
        args[arg_count].type = KUI_C_EXT_INT;
        args[arg_count].int_value = entity;
        ++arg_count;
    }
    for (i = 0; i < float_count && arg_count < KX_MAX_ARGS; ++i) {
        args[arg_count].type = KUI_C_EXT_FLOAT;
        args[arg_count].float_value = floats[i];
        ++arg_count;
    }

    view = kuex_by_id(g_doc, "view3d");
    if (!view) return 0;
    invoked = kui_document_extension_invoke(g_doc, view, method, 0, arg_count ? args : NULL, arg_count, max_results, &result);
    kui_element_release(view);
    if (invoked != KUI_OK || !result) return 0;
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0 && out) {
        size_t count = 0;
        kui_extension_result_get_count(result, &count);
        kept = count < max_results ? count : max_results;
        for (i = 0; i < kept; ++i) {
            memset(&out[i], 0, sizeof out[i]);
            if (kui_extension_result_get_value(result, i, &out[i]) != KUI_OK) memset(&out[i], 0, sizeof out[i]);
        }
    }
    kui_extension_result_release(result);
    return kept;
}

/* 第 index 个结果当数读（缺失给 0）：整数结果只填 int_value、浮点结果只填 float_value，所以不看 type。 */
static double number_at(const KuiCExtensionValue* values, size_t count, size_t index) {
    if (index >= count) return 0.0;
    return values[index].float_value != 0.0 ? values[index].float_value : (double)values[index].int_value;
}

/* 第 index 个结果当整数读（缺失给 0）。 */
static long long int_at(const KuiCExtensionValue* values, size_t count, size_t index) {
    return index < count ? (long long)values[index].int_value : 0;
}

/* ---- 场景 --------------------------------------------------------------------------------------------------------- */

static void apply_camera(void) {
    const double distance = slider_value("distance");
    const double fov = slider_value("fov");
    double projection[3];
    double look_at[6];
    char text[KX_TEXT_CAP];

    projection[0] = fov;
    projection[1] = 0.1;
    projection[2] = 300.0;
    call_view("setCameraProjection", 0, 0, projection, 3, NULL, KX_MAX_RESULTS);
    look_at[0] = 0.0;
    look_at[1] = 0.2;
    look_at[2] = distance;
    look_at[3] = 0.0;
    look_at[4] = 0.0;
    look_at[5] = 0.0;
    call_view("setCameraLookAt", 0, 0, look_at, 6, NULL, KX_MAX_RESULTS);

    snprintf(text, sizeof text, "%.1f", distance);
    kuex_set_text(g_doc, "distanceVal", text);
    snprintf(text, sizeof text, "%.0f°", fov);
    kuex_set_text(g_doc, "fovVal", text);
}

static void apply_triangle(void) {
    const double r = slider_value("red") / 100.0;
    const double g = slider_value("green") / 100.0;
    const double b = slider_value("blue") / 100.0;
    const double scale = slider_value("scale") / 100.0;
    double material[5];
    double transform[10];
    char text[KX_VALUE_CAP];

    material[0] = r;
    material[1] = g;
    material[2] = b;
    material[3] = 0.0;
    material[4] = 0.5;
    call_view("setMaterialProperties", 1, g_triangle, material, 5, NULL, KX_MAX_RESULTS);
    /* setEntityTransform(id, 位置 xyz, 四元数 xyzw, 缩放 xyz)：不动、不转，只缩放。 */
    transform[0] = 0.0;
    transform[1] = 0.0;
    transform[2] = 0.0;
    transform[3] = 0.0;
    transform[4] = 0.0;
    transform[5] = 0.0;
    transform[6] = 1.0;
    transform[7] = scale;
    transform[8] = scale;
    transform[9] = scale;
    call_view("setEntityTransform", 1, g_triangle, transform, 10, NULL, KX_MAX_RESULTS);

    snprintf(text, sizeof text, "%.2f", r);
    kuex_set_text(g_doc, "redVal", text);
    snprintf(text, sizeof text, "%.2f", g);
    kuex_set_text(g_doc, "greenVal", text);
    snprintf(text, sizeof text, "%.2f", b);
    kuex_set_text(g_doc, "blueVal", text);
    snprintf(text, sizeof text, "%.2f", scale);
    kuex_set_text(g_doc, "scaleVal", text);
}

static void apply_sky(void) {
    char chosen[KX_VALUE_CAP];
    size_t i;
    kuex_get_value(g_doc, "sky", chosen, sizeof chosen);
    for (i = 0; i < sizeof k_skies / sizeof k_skies[0]; ++i) {
        if (strcmp(chosen, k_skies[i].id) == 0) {
            double color[3];
            color[0] = k_skies[i].r;
            color[1] = k_skies[i].g;
            color[2] = k_skies[i].b;
            call_view("setSkyboxColor", 0, 0, color, 3, NULL, KX_MAX_RESULTS);
        }
    }
}

static void apply_light(int on) {
    if (on && !g_light) {
        double light[7];
        KuiCExtensionValue created[1];
        size_t count;
        light[0] = 1.0;
        light[1] = 0.95;
        light[2] = 0.88;
        light[3] = 110000.0;
        light[4] = -0.8;
        light[5] = -1.0;
        light[6] = -0.5;
        count = call_view("createDirectionalLight", 0, 0, light, 7, created, 1);
        g_light = count ? created[0].int_value : 0;
    } else if (!on && g_light) {
        call_view("destroyEntity", 1, g_light, NULL, 0, NULL, KX_MAX_RESULTS);
        g_light = 0;
    }
}

/* 向扩展现读一遍真实状态写到页面上。 */
static void refresh(void) {
    KuiCExtensionValue stats[KX_MAX_RESULTS];
    KuiCExtensionValue cam[KX_MAX_RESULTS];
    KuiCExtensionValue xf[KX_MAX_RESULTS];
    KuiCExtensionValue mat[KX_MAX_RESULTS];
    size_t stats_count;
    size_t cam_count;
    size_t xf_count;
    size_t mat_count;
    char text[KX_TEXT_CAP];

    stats_count = call_view("getSceneStats", 0, 0, NULL, 0, stats, 8);
    set_integer_text("renderables", int_at(stats, stats_count, 0));
    set_integer_text("inScene", int_at(stats, stats_count, 1));
    set_integer_text("lights", int_at(stats, stats_count, 2));
    set_integer_text("frames", int_at(stats, stats_count, 7));

    cam_count = call_view("getCameraInfo", 0, 0, NULL, 0, cam, 12);
    if (cam_count >= 12) {
        snprintf(text, sizeof text, "eye (%.1f, %.1f, %.1f), fov %.0f°", number_at(cam, cam_count, 0),
                 number_at(cam, cam_count, 1), number_at(cam, cam_count, 2), number_at(cam, cam_count, 9));
        kuex_set_text(g_doc, "camera", text);
    }
    xf_count = call_view("getEntityTransform", 1, g_triangle, NULL, 0, xf, 10);
    mat_count = call_view("getMaterialProperties", 1, g_triangle, NULL, 0, mat, 5);
    if (xf_count >= 10 && mat_count >= 5) {
        snprintf(text, sizeof text, "colour %.2f %.2f %.2f, scale %.2f", number_at(mat, mat_count, 0),
                 number_at(mat, mat_count, 1), number_at(mat, mat_count, 2), number_at(xf, xf_count, 7));
        kuex_set_text(g_doc, "triangle", text);
    }
}

/* 滑块按「初始值 × 100 四舍五入」的整数写回（静默：不派发 input / change 事件）。 */
static void set_slider_percent(const char* id, double value) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d", (int)(value * 100 + 0.5));
    kuex_set_value(g_doc, id, text);
}

static void set_slider_integer(const char* id, double value) {
    char text[KX_VALUE_CAP];
    snprintf(text, sizeof text, "%d", (int)value);
    kuex_set_value(g_doc, id, text);
}

/* Reset scene：全部控件回到初始值。 */
static void reset_controls(void) {
    set_slider_percent("red", k_red);
    set_slider_percent("green", k_green);
    set_slider_percent("blue", k_blue);
    set_slider_percent("scale", k_scale);
    set_slider_integer("distance", k_distance);
    set_slider_integer("fov", k_fov);
    kuex_set_value(g_doc, "sky", "night");
    set_checked("visible", 1);
    set_checked("light", 1);
}

/* ---- 事件 --------------------------------------------------------------------------------------------------------- */

static void on_visible(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    call_view(control_checked("visible") ? "addToScene" : "removeFromScene", 1, g_triangle, NULL, 0, NULL, KX_MAX_RESULTS);
    refresh();
}

static void on_triangle_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_triangle();
    refresh();
}

static void on_camera_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_camera();
    refresh();
}

static void on_sky(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_sky();
}

static void on_light(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_light(control_checked("light"));
    refresh();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset_controls();
    apply_camera();
    apply_sky();
    apply_light(1);
    call_view("addToScene", 1, g_triangle, NULL, 0, NULL, KX_MAX_RESULTS);
    apply_triangle();
    refresh();
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh();
}

/* 明暗两套主题只差根元素上的 data-theme，颜色全部经共享样式里的 --kx-* 取值。 */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[KX_VALUE_CAP];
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
    static const char* const triangle_sliders[] = {"red", "green", "blue", "scale"};
    static const char* const camera_sliders[] = {"distance", "fov"};
    KuiCExtensionValue created[1];
    double color[3];
    KuiElement* view;
    int loaded = 0;
    size_t count;
    size_t i;

    g_doc = host->document;

    /* 扩展在页面加载前已装好（运行器做的）；问一下它在不在。 */
    if (kui_document_extension_is_loaded(g_doc, KX_TAG, 0, &loaded) != KUI_OK) loaded = 0;
    view = kuex_by_id(g_doc, "view3d");
    if (!loaded || !view) {
        if (view) kui_element_release(view);
        kuex_set_class(g_doc, "status", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "status", "Not loaded");
        return 0;
    }
    kui_element_release(view);

    /* 搭场景：相机、天空、灯、三角形。 */
    apply_camera();
    apply_sky();
    apply_light(1);
    color[0] = k_red;
    color[1] = k_green;
    color[2] = k_blue;
    count = call_view("createTriangle", 0, 0, color, 3, created, 1);
    g_triangle = count ? created[0].int_value : 0;
    apply_triangle();
    refresh();

    if (kuex_on(g_doc, "visible", "change", on_visible, NULL)) return 1;
    for (i = 0; i < sizeof triangle_sliders / sizeof triangle_sliders[0]; ++i) {
        if (kuex_on(g_doc, triangle_sliders[i], "input", on_triangle_input, NULL)) return 1;
    }
    for (i = 0; i < sizeof camera_sliders / sizeof camera_sliders[0]; ++i) {
        if (kuex_on(g_doc, camera_sliders[i], "input", on_camera_input, NULL)) return 1;
    }
    if (kuex_on(g_doc, "sky", "change", on_sky, NULL)) return 1;
    if (kuex_on(g_doc, "light", "change", on_light, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_01_hello_triangle",
    "KUI — Minimal 3D Scene",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/01_hello_triangle/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
