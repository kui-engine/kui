/* native/3d_engine/04_texture_mapping（C 版）。页面是 examples/native/3d_engine/04_texture_mapping/page.html（各语言共用），
 * 宿主逻辑与 C++ 母版（同目录 main.cpp）逐项对应：<kui-3d-view id="view3d"> 由 kui_ext_3d 扩展绘制，运行器在页面加载前
 * 从可执行文件目录装上 kui_ext_*（KUI_C_EXAMPLE_EXTENSIONS），所以标签解析时就是已知的。
 *   场景   相机 (0, 2.6, 4.2) 看原点、夜空、一盏方向光；平面 / 立方体 / 球 / 圆柱四个几何体（颜色白、金属度 0）都建好，
 *          只让 Shape 选中的那个在场景里（addToScene / removeFromScene），其余摘出场景。
 *   贴图   Pattern + Colours + Cells 决定贴图：createProceduralTexture(图案名, 256, 颜色 A, 颜色 B, 格数)。其中任何一个改了，
 *          先 destroyTexture 旧的再造新的（所以 Textures 永远是 1，None 时是 0），并 setEntityTexture(实体, 贴图, Repeat U, Repeat V,
 *          采样方式 0 / 1 / 2) 给四个几何体都换上；None = clearEntityTexture，几何体回到灰色。Repeat U / V 与 Sampling
 *          只改 setEntityTexture 的参数，不重新造图。
 *   朝向   Yaw 滑块写绕 Y 轴的四元数（setEntityTransform）；Spin 勾上后每 33 ms 按墙钟时间差（单调时钟）转一点，Yaw 滑块跟着走。
 *   读数   Texture 一行 = getTextureInfo（宽 x 高、mipmap）；Shape 一行 = getEntityKind + getEntityTransform；
 *          Textures / In scene / Frames = getSceneStats。每 33 ms 与每次控件改动后都刷新一次。
 *   主题   两套主题只差根元素上的 data-theme，颜色全部经共享样式里的 --kx-* 取值。
 *
 * 窗口、页面与 DevTools 测试开关（KUI_EXAMPLE_DEVTOOLS_PORT）来自共享运行库（examples/c/runtime）；本文件就是整个示例。 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* 严格 C11 下 glibc 才会声明 clock_gettime */
#endif

#include "kui_c_example_dom.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#define KX_PI 3.14159265358979323846
#define KX_TEXTURE_SIZE 256
#define KX_SHAPES 4
#define KX_TICK_MS 33
#define KX_MAX_ARGS 11
#define KX_MAX_RESULTS 16
#define KX_NAME_CAP 64
#define KX_TEXT_CAP 256

typedef struct {
    const char* id;
    double a[3];
    double b[3];
} KxPalette;

static const KxPalette k_palettes[] = {
    {"blue", {0.15, 0.4, 0.9}, {0.95, 0.95, 0.95}},
    {"red", {0.85, 0.15, 0.1}, {0.95, 0.85, 0.2}},
    {"green", {0.2, 0.7, 0.3}, {0.05, 0.05, 0.05}},
};
#define KX_PALETTE_COUNT 3

typedef struct {
    const char* id;
    const char* method;
    double sx, sy, sz;
    double y;
} KxShape;

static const KxShape k_shapes[KX_SHAPES] = {
    {"plane", "createPlane", 3.0, 3.0, 3.0, 0.0},
    {"box", "createBox", 1.6, 1.6, 1.6, 0.0},
    {"sphere", "createSphere", 2.0, 2.0, 2.0, 0.0},
    {"cylinder", "createCylinder", 1.4, 2.0, 1.4, 0.0},
};

/* 一次扩展调用的参数。 */
typedef struct {
    KuiCExtensionValue values[KX_MAX_ARGS];
    size_t count;
} KxArgs;

/* 一次扩展调用的结果：最多 KX_MAX_RESULTS 个值，第一个是字符串时另存一份文字。 */
typedef struct {
    size_t count;
    KuiCExtensionValue values[KX_MAX_RESULTS];
    char text[KX_NAME_CAP];
} KxResult;

static KuiDocument* g_doc;
static long long g_entities[KX_SHAPES];
static long long g_texture;
static double g_yaw = 30.0;
static double g_last; /* 上一次定时器触发的单调时钟读数（秒） */

/* ---- 单调时钟 ------------------------------------------------------------------------------------------------------- */

static double monotonic_seconds(void) {
#ifdef _WIN32
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / (double)frequency.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1.0e9;
#endif
}

/* ---- 扩展值与调用 ------------------------------------------------------------------------------------------------- */

