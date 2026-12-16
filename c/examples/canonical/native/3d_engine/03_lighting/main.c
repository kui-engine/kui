/* native/3d_engine/03_lighting（C 版）。页面是各语言共用的 examples/native/3d_engine/03_lighting/page.html，宿主逻辑与 C++ 母版
 * （同目录 main.cpp）一致：一盏方向光（太阳）与两盏点光（蓝 / 橙）照三个材质不同的球（哑光红、金属蓝、粗糙绿）和一块地面。
 * 运行器在页面加载前先从可执行文件目录装好 kui_ext_3d（KUI_C_EXAMPLE_EXTENSIONS），所以 <kui-3d-view id="view3d"> 解析时就是已知标签。
 *   场景  相机 (5.5, 2.8, 7.2) 看 (0, 0.5, 0)、夜空；地面 createPlane 缩放 9（y = -0.7）；三个 createSphere（缩放 1.3，x = -2 / 0 / 2），
 *         材质由 setMaterialProperties 设成：哑光（金属度 0 / 粗糙度 0.85）、金属（0.95 / #rough 滑块 / 100）、粗糙（0.15 / 0.55）。
 *   灯    太阳 createDirectionalLight（强度 = #sunInt x 1000 lux，方向向下 45°、水平方向由 #sunAz 绕 Y 轴转）；点光 A（蓝）/ B（橙）
 *         createPointLight（强度 = 滑块 x 1000 流明）。改强度 / 方位走 setLightProperties 原地更新；#sunOn / #aOn / #bOn 取消勾选
 *         = destroyEntity，重新勾上 = 再创建一盏。
 *   读数  每盏灯下面一行是向扩展读回的 getLightInfo（"directional · N lux · x y z" / "point · N lm · x y z"，灯关着是 "off"）；
 *         Matte / Metal / Rough 三行是 getMaterialProperties（"r g b · m 金属度 · r 粗糙度"）；Lights / Renderables / Frames 来自
 *         getSceneStats。启动时、改了任何设置后各读一次，另有 250 ms 的定时器。
 *   主题  #themeBtn 只改根元素的 data-theme，颜色全部经共享样式里的 --kx-* 取值。
 * 窗口、页面与 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）由共享运行时提供；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#define KX_REFRESH_MS 250
#define KX_MAX_ARGS 12
#define KX_MAX_RESULTS 16
#define KX_MAX_VALUES 12
#define KX_TEXT_CAP 64
#define KX_LINE_CAP 256
#define KX_NUM_CAP 32
#define KX_ATTR_CAP 16

#define KX_PI 3.14159265358979323846

/* 一盏灯：id 为 0 表示没创建（关着）。方向光的 x y z 由太阳方位决定，点光的 x y z 是固定位置。 */
typedef struct {
    long long id;
    int directional;
    double r, g, b;
    double x, y, z;
    double range;
} KxLight;

/* 一次扩展调用的结果：每个值的整数 / 浮点部分，字符串结果另存其文字。 */
typedef struct {
    size_t count;
    long long ints[KX_MAX_VALUES];
    double floats[KX_MAX_VALUES];
    char text[KX_MAX_VALUES][KX_TEXT_CAP];
} KxValues;

static KuiDocument* g_doc;
static KuiElement* g_view; /* #view3d，整个进程期间一直持有 */
static long long g_matte, g_metal, g_rough;
static KxLight g_sun = {0, 1, 1.0, 0.95, 0.88, 0.0, 0.0, 0.0, 10.0};
static KxLight g_a = {0, 0, 0.25, 0.5, 1.0, -2.5, 3.5, 2.0, 12.0};
static KxLight g_b = {0, 0, 1.0, 0.3, 0.15, 2.5, 2.5, -1.0, 10.0};

/* ---- 控件 --------------------------------------------------------------------------------------------------------- */

/* 滑块的实时值（atof 其文字）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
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

/* ---- 调扩展方法 --------------------------------------------------------------------------------------------------- */

/* 调 #view3d 的扩展方法。format 里一个字母一个参数（i = long long 整数，d = double 浮点；浮点参数一定要传 double），
 * 参数值接在 format 后面。有 out 时填入至多 KX_MAX_VALUES 个结果；返回结果个数（调用失败得 0）。 */
