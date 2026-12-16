/* native/3d_engine/22_instancing (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 同一片「列 x 行」个盒子两种画法对照（一个实例批 / 每个盒子一个实体），宿主逐帧给每个盒子写同一份波浪高度。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 5, 6.5) 看 (0, -0.4, 0)，竖直视角 45 度；暗色天空、一盏方向光（关掉阴影，两种画法的画面才逐像素可比）、
 *          灰色地面（createBox 缩放 (8, 0.1, 8)，顶面 y = -0.9）。
 *   盒子   第 k 个盒子（k = 行 x 列数 + 列）放在 x = (列 - (列数 - 1) / 2) x Spacing、z = (行 - (行数 - 1) / 2) x Spacing，缩放 0.42，不旋转；
 *          高度 y = Amplitude x sin(2π x 0.5 Hz x t - 0.8 x (列 + 行))，t = 帧号 / 60 秒。
 *          One instanced batch：createInstancedBoxes 建一个实例批（批实体在原点），每一帧对每个实例 setInstanceTransform（相对批实体的局部变换）；
 *          Separate boxes：每个盒子 createBox 一个实体，每一帧对每个实体 setEntityTransform（世界变换，数值与批模式的局部变换相同）。
 *          Columns / Rows / Spacing / Draw as 任何一项变了就销毁旧的、按新参数重建，再写一次当前帧的高度。
 *   帧循环 归宿主：16 毫秒的定时器，Play 时每一拍帧号加 1；Step / Step x10 精确走 1 / 10 帧；Reset 回到第 0 帧、暂停、控件回到初始。
 *   读数   全部向扩展现读：Batch = getEntityKind + getInstanceInfo 的实例数与设备上限（独立模式写实体个数）；Bounds = 批的 getEntityBounds
 *          （独立模式是各盒子 getEntityBounds 的并集）的宽 / 深 / 高度范围；Heights = 第一个与最后一个盒子的 y（批模式 getInstanceTransform，
 *          独立模式 getEntityTransform）；Renderables = getSceneStats 的渲染实体数；Boxes = 列数 x 行数；Wave frame 是宿主推过的帧数。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_FRAME_MS 16
#define KX_NUM_CAP 32
#define KX_TEXT_CAP 128
#define KX_LINE_CAP 192
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16
#define KX_MAX_BOXES 1024

static const double k_pi = 3.14159265358979323846;
static const double k_scale = 0.42;
static const double k_colour[3] = {0.25, 0.55, 0.95};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    char text[KX_TEXT_CAP];
} KxResults;

static KuiDocument* g_doc;
static int g_batch_mode = 1;
static long long g_batch;                /* 批模式：实例批实体（0 = 没建成） */
static long long g_boxes[KX_MAX_BOXES];  /* 独立模式：每个盒子一个实体 */
static int g_box_count;
static int g_cols = 8;
static int g_rows = 8;
static double g_spacing = 0.7;
static int g_frame;
static int g_running = 1;

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

/* 控件当前值当浮点数读（atof 语义，取不到是 0）。 */
static double slider_value(const char* id) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, id, value, sizeof value);
    return atof(value);
}

/* 滑块值 -> 物理量：Spacing = 值 x 0.1 米，Amplitude = 值 x 0.1 米。 */
static double amplitude(void) { return slider_value("amp") * 0.1; }