static void args_int(KxArgs* args, long long value) {
    KuiCExtensionValue* slot;
    if (args->count >= KX_MAX_ARGS) return;
    slot = &args->values[args->count++];
    memset(slot, 0, sizeof *slot);
    slot->type = KUI_C_EXT_INT;
    slot->int_value = value;
}

static void args_str(KxArgs* args, const char* value) {
    KuiCExtensionValue* slot;
    if (args->count >= KX_MAX_ARGS) return;
    slot = &args->values[args->count++];
    memset(slot, 0, sizeof *slot);
    slot->type = KUI_C_EXT_STRING;
    slot->string_value = value;
    slot->string_len = strlen(value);
}

/* 追加 count 个浮点参数（调用时每个都必须是 double）。 */
static void args_nums(KxArgs* args, int count, ...) {
    va_list list;
    int i;
    va_start(list, count);
    for (i = 0; i < count; ++i) {
        const double value = va_arg(list, double);
        if (args->count < KX_MAX_ARGS) {
            KuiCExtensionValue* slot = &args->values[args->count++];
            memset(slot, 0, sizeof *slot);
            slot->type = KUI_C_EXT_FLOAT;
            slot->float_value = value;
        }
    }
    va_end(list);
}

/* 调 #view3d 上的一个扩展方法并取全部结果（最多 max_results 个）；调用失败（方法不存在、参数个数不对……）得到空结果。 */
static void call_into(KxResult* out, const char* method, const KxArgs* args, size_t max_results) {
    KuiElement* view = kuex_by_id(g_doc, "view3d");
    KuiExtensionResult* result = NULL;
    int status = -1;
    memset(out, 0, sizeof *out);
    if (!view) return;
    if (kui_document_extension_invoke(g_doc, view, method, 0, args && args->count ? args->values : NULL,
                                      args ? args->count : 0, max_results, &result) != KUI_OK ||
        !result) {
        kui_element_release(view);
        return;
    }
    kui_element_release(view);
    if (kui_extension_result_get_status(result, &status) == KUI_OK && status == 0) {
        size_t count = 0;
        size_t i;
        kui_extension_result_get_count(result, &count);
        if (count > max_results) count = max_results;
        if (count > KX_MAX_RESULTS) count = KX_MAX_RESULTS;
        for (i = 0; i < count; ++i) {
            if (kui_extension_result_get_value(result, i, &out->values[i]) != KUI_OK) {
                memset(&out->values[i], 0, sizeof out->values[i]);
            }
        }
        out->count = count;
        if (count > 0 && out->values[0].type == KUI_C_EXT_STRING) {
            if (kui_extension_result_get_string(result, 0, out->text, sizeof out->text, NULL) != KUI_OK) {
                out->text[0] = '\0';
            }
        }
    }
    kui_extension_result_release(result);
}

/* 只要效果、不要结果的调用。 */
static void call(const char* method, const KxArgs* args) {
    KxResult ignored;
    call_into(&ignored, method, args, KX_MAX_RESULTS);
}

/* 只带一个整数参数（实体或贴图句柄）的调用。 */
static void call_with_id(const char* method, long long id) {
    KxArgs args;
    args.count = 0;
    args_int(&args, id);
    call(method, &args);
}

/* 返回一个句柄 / 编号的调用（失败得 0）。 */
static long long call_id(const char* method, const KxArgs* args) {
    KxResult result;
    call_into(&result, method, args, 1);
    return result.count ? (long long)result.values[0].int_value : 0;
}

/* 第 index 个结果当整数 / 数读（缺失给 0）；整数结果只填 int_value、浮点结果只填 float_value。 */
static long long res_int(const KxResult* result, size_t index) {
    return index < result->count ? (long long)result->values[index].int_value : 0;
}

static double res_num(const KxResult* result, size_t index) {
    const KuiCExtensionValue* value;
    if (index >= result->count) return 0.0;
    value = &result->values[index];
    return value->float_value != 0.0 ? value->float_value : (double)value->int_value;
}

/* ---- 控件 ---------------------------------------------------------------------------------------------------------- */

