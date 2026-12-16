/* native/3d_engine/09_particles (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * CPU 粒子发射器。扩展没有粒子系统，所以宿主维护一个 150 个小球的对象池（createSphere），每个粒子是池里的一个球：
 * 出生 = 设颜色 + 写位置 + addToScene，死亡 = removeFromScene 回收。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (4.4, 2.6, 5.4) 看 (0, 0.2, 0)、夜空、一盏方向光、平台（createBox 缩放 7.4 x 0.18 x 7.4，y = -0.82）、发射器
 *          （createCylinder，y = -0.58）、150 个粒子球（缩放 0.3，出生前都摘出场景）。
 *   模拟   固定步长 dt = 1/60 秒。一步 = 先推进活着的粒子（vy -= g x dt；位置 += v x dt；年龄 + 1 步），年龄满了（Lifetime x 60 步）
 *          或高度落到 -0.58（粒子球落在平台上）就回收；再按发射率出生新粒子（整数累加：每步 acc += Rate，acc >= 60 就出生一个并减 60）。
 *          运行时按单调时钟经过的时间攒够 1/60 秒就走一步（每个 33 ms 的 tick 最多 5 步）；暂停后 Step / Step x10 精确走 1 / 10 步。
 *   出生   第 k 个粒子（k 从 0 起，Clear 归零）：位置 (0, -0.4, 0)；水平方向角 = k x 2.399963229728653（黄金角），
 *          水平速度 = 2 x (0.3 + 0.7 x frac(k x 0.6180339887))，竖直速度 = Speed x (0.8 + 0.2 x frac(k x 0.3819660113))；
 *          颜色按 k % 6 轮换；总是占池里编号最小的空槽。Burst 一次出生 24 个；Emit continuously 关掉后只有 Burst 出生粒子。
 *   读数   Alive 是宿主的活粒子数，In scene 是向扩展读回的真实数目（getSceneStats，应该恒等于 Alive + 2），Frames 是 getSceneStats 的第 7 个值，
 *          Oldest 是最老的活粒子在扩展里的世界位置（getEntityTransform，两位小数且不出现 -0.00）；Time / Totals 是宿主的步数与出生 / 回收累计。
 *   扩展没装上（或页面没有 #view3d）时，#state 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 33
#define KX_POOL 150
#define KX_MAX_STEPS_PER_TICK 5
#define KX_NUM_CAP 64
#define KX_TEXT_CAP 160
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

static const double k_dt = 1.0 / 60.0;
static const double k_floor_y = -0.58;

static const double k_palette[6][3] = {{0.18, 0.82, 1.00}, {0.28, 0.58, 1.00}, {0.58, 0.38, 1.00},
                                       {0.94, 0.34, 0.82}, {1.00, 0.54, 0.24}, {0.98, 0.82, 0.28}};

typedef struct {
    int alive;
    long long index; /* 出生序号 */
    int age_steps;
    double x, y, z, vx, vy, vz;
} KxParticle;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」存。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
} KxResults;

static KuiDocument* g_doc;
static long long g_ids[KX_POOL];
static KxParticle g_pool[KX_POOL];
static long long g_spawned; /* 下一个出生序号 */
static long long g_recycled;
static long long g_steps;
static int g_emit_acc;
static int g_running = 1;
static double g_accum;
static double g_last_ms; /* 上一个 tick 的单调时钟读数（毫秒） */

/* 平台的单调时钟（毫秒；读不到时给 0）。 */
static double now_ms(void) {
    double now = 0.0;
    if (kui_platform_now(&now) != KUI_OK) return 0.0;
    return now;
}

/* 滑块当前值（atof 语义，取不到是 0）。 */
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

