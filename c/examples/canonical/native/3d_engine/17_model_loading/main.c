/* native/3d_engine/17_model_loading (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 用 loadGltf 把一个 .glb 读进场景。运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），
 * 所以 #view3d 解析时就是已知标签。
 *   素材   stylized_tank.glb（带贴图的坦克）与页面放在同一个目录，随示例分发（页面旁素材：运行期在 assets/<条目 id>/ 下）；
 *          Path 输入框里写相对页面目录的文件名（也可以写绝对路径）。
 *   场景   相机 (7, 4.5, 9) 看 (0, 1.5, 0.3)、夜空、一盏方向光，没有地面。启动时先把 Path 里的坦克加载进来。
 *   加载   Load：先 loadGltf 新模型，成功了才 destroyAsset 旧的（失败：loadGltf 返回 0，原来的模型不受影响）；Unload：destroyAsset。
 *   摆放   setAssetTransform(句柄, 位置 (Offset X, 0, 0), 绕 Y 转 Yaw 的四元数, 缩放 Scale)：Yaw = 滑块值 x 15 度，Scale = 值 x 0.25，
 *          Offset X = 值 x 0.5 米。Frame 用读回的包围盒算出相机位置：中心 + 方向 (0.5, 0.35, 0.8) 的单位向量 x (包围球半径 / sin(fov/2) x 1.1)，
 *          看向中心（fov 50 度）。
 *   读数   全部向扩展现读（每 250 ms 与每次改动后）：Assets = getSceneStats 的资产数（与宿主记的句柄、getAssetAnimationCount 的剪辑数一起写在一行），
 *          Size / Center = getAssetBounds 读回的世界包围盒（含 Yaw / Scale / Offset X 的摆放），Camera = getCameraInfo 的眼睛位置。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_ENTRY_ID "native/3d_engine/17_model_loading"
#define KX_REFRESH_MS 250
#define KX_NUM_CAP 32
#define KX_LINE_CAP 256
#define KX_PATH_CAP 2048
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

#ifdef _WIN32
#define KX_PATH_SEP '\\'
#else
#define KX_PATH_SEP '/'
#endif

static const double k_pi = 3.14159265358979323846;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static char g_base_dir[KX_PATH_CAP]; /* 页面（与随它分发的模型）所在目录，没有分隔符结尾 */
static long long g_asset;            /* 当前模型的资产句柄，0 = 没有 */
static char* g_loaded_path;          /* 加载成功时记下的 Path 文字 */

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

static char* copy_string(const char* text) {
    const size_t length = strlen(text);
    char* out = (char*)malloc(length + 1);
    if (!out) return NULL;
    memcpy(out, text, length + 1);
    return out;
}

/* 控件的实时文字（用户键入后的值）：malloc 出来的字符串，取不到是空串；用完 free。 */
static char* control_text(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = element ? kuex_value_dup(element) : NULL;
    if (element) kui_element_release(element);
    return text ? text : copy_string("");
}