/* 滑块 / 下拉当前值当浮点数读（atof）。 */
static double slider_value(const char* id) {
    char value[KX_NAME_CAP];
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

static int current_shape(void) {
    char chosen[KX_NAME_CAP];
    int i;
    kuex_get_value(g_doc, "shape", chosen, sizeof chosen);
    for (i = 0; i < KX_SHAPES; ++i) {
        if (strcmp(chosen, k_shapes[i].id) == 0) return i;
    }
    return 0;
}

/* ---- 场景 ---------------------------------------------------------------------------------------------------------- */

/* 绕任意轴转 angle 弧度的四元数（x y z w）。 */
static void axis_angle(double ax, double ay, double az, double angle, double out[4]) {
    const double length = sqrt(ax * ax + ay * ay + az * az);
    const double s = length > 0 ? sin(angle * 0.5) / length : 0.0;
    out[0] = ax * s;
    out[1] = ay * s;
    out[2] = az * s;
    out[3] = length > 0 ? cos(angle * 0.5) : 1.0;
}

static void apply_transform(void) {
    const int index = current_shape();
    const KxShape* shape = &k_shapes[index];
    double q[4];
    char text[KX_TEXT_CAP];
    KxArgs args;
    axis_angle(0.0, 1.0, 0.0, g_yaw * KX_PI / 180.0, q);
    args.count = 0;
    args_int(&args, g_entities[index]);
    args_nums(&args, 10, 0.0, shape->y, 0.0, q[0], q[1], q[2], q[3], shape->sx, shape->sy, shape->sz);
    call("setEntityTransform", &args);
    snprintf(text, sizeof text, "%.0f°", g_yaw);
    kuex_set_text(g_doc, "yawVal", text);
    snprintf(text, sizeof text, "%d", (int)lround(g_yaw) % 360);
    kuex_set_value(g_doc, "yaw", text);
}

static void apply_shape_visibility(void) {
    const int index = current_shape();
    int i;
    for (i = 0; i < KX_SHAPES; ++i) call_with_id(i == index ? "addToScene" : "removeFromScene", g_entities[i]);
    apply_transform();
}

/* 给一个几何体贴上当前贴图（UV 重复次数与采样方式取自控件）。 */
static void set_entity_texture(long long entity) {
    KxArgs args;
    args.count = 0;
    args_int(&args, entity);
    args_int(&args, g_texture);
    args_nums(&args, 2, slider_value("repeatU"), slider_value("repeatV"));
    args_int(&args, (int)slider_value("filter"));
    call("setEntityTexture", &args);
}

/* 重新造贴图并贴到四个几何体上；None 清掉贴图。 */
static void apply_texture(void) {
    char kind[KX_NAME_CAP];
    int i;
    if (g_texture) {
        for (i = 0; i < KX_SHAPES; ++i) call_with_id("clearEntityTexture", g_entities[i]);
        call_with_id("destroyTexture", g_texture);
        g_texture = 0;
    }
    kuex_get_value(g_doc, "kind", kind, sizeof kind);
    if (strcmp(kind, "none") != 0) {
        char chosen[KX_NAME_CAP];
        const KxPalette* palette = &k_palettes[0];
        KxArgs args;
        int k;
        kuex_get_value(g_doc, "palette", chosen, sizeof chosen);
        for (k = 0; k < KX_PALETTE_COUNT; ++k) {
            if (strcmp(chosen, k_palettes[k].id) == 0) palette = &k_palettes[k];
        }
        args.count = 0;
        args_str(&args, kind);
        args_int(&args, KX_TEXTURE_SIZE);
        args_nums(&args, 7, palette->a[0], palette->a[1], palette->a[2], palette->b[0], palette->b[1], palette->b[2],
                  slider_value("cells"));
        g_texture = call_id("createProceduralTexture", &args);
    }
    for (i = 0; i < KX_SHAPES; ++i) {
        KxArgs material;
        material.count = 0;
        args_int(&material, g_entities[i]);
        if (g_texture) {
            args_nums(&material, 5, 1.0, 1.0, 1.0, 0.0, 0.6);
            call("setMaterialProperties", &material);
            set_entity_texture(g_entities[i]);
        } else {
            args_nums(&material, 5, 0.7, 0.7, 0.7, 0.0, 0.6);
            call("setMaterialProperties", &material);
        }
    }
}

/* 只改 UV 重复与采样（不重新造图）。 */
static void apply_sampling(void) {
    int i;
    if (!g_texture) return;
    for (i = 0; i < KX_SHAPES; ++i) set_entity_texture(g_entities[i]);
}

static void refresh(void) {
    KxResult stats;
    KxResult info;
    KxResult transform;
    KxResult kind;
    KxArgs args;
    char text[KX_TEXT_CAP];
    int index;

    snprintf(text, sizeof text, "%.0f", slider_value("cells"));
    kuex_set_text(g_doc, "cellsVal", text);
    snprintf(text, sizeof text, "%.0f", slider_value("repeatU"));
    kuex_set_text(g_doc, "repeatUVal", text);
    snprintf(text, sizeof text, "%.0f", slider_value("repeatV"));
    kuex_set_text(g_doc, "repeatVVal", text);

    call_into(&stats, "getSceneStats", NULL, 8);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 6));
    kuex_set_text(g_doc, "textures", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 1));
    kuex_set_text(g_doc, "inScene", text);
    snprintf(text, sizeof text, "%lld", res_int(&stats, 7));
    kuex_set_text(g_doc, "frames", text);

    if (g_texture) {
        args.count = 0;
        args_int(&args, g_texture);
        call_into(&info, "getTextureInfo", &args, 3);
        if (info.count >= 3) {
            snprintf(text, sizeof text, "%.0f x %.0f · %s", res_num(&info, 0), res_num(&info, 1),
                     res_int(&info, 2) ? "mipmapped" : "no mipmaps");
            kuex_set_text(g_doc, "texInfo", text);
        } else {
            kuex_set_text(g_doc, "texInfo", "—");
        }
    } else {
        kuex_set_text(g_doc, "texInfo", "none");
    }

    index = current_shape();
    args.count = 0;
    args_int(&args, g_entities[index]);
    call_into(&transform, "getEntityTransform", &args, 10);
    call_into(&kind, "getEntityKind", &args, 1);
    if (transform.count >= 10) {
        snprintf(text, sizeof text, "%s · scale %.1f %.1f %.1f · qy %.2f", kind.count ? kind.text : "",
                 res_num(&transform, 7), res_num(&transform, 8), res_num(&transform, 9), res_num(&transform, 4));
        kuex_set_text(g_doc, "shapeInfo", text);
    }
}

