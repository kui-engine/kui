/* native/3d_engine/19_post_processing (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 同一个场景上叠 Bloom（亮处泛光）、色调映射和距离雾。运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上
 * （KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景       相机 (0, 2.2, 8) 看 (0, 0.3, -1)、夜空、一盏很亮的方向光（450000 lux）、暗色地面（createPlane 缩放 30，y = -0.5）、
 *              三排亮色的盒子和球（x = -2.4 / 0 / 2.4，z = -4 / -1.5 / 1，下标为偶数是盒、奇数是球，边长 1.2）。
 *   Bloom      Enabled 勾选 = configureBloom(强度, 6 层, 阈值)（它同时把 Bloom 打开）/ setBloomEnabled(false)；
 *              强度 = 滑块值 x 0.1，阈值取下拉的 10 / 100 / 1000（扩展把阈值夹到不低于 10）。
 *   色调映射   setToneMapping(0 Linear / 1 ACES legacy / 2 ACES)。
 *   雾         Enabled 勾选 = configureFog(密度, 起雾距离 1, 最大不透明度 1, 雾色 rgb, 高度衰减 0, 类型 0) / setFogEnabled(false)；
 *              密度 = 滑块值 x 0.01，雾色取下拉的 Slate / Warm / White（未知的 id 退回 Slate）。
 *   读数       全部向扩展现读：Bloom / Tone map / Fog 三行 = getPostProcessInfo 读回的真实设置（扩展对参数的夹取也反映在里面），
 *              Objects / Lights = getSceneStats 的渲染实体数与灯数；每次改动后刷新一次（没有定时器）。
 *   Reset      把所有控件放回初始（Bloom 开 0.40 / 阈值 10，ACES legacy，雾关 0.06 / Slate）并重新应用。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_NUM_CAP 32
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

typedef struct {
    const char* id;
    double r, g, b;
} KxFogColour;

static const KxFogColour k_fog_colours[3] = {
    {"slate", 0.12, 0.18, 0.32}, {"warm", 0.85, 0.55, 0.35}, {"white", 0.90, 0.90, 0.95}};
static const char* const k_tone_names[3] = {"Linear", "ACES legacy", "ACES"};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」「布尔」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    int flag[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;

/* 控件的实时数值（atof 语义，取不到是 0）。 */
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

/* 写复选框的勾选状态（不派发 change 事件）。 */
static void set_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    (void)kui_element_set_checked(element, checked);
    kui_element_release(element);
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
            out->flag[i] = value.bool_value != 0;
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

/* 滑块值 -> 参数：Bloom 强度 = 值 x 0.1，雾密度 = 值 x 0.01。 */
static double strength(void) { return slider_value("bloomStrength") * 0.1; }
static double density(void) { return slider_value("fogDensity") * 0.01; }

static void show_values(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%.2f", strength());
    kuex_set_text(g_doc, "bloomStrengthVal", text);
    snprintf(text, sizeof text, "%.2f", density());
    kuex_set_text(g_doc, "fogDensityVal", text);
}

/* 勾选 = configureBloom（同时把 Bloom 打开），不勾 = setBloomEnabled(false)。 */
static void apply_bloom(void) {
    KxResults ignored;
    if (control_checked("bloomOn")) {
        KuiCExtensionValue args[3];
        args[0] = ext_num(strength());
        args[1] = ext_int(6);
        args[2] = ext_num(slider_value("bloomThreshold"));
        call_view("configureBloom", args, 3, KX_DEFAULT_RESULTS, &ignored);
    } else {
        KuiCExtensionValue off = ext_flag(0);
        call_view("setBloomEnabled", &off, 1, KX_DEFAULT_RESULTS, &ignored);
    }
}

static void apply_tone(void) {
    KuiCExtensionValue mode = ext_int((long long)slider_value("toneMap"));
    KxResults ignored;
    call_view("setToneMapping", &mode, 1, KX_DEFAULT_RESULTS, &ignored);
}

