/* native/3d_engine/20_pbr_materials (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 3 行 x 5 列 15 个球，行是金属度、列是粗糙度，同一个底色、同一片天空下并排比较。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 0, 7.6) 看 (0, 0, 0)，竖直视角 36°；15 个球（createSphere，32 x 64 细分，半径 0.5）放在 x = (列 - 2) x 1.2、y = (1 - 行) x 1.2；
 *          第 r 行金属度 = {0, 0.5, 1}[r]，第 c 列粗糙度 = {0, 0.25, 0.5, 0.75, 1}[c]。一盏方向光（主光）从相机左上方照过来，照射方向 (0.45, -0.55, -0.7)。
 *   环境   Environment：Day / Sunset 是程序化 cubemap 天空（setSkyboxCubemap，太阳放在主光的反方向，金属球表面能看到它的亮斑），
 *          Studio 是纯色背景（setSkyboxColor，环境光回到扩展缺省的均匀光）；Ambient（25～200 %）走 setSkyboxIntensity，
 *          Key light（0～150 klx）走 setLightProperties 原地改主光强度。
 *   选中   点画面：click 事件的 offsetX / offsetY（相对 <kui-3d-view> 的左上角）交给 pickEntity，命中哪个球就选中它；Prev / Next 按行优先顺序循环选。
 *          Metallic / Roughness 两个滑块（0～1，步长 0.05）只改选中的那个球；Reset 让它回到格子里的值；Base colour 换全部 15 个球的底色，
 *          各球保持自己当前的金属度与粗糙度。
 *   读数   全部向扩展现读（每 250 ms 与每次改动后）：Spheres / Lights / Frames = getSceneStats，Row 1～3 = 该行第一列与最后一列两个球的
 *          getMaterialProperties（金属度、粗糙度），Selected = getEntityKind + getMaterialProperties（扩展把粗糙度夹到 0.04～1，
 *          所以拖到 0 读回 0.04），Scene 一行 = getSkyboxInfo 的种类与环境倍率、getLightInfo 的主光强度。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_REFRESH_MS 250
#define KX_ROWS 3
#define KX_COLS 5
#define KX_COUNT (KX_ROWS * KX_COLS)
#define KX_NUM_CAP 64
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 16
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_metal[KX_ROWS] = {0.0, 0.5, 1.0};
static const double k_rough[KX_COLS] = {0.0, 0.25, 0.5, 0.75, 1.0};
static const double k_spacing = 1.2;
/* 主光的照射方向；天空里的太阳放在它的反方向（指向太阳）。 */
static const double k_light_dir[3] = {0.45, -0.55, -0.7};

typedef struct {
    const char* id;
    double rgb[3];
} KxColour;

static const KxColour k_colours[4] = {
    {"gold", {1.0, 0.78, 0.34}},
    {"copper", {0.95, 0.64, 0.54}},
    {"red", {0.75, 0.08, 0.06}},
    {"white", {0.92, 0.92, 0.92}},
};

typedef struct {
    const char* id;
    int cubemap;
    double top[3], horizon[3], bottom[3];
    double sun_size, sun_power;
} KxSky;

