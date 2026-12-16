/* native/3d_engine/07_skybox (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 程序化 cubemap 天空 + 太阳，金属球反射天空、哑光球被它照亮。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 1.2, 7) 看 (0, 1.4, 0)（略微仰视，上半是天空）、地面、左边全金属球（metallic 1、roughness 0.12，橙色）、
 *          右边哑光蓝球（metallic 0、roughness 0.72）、一盏方向光（太阳光：方向取 -太阳方向，强度 = 太阳 Power x 3000 lux）。
 *   天空   Preset 选一套天顶 / 地平线 / 地底三色加太阳的默认值（Day / Sunset / Night / Overcast 走 setSkyboxCubemap，每面 256 像素；
 *          Solid colour 走 setSkyboxColor；None 走 clearSkybox）；Elevation（0～60°）/ Azimuth（0～345°）/ Size（太阳角直径 0～20°）/
 *          Power（太阳亮度 0～50）在 cubemap 天空上改太阳，也驱动那盏方向光；选了预设之后四个滑块回到该预设的默认值。
 *          太阳方向 = (cos 仰角 x sin 方位, sin 仰角, cos 仰角 x cos 方位)，方位 180° 正对相机朝向。
 *          Ambient（25～200 %）走 setSkyboxIntensity：环境光、反射与 cubemap 背景一起变亮 / 变暗；每次改动后都重新调一次，确保与滑块一致。
 *   读数   Sky / Ambient / Sun / Top / Horizon 全是向扩展读回的天空状态（getSkyboxInfo：种类、环境倍率、太阳角直径与亮度、单位化的太阳方向、
 *          三组颜色，共 16 个值），Frames 来自 getSceneStats 的第 7 个值；Sun / Top / Horizon 取两位小数且不出现 -0.00。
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
#define KX_PRESETS 6

typedef struct {
    const char* id;
    int mode; /* 0 cubemap，1 纯色，2 没有天空 */
    double top[3], horizon[3], bottom[3];
    int elevation, azimuth, size, power;
} KxPreset;

static const KxPreset k_presets[KX_PRESETS] = {
    {"day", 0, {0.15, 0.35, 0.85}, {0.65, 0.75, 0.90}, {0.25, 0.22, 0.20}, 20, 165, 6, 20},
    {"sunset", 0, {0.10, 0.12, 0.30}, {0.95, 0.45, 0.15}, {0.10, 0.06, 0.05}, 5, 195, 12, 30},
    {"night", 0, {0.005, 0.01, 0.04}, {0.02, 0.03, 0.08}, {0.005, 0.005, 0.01}, 15, 150, 0, 0},
    {"overcast", 0, {0.45, 0.47, 0.50}, {0.60, 0.62, 0.65}, {0.30, 0.30, 0.30}, 40, 180, 0, 0},
    {"solid", 1, {0.22, 0.38, 0.55}, {0.22, 0.38, 0.55}, {0.22, 0.38, 0.55}, 20, 165, 6, 20},
    {"none", 2, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, 20, 165, 6, 20},
};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    char text[KX_NUM_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_light;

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

/* setMaterialProperties(id, r, g, b, metallic, roughness)。 */
static void set_material(long long entity, double r, double g, double b, double metallic, double roughness) {
    KuiCExtensionValue args[6];
    KxResults ignored;
    args[0] = ext_int(entity);
    args[1] = ext_num(r);
    args[2] = ext_num(g);
    args[3] = ext_num(b);
    args[4] = ext_num(metallic);
    args[5] = ext_num(roughness);
    call_view("setMaterialProperties", args, 6, KX_DEFAULT_RESULTS, &ignored);
}

/* 当前选的预设（取不到、不认识时是第一套）。 */
static const KxPreset* current_preset(void) {
    char chosen[KX_NUM_CAP];
    int i;
    kuex_get_value(g_doc, "preset", chosen, sizeof chosen);
    for (i = 0; i < KX_PRESETS; ++i) {
        if (strcmp(chosen, k_presets[i].id) == 0) return &k_presets[i];
    }
    return &k_presets[0];
}

/* Frames 来自 getSceneStats 的第 7 个值。 */
static void refresh_frames(void) {
    KxResults stats;
    char text[KX_TEXT_CAP];
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 7));
    kuex_set_text(g_doc, "frames", text);
}