static double frac(double v) {
    return v - floor(v);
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

/* 只带一个实体编号的调用（addToScene / removeFromScene）。 */
static void call_entity(const char* method, long long entity) {
    KuiCExtensionValue arg = ext_int(entity);
    KxResults ignored;
    call_view(method, &arg, 1, KX_DEFAULT_RESULTS, &ignored);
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

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* 把一个粒子球的位置（缩放 0.3）写给扩展。 */
static void write_transform(int slot) {
    const KxParticle* p = &g_pool[slot];
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    set_transform(g_ids[slot], p->x, p->y, p->z, identity, 0.3, 0.3, 0.3);
}

/* 在池里编号最小的空槽出生一个粒子；池满了就不出生（也不占序号）。 */
static void spawn(void) {
    KuiCExtensionValue args[6];
    KxResults ignored;
    const double* c;
    KxParticle* p;
    long long k;
    double theta;
    double horizontal;
    int slot = -1;
    int i;
    for (i = 0; i < KX_POOL; ++i) {
        if (!g_pool[i].alive) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return;
    k = g_spawned++;
    p = &g_pool[slot];
    theta = (double)k * 2.399963229728653;
    horizontal = 2.0 * (0.3 + 0.7 * frac((double)k * 0.6180339887));
    p->alive = 1;
    p->index = k;
    p->age_steps = 0;
    p->x = 0.0;
    p->y = -0.4;
    p->z = 0.0;
    p->vx = horizontal * cos(theta);
    p->vz = horizontal * sin(theta);
    p->vy = slider_value("speed") * (0.8 + 0.2 * frac((double)k * 0.3819660113));
    c = k_palette[k % 6];
    args[0] = ext_int(g_ids[slot]);
    args[1] = ext_num(c[0]);
    args[2] = ext_num(c[1]);
    args[3] = ext_num(c[2]);
    args[4] = ext_num(0.0);
    args[5] = ext_num(0.4);
    call_view("setMaterialProperties", args, 6, KX_DEFAULT_RESULTS, &ignored);
    write_transform(slot);
    call_entity("addToScene", g_ids[slot]);
}

static void kill_particle(int slot) {
    g_pool[slot].alive = 0;
    ++g_recycled;
    call_entity("removeFromScene", g_ids[slot]);
}

/* 固定步长走一步：先推进活着的粒子，再出生新的。 */
static void step_once(void) {
    const double gravity = slider_value("gravity");
    const int life_steps = (int)lround(slider_value("life") * 60.0);
    int i;
    for (i = 0; i < KX_POOL; ++i) {
        KxParticle* p = &g_pool[i];
        if (!p->alive) continue;
        p->vy -= gravity * k_dt;
        p->x += p->vx * k_dt;
        p->y += p->vy * k_dt;
        p->z += p->vz * k_dt;
        ++p->age_steps;
        if (p->age_steps >= life_steps || p->y <= k_floor_y) kill_particle(i);
        else write_transform(i);
    }
    if (control_checked("emit")) {
        g_emit_acc += (int)slider_value("rate");
        while (g_emit_acc >= 60) {
            g_emit_acc -= 60;
            spawn();
        }
    }
    ++g_steps;
}

/* 把宿主的模拟状态与扩展读回的场景状态写到页面上。 */
static void refresh(void) {
    KxResults stats;
    char text[KX_TEXT_CAP];
    int alive = 0;
    int oldest = -1;
    int i;
    call_view("getSceneStats", NULL, 0, 8, &stats);
    for (i = 0; i < KX_POOL; ++i) {
        if (!g_pool[i].alive) continue;
        ++alive;
        if (oldest < 0 || g_pool[i].index < g_pool[oldest].index) oldest = i;
    }
    snprintf(text, sizeof text, "%d", alive);
    kuex_set_text(g_doc, "alive", text);
    snprintf(text, sizeof text, "%lld", stats.count > 1 ? stats.integer[1] : 0LL);
    kuex_set_text(g_doc, "inScene", text);
    snprintf(text, sizeof text, "%lld", stats.count > 7 ? stats.integer[7] : 0LL);
    kuex_set_text(g_doc, "frames", text);
    snprintf(text, sizeof text, "%.2f s · %lld steps", (double)g_steps / 60.0, g_steps);
    kuex_set_text(g_doc, "timeInfo", text);
    snprintf(text, sizeof text, "emitted %lld · recycled %lld", g_spawned, g_recycled);
    kuex_set_text(g_doc, "totals", text);
    if (oldest < 0) {
        kuex_set_text(g_doc, "oldest", "—");
    } else {
        KuiCExtensionValue arg = ext_int(g_ids[oldest]);
        KxResults xf;
        call_view("getEntityTransform", &arg, 1, 10, &xf);
        if (xf.count >= 10) {
            snprintf(text, sizeof text, "#%lld · age %.2f s · %.2f, %.2f, %.2f", g_pool[oldest].index,
                     g_pool[oldest].age_steps / 60.0, clean2(xf.number[0]), clean2(xf.number[1]), clean2(xf.number[2]));
            kuex_set_text(g_doc, "oldest", text);
        }
    }
    snprintf(text, sizeof text, "%.0f/s", slider_value("rate"));
    kuex_set_text(g_doc, "rateVal", text);
    snprintf(text, sizeof text, "%.1f s", slider_value("life"));
    kuex_set_text(g_doc, "lifeVal", text);
    snprintf(text, sizeof text, "%.0f", slider_value("speed"));
    kuex_set_text(g_doc, "speedVal", text);
    snprintf(text, sizeof text, "%.0f", slider_value("gravity"));
    kuex_set_text(g_doc, "gravityVal", text);
}

/* Pause / Play：重置计时，切换按钮与状态标签，暂停时 Step / Step x10 才可用。 */
static void set_running(int running) {
    g_running = running;
    g_accum = 0.0;
    g_last_ms = now_ms();
    kuex_set_text(g_doc, "toggle", running ? "Pause" : "Play");
    kuex_set_text(g_doc, "state", running ? "Running" : "Paused");
    kuex_set_class(g_doc, "state", running ? "kx-tag kx-tag-success" : "kx-tag kx-tag-warning");
    set_disabled("step", running);
    set_disabled("step10", running);
}

static void clear_all(void) {
    int i;
    for (i = 0; i < KX_POOL; ++i) {
        if (g_pool[i].alive) call_entity("removeFromScene", g_ids[i]);
        memset(&g_pool[i], 0, sizeof g_pool[i]);
    }
    g_spawned = g_recycled = g_steps = 0;
    g_emit_acc = 0;
}

static void on_toggle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    set_running(!g_running);
}

static void on_step(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    step_once();
    refresh();
}

static void on_step10(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < 10; ++i) step_once();
    refresh();
}

static void on_burst(KuiEvent* event, void* user_data) {
    int i;
    (void)event;
    (void)user_data;
    for (i = 0; i < 24; ++i) spawn();
    refresh();
}

static void on_clear(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    clear_all();
    refresh();
}

static void on_slider(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    refresh();
}

/* 33 ms 一次：运行中按经过的时间攒够 1/60 秒就走一步（最多 5 步），然后把读数写一遍。 */
static void on_tick(void* user_data) {
    const double now = now_ms();
    const double dt = (now - g_last_ms) / 1000.0;
    (void)user_data;
    g_last_ms = now;
    if (g_running) {
        int n = 0;
        g_accum += dt;
        while (g_accum >= k_dt && n < KX_MAX_STEPS_PER_TICK) {
            step_once();
            g_accum -= k_dt;
            ++n;
        }
        if (g_accum > k_dt) g_accum = 0.0;
    }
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
    static const char* const slider_ids[] = {"rate", "life", "speed", "gravity"};
    KuiElement* view;
    int loaded = 0;
    const double identity[4] = {0.0, 0.0, 0.0, 1.0};
    long long platform;
    long long emitter;
    size_t i;

    g_doc = host->document;

    view = kuex_by_id(g_doc, "view3d");
    if (kui_document_extension_is_loaded(g_doc, "kui-3d-view", 0, &loaded) != KUI_OK) loaded = 0;
    if (!loaded || !view) {
        if (view) kui_element_release(view);
        kuex_set_class(g_doc, "state", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "state", "Not loaded");
        return 0;
    }
    kui_element_release(view);

    /* 搭场景：相机、夜空、灯、平台、发射器、150 个粒子球（先都摘出场景）。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {4.4, 2.6, 5.4, 0.0, 0.2, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double light[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        const double slab[3] = {0.07, 0.10, 0.18};
        const double pad[3] = {0.10, 0.72, 0.96};
        const double ball[3] = {1.0, 1.0, 1.0};
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", light, 7);
        platform = create_entity("createBox", slab, 3);
        set_transform(platform, 0.0, -0.82, 0.0, identity, 7.4, 0.18, 7.4);
        emitter = create_entity("createCylinder", pad, 3);
        set_transform(emitter, 0.0, -0.58, 0.0, identity, 0.72, 0.24, 0.72);
        for (i = 0; i < KX_POOL; ++i) {
            g_ids[i] = create_entity("createSphere", ball, 3);
            call_entity("removeFromScene", g_ids[i]);
        }
    }
    g_last_ms = now_ms();
    refresh();

    if (kuex_on(g_doc, "toggle", "click", on_toggle, NULL)) return 1;
    if (kuex_on(g_doc, "step", "click", on_step, NULL)) return 1;
    if (kuex_on(g_doc, "step10", "click", on_step10, NULL)) return 1;
    if (kuex_on(g_doc, "burst", "click", on_burst, NULL)) return 1;
    if (kuex_on(g_doc, "clear", "click", on_clear, NULL)) return 1;
    for (i = 0; i < sizeof slider_ids / sizeof slider_ids[0]; ++i) {
        if (kuex_on(g_doc, slider_ids[i], "input", on_slider, NULL)) return 1;
    }
    if (kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) return 1;
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_09_particles",
    "KUI — Particles",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/09_particles/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