static const KxSky k_skies[3] = {
    {"day", 1, {0.15, 0.35, 0.85}, {0.65, 0.75, 0.90}, {0.25, 0.22, 0.20}, 6.0, 20.0},
    {"sunset", 1, {0.10, 0.12, 0.30}, {0.95, 0.45, 0.15}, {0.10, 0.06, 0.05}, 10.0, 30.0},
    {"studio", 0, {0.16, 0.17, 0.19}, {0.16, 0.17, 0.19}, {0.16, 0.17, 0.19}, 0.0, 0.0},
};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    char text[KX_NUM_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_sphere[KX_COUNT];
static double g_metallic[KX_COUNT];
static double g_roughness[KX_COUNT];
static int g_selected = 7; /* 第 2 行第 3 列（金属度 0.5、粗糙度 0.5） */
static long long g_light;

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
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

/* 第 index 个结果当整数 / 数读（缺失给 0）。 */
static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

/* 当前选的底色（取不到、不认识时是第一套）。 */
static const KxColour* current_colour(void) {
    char chosen[KX_NUM_CAP];
    size_t i;
    kuex_get_value(g_doc, "baseColour", chosen, sizeof chosen);
    for (i = 0; i < sizeof k_colours / sizeof k_colours[0]; ++i) {
        if (strcmp(chosen, k_colours[i].id) == 0) return &k_colours[i];
    }
    return &k_colours[0];
}

/* 当前选的天空（取不到、不认识时是第一套）。 */
static const KxSky* current_sky(void) {
    char chosen[KX_NUM_CAP];
    size_t i;
    kuex_get_value(g_doc, "environment", chosen, sizeof chosen);
    for (i = 0; i < sizeof k_skies / sizeof k_skies[0]; ++i) {
        if (strcmp(chosen, k_skies[i].id) == 0) return &k_skies[i];
    }
    return &k_skies[0];
}

/* 滑块值 -> 物理量：Ambient = 值 x 25 %，Key light = 值 x 10 klx，Metallic / Roughness = 值 x 0.05。 */
static double ambient_scale(void) { return slider_value("ambient") * 0.25; }
static double key_lux(void) { return slider_value("keyLight") * 10000.0; }

/* setMaterialProperties(球, 当前底色, 该球当前的金属度与粗糙度)。 */
static void apply_material(int i) {
    const KxColour* c = current_colour();
    KuiCExtensionValue args[6];
    KxResults ignored;
    args[0] = ext_int(g_sphere[i]);
    args[1] = ext_num(c->rgb[0]);
    args[2] = ext_num(c->rgb[1]);
    args[3] = ext_num(c->rgb[2]);
    args[4] = ext_num(g_metallic[i]);
    args[5] = ext_num(g_roughness[i]);
    call_view("setMaterialProperties", args, 6, KX_DEFAULT_RESULTS, &ignored);
}

static void apply_environment(void) {
    const KxSky* s = current_sky();
    const double intensity = ambient_scale();
    if (s->cubemap) {
        const double len = sqrt(k_light_dir[0] * k_light_dir[0] + k_light_dir[1] * k_light_dir[1] +
                                k_light_dir[2] * k_light_dir[2]);
        double cubemap[15];
        int k;
        for (k = 0; k < 3; ++k) {
            cubemap[k] = s->top[k];
            cubemap[3 + k] = s->horizon[k];
            cubemap[6 + k] = s->bottom[k];
            cubemap[9 + k] = -k_light_dir[k] / len;
        }
        cubemap[12] = s->sun_size;
        cubemap[13] = s->sun_power;
        cubemap[14] = 256.0;
        call_numbers("setSkyboxCubemap", cubemap, 15);
    } else {
        call_numbers("setSkyboxColor", s->top, 3);
    }
    call_numbers("setSkyboxIntensity", &intensity, 1);
}

static void apply_light(void) {
    KuiCExtensionValue args[8];
    KxResults ignored;
    args[0] = ext_int(g_light);
    args[1] = ext_num(1.0);
    args[2] = ext_num(0.97);
    args[3] = ext_num(0.92);
    args[4] = ext_num(key_lux());
    args[5] = ext_num(k_light_dir[0]);
    args[6] = ext_num(k_light_dir[1]);
    args[7] = ext_num(k_light_dir[2]);
    call_view("setLightProperties", args, 8, KX_DEFAULT_RESULTS, &ignored);
}

static void show_values(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%.0f %%", ambient_scale() * 100.0);
    kuex_set_text(g_doc, "ambientVal", text);
    snprintf(text, sizeof text, "%.0f klx", key_lux() / 1000.0);
    kuex_set_text(g_doc, "keyLightVal", text);
    snprintf(text, sizeof text, "%.2f", slider_value("metallic") * 0.05);
    kuex_set_text(g_doc, "metallicVal", text);
    snprintf(text, sizeof text, "%.2f", slider_value("roughness") * 0.05);
    kuex_set_text(g_doc, "roughnessVal", text);
}

/* getMaterialProperties(球) 取回 5 个值：r g b 金属度 粗糙度。 */
static void read_material(long long sphere, KxResults* out) {
    KuiCExtensionValue arg = ext_int(sphere);
    call_view("getMaterialProperties", &arg, 1, 5, out);
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    static const char* const row_ids[KX_ROWS] = {"row1", "row2", "row3"};
    KxResults stats, kind, mat, sky, light;
    KuiCExtensionValue arg;
    char text[KX_LINE_CAP];
    int r;
    int i;

    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "spheres", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 2));
    kuex_set_text(g_doc, "lights", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 7));
    kuex_set_text(g_doc, "frames", text);

    for (r = 0; r < KX_ROWS; ++r) {
        KxResults first, last;
        read_material(g_sphere[r * KX_COLS], &first);
        read_material(g_sphere[r * KX_COLS + KX_COLS - 1], &last);
        if (first.count >= 5 && last.count >= 5) {
            snprintf(text, sizeof text, "metallic %.2f · roughness %.2f to %.2f", res_num(&first, 3),
                     res_num(&first, 4), res_num(&last, 4));
            kuex_set_text(g_doc, row_ids[r], text);
        }
    }

    i = g_selected;
    arg = ext_int(g_sphere[i]);
    call_view("getEntityKind", &arg, 1, 1, &kind);
    snprintf(text, sizeof text, "row %d · column %d · %s", i / KX_COLS + 1, i % KX_COLS + 1, kind.text);
    kuex_set_text(g_doc, "selInfo", text);
    read_material(g_sphere[i], &mat);
    if (mat.count >= 5) {
        snprintf(text, sizeof text, "rgb %.2f %.2f %.2f · metallic %.2f · roughness %.2f", res_num(&mat, 0),
                 res_num(&mat, 1), res_num(&mat, 2), res_num(&mat, 3), res_num(&mat, 4));
        kuex_set_text(g_doc, "selMat", text);
    }
    call_view("getSkyboxInfo", NULL, 0, 16, &sky);
    arg = ext_int(g_light);
    call_view("getLightInfo", &arg, 1, 9, &light);
    snprintf(text, sizeof text, "sky %s · ambient %.2f · key light %.0f lux", sky.text, res_num(&sky, 1),
             res_num(&light, 4));
    kuex_set_text(g_doc, "sceneInfo", text);
}

