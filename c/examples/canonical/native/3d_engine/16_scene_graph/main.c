/* native/3d_engine/16_scene_graph (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 三个节点 Root（蓝球）→ Arm（橙盒）→ Tip（绿球）组成父子层级，世界位置由整条链的局部变换一路累乘得到。运行器在页面加载前先把可执行文件目录里的
 * kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 1, 10) 看 (0, 0, 0)、夜空、一盏方向光，没有地面。三个渲染实体：Root（createSphere，局部位置 (-2, 0, 0)，绕 Z 转 Root angle，缩放 1）、
 *          Arm（createBox，局部位置 (1.8, 0, 0)，绕 Z 转 Arm bend，缩放 1）、Tip（createSphere，局部位置 (Tip offset, 0, 0)，缩放 0.6）；
 *          父子关系用 setEntityParent：开局 Arm 挂在 Root 下、Tip 挂在 Arm 下。局部变换用 setEntityTransform 设（它设的是相对父节点的局部变换）。
 *   层级   三个下拉各改一个节点的父节点（Root under: 无 / Tip；Arm under: Root / 无；Tip under: Arm / Root / 无）：局部变换不变，
 *          所以换了父节点它的世界位置就跳到新地方。Root 挂到自己的后代 Tip 下面会成环，扩展拒绝（setEntityParent 返回 false）：
 *          下拉退回原值，Hierarchy 卡片里的提示写明被拒绝。
 *   读数   全部向扩展现读（每 250 ms 与每次改动后）：Nodes = getSceneStats 的渲染实体数，Roots = 父节点为 0 的节点数（getEntityParent），
 *          Depth = 沿 getEntityParent 一路上溯得到的最长链；Root / Arm / Tip 三行 = 父节点（getEntityParent）、子节点数（getEntityChildCount）、
 *          世界位置（getEntityTransform 读回的平移）。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_REFRESH_MS 250
#define KX_NUM_CAP 32
#define KX_LINE_CAP 256
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_pi = 3.14159265358979323846;
static const char* const k_names[3] = {"Root", "Arm", "Tip"};
static const char* const k_info_ids[3] = {"rootInfo", "armInfo", "tipInfo"};
static const char* const k_select_ids[3] = {"rootParent", "armParent", "tipParent"};
static const int k_child_index[3] = {0, 1, 2};

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」「布尔」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    int flag[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_node[3];        /* 0 Root、1 Arm、2 Tip */
static char g_chosen[3][KX_NUM_CAP]; /* 三个下拉当前生效的值 */

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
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

/* 绕 +Z 转 angle 弧度的四元数（x y z w）。 */
static void axis_angle_z(double angle, double out[4]) {
    out[0] = 0.0;
    out[1] = 0.0;
    out[2] = sin(angle * 0.5);
    out[3] = cos(angle * 0.5);
}

/* setEntityParent(child, parent)：成功是 1，成环被拒绝（或调用失败）是 0；parent 为 0 表示摘到场景根。 */
static int set_parent(long long child, long long parent, size_t result_cap) {
    KuiCExtensionValue args[2];
    KxResults ok;
    args[0] = ext_int(child);
    args[1] = ext_int(parent);
    call_view("setEntityParent", args, 2, result_cap, &ok);
    return ok.count > 0 && ok.flag[0];
}

/* 滑块值 -> 局部变换：Root angle = 值 x 15 度，Arm bend = 值 x 15 度，Tip offset = 值 x 0.5 米。 */
static double root_deg(void) { return slider_value("rootAngle") * 15.0; }
static double arm_deg(void) { return slider_value("armBend") * 15.0; }
static double tip_offset(void) { return slider_value("tipOffset") * 0.5; }

static void show_values(void) {
    char text[KX_NUM_CAP];
    snprintf(text, sizeof text, "%.0f°", root_deg());
    kuex_set_text(g_doc, "rootAngleVal", text);
    snprintf(text, sizeof text, "%.0f°", arm_deg());
    kuex_set_text(g_doc, "armBendVal", text);
    snprintf(text, sizeof text, "%.1f m", tip_offset());
    kuex_set_text(g_doc, "tipOffsetVal", text);
}

/* 三个节点的局部变换（相对各自的父节点）。 */
static void apply_locals(void) {
    static const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    double q[4];
    axis_angle_z(root_deg() * k_pi / 180.0, q);
    set_transform(g_node[0], -2.0, 0.0, 0.0, q, 1.0, 1.0, 1.0);
    axis_angle_z(arm_deg() * k_pi / 180.0, q);
    set_transform(g_node[1], 1.8, 0.0, 0.0, q, 1.0, 1.0, 1.0);
    set_transform(g_node[2], tip_offset(), 0.0, 0.0, identity, 0.6, 0.6, 0.6);
}

/* 实体 id 的父节点 id（0 = 没有父节点）。 */
static long long parent_of_id(long long id) {
    KxResults result;
    call_handle("getEntityParent", id, 1, &result);
    return res_int(&result, 0);
}

/* 实体 id 对应的节点下标（0 Root、1 Arm、2 Tip），不是这三个节点是 -1。 */
static int index_of_node(long long id) {
    int i;
    for (i = 0; i < 3; ++i) {
        if (g_node[i] == id) return i;
    }
    return -1;
}