/* ---- 事件 ---------------------------------------------------------------------------------------------------------- */

static void on_shape(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_shape_visibility();
    refresh();
}

static void on_texture(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_texture();
    refresh();
}

static void on_sampling(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    apply_sampling();
    refresh();
}

static void on_yaw(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_yaw = slider_value("yaw");
    apply_transform();
    refresh();
}

/* 每 33 ms：Spin 勾上时按墙钟时间差（上限 0.1 秒）把偏航角转 45°/s，然后刷新读数。 */
static void on_tick(void* user_data) {
    const double now = monotonic_seconds();
    double dt = now - g_last;
    (void)user_data;
    g_last = now;
    if (dt > 0.1) dt = 0.1;
    if (control_checked("spin")) {
        g_yaw = fmod(g_yaw + 45.0 * dt, 360.0);
        apply_transform();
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
    KuiElement* view;
    KxArgs args;
    int loaded = 0;
    int i;
    g_doc = host->document;

    view = kuex_by_id(g_doc, "view3d");
    if (kui_document_extension_is_loaded(g_doc, "kui-3d-view", 0, &loaded) != KUI_OK) loaded = 0;
    if (!view || !loaded) {
        if (view) kui_element_release(view);
        kuex_set_class(g_doc, "status", "kx-tag kx-tag-danger");
        kuex_set_text(g_doc, "status", "Not loaded");
        return 0;
    }
    kui_element_release(view);

    args.count = 0;
    args_nums(&args, 3, 50.0, 0.1, 300.0);
    call("setCameraProjection", &args);
    args.count = 0;
    args_nums(&args, 6, 0.0, 2.6, 4.2, 0.0, 0.0, 0.0);
    call("setCameraLookAt", &args);
    args.count = 0;
    args_nums(&args, 3, 0.02, 0.035, 0.08);
    call("setSkyboxColor", &args);
    args.count = 0;
    args_nums(&args, 7, 1.0, 0.95, 0.88, 60000.0, -0.4, -1.0, -0.6);
    call("createDirectionalLight", &args);
    for (i = 0; i < KX_SHAPES; ++i) {
        args.count = 0;
        args_nums(&args, 3, 1.0, 1.0, 1.0);
        g_entities[i] = call_id(k_shapes[i].method, &args);
    }
    apply_texture();
    apply_shape_visibility();
    g_last = monotonic_seconds();
    refresh();

    if (kuex_on(g_doc, "shape", "change", on_shape, NULL)) return 1;
    if (kuex_on(g_doc, "kind", "change", on_texture, NULL)) return 1;
    if (kuex_on(g_doc, "palette", "change", on_texture, NULL)) return 1;
    if (kuex_on(g_doc, "cells", "input", on_texture, NULL)) return 1;
    if (kuex_on(g_doc, "repeatU", "input", on_sampling, NULL)) return 1;
    if (kuex_on(g_doc, "repeatV", "input", on_sampling, NULL)) return 1;
    if (kuex_on(g_doc, "filter", "change", on_sampling, NULL)) return 1;
    if (kuex_on(g_doc, "yaw", "input", on_yaw, NULL)) return 1;
    if (kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_3d_engine_04_texture_mapping",
    "KUI — Texture Mapping",
    800, 600,
    KUI_C_EXAMPLE_EXTENSIONS,
    "native/3d_engine/04_texture_mapping/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
