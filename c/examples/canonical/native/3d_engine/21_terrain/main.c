/* native/3d_engine/21_terrain (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 程序化高度场 + 贴地的探针小球 + 水面。运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），
 * 所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 8.5, 12) 看 (0, 0.3, 0)，竖直视角 45°；淡蓝色纯色天空、一盏方向光。
 *          地形 = createTerrain(64, 64, 10, 10, Height, Seed, Octaves, 低处绿, 高处浅棕)：64 x 64 格、10 x 10 米、以原点为中心，高度 ∈ [0, Height)；
 *          Seed / Octaves / Height 任何一项变了就 destroyEntity 旧地形、按新参数重建（地形保持单位变换，getTerrainHeight 的局部坐标就是世界坐标）。
 *   探针   小球（createSphere，缩放 0.6，半径 0.3）放在 (Probe X, 地面高度 + 0.3, Probe Z)，地面高度向扩展读（getTerrainHeight）；地形重建后重新放一次。
 *   水面   蓝色平面（createPlane，缩放 10 x 10）放在 y = Height x Sea level；Sea level 为 0 % 时 removeFromScene 把它拿掉，再调回来时 addToScene。
 *   读数   全部向扩展现读：Objects / In scene / Frames = getSceneStats；Mesh = getTerrainInfo 的格子 / 顶点 / 三角形数；Heights = getTerrainInfo 的最低 / 最高点；
 *          Probe = getTerrainHeight 的地面高度与探针 getEntityTransform 的 y；水面一行 = 水面 isEntityInScene 与 getEntityTransform 的 y，
 *          探针在水上还是水下由这两个读数比较得出。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_REFRESH_MS 250
#define KX_CELLS 64
#define KX_NUM_CAP 32
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 16
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_size = 10.0;
static const double k_probe_radius = 0.3;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_terrain;
static long long g_probe;
static long long g_water;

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

/* 滑块值 -> 物理量：Height = 值 x 0.25 米，Probe X / Z = 值 x 0.5 米，Sea level = 值 x 10 %；Seed 取下拉的整数值，Octaves 取整。 */
static int seed_value(void) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, "seed", value, sizeof value);
    return atoi(value);
}

static int octaves_value(void) { return (int)slider_value("octaves"); }
static double height_scale(void) { return slider_value("height") * 0.25; }
static double probe_x(void) { return slider_value("probeX") * 0.5; }
static double probe_z(void) { return slider_value("probeZ") * 0.5; }
static double sea_fraction(void) { return slider_value("sea") * 0.1; }

/* 一位小数、没有 "-0.0"：先四舍五入，-0 并成 +0。 */
static double clean(double v, double scale) {
    v = round(v * scale) / scale;
    return v == 0.0 ? 0.0 : v;
}

static void show_values(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%d", octaves_value());
    kuex_set_text(g_doc, "octavesVal", text);
    snprintf(text, sizeof text, "%.2f m", height_scale());
    kuex_set_text(g_doc, "heightVal", text);
    snprintf(text, sizeof text, "%.1f m", clean(probe_x(), 10.0));
    kuex_set_text(g_doc, "probeXVal", text);
    snprintf(text, sizeof text, "%.1f m", clean(probe_z(), 10.0));
    kuex_set_text(g_doc, "probeZVal", text);
    snprintf(text, sizeof text, "%.0f %%", sea_fraction() * 100.0);
    kuex_set_text(g_doc, "seaVal", text);
}

/* 销毁旧地形（有的话）、按当前 Seed / Octaves / Height 重建。 */
static void build_terrain(void) {
    KuiCExtensionValue args[13];
    KxResults created;
    if (g_terrain) {
        KxResults ignored;
        call_handle("destroyEntity", g_terrain, KX_DEFAULT_RESULTS, &ignored);
    }
    args[0] = ext_int(KX_CELLS);
    args[1] = ext_int(KX_CELLS);
    args[2] = ext_num(k_size);
    args[3] = ext_num(k_size);
    args[4] = ext_num(height_scale());
    args[5] = ext_int(seed_value());
    args[6] = ext_int(octaves_value());
    args[7] = ext_num(0.20);
    args[8] = ext_num(0.45);
    args[9] = ext_num(0.16);
    args[10] = ext_num(0.86);
    args[11] = ext_num(0.78);
    args[12] = ext_num(0.62);
    call_view("createTerrain", args, 13, 1, &created);
    g_terrain = res_int(&created, 0);
}

/* 地形在局部坐标 (x, z) 处的地面高度（getTerrainHeight）。 */
static double terrain_height(double x, double z) {
    KuiCExtensionValue args[3];
    KxResults result;
    args[0] = ext_int(g_terrain);
    args[1] = ext_num(x);
    args[2] = ext_num(z);
    call_view("getTerrainHeight", args, 3, 1, &result);
    return res_num(&result, 0);
}