static size_t vinvoke(const char* method, size_t max_results, KxValues* out, const char* format, va_list list) {
    KuiCExtensionValue args[KX_MAX_ARGS];
    KuiExtensionResult* result = NULL;
    size_t arg_count = 0;
    size_t count = 0;
    size_t i;
    int status = -1;

    if (out) memset(out, 0, sizeof *out);
    for (; format[arg_count] && arg_count < KX_MAX_ARGS; ++arg_count) {
        KuiCExtensionValue* arg = &args[arg_count];
        memset(arg, 0, sizeof *arg);
        if (format[arg_count] == 'i') {
            arg->type = KUI_C_EXT_INT;
            arg->int_value = va_arg(list, long long);
        } else {
            arg->type = KUI_C_EXT_FLOAT;
            arg->float_value = va_arg(list, double);
        }
    }
    if (kui_document_extension_invoke(g_doc, g_view, method, 0, args, arg_count, max_results, &result) != KUI_OK ||
        !result) {
        return 0;
    }
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0) {
        kui_extension_result_get_count(result, &count);
        if (count > KX_MAX_VALUES) count = KX_MAX_VALUES;
        for (i = 0; i < count; ++i) {
            KuiCExtensionValue value;
            memset(&value, 0, sizeof value);
            if (kui_extension_result_get_value(result, i, &value) != KUI_OK) {
                count = i;
                break;
            }
            if (!out) continue;
            out->ints[i] = (long long)value.int_value;
            out->floats[i] = value.float_value;
            if (value.type == KUI_C_EXT_STRING) {
                size_t length = 0;
                if (kui_extension_result_get_string(result, i, out->text[i], KX_TEXT_CAP, &length) != KUI_OK) {
                    out->text[i][0] = '\0';
                }
            }
        }
    }
    kui_extension_result_release(result);
    if (out) out->count = count;
    return count;
}

/* 调一个方法，不要结果。 */
static void call(const char* method, const char* format, ...) {
    va_list list;
    va_start(list, format);
    vinvoke(method, KX_MAX_RESULTS, NULL, format, list);
    va_end(list);
}

/* 调一个方法，取结果。max_results 要不小于方法返回的值个数。 */
static size_t call_values(const char* method, size_t max_results, KxValues* out, const char* format, ...) {
    size_t count;
    va_list list;
    va_start(list, format);
    count = vinvoke(method, max_results, out, format, list);
    va_end(list);
    return count;
}

/* 调创建类方法，得新实体的 id（失败得 0）。 */
static long long call_id(const char* method, const char* format, ...) {
    KxValues values;
    size_t count;
    va_list list;
    va_start(list, format);
    count = vinvoke(method, 1, &values, format, list);
    va_end(list);
    return count ? values.ints[0] : 0;
}

/* 第 index 个结果当数读：浮点部分不为 0 取浮点，否则取整数部分（缺失得 0）。 */
static double number_at(const KxValues* values, size_t index) {
    if (index >= values->count) return 0.0;
    return values->floats[index] != 0.0 ? values->floats[index] : (double)values->ints[index];
}

static long long int_at(const KxValues* values, size_t index) {
    return index < values->count ? values->ints[index] : 0;
}

/* setEntityTransform(id, 位置, 四元数, 缩放)。 */
static void set_transform(long long entity, double x, double y, double z, const double q[4], double scale) {
    call("setEntityTransform", "i" "ddd" "dddd" "ddd", entity, x, y, z, q[0], q[1], q[2], q[3], scale, scale, scale);
}

/* ---- 灯 ----------------------------------------------------------------------------------------------------------- */

/* 太阳的方向：向下 45°，水平方向由方位角决定（0° 从 +Z 照过来、朝 -Z；90° 从 +X 照过来、朝 -X）。 */
static void sun_direction(double out[3]) {
    const double az = slider_value("sunAz") * KX_PI / 180.0;
    const double h = cos(KX_PI / 4.0);
    const double v = sin(KX_PI / 4.0);
    out[0] = -h * sin(az);
    out[1] = -v;
    out[2] = -h * cos(az);
}

