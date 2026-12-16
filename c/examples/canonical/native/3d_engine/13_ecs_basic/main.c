/* native/3d_engine/13_ecs_basic (C 版)。页面是各语言共用的 page.html，宿主逻辑与 C++ 母版（同目录 main.cpp）一致：
 * 扩展 kui_ext_3d 里有一个 ECS 世界（实体 = 带版本号的句柄，组件 = 挂在实体上的数据）。
 * 运行器在页面加载前先把可执行文件目录里的 kui_ext_* 全装上（KUI_C_EXAMPLE_EXTENSIONS 标志位），所以 #view3d 解析时就是已知标签。
 *   场景   相机 (0, 2.6, 9) 看 (0, 0.9, 0)、夜空、一盏方向光；六个槽位在 x = -3.5 + 1.4 x 序号 的一排上，每个槽位一个盒子
 *          （红 / 橙 / 黄 / 绿 / 蓝 / 紫，边长 1），没有地面，所以 Boxes 恰是盒子数。
 *   实体   Spawn 在选中的空槽位上建一个 ECS 实体（ecsCreateEntity，名字 slot-N），挂 Transform（位置 = 槽位 x、高度 = 1.2 x Raise 档位（0 / 1 / 2））
 *          与 Renderable（绑定一个新建的盒子渲染实体），再 ecsStep(0) 让 RenderSync 把 Transform 写到盒子上。
 *          Destroy = ecsDestroyEntity：连带销毁 Renderable 绑定的渲染实体；Renderable 事先被摘掉的话渲染实体没人管，由宿主自己销毁。
 *   组件   Transform / Renderable 按钮挂 / 摘组件（ecsAddComponent / ecsRemoveComponent，同名组件再 Add = 覆盖）。摘掉 Renderable 后盒子留在场景里、
 *          不再被 Transform 驱动；摘掉 Transform 后 RenderSync 也跳过这个实体（要同时有 Transform 与 Renderable 才会被驱动）。
 *   读数   全部向 ECS 现读：Entities = ecsEntityCount，Matching = ecsQuery("Transform", "Renderable") 的数量、Query 一行是这些实体的名字
 *          （ecsQueryAt + ecsGetName），Boxes = getSceneStats 的渲染实体数；实体清单的名字 / 句柄（「v 版本 # 下标」）/ 组件来自 ecsGetName /
 *          ecsHasComponent；Selected 一行是 ecsGetComponent 读回的 Transform 高度与盒子的真实世界高度（getEntityTransform）；
 *          Destroyed 是最近一次销毁留下的旧句柄与 ecsIsAlive 的结果：槽位再次 Spawn 会复用下标，但版本号变大，旧句柄永远失效。
 *          每 250 ms 与每次改动后都刷新一遍。
 *   扩展没装上（或页面没有 #view3d）时，#status 显示 Not loaded（红色标签），其余什么都不接。
 *
 * 窗口、页面和 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）都来自共享运行时（examples/c/runtime）；本文件就是整个示例。 */
#include "kui_c_example_dom.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define KX_TICK_MS 250
#define KX_SLOTS 6
#define KX_INITIAL_ENTITIES 3
#define KX_ID_CAP 32
#define KX_TEXT_CAP 128
#define KX_LINE_CAP 512
#define KX_MAX_ARGS 12
#define KX_RESULTS_CAP 16
#define KX_DEFAULT_RESULTS 16

typedef struct {
    double r, g, b;
} KxColour;

static const KxColour k_colours[KX_SLOTS] = {
    {0.92, 0.24, 0.20}, {0.98, 0.58, 0.16}, {0.95, 0.82, 0.22}, {0.22, 0.78, 0.42}, {0.18, 0.48, 0.95}, {0.55, 0.30, 0.92},
};

typedef struct {
    long long entity; /* ECS 实体句柄（0 = 槽位是空的） */
    long long box;    /* 绑定的盒子渲染实体 */
    int level;        /* Raise 档位 0 / 1 / 2：Transform 的高度 */
} KxSlot;

/* 一次扩展调用读回的结果：每个值既按「数」（浮点结果优先、否则整数）也按「整数」「布尔」存；第一个值是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    double number[KX_RESULTS_CAP];
    long long integer[KX_RESULTS_CAP];
    int flag[KX_RESULTS_CAP];
    char text[KX_TEXT_CAP];
} KxResults;

static KuiDocument* g_doc;
static KxSlot g_slots[KX_SLOTS];
static int g_sel;
static long long g_last_dead;

/* 两位小数、没有 "-0.00"：先四舍五入到两位，-0 并成 +0。 */
static double clean2(double v) {
    v = round(v * 100.0) / 100.0;
    return v == 0.0 ? 0.0 : v;
}