static int mode_is_batch(void) {
    char value[KX_NUM_CAP];
    kuex_get_value(g_doc, "mode", value, sizeof value);
    return strcmp(value, "batch") == 0;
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

static void show_values(void) {
    char text[KX_LINE_CAP];
    snprintf(text, sizeof text, "%d", (int)slider_value("cols"));
    kuex_set_text(g_doc, "colsVal", text);
    snprintf(text, sizeof text, "%d", (int)slider_value("rows"));
    kuex_set_text(g_doc, "rowsVal", text);
    snprintf(text, sizeof text, "%.2f m", slider_value("spacing") * 0.1);
    kuex_set_text(g_doc, "spacingVal", text);
    snprintf(text, sizeof text, "%.2f m", amplitude());
    kuex_set_text(g_doc, "ampVal", text);
}

/* 第 k 个盒子当前帧的位置。 */
static void box_position(int k, double amp, double out[3]) {
    const int col = k % g_cols;
    const int row = k / g_cols;
    const double t = g_frame / 60.0;
    out[0] = (col - (g_cols - 1) / 2.0) * g_spacing;
    out[1] = amp * sin(2.0 * k_pi * 0.5 * t - 0.8 * (col + row));
    out[2] = (row - (g_rows - 1) / 2.0) * g_spacing;
}

/* 位置 p、不旋转、缩放 0.42：写进 args 的 10 个值。 */
static void fill_pose(KuiCExtensionValue* args, const double p[3]) {
    args[0] = ext_num(p[0]);
    args[1] = ext_num(p[1]);
    args[2] = ext_num(p[2]);
    args[3] = ext_num(0.0);
    args[4] = ext_num(0.0);
    args[5] = ext_num(0.0);
    args[6] = ext_num(1.0);
    args[7] = ext_num(k_scale);
    args[8] = ext_num(k_scale);
    args[9] = ext_num(k_scale);
}

/* 按当前帧号与振幅把每个盒子摆好（批模式写实例、独立模式写实体）。 */
static void apply_wave(void) {
    const int n = g_cols * g_rows;
    const double amp = amplitude();
    int k;
    for (k = 0; k < n; ++k) {
        double p[3];
        KuiCExtensionValue args[KX_MAX_ARGS];
        KxResults ignored;
        box_position(k, amp, p);
        if (g_batch_mode) {
            if (!g_batch) return;
            args[0] = ext_int(g_batch);
            args[1] = ext_int(k);
            fill_pose(args + 2, p);
            call_view("setInstanceTransform", args, 12, 1, &ignored);
        } else if (k < g_box_count) {
            args[0] = ext_int(g_boxes[k]);
            fill_pose(args + 1, p);
            call_view("setEntityTransform", args, 11, 1, &ignored);
        }
    }
}

static void destroy_entity(long long id) {
    KxResults ignored;
    call_handle("destroyEntity", id, KX_DEFAULT_RESULTS, &ignored);
}

static void destroy_all(void) {
    int i;
    if (g_batch) destroy_entity(g_batch);
    g_batch = 0;
    for (i = 0; i < g_box_count; ++i) destroy_entity(g_boxes[i]);
    g_box_count = 0;
}

/* 销毁旧的、按控件上的列数 / 行数 / 间距 / 画法重建，再写一次当前帧的高度。 */
static void rebuild(void) {
    destroy_all();
    g_batch_mode = mode_is_batch();
    g_cols = (int)slider_value("cols");
    g_rows = (int)slider_value("rows");
    g_spacing = slider_value("spacing") * 0.1;
    if (g_batch_mode) {
        KuiCExtensionValue args[6];
        KxResults created;
        args[0] = ext_int(g_cols);
        args[1] = ext_int(g_rows);
        args[2] = ext_num(g_spacing);
        args[3] = ext_num(k_colour[0]);
        args[4] = ext_num(k_colour[1]);
        args[5] = ext_num(k_colour[2]);
        call_view("createInstancedBoxes", args, 6, 1, &created);
        g_batch = created.count ? created.integer[0] : 0;
    } else {
        int k;
        for (k = 0; k < g_cols * g_rows && g_box_count < KX_MAX_BOXES; ++k) {
            g_boxes[g_box_count++] = call_id_numbers("createBox", k_colour, 3);
        }
    }
    apply_wave();
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    const int n = g_cols * g_rows;
    KxResults stats;
    char text[KX_LINE_CAP];
    double lo[3] = {0.0, 0.0, 0.0};
    double hi[3] = {0.0, 0.0, 0.0};
    double first = 0.0;
    double last = 0.0;
    int i;

    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%d", n);
    kuex_set_text(g_doc, "boxes", text);
    snprintf(text, sizeof text, "%d", (int)res_int(&stats, 0));
    kuex_set_text(g_doc, "renderables", text);
    snprintf(text, sizeof text, "%d", g_frame);
    kuex_set_text(g_doc, "frame", text);

    if (g_batch_mode) {
        KxResults kind, info, b, transform;
        KuiCExtensionValue args[2];
        if (!g_batch) {
            kuex_set_text(g_doc, "batchInfo", "createInstancedBoxes refused this size");
            return;
        }
        call_handle("getEntityKind", g_batch, 1, &kind);
        call_handle("getInstanceInfo", g_batch, 2, &info);
        snprintf(text, sizeof text, "%s · %d instances · limit %d", kind.text, (int)res_int(&info, 0),
                 (int)res_int(&info, 1));
        kuex_set_text(g_doc, "batchInfo", text);
        call_handle("getEntityBounds", g_batch, 6, &b);
        for (i = 0; i < 3; ++i) {
            lo[i] = res_num(&b, (size_t)i);
            hi[i] = res_num(&b, (size_t)i + 3);
        }
        args[0] = ext_int(g_batch);
        args[1] = ext_int(0);
        call_view("getInstanceTransform", args, 2, 10, &transform);
        first = res_num(&transform, 1);
        args[1] = ext_int(n - 1);
        call_view("getInstanceTransform", args, 2, 10, &transform);
        last = res_num(&transform, 1);
    } else {
        int k;
        snprintf(text, sizeof text, "separate · %d box entities", g_box_count);
        kuex_set_text(g_doc, "batchInfo", text);
        for (k = 0; k < g_box_count; ++k) {
            KxResults b;
            call_handle("getEntityBounds", g_boxes[k], 6, &b);
            for (i = 0; i < 3; ++i) {
                const double bl = res_num(&b, (size_t)i);
                const double bh = res_num(&b, (size_t)i + 3);
                lo[i] = k == 0 ? bl : (lo[i] < bl ? lo[i] : bl);
                hi[i] = k == 0 ? bh : (hi[i] > bh ? hi[i] : bh);
            }
        }
        if (g_box_count > 0) {
            KxResults transform;
            call_handle("getEntityTransform", g_boxes[0], 10, &transform);
            first = res_num(&transform, 1);
            call_handle("getEntityTransform", g_boxes[g_box_count - 1], 10, &transform);
            last = res_num(&transform, 1);
        }
    }
    snprintf(text, sizeof text, "w %.2f · d %.2f · y %.2f to %.2f", hi[0] - lo[0], hi[2] - lo[2], clean2(lo[1]),
             clean2(hi[1]));
    kuex_set_text(g_doc, "boundsInfo", text);
    snprintf(text, sizeof text, "#0 y %.2f · #%d y %.2f", clean2(first), n - 1, clean2(last));
    kuex_set_text(g_doc, "heightInfo", text);
}

static void set_running(int running) {
    g_running = running;
    kuex_set_text(g_doc, "play", running ? "Pause" : "Play");
}

static void advance(int frames) {
    g_frame += frames;
    apply_wave();
    refresh();
}

static void reset(void) {
    kuex_set_value(g_doc, "mode", "batch");
    kuex_set_value(g_doc, "cols", "8");
    kuex_set_value(g_doc, "rows", "8");
    kuex_set_value(g_doc, "spacing", "7");
    kuex_set_value(g_doc, "amp", "3");
    g_frame = 0;
    set_running(0);
    show_values();
    rebuild();
    refresh();
}

static void on_mode(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    rebuild();
    refresh();
}

/* Columns / Rows / Spacing：改动后刷新标签、重建、再读回。 */
static void on_layout(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    rebuild();
    refresh();
}

/* Amplitude：只刷新标签并重新摆一次，不重建。 */
static void on_amp(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_wave();
    refresh();
}

static void on_play(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
}

static void on_step1(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    advance(1);
}

static void on_step10(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    advance(10);
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
}

static void on_frame_tick(void* user_data) {
    (void)user_data;
    if (g_running) advance(1);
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
    static const char* const layout_ids[3] = {"cols", "rows", "spacing"};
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

    /* 搭场景：相机、暗色天空、一盏方向光（阴影关）、灰色地面。 */
    {
        const double projection[3] = {45.0, 0.1, 100.0};
        const double look_at[6] = {0.0, 5.0, 6.5, 0.0, -0.4, 0.0};
        const double sky[3] = {0.04, 0.06, 0.11};
        const double sun[7] = {1.0, 0.96, 0.9, 80000.0, -0.4, -1.0, -0.5};
        const double ground_colour[3] = {0.30, 0.32, 0.36};
        const double identity[4] = {0.0, 0.0, 0.0, 1.0};
        KuiCExtensionValue shadows_off[1];
        KxResults ignored;
        long long ground;
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        shadows_off[0] = ext_flag(0);
        call_view("setShadowsEnabled", shadows_off, 1, KX_DEFAULT_RESULTS, &ignored);
        ground = call_id_numbers("createBox", ground_colour, 3);
        set_transform(ground, 0.0, -0.95, 0.0, identity, 8.0, 0.1, 8.0);
    }
    show_values();
    rebuild();
    set_running(1);
    refresh();

    if (kuex_on(g_doc, "mode", "change", on_mode, NULL)) return 1;
    for (i = 0; i < 3; ++i) {
        if (kuex_on(g_doc, layout_ids[i], "input", on_layout, NULL)) return 1;
    }
    if (kuex_on(g_doc, "amp", "input", on_amp, NULL)) return 1;
    if (kuex_on(g_doc, "play", "click", on_play, NULL)) return 1;
    if (kuex_on(g_doc, "step1", "click", on_step1, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kui_platform_set_interval(on_frame_tick, NULL, KX_FRAME_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_22_instancing",
    "KUI — Instancing",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/22_instancing/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