/* 让一盏灯与它的复选框、强度滑块一致：取消勾选就销毁，勾着而没创建就创建，已创建就原地更新。 */
static void sync_light(KxLight* light, const char* on_id, const char* intensity_id) {
    double intensity;
    double dir[3] = {0.0, 0.0, 0.0};
    double x, y, z;

    if (!control_checked(on_id)) {
        if (light->id) {
            call("destroyEntity", "i", light->id);
            light->id = 0;
        }
        return;
    }
    intensity = slider_value(intensity_id) * 1000.0;
    if (light->directional) sun_direction(dir);
    x = light->directional ? dir[0] : light->x;
    y = light->directional ? dir[1] : light->y;
    z = light->directional ? dir[2] : light->z;
    if (!light->id) {
        if (light->directional) {
            light->id = call_id("createDirectionalLight", "ddddddd", light->r, light->g, light->b, intensity, x, y, z);
        } else {
            light->id = call_id("createPointLight", "dddddddd", light->r, light->g, light->b, intensity, x, y, z,
                                light->range);
        }
    } else {
        call("setLightProperties", "i" "dddddddd", light->id, light->r, light->g, light->b, intensity, x, y, z,
             light->range);
    }
}

static void sync_all(void) {
    sync_light(&g_sun, "sunOn", "sunInt");
    sync_light(&g_a, "aOn", "aInt");
    sync_light(&g_b, "bOn", "bInt");
}

/* 金属球的材质：粗糙度取自 #rough 滑块 / 100。 */
static void apply_metal(void) {
    const double roughness = slider_value("rough") / 100.0;
    call("setMaterialProperties", "i" "ddddd", g_metal, 0.18, 0.55, 0.95, 0.95, roughness);
}

/* ---- 读数 --------------------------------------------------------------------------------------------------------- */

/* 一盏灯下面的一行：向扩展读回的种类、强度、方向 / 位置。 */
static void show_light(const char* read_id, const KxLight* light) {
    KxValues info;
    char line[KX_LINE_CAP];
    const char* kind;

    if (!light->id) {
        kuex_set_text(g_doc, read_id, "off");
        return;
    }
    if (call_values("getLightInfo", 9, &info, "i", light->id) < 9) {
        kuex_set_text(g_doc, read_id, "—");
        return;
    }
    kind = info.text[0];
    if (strcmp(kind, "directional") == 0) {
        snprintf(line, sizeof line, "%s · %.0f lux · %.2f %.2f %.2f", kind, number_at(&info, 4), number_at(&info, 5),
                 number_at(&info, 6), number_at(&info, 7));
    } else {
        snprintf(line, sizeof line, "%s · %.0f lm · %.1f %.1f %.1f", kind, number_at(&info, 4), number_at(&info, 5),
                 number_at(&info, 6), number_at(&info, 7));
    }
    kuex_set_text(g_doc, read_id, line);
}

/* 一个球的材质行：颜色 · m 金属度 · r 粗糙度。 */
static void show_material(const char* id, long long entity) {
    KxValues material;
    char line[KX_LINE_CAP];
    if (call_values("getMaterialProperties", 5, &material, "i", entity) < 5) return;
    snprintf(line, sizeof line, "%.2f %.2f %.2f · m %.2f · r %.2f", number_at(&material, 0), number_at(&material, 1),
             number_at(&material, 2), number_at(&material, 3), number_at(&material, 4));
    kuex_set_text(g_doc, id, line);
}