/* 勾选 = configureFog（同时把雾打开），不勾 = setFogEnabled(false)。 */
static void apply_fog(void) {
    KxResults ignored;
    if (control_checked("fogOn")) {
        KuiCExtensionValue args[8];
        char id[KX_NUM_CAP];
        KxFogColour colour = k_fog_colours[0];
        size_t i;
        kuex_get_value(g_doc, "fogColour", id, sizeof id);
        for (i = 0; i < 3; ++i) {
            if (strcmp(id, k_fog_colours[i].id) == 0) colour = k_fog_colours[i];
        }
        args[0] = ext_num(density());
        args[1] = ext_num(1.0);
        args[2] = ext_num(1.0);
        args[3] = ext_num(colour.r);
        args[4] = ext_num(colour.g);
        args[5] = ext_num(colour.b);
        args[6] = ext_num(0.0);
        args[7] = ext_int(0);
        call_view("configureFog", args, 8, KX_DEFAULT_RESULTS, &ignored);
    } else {
        KuiCExtensionValue off = ext_flag(0);
        call_view("setFogEnabled", &off, 1, KX_DEFAULT_RESULTS, &ignored);
    }
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults info, stats;
    char text[KX_LINE_CAP];

    call_view("getPostProcessInfo", NULL, 0, 13, &info);
    if (info.count >= 13) {
        const int tone = (int)res_int(&info, 4);
        if (res_int(&info, 0)) {
            snprintf(text, sizeof text, "on · strength %.2f · %d levels · threshold %.0f", res_num(&info, 1),
                     (int)res_int(&info, 2), res_num(&info, 3));
        } else {
            snprintf(text, sizeof text, "%s", "off");
        }
        kuex_set_text(g_doc, "bloomInfo", text);
        kuex_set_text(g_doc, "toneInfo", tone >= 0 && tone < 3 ? k_tone_names[tone] : "?");
        if (res_int(&info, 5)) {
            snprintf(text, sizeof text, "on · density %.2f · colour %.2f, %.2f, %.2f", res_num(&info, 6),
                     res_num(&info, 9), res_num(&info, 10), res_num(&info, 11));
        } else {
            snprintf(text, sizeof text, "%s", "off");
        }
        kuex_set_text(g_doc, "fogInfo", text);
    }
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "objects", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 2));
    kuex_set_text(g_doc, "lights", text);
}

static void apply_all(void) {
    show_values();
    apply_bloom();
    apply_tone();
    apply_fog();
    refresh();
}

static void on_bloom_on(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_bloom();
    refresh();
}

static void on_bloom_strength(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_bloom();
    refresh();
}

static void on_tone(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_tone();
    refresh();
}

static void on_fog_on(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_fog();
    refresh();
}

static void on_fog_density(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_fog();
    refresh();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_checked("bloomOn", 1);
    kuex_set_value(g_doc, "bloomStrength", "4");
    kuex_set_value(g_doc, "bloomThreshold", "10");
    kuex_set_value(g_doc, "toneMap", "1");
    set_checked("fogOn", 0);
    kuex_set_value(g_doc, "fogDensity", "6");
    kuex_set_value(g_doc, "fogColour", "slate");
    apply_all();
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
        kuex_set_class(g_doc, "status", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "status", "Not loaded");
        return 0;
    }
    kui_element_release(view);

    /* 搭场景：相机、夜空、一盏方向光、地面，再摆 3 x 3 个盒子和球（盒与球交替）。 */
    {
        static const double identity[4] = {0.0, 0.0, 0.0, 1.0};
        static const double colours[9][3] = {{1.00, 0.18, 0.08}, {1.00, 0.85, 0.10}, {0.28, 1.00, 0.30},
                                             {0.08, 0.88, 1.00}, {1.00, 1.00, 1.00}, {1.00, 0.16, 0.58},
                                             {1.00, 0.55, 0.10}, {0.20, 0.42, 1.00}, {0.74, 0.20, 1.00}};
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 2.2, 8.0, 0.0, 0.3, -1.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 450000.0, -0.5, -1.0, -0.6};
        const double ground_colour[3] = {0.03, 0.035, 0.045};
        long long ground;
        int i;
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        ground = call_id_numbers("createPlane", ground_colour, 3);
        set_transform(ground, 0.0, -0.5, 0.0, identity, 30.0, 30.0, 30.0);
        for (i = 0; i < 9; ++i) {
            const long long entity = call_id_numbers(i % 2 ? "createSphere" : "createBox", colours[i], 3);
            const double x = -2.4 + 2.4 * (i % 3);
            const double z = -4.0 + 2.5 * (i / 3);
            set_transform(entity, x, 0.0, z, identity, 1.2, 1.2, 1.2);
        }
    }
    apply_all();

    if (kuex_on(g_doc, "bloomOn", "change", on_bloom_on, NULL)) return 1;
    if (kuex_on(g_doc, "bloomStrength", "input", on_bloom_strength, NULL)) return 1;
    if (kuex_on(g_doc, "bloomThreshold", "change", on_bloom_on, NULL)) return 1;
    if (kuex_on(g_doc, "toneMap", "change", on_tone, NULL)) return 1;
    if (kuex_on(g_doc, "fogOn", "change", on_fog_on, NULL)) return 1;
    if (kuex_on(g_doc, "fogDensity", "input", on_fog_density, NULL)) return 1;
    if (kuex_on(g_doc, "fogColour", "change", on_fog_on, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_19_post_processing",
    "KUI — Post Processing",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/19_post_processing/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