/* 按当前预设与四个滑块把天空、环境倍率和太阳光写给扩展，再把读回的天空状态写到页面上。 */
static void apply(void) {
    const KxPreset* p = current_preset();
    const double el = slider_value("elevation") * KX_PI / 180.0;
    const double az = slider_value("azimuth") * KX_PI / 180.0;
    const double dx = cos(el) * sin(az);
    const double dy = sin(el);
    const double dz = cos(el) * cos(az);
    const double size = slider_value("size");
    const double power = slider_value("power");
    KxResults ignored;
    KxResults info;
    char text[KX_TEXT_CAP];

    if (p->mode == 0) {
        /* 天顶、地平线、地底三色，太阳方向，太阳角直径与亮度，每面像素数（256，太阳边缘才不糊）。 */
        double cubemap[15];
        int k;
        for (k = 0; k < 3; ++k) {
            cubemap[k] = p->top[k];
            cubemap[3 + k] = p->horizon[k];
            cubemap[6 + k] = p->bottom[k];
        }
        cubemap[9] = dx;
        cubemap[10] = dy;
        cubemap[11] = dz;
        cubemap[12] = size;
        cubemap[13] = power;
        cubemap[14] = 256.0;
        call_numbers("setSkyboxCubemap", cubemap, 15, &ignored);
    } else if (p->mode == 1) {
        call_numbers("setSkyboxColor", p->top, 3, &ignored);
    } else {
        call_view("clearSkybox", NULL, 0, KX_DEFAULT_RESULTS, &ignored);
    }
    {
        const double intensity = slider_value("ambientRange") / 100.0;
        call_numbers("setSkyboxIntensity", &intensity, 1, &ignored);
    }
    {
        KuiCExtensionValue args[8];
        args[0] = ext_int(g_light);
        args[1] = ext_num(1.0);
        args[2] = ext_num(0.95);
        args[3] = ext_num(0.85);
        args[4] = ext_num(power * 3000.0);
        args[5] = ext_num(-dx);
        args[6] = ext_num(-dy);
        args[7] = ext_num(-dz);
        call_view("setLightProperties", args, 8, KX_DEFAULT_RESULTS, &ignored);
    }

    call_view("getSkyboxInfo", NULL, 0, 16, &info);
    if (info.count >= 16) {
        kuex_set_text(g_doc, "skyKind", info.text);
        snprintf(text, sizeof text, "%.2f", res_num(&info, 1));
        kuex_set_text(g_doc, "ambient", text);
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f · %.0f° · %.0f", clean2(res_num(&info, 4)),
                 clean2(res_num(&info, 5)), clean2(res_num(&info, 6)), res_num(&info, 2), res_num(&info, 3));
        kuex_set_text(g_doc, "sunInfo", text);
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&info, 7)), clean2(res_num(&info, 8)),
                 clean2(res_num(&info, 9)));
        kuex_set_text(g_doc, "topInfo", text);
        snprintf(text, sizeof text, "%.2f, %.2f, %.2f", clean2(res_num(&info, 10)), clean2(res_num(&info, 11)),
                 clean2(res_num(&info, 12)));
        kuex_set_text(g_doc, "horizonInfo", text);
    }
    refresh_frames();
    snprintf(text, sizeof text, "%.2f", slider_value("ambientRange") / 100.0);
    kuex_set_text(g_doc, "ambientVal", text);
    snprintf(text, sizeof text, "%.0f°", slider_value("elevation"));
    kuex_set_text(g_doc, "elevationVal", text);
    snprintf(text, sizeof text, "%.0f°", slider_value("azimuth"));
    kuex_set_text(g_doc, "azimuthVal", text);
    snprintf(text, sizeof text, "%.0f°", size);
    kuex_set_text(g_doc, "sizeVal", text);
    snprintf(text, sizeof text, "%.0f", power);
    kuex_set_text(g_doc, "powerVal", text);
}

/* 选了预设：四个太阳滑块回到该预设的默认值，再应用。 */
static void choose_preset(void) {
    const KxPreset* p = current_preset();
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%d", p->elevation);
    kuex_set_value(g_doc, "elevation", text);
    snprintf(text, sizeof text, "%d", p->azimuth);
    kuex_set_value(g_doc, "azimuth", text);
    snprintf(text, sizeof text, "%d", p->size);
    kuex_set_value(g_doc, "size", text);
    snprintf(text, sizeof text, "%d", p->power);
    kuex_set_value(g_doc, "power", text);
    apply();
}

static void on_preset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    choose_preset();
}

static void on_slider(KuiEvent* event, void* user_data) {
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
    static const char* const slider_ids[] = {"ambientRange", "elevation", "azimuth", "size", "power"};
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

    /* 搭场景：相机、地面、金属球、哑光球、太阳光；天空与读数由 choose_preset 写。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 1.2, 7.0, 0.0, 1.4, 0.0};
        const double plane[3] = {0.1, 0.12, 0.17};
        const double mirror_colour[3] = {0.95, 0.45, 0.18};
        const double matte_colour[3] = {0.18, 0.62, 0.98};
        const double sun[7] = {1.0, 0.95, 0.85, 60000.0, -0.5, -0.4, -0.7};
        long long ground;
        long long mirror;
        long long matte;
        call_numbers("setCameraProjection", projection, 3, &ignored);
        call_numbers("setCameraLookAt", look_at, 6, &ignored);
        ground = create_entity("createPlane", plane, 3);
        set_transform(ground, 0.0, -0.7, 0.0, identity, 6.5, 6.5, 6.5);
        mirror = create_entity("createSphere", mirror_colour, 3);
        set_transform(mirror, -1.5, 0.0, 0.0, identity, 1.4, 1.4, 1.4);
        set_material(mirror, 0.95, 0.45, 0.18, 1.0, 0.12);
        matte = create_entity("createSphere", matte_colour, 3);
        set_transform(matte, 1.5, 0.0, 0.0, identity, 1.4, 1.4, 1.4);
        set_material(matte, 0.18, 0.62, 0.98, 0.0, 0.72);
        g_light = create_entity("createDirectionalLight", sun, 7);
    }
    choose_preset();

    if (kuex_on(g_doc, "preset", "change", on_preset, NULL)) return 1;
    for (i = 0; i < sizeof slider_ids / sizeof slider_ids[0]; ++i) {
        if (kuex_on(g_doc, slider_ids[i], "input", on_slider, NULL)) return 1;
    }
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_07_skybox",
    "KUI — Skybox",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/07_skybox/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