/* 选中的球变了：两个滑块显示它当前的金属度与粗糙度。 */
static void show_selected(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%ld", lround(g_metallic[g_selected] / 0.05));
    kuex_set_value(g_doc, "metallic", text);
    snprintf(text, sizeof text, "%ld", lround(g_roughness[g_selected] / 0.05));
    kuex_set_value(g_doc, "roughness", text);
    show_values();
    refresh();
}

static void select_sphere(int index, const char* message) {
    g_selected = (index % KX_COUNT + KX_COUNT) % KX_COUNT;
    kuex_set_text(g_doc, "msg", message);
    show_selected();
}

/* 点 <kui-3d-view>：click 的 offsetX / offsetY 交给 pickEntity，命中哪个球就选中它。 */
static void on_pick(KuiEvent* event, void* user_data) {
    float x = 0.0f, y = 0.0f;
    KuiCExtensionValue args[2];
    KxResults hit;
    long long id;
    int i;
    (void)user_data;
    if (kui_event_mouse_get_offset_xy(event, &x, &y) != KUI_OK) return;
    args[0] = ext_num((double)x);
    args[1] = ext_num((double)y);
    call_view("pickEntity", args, 2, 5, &hit);
    id = res_int(&hit, 0);
    for (i = 0; i < KX_COUNT; ++i) {
        if (id != 0 && g_sphere[i] == id) {
            char message[KX_LINE_CAP];
            snprintf(message, sizeof message, "Picked row %d, column %d.", i / KX_COLS + 1, i % KX_COLS + 1);
            select_sphere(i, message);
            return;
        }
    }
    kuex_set_text(g_doc, "msg", "No sphere under the pointer.");
}

static void on_base_colour(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < KX_COUNT; ++i) apply_material(i);
    refresh();
}