static void refresh(void) {
    KxValues stats;
    char line[KX_LINE_CAP];

    snprintf(line, sizeof line, "%.0fk", slider_value("sunInt"));
    kuex_set_text(g_doc, "sunIntVal", line);
    snprintf(line, sizeof line, "%.0f°", slider_value("sunAz"));
    kuex_set_text(g_doc, "sunAzVal", line);
    snprintf(line, sizeof line, "%.0fk", slider_value("aInt"));
    kuex_set_text(g_doc, "aIntVal", line);
    snprintf(line, sizeof line, "%.0fk", slider_value("bInt"));
    kuex_set_text(g_doc, "bIntVal", line);
    snprintf(line, sizeof line, "%.2f", slider_value("rough") / 100.0);
    kuex_set_text(g_doc, "roughVal", line);

    call_values("getSceneStats", 8, &stats, "");
    snprintf(line, sizeof line, "%lld", int_at(&stats, 2));
    kuex_set_text(g_doc, "lights", line);
    snprintf(line, sizeof line, "%lld", int_at(&stats, 0));
    kuex_set_text(g_doc, "renderables", line);
    snprintf(line, sizeof line, "%lld", int_at(&stats, 7));
    kuex_set_text(g_doc, "frames", line);

    show_light("sunRead", &g_sun);
    show_light("aRead", &g_a);
    show_light("bRead", &g_b);
    show_material("matMatte", g_matte);
    show_material("matMetal", g_metal);
    show_material("matRough", g_rough);
}

/* ---- 事件与定时器 ------------------------------------------------------------------------------------------------- */

/* 复选框 change、强度 / 方位滑块 input：灯跟着控件，再读一次。 */
static void on_lights(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    sync_all();
    refresh();
}

/* #rough 滑块 input：改金属球的粗糙度，再读一次。 */
static void on_rough(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_metal();
    refresh();
}

static void on_tick(void* user_data) {
    (void)user_data;
    refresh();
}

/* 明暗两套主题只差根元素上的 data-theme，颜色全部经共享样式里的 --kx-* 取值。 */
static void on_theme(KuiEvent* event, void* user_data) {
    KuiElement* root = NULL;
    char current[KX_ATTR_CAP];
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

/* ---- 场景 --------------------------------------------------------------------------------------------------------- */

/* 一个球：位置 (x, -0.05, 0)、缩放 1.3，颜色与材质（金属度、粗糙度）。 */
static long long make_sphere(double x, double r, double g, double b, double metallic, double roughness) {
    static const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    const long long id = call_id("createSphere", "ddd", r, g, b);
    set_transform(id, x, -0.05, 0.0, identity, 1.3);
    call("setMaterialProperties", "i" "ddddd", id, r, g, b, metallic, roughness);
    return id;
}

static int ready(const KuiCExampleHost* host) {
    static const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    static const char* const k_toggles[] = {"sunOn", "aOn", "bOn"};
    static const char* const k_sliders[] = {"sunInt", "sunAz", "aInt", "bInt"};
    int loaded = 0;
    long long ground;
    size_t i;

    g_doc = host->document;
    g_view = kuex_by_id(g_doc, "view3d");
    if (kui_document_extension_is_loaded(g_doc, "kui-3d-view", 0, &loaded) != KUI_OK || !loaded || !g_view) {
        kuex_set_class(g_doc, "status", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "status", "Not loaded");
        return 0;
    }

    /* 场景：相机、天空、地面、三个球。 */
    call("setCameraProjection", "ddd", 55.0, 0.1, 300.0);
    call("setCameraLookAt", "dddddd", 5.5, 2.8, 7.2, 0.0, 0.5, 0.0);
    call("setSkyboxColor", "ddd", 0.02, 0.035, 0.08);
    ground = call_id("createPlane", "ddd", 0.18, 0.2, 0.25);
    set_transform(ground, 0.0, -0.7, 0.0, identity, 9.0);
    g_matte = make_sphere(-2.0, 0.85, 0.18, 0.12, 0.0, 0.85);
    g_metal = make_sphere(0.0, 0.18, 0.55, 0.95, 0.95, 0.2);
    g_rough = make_sphere(2.0, 0.25, 0.9, 0.4, 0.15, 0.55);
    apply_metal();

    sync_all();
    refresh();

    for (i = 0; i < sizeof k_toggles / sizeof k_toggles[0]; ++i) {
        if (kuex_on(g_doc, k_toggles[i], "change", on_lights, NULL)) return 1;
    }
    for (i = 0; i < sizeof k_sliders / sizeof k_sliders[0]; ++i) {
        if (kuex_on(g_doc, k_sliders[i], "input", on_lights, NULL)) return 1;
    }
    if (kuex_on(g_doc, "rough", "input", on_rough, NULL)) return 1;

    if (kui_platform_set_interval(on_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;

    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_03_lighting",
    "KUI — Lighting",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/03_lighting/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