/* 去掉两端的空格与制表符：malloc 出来的新字符串；用完 free。 */
static char* trimmed_copy(const char* text) {
    size_t start = 0;
    size_t end = strlen(text);
    char* out;
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
    while (start < end && (text[start] == ' ' || text[start] == '\t')) ++start;
    out = (char*)malloc(end - start + 1);
    if (!out) return NULL;
    memcpy(out, text + start, end - start);
    out[end - start] = '\0';
    return out;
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

static KuiCExtensionValue ext_str(const char* text) {
    KuiCExtensionValue value;
    memset(&value, 0, sizeof value);
    value.type = KUI_C_EXT_STRING;
    value.string_value = text;
    value.string_len = strlen(text);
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

/* 只带一个整数（资产句柄）参数的调用，result_cap 是最多取回的结果个数。 */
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

/* 滑块值 -> 摆放：Yaw = 值 x 15 度，Scale = 值 x 0.25，Offset X = 值 x 0.5 米。 */
static double yaw_deg(void) { return slider_value("yaw") * 15.0; }
static double scale_value(void) { return slider_value("scale") * 0.25; }
static double offset_x(void) { return slider_value("offset") * 0.5; }

static void show_values(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%.0f°", yaw_deg());
    kuex_set_text(g_doc, "yawVal", text);
    snprintf(text, sizeof text, "%.2f", scale_value());
    kuex_set_text(g_doc, "scaleVal", text);
    snprintf(text, sizeof text, "%.1f m", offset_x());
    kuex_set_text(g_doc, "offsetVal", text);
}

/* setAssetTransform(句柄, 位置 xyz, 四元数 xyzw, 缩放 xyz)：位置 (Offset X, 0, 0)、绕 Y 转 Yaw、均匀缩放 Scale。 */
static void apply_transform(void) {
    KuiCExtensionValue args[11];
    KxResults ignored;
    double angle, s;
    if (!g_asset) return;
    angle = yaw_deg() * k_pi / 180.0;
    s = scale_value();
    args[0] = ext_int(g_asset);
    args[1] = ext_num(offset_x());
    args[2] = ext_num(0.0);
    args[3] = ext_num(0.0);
    args[4] = ext_num(0.0);
    args[5] = ext_num(sin(angle * 0.5));
    args[6] = ext_num(0.0);
    args[7] = ext_num(cos(angle * 0.5));
    args[8] = ext_num(s);
    args[9] = ext_num(s);
    args[10] = ext_num(s);
    call_view("setAssetTransform", args, 11, KX_DEFAULT_RESULTS, &ignored);
}

/* Path 框里的文字 -> 文件：绝对路径（盘符 C:\ / C:/ 开头，或以 / 、\ 开头）照用，相对路径按页面所在目录。
 * 返回 malloc 出来的字符串（UTF-8）；用完 free。 */
static int is_absolute_path(const char* path) {
    if (path[0] == '/' || path[0] == '\\') return 1;
    return ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':' &&
           (path[2] == '\\' || path[2] == '/');
}

static char* resolve_path(const char* typed) {
    const size_t base_length = strlen(g_base_dir);
    const size_t total = base_length + 1 + strlen(typed) + 1;
    char* out;
    if (base_length == 0 || is_absolute_path(typed)) return copy_string(typed);
    out = (char*)malloc(total);
    if (!out) return NULL;
    snprintf(out, total, "%s%c%s", g_base_dir, KX_PATH_SEP, typed);
    return out;
}

/* 把「前缀 + 名字 + 后缀」写进 #msg（名字是用户键入的，长度不限，所以不走定长缓冲）。 */
static void set_msg_named(const char* head, const char* name, const char* tail) {
    const size_t total = strlen(head) + strlen(name) + strlen(tail) + 1;
    char* line = (char*)malloc(total);
    if (!line) return;
    snprintf(line, total, "%s%s%s", head, name, tail);
    kuex_set_text(g_doc, "msg", line);
    free(line);
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults stats, clips, bounds, camera;
    char text[KX_LINE_CAP];
    char handle[KX_NUM_CAP];

    call_view("getSceneStats", NULL, 0, 8, &stats);
    if (g_asset) call_handle("getAssetAnimationCount", g_asset, 1, &clips);
    else memset(&clips, 0, sizeof clips);
    if (g_asset) snprintf(handle, sizeof handle, "%lld", g_asset);
    else snprintf(handle, sizeof handle, "%s", "—");
    snprintf(text, sizeof text, "%d loaded · handle %s · %d clips", (int)res_int(&stats, 3), handle,
             (int)res_int(&clips, 0));
    kuex_set_text(g_doc, "assetsInfo", text);
    kuex_set_text(g_doc, "modelInfo", g_asset && g_loaded_path ? g_loaded_path : "none");

    if (g_asset) call_handle("getAssetBounds", g_asset, 6, &bounds);
    else memset(&bounds, 0, sizeof bounds);
    if (bounds.count >= 6) {
        snprintf(text, sizeof text, "%.2f x %.2f x %.2f m", clean2(res_num(&bounds, 3) - res_num(&bounds, 0)),
                 clean2(res_num(&bounds, 4) - res_num(&bounds, 1)), clean2(res_num(&bounds, 5) - res_num(&bounds, 2)));
        kuex_set_text(g_doc, "sizeInfo", text);
        snprintf(text, sizeof text, "x %.2f · y %.2f · z %.2f", clean2((res_num(&bounds, 0) + res_num(&bounds, 3)) / 2),
                 clean2((res_num(&bounds, 1) + res_num(&bounds, 4)) / 2),
                 clean2((res_num(&bounds, 2) + res_num(&bounds, 5)) / 2));
        kuex_set_text(g_doc, "centerInfo", text);
    } else {
        kuex_set_text(g_doc, "sizeInfo", "—");
        kuex_set_text(g_doc, "centerInfo", "—");
    }

    call_view("getCameraInfo", NULL, 0, 12, &camera);
    if (camera.count >= 3) {
        snprintf(text, sizeof text, "eye (%.2f, %.2f, %.2f)", clean2(res_num(&camera, 0)), clean2(res_num(&camera, 1)),
                 clean2(res_num(&camera, 2)));
        kuex_set_text(g_doc, "cameraInfo", text);
    }
}

/* Load：先 loadGltf 新模型，成功了才 destroyAsset 旧的；Path 为空串时不调 loadGltf（当作失败）。 */
static void load(void) {
    char* raw = control_text("modelPath");
    char* typed = raw ? trimmed_copy(raw) : NULL;
    long long handle = 0;
    free(raw);
    if (!typed) return;
    if (typed[0] != '\0') {
        char* full = resolve_path(typed);
        if (full) {
            KuiCExtensionValue arg = ext_str(full);
            KxResults result;
            call_view("loadGltf", &arg, 1, 1, &result);
            handle = res_int(&result, 0);
            free(full);
        }
    }
    if (!handle) {
        set_msg_named("Could not load ", typed, " (loadGltf returned 0).");
        free(typed);
        refresh();
        return;
    }
    if (g_asset) {
        KxResults ignored;
        call_handle("destroyAsset", g_asset, 1, &ignored);
    }
    g_asset = handle;
    free(g_loaded_path);
    g_loaded_path = copy_string(typed);
    apply_transform();
    {
        char tail[KX_NUM_CAP + 16];
        snprintf(tail, sizeof tail, " as asset %lld.", handle);
        set_msg_named("Loaded ", typed, tail);
    }
    free(typed);
    refresh();
}

static void unload(void) {
    KxResults ignored;
    char text[KX_LINE_CAP];
    if (!g_asset) {
        kuex_set_text(g_doc, "msg", "No model is loaded.");
        refresh();
        return;
    }
    call_handle("destroyAsset", g_asset, 1, &ignored);
    snprintf(text, sizeof text, "Unloaded asset %lld.", g_asset);
    kuex_set_text(g_doc, "msg", text);
    g_asset = 0;
    refresh();
}

/* 用读回的包围盒把相机对准模型。 */
static void frame_model(void) {
    KxResults b;
    double cx, cy, cz, sx, sy, sz, radius, distance, len;
    const double dx = 0.5, dy = 0.35, dz = 0.8;
    double look_at[6];
    if (g_asset) call_handle("getAssetBounds", g_asset, 6, &b);
    else memset(&b, 0, sizeof b);
    if (b.count < 6) {
        kuex_set_text(g_doc, "msg", "Nothing to frame.");
        return;
    }
    cx = (res_num(&b, 0) + res_num(&b, 3)) / 2;
    cy = (res_num(&b, 1) + res_num(&b, 4)) / 2;
    cz = (res_num(&b, 2) + res_num(&b, 5)) / 2;
    sx = res_num(&b, 3) - res_num(&b, 0);
    sy = res_num(&b, 4) - res_num(&b, 1);
    sz = res_num(&b, 5) - res_num(&b, 2);
    radius = 0.5 * sqrt(sx * sx + sy * sy + sz * sz);
    distance = radius / sin(25.0 * k_pi / 180.0) * 1.1;
    len = sqrt(dx * dx + dy * dy + dz * dz);
    look_at[0] = cx + dx / len * distance;
    look_at[1] = cy + dy / len * distance;
    look_at[2] = cz + dz / len * distance;
    look_at[3] = cx;
    look_at[4] = cy;
    look_at[5] = cz;
    call_numbers("setCameraLookAt", look_at, 6);
    kuex_set_text(g_doc, "msg", "Camera framed on the model.");
    refresh();
}

static void reset_placement(void) {
    kuex_set_value(g_doc, "yaw", "0");
    kuex_set_value(g_doc, "scale", "4");
    kuex_set_value(g_doc, "offset", "0");
    show_values();
    apply_transform();
    refresh();
}

static void on_load(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    load();
}

static void on_unload(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    unload();
}

static void on_frame(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    frame_model();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset_placement();
}

static void on_slider(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_transform();
    refresh();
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
    static const char* const slider_ids[3] = {"yaw", "scale", "offset"};
    KuiElement* view;
    int loaded = 0;
    size_t i;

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

    /* 模型随示例分发、与页面同目录：按条目 id 相对 assets 找到它，去掉文件名就是页面所在目录。 */
    g_base_dir[0] = '\0';
    {
        char found[KX_PATH_CAP];
        if (kui_c_example_find_asset(KX_ENTRY_ID "/stylized_tank.glb", found, sizeof found)) {
            size_t length = strlen(found);
            while (length > 0 && found[length - 1] != '/' && found[length - 1] != '\\') --length;
            if (length > 0) --length; /* 连同最后一个分隔符一起去掉 */
            found[length] = '\0';
            snprintf(g_base_dir, sizeof g_base_dir, "%s", found);
        }
    }

    /* 搭场景：相机、夜空、一盏方向光。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {7.0, 4.5, 9.0, 0.0, 1.5, 0.3};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
    }
    show_values();
    load();

    if (kuex_on(g_doc, "load", "click", on_load, NULL)) return 1;
    if (kuex_on(g_doc, "unload", "click", on_unload, NULL)) return 1;
    if (kuex_on(g_doc, "frame", "click", on_frame, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    for (i = 0; i < 3; ++i) {
        if (kuex_on(g_doc, slider_ids[i], "input", on_slider, NULL)) return 1;
    }
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_17_model_loading",
    "KUI — Model Loading",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/17_model_loading/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
