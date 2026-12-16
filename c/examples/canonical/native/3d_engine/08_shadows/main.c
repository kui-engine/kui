/* native/3d_engine/08_shadows (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 一盏方向光照着一个蓝盒和一个红球，地面接收影子；阴影开关、贴图分辨率、类型、柔和度、每个物体的「投影 / 接收」、光的方位与仰角都能改。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景  相机 (5.5, 3.3, 7.5) 看 (0, -0.2, 0)（远平面 40）、夜空、地面（createPlane 缩放 8.5，y = -0.7，只接收阴影）、
 *         蓝盒 (-1.35, -0.05, 0) 与红球 (1.35, -0.05, 0)（缩放 1.3，缺省投影也接收）、一盏方向光（100000 lux），环境光倍率压到 0.35（setSkyboxIntensity）。
 *         光「来自」方位 Azimuth（0～345°）、仰角 Elevation（20～80°）：指向光源的单位向量 L = (cos 仰角 x sin 方位, sin 仰角, cos 仰角 x cos 方位)，
 *         经 setLightProperties 写成照射方向 -L。
 *   阴影  Shadows on = setShadowsEnabled；Map size / Type / Softness = configureShadows(mapSize, softness, type)（type 0 PCF / 1 VSM / 2 DPCF / 3 PCSS）；
 *         Box / Sphere casts、Ground receives = setEntityShadow(实体, 投影, 接收)（地面只接收、不投影）。每次改动后三组设置一起重新写给扩展，保证与控件一致。
 *   读数  Shadows / Map size / Type / Settings 是 getShadowSettings 读回的真实设置（开关、贴图边长、类型、柔和度、偏移），
 *         Light 是 getLightInfo 读回的单位照射方向（取两位小数且不出现 -0.00），Frames 来自 getSceneStats 的第 7 个值。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 250
#define KX_PI 3.14159265358979323846
#define KX_NUM_CAP 64
#define KX_TEXT_CAP 128
#define KX_MAX_ARGS 16
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

/* getShadowSettings 返回的类型编号对应的名字（0 PCF / 1 VSM / 2 DPCF / 3 PCSS）。 */
static const char* const k_type_names[] = {"PCF", "VSM", "DPCF", "PCSS"};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_ground;
static long long g_box;
static long long g_sphere;
static long long g_light;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 复选框现在是否勾选（用户点过之后的状态）。 */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (element) {
        if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
        kui_element_release(element);
    }
    return checked;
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

/* setEntityShadow(id, 投影, 接收)。 */
static void set_entity_shadow(long long entity, int casts, int receives) {
    KuiCExtensionValue args[3];
    KxResults ignored;
    args[0] = ext_int(entity);
    args[1] = ext_flag(casts);
    args[2] = ext_flag(receives);
    call_view("setEntityShadow", args, 3, KX_DEFAULT_RESULTS, &ignored);
}

/* 当前选的阴影类型编号（0 PCF / 1 VSM / 2 DPCF / 3 PCSS；取不到、不认识时是 0）。 */
static int type_index(void) {
    char chosen[KX_NUM_CAP];
    kuex_get_value(g_doc, "type", chosen, sizeof chosen);
    if (strcmp(chosen, "vsm") == 0) return 1;
    if (strcmp(chosen, "dpcf") == 0) return 2;
    if (strcmp(chosen, "pcss") == 0) return 3;
    return 0;
}

/* Frames 来自 getSceneStats 的第 7 个值。 */
static void refresh_frames(void) {
    KxResults stats;
    char text[KX_TEXT_CAP];
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 7));
    kuex_set_text(g_doc, "frames", text);
}