static double slot_x(int k) {
    return -3.5 + 1.4 * k;
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

/* 在 dst 末尾追加文字（放不下就截断）。 */
static void append_text(char* dst, size_t capacity, const char* value) {
    const size_t used = strlen(dst);
    if (used + 1 < capacity) snprintf(dst + used, capacity - used, "%s", value);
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

/* 字符串参数：value 要在调用结束前一直有效。 */
static KuiCExtensionValue ext_text(const char* value) {
    KuiCExtensionValue arg;
    memset(&arg, 0, sizeof arg);
    arg.type = KUI_C_EXT_STRING;
    arg.string_value = value;
    arg.string_len = strlen(value);
    return arg;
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
            out->flag[i] = value.bool_value != 0;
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

/* 只带一个整数（实体句柄或下标）参数的调用，result_cap 是最多取回的结果个数。 */
static void call_handle(const char* method, long long handle, size_t result_cap, KxResults* out) {
    KuiCExtensionValue arg = ext_int(handle);
    call_view(method, &arg, 1, result_cap, out);
}

/* 带「实体句柄 + 组件名」两个参数的调用（ecsHasComponent / ecsRemoveComponent / ecsGetComponent）。 */
static void call_component(const char* method, long long entity, const char* name, size_t result_cap, KxResults* out) {
    KuiCExtensionValue args[2];
    args[0] = ext_int(entity);
    args[1] = ext_text(name);
    call_view(method, args, 2, result_cap, out);
}

/* 创建类方法：返回的整数 id（失败是 0）。 */
static long long call_id(const char* method, const KuiCExtensionValue* args, size_t arg_count) {
    KxResults results;
    call_view(method, args, arg_count, 1, &results);
    return results.count ? results.integer[0] : 0;
}

/* 第 index 个结果当整数 / 数读（缺失给 0）。 */
static long long res_int(const KxResults* results, size_t index) {
    return index < results->count ? results->integer[index] : 0;
}

static double res_num(const KxResults* results, size_t index) {
    return index < results->count ? results->number[index] : 0.0;
}

static int has_comp(long long entity, const char* name) {
    KxResults results;
    call_component("ecsHasComponent", entity, name, 1, &results);
    return results.count > 0 && results.flag[0];
}

static int is_alive(long long entity) {
    KxResults results;
    call_handle("ecsIsAlive", entity, 1, &results);
    return results.count > 0 && results.flag[0];
}

/* 句柄的高 32 位是版本、低 32 位是下标：「v1 #0」。 */
static void id_text(long long id, char* out, size_t capacity) {
    const unsigned long long bits = (unsigned long long)id;
    snprintf(out, capacity, "v%u #%u", (unsigned)((bits >> 32) & 0xffffffffu), (unsigned)(bits & 0xffffffffu));
}

/* 同名组件再 Add = 覆盖：Transform = 槽位 x、1.2 x 档位、0，单位四元数，单位缩放。 */
static void add_transform(int k) {
    const KxSlot* slot = &g_slots[k];
    const double rest[10] = {slot_x(k), 1.2 * slot->level, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    KuiCExtensionValue args[KX_MAX_ARGS];
    KxResults ignored;
    size_t i;
    args[0] = ext_int(slot->entity);
    args[1] = ext_text("Transform");
    for (i = 0; i < 10; ++i) args[i + 2] = ext_num(rest[i]);
    call_view("ecsAddComponent", args, 12, KX_DEFAULT_RESULTS, &ignored);
}

static void add_renderable(int k) {
    const KxSlot* slot = &g_slots[k];
    KuiCExtensionValue args[3];
    KxResults ignored;
    args[0] = ext_int(slot->entity);
    args[1] = ext_text("Renderable");
    args[2] = ext_int(slot->box);
    call_view("ecsAddComponent", args, 3, KX_DEFAULT_RESULTS, &ignored);
}

static void step_ecs(void) {
    KuiCExtensionValue arg = ext_num(0.0);
    KxResults ignored;
    call_view("ecsStep", &arg, 1, 1, &ignored);
}

static void spawn_slot(int k) {
    KxSlot* slot = &g_slots[k];
    KuiCExtensionValue args[3];
    char name[KX_ID_CAP];
    if (slot->entity) return;
    args[0] = ext_num(k_colours[k].r);
    args[1] = ext_num(k_colours[k].g);
    args[2] = ext_num(k_colours[k].b);
    slot->box = call_id("createBox", args, 3);
    snprintf(name, sizeof name, "slot-%d", k + 1);
    args[0] = ext_text(name);
    slot->entity = call_id("ecsCreateEntity", args, 1);
    slot->level = 0;
    add_transform(k);
    add_renderable(k);
    step_ecs();
}

static void destroy_slot(int k) {
    KxSlot* slot = &g_slots[k];
    KxResults ignored;
    int bound;
    if (!slot->entity) return;
    bound = has_comp(slot->entity, "Renderable");
    call_handle("ecsDestroyEntity", slot->entity, 1, &ignored);
    if (!bound) call_handle("destroyEntity", slot->box, 1, &ignored);
    g_last_dead = slot->entity;
    memset(slot, 0, sizeof *slot);
}

/* 把 ECS 里的状态读回来写到页面上。 */
static void refresh(void) {
    KxResults count, matches, stats;
    KuiCExtensionValue query_args[2];
    char text[KX_LINE_CAP];
    char names[KX_LINE_CAP];
    char part[KX_LINE_CAP];
    char id[KX_ID_CAP];
    char ident[KX_ID_CAP];
    const KxSlot* slot;
    long long i;
    int k;
    int occupied, has_t, has_r;

    call_view("ecsEntityCount", NULL, 0, 1, &count);
    query_args[0] = ext_text("Transform");
    query_args[1] = ext_text("Renderable");
    call_view("ecsQuery", query_args, 2, 1, &matches);
    call_view("getSceneStats", NULL, 0, 8, &stats);
    snprintf(text, sizeof text, "%lld", res_int(&count, 0));
    kuex_set_text(g_doc, "entities", text);
    snprintf(text, sizeof text, "%lld", res_int(&matches, 0));
    kuex_set_text(g_doc, "matching", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 0));
    kuex_set_text(g_doc, "boxes", text);

    names[0] = '\0';
    for (i = 0; i < res_int(&matches, 0); ++i) {
        KxResults who, name;
        call_handle("ecsQueryAt", i, 1, &who);
        call_handle("ecsGetName", res_int(&who, 0), 1, &name);
        if (names[0] != '\0') append_text(names, sizeof names, " ");
        append_text(names, sizeof names, name.text);
    }
    kuex_set_text(g_doc, "queryInfo", names[0] != '\0' ? names : "(none)");

    for (k = 0; k < KX_SLOTS; ++k) {
        slot = &g_slots[k];
        if (slot->entity) {
            KxResults name;
            call_handle("ecsGetName", slot->entity, 1, &name);
            snprintf(id, sizeof id, "eName%d", k + 1);
            kuex_set_text(g_doc, id, name.text);
            snprintf(id, sizeof id, "eId%d", k + 1);
            id_text(slot->entity, ident, sizeof ident);
            kuex_set_text(g_doc, id, ident);
            snprintf(id, sizeof id, "eComp%d", k + 1);
            snprintf(text, sizeof text, "%s %s", has_comp(slot->entity, "Transform") ? "T" : "-",
                     has_comp(slot->entity, "Renderable") ? "R" : "-");
            kuex_set_text(g_doc, id, text);
        } else {
            snprintf(id, sizeof id, "eName%d", k + 1);
            kuex_set_text(g_doc, id, "—");
            snprintf(id, sizeof id, "eId%d", k + 1);
            kuex_set_text(g_doc, id, "—");
            snprintf(id, sizeof id, "eComp%d", k + 1);
            kuex_set_text(g_doc, id, "empty");
        }
        snprintf(id, sizeof id, "row%d", k + 1);
        kuex_set_class(g_doc, id, k == g_sel ? "erow selected" : "erow");
    }

    slot = &g_slots[g_sel];
    snprintf(text, sizeof text, "%d / %d", g_sel + 1, KX_SLOTS);
    kuex_set_text(g_doc, "selLabel", text);
    if (!slot->entity) {
        snprintf(text, sizeof text, "slot %d is empty", g_sel + 1);
        kuex_set_text(g_doc, "selInfo", text);
    } else {
        KxResults name, transform, box;
        call_handle("ecsGetName", slot->entity, 1, &name);
        call_component("ecsGetComponent", slot->entity, "Transform", 10, &transform);
        call_handle("getEntityTransform", slot->box, 10, &box);
        snprintf(text, sizeof text, "%s · ", name.text);
        if (transform.count >= 3) {
            snprintf(part, sizeof part, "Transform y %.2f", clean2(res_num(&transform, 1)));
        } else {
            snprintf(part, sizeof part, "no Transform");
        }
        append_text(text, sizeof text, part);
        if (box.count >= 3) {
            snprintf(part, sizeof part, " · box y %.2f", clean2(res_num(&box, 1)));
        } else {
            snprintf(part, sizeof part, " · no box");
        }
        append_text(text, sizeof text, part);
        kuex_set_text(g_doc, "selInfo", text);
    }
    if (g_last_dead) {
        id_text(g_last_dead, ident, sizeof ident);
        snprintf(text, sizeof text, "%s%s", ident, is_alive(g_last_dead) ? " · alive: yes" : " · alive: no");
    } else {
        snprintf(text, sizeof text, "none yet");
    }
    kuex_set_text(g_doc, "deadInfo", text);

    occupied = slot->entity != 0;
    has_t = occupied && has_comp(slot->entity, "Transform");
    has_r = occupied && has_comp(slot->entity, "Renderable");
    set_disabled("spawn", occupied);
    set_disabled("destroy", !occupied);
    set_disabled("raise", !has_t);
    set_disabled("toggleTransform", !occupied);
    set_disabled("toggleRenderable", !occupied);
    kuex_set_text(g_doc, "toggleTransform", has_t || !occupied ? "Remove Transform" : "Add Transform");
    kuex_set_text(g_doc, "toggleRenderable", has_r || !occupied ? "Remove Renderable" : "Add Renderable");
}

static void select_slot(int k) {
    g_sel = (k % KX_SLOTS + KX_SLOTS) % KX_SLOTS;
    refresh();
}

/* 点实体清单的第 k + 1 行（user_data 是槽位序号）。 */
static void on_row(KuiEvent* event, void* user_data) {
    (void)event;
    select_slot((int)(intptr_t)user_data);
}

static void on_prev(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    select_slot(g_sel - 1);
}

static void on_next(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    select_slot(g_sel + 1);
}

static void on_spawn(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    spawn_slot(g_sel);
    refresh();
}

static void on_destroy(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    destroy_slot(g_sel);
    refresh();
}

/* Raise：Transform 的高度换成下一档（同名组件再 Add = 覆盖），再 ecsStep(0) 让盒子跟上。 */
static void on_raise(KuiEvent* event, void* user_data) {
    KxSlot* slot = &g_slots[g_sel];
    (void)event;
    (void)user_data;
    if (!slot->entity) return;
    slot->level = (slot->level + 1) % 3;
    add_transform(g_sel);
    step_ecs();
    refresh();
}

static void on_toggle_transform(KuiEvent* event, void* user_data) {
    const KxSlot* slot = &g_slots[g_sel];
    (void)event;
    (void)user_data;
    if (!slot->entity) return;
    if (has_comp(slot->entity, "Transform")) {
        KxResults ignored;
        call_component("ecsRemoveComponent", slot->entity, "Transform", 1, &ignored);
    } else {
        add_transform(g_sel);
    }
    step_ecs();
    refresh();
}

static void on_toggle_renderable(KuiEvent* event, void* user_data) {
    const KxSlot* slot = &g_slots[g_sel];
    (void)event;
    (void)user_data;
    if (!slot->entity) return;
    if (has_comp(slot->entity, "Renderable")) {
        KxResults ignored;
        call_component("ecsRemoveComponent", slot->entity, "Renderable", 1, &ignored);
    } else {
        add_renderable(g_sel);
    }
    step_ecs();
    refresh();
}

static void on_tick(void* user_data) {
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
    int k;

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

    /* 搭场景：相机、夜空、一盏方向光；先 Spawn 槽位 0..2，再第一次刷新、再挂监听与定时器。 */
    {
        const double projection[3] = {50.0, 0.1, 300.0};
        const double look_at[6] = {0.0, 2.6, 9.0, 0.0, 0.9, 0.0};
        const double sky[3] = {0.02, 0.035, 0.08};
        const double sun[7] = {1.0, 0.95, 0.88, 70000.0, -0.6, -1.0, -0.4};
        call_numbers("setCameraProjection", projection, 3);
        call_numbers("setCameraLookAt", look_at, 6);
        call_numbers("setSkyboxColor", sky, 3);
        call_numbers("createDirectionalLight", sun, 7);
    }
    for (k = 0; k < KX_INITIAL_ENTITIES; ++k) spawn_slot(k);
    refresh();

    for (k = 0; k < KX_SLOTS; ++k) {
        char id[KX_ID_CAP];
        snprintf(id, sizeof id, "row%d", k + 1);
        if (kuex_on(g_doc, id, "click", on_row, (void*)(intptr_t)k)) return 1;
    }
    if (kuex_on(g_doc, "prev", "click", on_prev, NULL)) return 1;
    if (kuex_on(g_doc, "next", "click", on_next, NULL)) return 1;
    if (kuex_on(g_doc, "spawn", "click", on_spawn, NULL)) return 1;
    if (kuex_on(g_doc, "destroy", "click", on_destroy, NULL)) return 1;
    if (kuex_on(g_doc, "raise", "click", on_raise, NULL)) return 1;
    if (kuex_on(g_doc, "toggleTransform", "click", on_toggle_transform, NULL)) return 1;
    if (kuex_on(g_doc, "toggleRenderable", "click", on_toggle_renderable, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_13_ecs_basic",
    "KUI — Entity Lifecycle",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/13_ecs_basic/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