static void on_environment(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_environment();
    refresh();
}

static void on_ambient(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_environment();
    refresh();
}

static void on_key_light(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_light();
    refresh();
}

static void on_metallic(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_metallic[g_selected] = slider_value("metallic") * 0.05;
    apply_material(g_selected);
    show_values();
    refresh();
}

static void on_roughness(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_roughness[g_selected] = slider_value("roughness") * 0.05;
    apply_material(g_selected);
    show_values();
    refresh();
}

static void on_prev(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    select_sphere(g_selected - 1, "Selected the previous sphere.");
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    select_sphere(g_selected + 1, "Selected the next sphere.");
}

static void on_reset_sphere(KuiEvent* event, void* user_data) {
    const int i = g_selected;
    (void)event;
    (void)user_data;
    g_metallic[i] = k_metal[i / KX_COLS];
    g_roughness[i] = k_rough[i % KX_COLS];
    apply_material(i);
    kuex_set_text(g_doc, "msg", "Sphere back to its grid values.");
    show_selected();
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
    int i;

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

    /* 搭场景：相机、主光、15 个球（位置、金属度、粗糙度、底色），再写天空与读数。 */
    {
        const double projection[3] = {36.0, 0.1, 100.0};
        const double look_at[6] = {0.0, 0.0, 7.6, 0.0, 0.0, 0.0};
        const KxColour* colour;
        KuiCExtensionValue args[7];
        KxResults created;
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        args[0] = ext_num(1.0);
        args[1] = ext_num(0.97);
        args[2] = ext_num(0.92);
        args[3] = ext_num(key_lux());
        args[4] = ext_num(k_light_dir[0]);
        args[5] = ext_num(k_light_dir[1]);
        args[6] = ext_num(k_light_dir[2]);
        call_view("createDirectionalLight", args, 7, 1, &created);
        g_light = res_int(&created, 0);
        colour = current_colour();
        for (i = 0; i < KX_COUNT; ++i) {
            const int r = i / KX_COLS, c = i % KX_COLS;
            KuiCExtensionValue sphere_args[6];
            KuiCExtensionValue position[4];
            KxResults ignored;
            sphere_args[0] = ext_num(colour->rgb[0]);
            sphere_args[1] = ext_num(colour->rgb[1]);
            sphere_args[2] = ext_num(colour->rgb[2]);
            sphere_args[3] = ext_num(1.0);
            sphere_args[4] = ext_int(32);
            sphere_args[5] = ext_int(64);
            call_view("createSphere", sphere_args, 6, 1, &created);
            g_sphere[i] = res_int(&created, 0);
            position[0] = ext_int(g_sphere[i]);
            position[1] = ext_num((c - 2) * k_spacing);
            position[2] = ext_num((1 - r) * k_spacing);
            position[3] = ext_num(0.0);
            call_view("setEntityPosition", position, 4, KX_DEFAULT_RESULTS, &ignored);
            g_metallic[i] = k_metal[r];
            g_roughness[i] = k_rough[c];
            apply_material(i);
        }
    }
    apply_environment();
    show_selected();

    if (kuex_on(g_doc, "baseColour", "change", on_base_colour, NULL)) return 1;
    if (kuex_on(g_doc, "environment", "change", on_environment, NULL)) return 1;
    if (kuex_on(g_doc, "ambient", "input", on_ambient, NULL)) return 1;
    if (kuex_on(g_doc, "keyLight", "input", on_key_light, NULL)) return 1;
    if (kuex_on(g_doc, "metallic", "input", on_metallic, NULL)) return 1;
    if (kuex_on(g_doc, "roughness", "input", on_roughness, NULL)) return 1;
    if (kuex_on(g_doc, "prev", "click", on_prev, NULL)) return 1;
    if (kuex_on(g_doc, "next", "click", on_next, NULL)) return 1;
    if (kuex_on(g_doc, "resetSphere", "click", on_reset_sphere, NULL)) return 1;
    if (kuex_on(g_doc, "view3d", "click", on_pick, NULL)) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_20_pbr_materials",
    "KUI — PBR Materials",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/20_pbr_materials/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