/* 把扩展里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults stats;
    char text[KX_LINE_CAP];
    int roots = 0, depth = 0;
    int n;

    call_view("getSceneStats", NULL, 0, 8, &stats);
    for (n = 0; n < 3; ++n) {
        KxResults children, world;
        const long long parent = parent_of_id(g_node[n]);
        long long p;
        int d = 1;
        int pi;
        for (p = parent; p != 0 && d < 8; p = parent_of_id(p)) ++d;
        if (parent == 0) ++roots;
        if (d > depth) depth = d;
        pi = index_of_node(parent);
        call_handle("getEntityChildCount", g_node[n], 1, &children);
        call_handle("getEntityTransform", g_node[n], 10, &world);
        if (world.count >= 3) {
            snprintf(text, sizeof text, "parent %s · children %d · x %.2f · y %.2f", pi >= 0 ? k_names[pi] : "—",
                     (int)res_int(&children, 0), clean2(res_num(&world, 0)), clean2(res_num(&world, 1)));
            kuex_set_text(g_doc, k_info_ids[n], text);
        }
    }
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "nodes", text);
    snprintf(text, sizeof text, "%d", roots);
    kuex_set_text(g_doc, "roots", text);
    snprintf(text, sizeof text, "%d", depth);
    kuex_set_text(g_doc, "depth", text);
}

/* 下拉选项 -> 父节点下标（-1 = 无）。 */
static int parent_index(const char* which) {
    if (strcmp(which, "root") == 0) return 0;
    if (strcmp(which, "arm") == 0) return 1;
    if (strcmp(which, "tip") == 0) return 2;
    return -1;
}

/* 下拉改了：按当前选中值给 child 换父节点；成功就记下，成环被拒绝就把下拉退回原值。 */
static void attach(int child, const char* select_id) {
    char which[KX_NUM_CAP];
    char text[KX_LINE_CAP];
    int p;
    kuex_get_value(g_doc, select_id, which, sizeof which);
    p = parent_index(which);
    if (set_parent(g_node[child], p >= 0 ? g_node[p] : 0, 1)) {
        snprintf(g_chosen[child], sizeof g_chosen[child], "%s", which);
        if (p >= 0) snprintf(text, sizeof text, "%s is now a child of %s.", k_names[child], k_names[p]);
        else snprintf(text, sizeof text, "%s is now a scene root.", k_names[child]);
        kuex_set_text(g_doc, "msg", text);
    } else {
        kuex_set_value(g_doc, select_id, g_chosen[child]);
        snprintf(text, sizeof text, "Rejected: %s under %s would make a cycle.", k_names[child],
                 k_names[p >= 0 ? p : 0]);
        kuex_set_text(g_doc, "msg", text);
    }
    refresh();
}

/* 开局与 Reset 共用：控件回到初始值、层级回到 Root → Arm → Tip、局部变换重摆。 */
static void defaults(void) {
    kuex_set_value(g_doc, "rootAngle", "0");
    kuex_set_value(g_doc, "armBend", "2");
    kuex_set_value(g_doc, "tipOffset", "4");
    kuex_set_value(g_doc, "rootParent", "none");
    kuex_set_value(g_doc, "armParent", "root");
    kuex_set_value(g_doc, "tipParent", "arm");
    snprintf(g_chosen[0], sizeof g_chosen[0], "%s", "none");
    snprintf(g_chosen[1], sizeof g_chosen[1], "%s", "root");
    snprintf(g_chosen[2], sizeof g_chosen[2], "%s", "arm");
    set_parent(g_node[0], 0, KX_DEFAULT_RESULTS);
    set_parent(g_node[1], g_node[0], KX_DEFAULT_RESULTS);
    set_parent(g_node[2], g_node[1], KX_DEFAULT_RESULTS);
    show_values();
    apply_locals();
    kuex_set_text(g_doc, "msg", "Chain: Root, Arm, Tip.");
    refresh();
}

static void on_slider(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_values();
    apply_locals();
    refresh();
}

static void on_parent(KuiEvent* event, void* user_data) {
    const int child = *(const int*)user_data;
    (void)event;
    attach(child, k_select_ids[child]);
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
    static const char* const slider_ids[3] = {"rootAngle", "armBend", "tipOffset"};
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

    /* 搭场景：相机、夜空、一盏方向光，再依次建 Root 球、Arm 盒、Tip 球。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 1.0, 10.0, 0.0, 0.0, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double root_colour[3] = {0.18, 0.48, 0.95};
        const double arm_colour[3] = {0.98, 0.58, 0.16};
        const double tip_colour[3] = {0.22, 0.78, 0.42};
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
        g_node[0] = call_id_numbers("createSphere", root_colour, 3);
        g_node[1] = call_id_numbers("createBox", arm_colour, 3);
        g_node[2] = call_id_numbers("createSphere", tip_colour, 3);
    }
    defaults();

    for (i = 0; i < 3; ++i) {
        if (kuex_on(g_doc, slider_ids[i], "input", on_slider, NULL)) return 1;
        if (kuex_on(g_doc, k_select_ids[i], "change", on_parent, (void*)&k_child_index[i])) return 1;
    }
    if (kuex_on(g_doc, "reset", "click", on_reset, NULL)) return 1;
    if (kui_platform_set_interval(on_refresh_tick, NULL, KX_REFRESH_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_16_scene_graph",
    "KUI — Scene Graph",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/16_scene_graph/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