/* 把控件上的全部阴影设置与光的方向写给扩展，再把扩展读回的设置写到页面上。 */
static void apply(void) {
    const double el = slider_value("lightEl") * KX_PI / 180.0;
    const double az = slider_value("lightAz") * KX_PI / 180.0;
    const double lx = cos(el) * sin(az);
    const double ly = sin(el);
    const double lz = cos(el) * cos(az);
    KxResults ignored;
    KxResults settings;
    KxResults info;
    char text[KX_TEXT_CAP];

    {
        KuiCExtensionValue args[8];
        args[0] = ext_int(g_light);
        args[1] = ext_num(1.0);
        args[2] = ext_num(0.95);
        args[3] = ext_num(0.88);
        args[4] = ext_num(100000.0);
        args[5] = ext_num(-lx);
        args[6] = ext_num(-ly);
        args[7] = ext_num(-lz);
        call_view("setLightProperties", args, 8, KX_DEFAULT_RESULTS, &ignored);
    }
    {
        KuiCExtensionValue args[1];
        args[0] = ext_flag(control_checked("shadows"));
        call_view("setShadowsEnabled", args, 1, KX_DEFAULT_RESULTS, &ignored);
    }
    {
        char map_size[KX_NUM_CAP];
        KuiCExtensionValue args[3];
        kuex_get_value(g_doc, "mapSize", map_size, sizeof map_size);
        args[0] = ext_num(atof(map_size));
        args[1] = ext_num(slider_value("softness"));
        args[2] = ext_int(type_index());
        call_view("configureShadows", args, 3, KX_DEFAULT_RESULTS, &ignored);
    }
    set_entity_shadow(g_box, control_checked("boxCasts"), 1);
    set_entity_shadow(g_sphere, control_checked("sphereCasts"), 1);
    set_entity_shadow(g_ground, 0, control_checked("groundReceives"));

    call_view("getShadowSettings", NULL, 0, 5, &settings);
    if (settings.count >= 5) {
        const int type = (int)res_int(&settings, 3);
        kuex_set_text(g_doc, "stEnabled", res_int(&settings, 0) ? "On" : "Off");
        snprintf(text, sizeof text, "%lld", res_int(&settings, 1));
        kuex_set_text(g_doc, "stMap", text);
        kuex_set_text(g_doc, "stType", type >= 0 && type < 4 ? k_type_names[type] : "?");
        snprintf(text, sizeof text, "softness %.1f · bias %.4f", res_num(&settings, 2), res_num(&settings, 4));
        kuex_set_text(g_doc, "softInfo", text);
    }
    {
        KuiCExtensionValue args[1];
        args[0] = ext_int(g_light);
        call_view("getLightInfo", args, 1, 9, &info);
    }
    if (info.count >= 8) {
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&info, 5)), clean2(res_num(&info, 6)),
                 clean2(res_num(&info, 7)));
        kuex_set_text(g_doc, "lightInfo", text);
    }
    refresh_frames();
    snprintf(text, sizeof text, "%.1f", slider_value("softness"));
    kuex_set_text(g_doc, "softnessVal", text);
    snprintf(text, sizeof text, "%.0f°", slider_value("lightAz"));
    kuex_set_text(g_doc, "lightAzVal", text);
    snprintf(text, sizeof text, "%.0f°", slider_value("lightEl"));
    kuex_set_text(g_doc, "lightElVal", text);
}

static void on_control(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply();
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh_frames();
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
    static const char* const change_ids[] = {"shadows", "boxCasts", "sphereCasts", "groundReceives", "mapSize", "type"};
    static const char* const input_ids[] = {"softness", "lightAz", "lightEl"};
    KuiElement* view;
    int loaded = 0;
    size_t i;
    KxResults ignored;
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};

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

    /* 搭场景：相机、夜空、地面、蓝盒、红球、方向光；阴影设置与读数由 apply 写。 */
    {
        const double projection[3] = {50.0, 0.1, 40.0}; /* 远平面收近：阴影贴图覆盖的范围跟着缩小，影子更清晰 */
        const double look_at[6] = {5.5, 3.3, 7.5, 0.0, -0.2, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double intensity[1] = {0.35}; /* 压低环境光，影子里才暗得下来 */
        const double plane[3] = {0.50, 0.55, 0.62};
        const double box_colour[3] = {0.18, 0.58, 0.98};
        const double sphere_colour[3] = {0.98, 0.32, 0.16};
        const double sun[7] = {1.0, 0.95, 0.88, 100000.0, 0.5, -0.6, -0.5};
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        call_numbers("setSkyboxColor", sky, 3, &ignored);
        call_numbers("setSkyboxIntensity", intensity, 1, &ignored);
        g_ground = create_entity("createPlane", plane, 3);
        set_transform(g_ground, 0.0, -0.7, 0.0, identity, 8.5, 8.5, 8.5);
        g_box = create_entity("createBox", box_colour, 3);
        set_transform(g_box, -1.35, -0.05, 0.0, identity, 1.3, 1.3, 1.3);
        g_sphere = create_entity("createSphere", sphere_colour, 3);
        set_transform(g_sphere, 1.35, -0.05, 0.0, identity, 1.3, 1.3, 1.3);
        g_light = create_entity("createDirectionalLight", sun, 7);
    }
    apply();

    for (i = 0; i < sizeof change_ids / sizeof change_ids[0]; ++i) {
        if (kuex_on(g_doc, change_ids[i], "change", on_control, NULL)) return 1;
    }
    for (i = 0; i < sizeof input_ids / sizeof input_ids[0]; ++i) {
        if (kuex_on(g_doc, input_ids[i], "input", on_control, NULL)) return 1;
    }
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_08_shadows",
    "KUI — Shadows",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/08_shadows/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