/* 探针贴地：地面高度向扩展读，球心放在地面上方一个半径处。 */
static void place_probe(void) {
    static const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    const double ground = terrain_height(probe_x(), probe_z());
    set_transform(g_probe, probe_x(), ground + k_probe_radius, probe_z(), identity, 2.0 * k_probe_radius,
                  2.0 * k_probe_radius, 2.0 * k_probe_radius);
}

static void place_water(void) {
    static const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    KxResults in_scene;
    KxResults ignored;
    if (sea_fraction() <= 0.0) {
        call_handle("removeFromScene", g_water, KX_DEFAULT_RESULTS, &ignored);
        return;
    }
    set_transform(g_water, 0.0, height_scale() * sea_fraction(), 0.0, identity, k_size, 1.0, k_size);
    call_handle("isEntityInScene", g_water, 1, &in_scene);
    if (res_int(&in_scene, 0) == 0) call_handle("addToScene", g_water, KX_DEFAULT_RESULTS, &ignored);
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults stats, info, probe, in_scene;
    char text[KX_LINE_CAP];
    double ground;
    int wet;

    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "objects", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 1));
    kuex_set_text(g_doc, "inScene", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 7));
    kuex_set_text(g_doc, "frames", text);

    call_handle("getTerrainInfo", g_terrain, 6, &info);
    if (info.count >= 6) {
        snprintf(text, sizeof text, "%d x %d cells · %d verts · %d tris", (int)res_int(&info, 0), (int)res_int(&info, 1),
                 (int)res_int(&info, 2), (int)res_int(&info, 3));
        kuex_set_text(g_doc, "meshInfo", text);
        snprintf(text, sizeof text, "min %.2f m · max %.2f m", res_num(&info, 4), res_num(&info, 5));
        kuex_set_text(g_doc, "heightInfo", text);
    }

    ground = terrain_height(probe_x(), probe_z());
    call_handle("getEntityTransform", g_probe, 10, &probe);
    snprintf(text, sizeof text, "ground %.2f m · ball y %.2f m", ground, res_num(&probe, 1));
    kuex_set_text(g_doc, "probeInfo", text);

    call_handle("isEntityInScene", g_water, 1, &in_scene);
    wet = res_int(&in_scene, 0) != 0;
    if (wet) {
        KxResults water;
        double level;
        call_handle("getEntityTransform", g_water, 10, &water);
        level = res_num(&water, 1);
        snprintf(text, sizeof text, "water at %.2f m · ground %s water", level, ground < level ? "under" : "above");
        kuex_set_text(g_doc, "waterInfo", text);
    } else {
        kuex_set_text(g_doc, "waterInfo", "no water (plane removed from the scene)");
    }
}

static void rebuild(void) {
    show_values();
    build_terrain();
    place_probe();
    place_water();
    refresh();
}

/* 开局与 Reset 共用：控件回到初始值、重建。 */
static void defaults(void) {
    kuex_set_value(g_doc, "seed", "1234");
    kuex_set_value(g_doc, "octaves", "5");
    kuex_set_value(g_doc, "height", "8");
    kuex_set_value(g_doc, "probeX", "0");
    kuex_set_value(g_doc, "probeZ", "0");
    kuex_set_value(g_doc, "sea", "3");
    rebuild();
}

static void on_terrain_change(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    rebuild();
}

static void on_probe(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    place_probe();
    refresh();
}

static void on_sea(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    place_water();
    refresh();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    defaults();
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

    /* 搭场景：相机、天空、一盏方向光，再建探针球与水面平面；地形由 defaults() 里的 rebuild() 建。 */
    {
        const double projection[3] = {45.0, 0.1, 100.0};
        const double look_at[6] = {0.0, 8.5, 12.0, 0.0, 0.3, 0.0};
        const double sky[3] = {0.42, 0.62, 0.86};
        const double sun[7] = {1.0, 0.96, 0.9, 90000.0, -0.45, -1.0, -0.35};
        const double probe_colour[3] = {0.95, 0.28, 0.18};
        const double water_colour[3] = {0.12, 0.36, 0.72};
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        g_probe = call_id_numbers("createSphere", probe_colour, 3);
        g_water = call_id_numbers("createPlane", water_colour, 3);
    }
    defaults();

    if (kuex_on(g_doc, "seed", "change", on_terrain_change, NULL)) return 1;
    if (kuex_on(g_doc, "octaves", "input", on_terrain_change, NULL)) return 1;
    if (kuex_on(g_doc, "height", "input", on_terrain_change, NULL)) return 1;
    if (kuex_on(g_doc, "probeX", "input", on_probe, NULL)) return 1;
    if (kuex_on(g_doc, "probeZ", "input", on_probe, NULL)) return 1;
    if (kuex_on(g_doc, "sea", "input", on_sea, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_21_terrain",
    "KUI — Terrain",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/21_terrain/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
