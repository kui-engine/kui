// ===========================================================================
// kui_ext_hello.c — Example extension DLL (the DOM element extension protocol kuiext_*)
//
// Registers one custom element, <kui-hello>, and enough real behaviour for the nine
// native/extension examples to demonstrate what an extension can do through the pure
// C ABI (no KUI binary symbol is linked; every service comes from KuiExtHostAPI):
//
//   Painting   onPaint draws with dlFillRect / dlDrawText. The `mode` attribute picks
//              what is drawn: a banner (default), a bar chart (mode="chart") or a
//              tick-driven LED spectrum (mode="spectrum"); mode="data" draws nothing.
//   Lifecycle  onConnected / onDisconnected / onAttributeChanged are counted and kept in a
//              small event ring the page can read back (getStats, getEvent ...).
//   Ticking    onTick advances the spectrum frame and asks for a repaint; onNeedsTick says
//              when the element wants ticks at all (so an idle page can sleep).
//   Methods    typed methods callable from the host (Lua, C++ ExtensionManager::invoke, the C
//              ABI kui_document_extension_invoke ...): greet / add / describe / upper /
//              reverse / repeat / wordCount / toggle (argument and result types), getVersion,
//              getStats / getElementStats / getEvent / resetStats (lifecycle), setFrame, getRow /
//              refreshData (a data set), getSeries / getSpectrum (the numbers behind the
//              chart and the spectrum), postNotice / takeNotice (a notification queue).
//
// Every number the element draws or returns is computed with integer arithmetic only, so
// the same inputs give the same values on every platform (the examples' tests rely on it).
//
// Attributes (all optional): mode, name, label, color, size, series, bars, bands, phase,
// speed, paused, peak, labels, notify. See attr_* helpers below for the exact meaning.
//
// Build: produces kui_ext_hello.dll / libkui_ext_hello.so / libkui_ext_hello.dylib
// ===========================================================================

#include <kui/extension/kui_extension_api.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HELLO_VERSION_MAJOR 1
#define HELLO_VERSION_MINOR 1
#define HELLO_VERSION_PATCH 0

// ---------------------------------------------------------------------------
// Global state (one plugin instance per process)
// ---------------------------------------------------------------------------
static const KuiExtHostAPI* g_host = NULL;
static int g_frameCount = 0;     // onTick calls over all elements
static int g_connected = 0;      // onConnected calls since load / resetStats
static int g_disconnected = 0;
static int g_attrChanges = 0;
static int g_paints = 0;

enum { kMaxElements = 64, kEventCap = 24, kNoticeCap = 16, kRowBase = 10 };

typedef struct {
    void* element;               // NULL = free slot
    int ticks;                   // onTick calls seen by this element
    int paints;
    int attrChanges;
    int frame;                   // chart / spectrum frame: `phase` assigns it, onTick advances it
} ElementState;
static ElementState g_elements[kMaxElements];

typedef struct {
    int seq;
    char kind[16];               // "connected" | "disconnected" | "attribute"
    char detail[112];
} LifecycleEvent;
static LifecycleEvent g_events[kEventCap];
static int g_eventTotal = 0;     // events recorded since load / resetStats (ring holds the last kEventCap)

typedef struct {
    int id;
    char level[12];              // info | success | warning | error
    char text[96];
} Notice;
static Notice g_notices[kNoticeCap];
static int g_noticeCount = 0;
static int g_noticeNextId = 1;

static int g_dataRevision = 0;   // refreshData() bumps it; getRow() derives every row from it

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static void logInfo(const char* msg) {
    if (g_host && g_host->logInfo) g_host->logInfo(msg);
}

static void copyText(char* out, size_t cap, const char* text) {
    size_t n = text ? strlen(text) : 0;
    if (cap == 0) return;
    if (n >= cap) n = cap - 1;
    if (n) memcpy(out, text, n);
    out[n] = '\0';
}

static int clampInt(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// The host returns "" (never NULL) for a missing attribute, in a buffer that the next
// getAttribute call overwrites: copy before asking again.
static void attrCopy(void* el, const char* name, char* out, size_t cap) {
    const char* v = (g_host && g_host->getAttribute) ? g_host->getAttribute(el, name) : NULL;
    copyText(out, cap, v ? v : "");
}

static int attrInt(void* el, const char* name, int def, int lo, int hi) {
    char buf[32];
    attrCopy(el, name, buf, sizeof buf);
    if (buf[0] == '\0') return def;
    return clampInt(atoi(buf), lo, hi);
}

// "true" / "1" / "yes" are on; empty (missing, or a bare boolean attribute) is off.
static int attrOn(void* el, const char* name) {
    char buf[16];
    attrCopy(el, name, buf, sizeof buf);
    return strcmp(buf, "true") == 0 || strcmp(buf, "1") == 0 || strcmp(buf, "yes") == 0;
}

typedef enum { MODE_BANNER = 0, MODE_CHART, MODE_SPECTRUM, MODE_DATA } Mode;

static Mode modeOf(void* el) {
    char buf[16];
    attrCopy(el, "mode", buf, sizeof buf);
    if (strcmp(buf, "chart") == 0) return MODE_CHART;
    if (strcmp(buf, "spectrum") == 0) return MODE_SPECTRUM;
    if (strcmp(buf, "data") == 0) return MODE_DATA;
    return MODE_BANNER;
}

static ElementState* stateOf(void* el, int create) {
    int i;
    ElementState* freeSlot = NULL;
    if (!el) return NULL;
    for (i = 0; i < kMaxElements; ++i) {
        if (g_elements[i].element == el) return &g_elements[i];
        if (!g_elements[i].element && !freeSlot) freeSlot = &g_elements[i];
    }
    if (!create || !freeSlot) return NULL;
    memset(freeSlot, 0, sizeof *freeSlot);
    freeSlot->element = el;
    return freeSlot;
}

typedef struct { uint8_t r, g, b; } Rgb;

// #rgb, #rrggbb or one of a few names; anything else is the default teal.
static Rgb parseColor(const char* text) {
    static const struct { const char* name; Rgb c; } names[] = {
        {"teal", {0, 128, 128}},   {"blue", {37, 99, 235}},   {"green", {22, 163, 74}},
        {"orange", {234, 88, 12}}, {"red", {220, 38, 38}},    {"purple", {124, 58, 237}},
        {"slate", {71, 85, 105}},
    };
    Rgb out = {0, 128, 128};
    size_t i, n = text ? strlen(text) : 0;
    if (n >= 4 && text[0] == '#') {
        unsigned v[6];
        size_t k;
        int ok = (n == 4 || n == 7);
        for (k = 1; ok && k < n; ++k) {
            char c = text[k];
            if (c >= '0' && c <= '9') v[k - 1] = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') v[k - 1] = (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v[k - 1] = (unsigned)(c - 'A' + 10);
            else ok = 0;
        }
        if (ok && n == 7) {
            out.r = (uint8_t)(v[0] * 16 + v[1]);
            out.g = (uint8_t)(v[2] * 16 + v[3]);
            out.b = (uint8_t)(v[4] * 16 + v[5]);
        } else if (ok) {
            out.r = (uint8_t)(v[0] * 17);
            out.g = (uint8_t)(v[1] * 17);
            out.b = (uint8_t)(v[2] * 17);
        }
        return out;
    }
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if (text && strcmp(text, names[i].name) == 0) return names[i].c;
    }
    return out;
}

static Rgb colorOf(void* el) {
    char buf[32];
    attrCopy(el, "color", buf, sizeof buf);
    return parseColor(buf);
}

// ---------------------------------------------------------------------------
// The numbers behind the chart and the spectrum (integer arithmetic only)
// ---------------------------------------------------------------------------
// Series 0 triangle, 1 ramp, 2 pulse, 3 hashed noise; 0..100 for bar `index` at `frame`.
static int waveValue(int series, int frame, int index) {
    switch (series) {
    case 0: {
        int t = (index * 13 + frame * 7) % 40;
        return t < 20 ? t * 5 : (40 - t) * 5;
    }
    case 1:
        return (index * 17 + frame * 11) % 101;
    case 2:
        return ((index + frame) % 4 == 0) ? 90 : 20 + (index * 7 + frame * 3) % 15;
    default: {
        uint32_t h = (uint32_t)index * 2654435761u ^ (uint32_t)frame * 40503u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        return (int)(h % 101u);
    }
    }
}

// 4..97 scaled by an envelope that falls from 100 % (band 0) to 40 % (last band).
static int spectrumValue(int frame, int band, int bands) {
    int x = (frame * 5 + band * 29) % 64;
    int tri = x < 32 ? x : 63 - x;
    int env = 100 - (band * 60) / (bands > 1 ? bands - 1 : 1);
    return (tri * 3 + 4) * env / 100;
}

// The highest value of the last 12 frames: what a peak-hold cap shows.
static int spectrumPeak(int frame, int band, int bands) {
    int k, best = 0;
    for (k = 0; k < 12 && frame - k >= 0; ++k) {
        int v = spectrumValue(frame - k, band, bands);
        if (v > best) best = v;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Lifecycle log and notices
// ---------------------------------------------------------------------------
static void recordEvent(const char* kind, const char* detail) {
    LifecycleEvent* ev = &g_events[g_eventTotal % kEventCap];
    ++g_eventTotal;
    ev->seq = g_eventTotal;
    copyText(ev->kind, sizeof ev->kind, kind);
    copyText(ev->detail, sizeof ev->detail, detail);
}

static int postNoticeText(const char* level, const char* text) {
    Notice* n;
    int id = g_noticeNextId++;
    if (g_noticeCount == kNoticeCap) {          // full: the oldest one goes
        memmove(&g_notices[0], &g_notices[1], sizeof(Notice) * (kNoticeCap - 1));
        --g_noticeCount;
    }
    n = &g_notices[g_noticeCount++];
    n->id = id;
    if (level && (strcmp(level, "success") == 0 || strcmp(level, "warning") == 0 || strcmp(level, "error") == 0)) {
        copyText(n->level, sizeof n->level, level);
    } else {
        copyText(n->level, sizeof n->level, "info");
    }
    copyText(n->text, sizeof n->text, text);
    return id;
}

// ---------------------------------------------------------------------------
// Lifecycle callbacks
// ---------------------------------------------------------------------------
static void describeElement(void* el, char* out, size_t cap) {
    const char* id = (g_host && g_host->getId) ? g_host->getId(el) : NULL;
    if (id && id[0]) {
        snprintf(out, cap, "#%s", id);
    } else {
        copyText(out, cap, "(no id)");
    }
}

static void onConnected(void* element) {
    char who[64], detail[112];
    ElementState* st = stateOf(element, 1);
    if (st) st->frame = attrInt(element, "phase", 0, 0, 1000000);
    ++g_connected;
    describeElement(element, who, sizeof who);
    recordEvent("connected", who);
    if (attrOn(element, "notify")) {
        snprintf(detail, sizeof detail, "%s connected to the document", who);
        postNoticeText("success", detail);
    }
    logInfo("kui-hello: connected to DOM");
}

static void onDisconnected(void* element) {
    char who[64], detail[112];
    ElementState* st = stateOf(element, 0);
    ++g_disconnected;
    describeElement(element, who, sizeof who);
    recordEvent("disconnected", who);
    if (attrOn(element, "notify")) {
        snprintf(detail, sizeof detail, "%s left the document", who);
        postNoticeText("warning", detail);
    }
    if (st) st->element = NULL;
    logInfo("kui-hello: disconnected from DOM");
}

static void onAttributeChanged(void* element, const char* name, const char* oldVal, const char* newVal) {
    char who[64], detail[112];
    ElementState* st = stateOf(element, 0);   // only connected elements have state (a detached one would leak a slot)
    ++g_attrChanges;
    if (st) {
        ++st->attrChanges;
        if (name && strcmp(name, "phase") == 0) st->frame = clampInt(newVal ? atoi(newVal) : 0, 0, 1000000);
    }
    describeElement(element, who, sizeof who);
    snprintf(detail, sizeof detail, "%s %s: '%s' -> '%s'", who, name ? name : "?", oldVal ? oldVal : "", newVal ? newVal : "");
    recordEvent("attribute", detail);
    if (attrOn(element, "notify")) {
        snprintf(detail, sizeof detail, "%s: %s is now '%s'", who, name ? name : "?", newVal ? newVal : "");
        postNoticeText("info", detail);
    }
    if (g_host && g_host->logInfo) {
        char buf[256];
        snprintf(buf, sizeof(buf), "kui-hello: attr '%s' changed: '%s' -> '%s'", name ? name : "?",
                 oldVal ? oldVal : "(null)", newVal ? newVal : "(null)");
        g_host->logInfo(buf);
    }
    if (g_host && g_host->scheduleRepaint) g_host->scheduleRepaint(element);
}

// ---------------------------------------------------------------------------
// Paint callback
// ---------------------------------------------------------------------------
static void drawRect(void* dl, float x, float y, float w, float h, Rgb c) {
    if (w > 0.0f && h > 0.0f) g_host->dlFillRect(dl, x, y, w, h, c.r, c.g, c.b, 255);
}

static void drawLabel(void* dl, const char* s, float x, float y, float size, Rgb c) {
    if (g_host->dlDrawText) g_host->dlDrawText(dl, s, x, y, "sans-serif", size, c.r, c.g, c.b, 255);
}

static void paintBanner(KuiExtPaintContext* ctx) {
    char label[96], name[64];
    int size = attrInt(ctx->element, "size", 16, 8, 48);
    float ty;
    Rgb white = {255, 255, 255};
    drawRect(ctx->displayList, 0, 0, ctx->contentWidth, ctx->contentHeight, colorOf(ctx->element));
    attrCopy(ctx->element, "label", label, sizeof label);
    if (label[0] == '\0') {
        attrCopy(ctx->element, "name", name, sizeof name);
        if (name[0]) snprintf(label, sizeof label, "Hello, %s!", name);
        else copyText(label, sizeof label, "Hello from Extension!");
    }
    // dlDrawText's y is the top of the line box: centre the line vertically (never above the box).
    ty = (ctx->contentHeight - (float)size * 1.25f) / 2.0f;
    drawLabel(ctx->displayList, label, 10.0f, ty < 2.0f ? 2.0f : ty, (float)size, white);
}

static void paintChart(KuiExtPaintContext* ctx, ElementState* st) {
    void* el = ctx->element;
    void* dl = ctx->displayList;
    int series = attrInt(el, "series", 0, 0, 3);
    int bars = attrInt(el, "bars", 8, 3, 16);
    int frame = st ? st->frame : 0;
    float pad = 10.0f, top = 26.0f, bottom = 18.0f, gap = 4.0f;
    float areaX = pad, areaY = top, areaW = ctx->contentWidth - 2 * pad, areaH = ctx->contentHeight - top - bottom;
    float barW;
    int i;
    Rgb bg = {15, 23, 42}, axis = {100, 116, 139}, light = {203, 213, 225}, bar = colorOf(el);
    char title[64], name[48];
    int labels = 1;
    char flag[8];
    drawRect(dl, 0, 0, ctx->contentWidth, ctx->contentHeight, bg);
    attrCopy(el, "name", name, sizeof name);
    snprintf(title, sizeof title, "%s", name[0] ? name : "Chart");
    drawLabel(dl, title, pad, 5.0f, 12.0f, light);
    if (areaW <= 0 || areaH <= 0) return;
    barW = (areaW - gap * (float)(bars - 1)) / (float)bars;
    attrCopy(el, "labels", flag, sizeof flag);
    if (strcmp(flag, "false") == 0) labels = 0;
    for (i = 0; i < bars; ++i) {
        int v = waveValue(series, frame, i);
        float h = areaH * (float)v / 100.0f;
        float x = areaX + (float)i * (barW + gap);
        drawRect(dl, x, areaY + areaH - h, barW, h, bar);
        if (labels) {
            char num[8];
            snprintf(num, sizeof num, "%d", v);
            drawLabel(dl, num, x, areaY + areaH + 4.0f, 10.0f, light);
        }
    }
    drawRect(dl, areaX, areaY + areaH, areaW, 1.0f, axis);
}

// LED cells: each 6 px tall with a 2 px gap, lit up to the band's level. Colour by height:
// the element's colour below 60 %, amber up to 85 %, red above; a white cap marks the peak.
static void paintSpectrum(KuiExtPaintContext* ctx, ElementState* st) {
    void* el = ctx->element;
    void* dl = ctx->displayList;
    int bands = attrInt(el, "bands", 12, 4, 24);
    int frame = st ? st->frame : 0;
    int showPeak = 1;
    char flag[8];
    float pad = 10.0f, gap = 3.0f;
    int areaH = (int)(ctx->contentHeight - 2 * pad);
    float areaW = ctx->contentWidth - 2 * pad, barW, bottom = pad + (float)areaH;
    int b;
    Rgb bg = {2, 6, 23}, base = colorOf(el), amber = {234, 179, 8}, hot = {239, 68, 68}, cap = {226, 232, 240};
    drawRect(dl, 0, 0, ctx->contentWidth, ctx->contentHeight, bg);
    if (areaW <= 0 || areaH <= 0) return;
    attrCopy(el, "peak", flag, sizeof flag);
    if (strcmp(flag, "false") == 0) showPeak = 0;
    barW = (areaW - gap * (float)(bands - 1)) / (float)bands;
    for (b = 0; b < bands; ++b) {
        int level = areaH * spectrumValue(frame, b, bands) / 100;
        int cells = (level + 2) / 8;
        int k;
        float x = pad + (float)b * (barW + gap);
        for (k = 0; k < cells; ++k) {
            int ratio = (k + 1) * 8 * 100 / areaH;
            Rgb c = ratio < 60 ? base : (ratio < 85 ? amber : hot);
            drawRect(dl, x, bottom - (float)((k + 1) * 8) + 2.0f, barW, 6.0f, c);
        }
        if (showPeak) {
            int peakCells = (areaH * spectrumPeak(frame, b, bands) / 100 + 2) / 8;
            if (peakCells > cells) drawRect(dl, x, bottom - (float)(peakCells * 8) + 2.0f, barW, 6.0f, cap);
        }
    }
}

static void onPaint(KuiExtPaintContext* ctx) {
    ElementState* st;
    if (!ctx || !g_host || !g_host->dlFillRect) return;
    ++g_paints;
    st = stateOf(ctx->element, 1);
    if (st) ++st->paints;
    switch (modeOf(ctx->element)) {
    case MODE_CHART: paintChart(ctx, st); break;
    case MODE_SPECTRUM: paintSpectrum(ctx, st); break;
    case MODE_DATA: break;
    default: paintBanner(ctx); break;
    }
}

// ---------------------------------------------------------------------------
// Tick: the spectrum advances one `speed` step per frame; everything else only counts frames.
// ---------------------------------------------------------------------------
static void onTick(void* element, double dt) {
    ElementState* st = stateOf(element, 1);
    (void)dt;
    ++g_frameCount;
    if (!st) return;
    ++st->ticks;
    if (modeOf(element) == MODE_SPECTRUM && !attrOn(element, "paused")) {
        st->frame = (st->frame + attrInt(element, "speed", 1, 1, 8)) % 1000000;
        if (g_host && g_host->scheduleRepaint) g_host->scheduleRepaint(element);
    }
}

static int onNeedsTick(void* element) {
    switch (modeOf(element)) {
    case MODE_SPECTRUM: return !attrOn(element, "paused");
    case MODE_CHART:
    case MODE_DATA: return 0;
    default: return g_frameCount < 300;     // the banner only counts frames: ~5 seconds at 60 fps
    }
}

static KuiExtSize onIntrinsicSize(void* element, float availableWidth) {
    KuiExtSize s;
    (void)availableWidth;
    switch (modeOf(element)) {
    case MODE_CHART: s.width = 320; s.height = 160; break;
    case MODE_SPECTRUM: s.width = 320; s.height = 120; break;
    case MODE_DATA: s.width = 0; s.height = 0; break;
    default: s.width = 180; s.height = 36; break;
    }
    return s;
}

// ---------------------------------------------------------------------------
// Typed methods
// ---------------------------------------------------------------------------
static void setInt(KuiValue* v, int64_t x) { v->type = KUI_VAL_INT; v->intVal = x; }
static void setFloat(KuiValue* v, double x) { v->type = KUI_VAL_FLOAT; v->floatVal = x; }
static void setBool(KuiValue* v, int x) { v->type = KUI_VAL_BOOL; v->boolVal = x ? 1 : 0; }
static void setStr(KuiValue* v, const char* s) { v->type = KUI_VAL_STRING; v->strVal = s; }

// greet(name) -> "Hello, <name>!"
static int luaGreet(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    static char greetBuf[256];
    const char* name = "World";
    (void)element;
    if (maxResults < 1) return 0;
    if (argc > 0 && argv[0].type == KUI_VAL_STRING && argv[0].strVal) name = argv[0].strVal;
    snprintf(greetBuf, sizeof(greetBuf), "Hello, %s!", name);
    setStr(&results[0], greetBuf);
    return 1;
}

static int luaGetFrameCount(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 1) return 0;
    setInt(&results[0], g_frameCount);
    return 1;
}

// getVersion() -> major, minor, patch, name, tag
static int luaGetVersion(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 5) return 0;
    setInt(&results[0], HELLO_VERSION_MAJOR);
    setInt(&results[1], HELLO_VERSION_MINOR);
    setInt(&results[2], HELLO_VERSION_PATCH);
    setStr(&results[3], "kui_ext_hello");
    setStr(&results[4], "kui-hello");
    return 5;
}

// add(a, b): two integers give an integer, anything numeric with a float gives a float, else nil.
static int numberOf(const KuiValue* v, double* out, int* isInt) {
    if (v->type == KUI_VAL_INT) { *out = (double)v->intVal; *isInt = 1; return 1; }
    if (v->type == KUI_VAL_FLOAT) { *out = v->floatVal; *isInt = 0; return 1; }
    return 0;
}

static int luaAdd(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    double a, b;
    int ia, ib;
    (void)element;
    if (maxResults < 1) return 0;
    if (argc < 2 || !numberOf(&argv[0], &a, &ia) || !numberOf(&argv[1], &b, &ib)) {
        results[0].type = KUI_VAL_NIL;
        return 1;
    }
    if (ia && ib) setInt(&results[0], argv[0].intVal + argv[1].intVal);
    else setFloat(&results[0], a + b);
    return 1;
}

// describe(value) -> type name, text form
static int luaDescribe(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    static char repr[160];
    const char* type = "nil";
    (void)element;
    if (maxResults < 2) return 0;
    repr[0] = '\0';
    if (argc > 0) {
        switch (argv[0].type) {
        case KUI_VAL_INT: type = "int"; snprintf(repr, sizeof repr, "%lld", (long long)argv[0].intVal); break;
        case KUI_VAL_FLOAT: type = "float"; snprintf(repr, sizeof repr, "%.3f", argv[0].floatVal); break;
        case KUI_VAL_STRING: type = "string"; snprintf(repr, sizeof repr, "%u bytes", (unsigned)(argv[0].strVal ? strlen(argv[0].strVal) : 0)); break;
        case KUI_VAL_BOOL: type = "bool"; copyText(repr, sizeof repr, argv[0].boolVal ? "true" : "false"); break;
        default: break;
        }
    }
    setStr(&results[0], type);
    setStr(&results[1], repr);
    return 2;
}

static int luaUpper(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    static char buf[256];
    size_t i;
    (void)element;
    if (maxResults < 1) return 0;
    copyText(buf, sizeof buf, (argc > 0 && argv[0].type == KUI_VAL_STRING) ? argv[0].strVal : "");
    for (i = 0; buf[i]; ++i) if (buf[i] >= 'a' && buf[i] <= 'z') buf[i] = (char)(buf[i] - 'a' + 'A');
    setStr(&results[0], buf);
    return 1;
}

// reverse(text): reverses bytes (the examples only feed it ASCII).
static int luaReverse(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    static char buf[256];
    size_t i, n;
    (void)element;
    if (maxResults < 1) return 0;
    copyText(buf, sizeof buf, (argc > 0 && argv[0].type == KUI_VAL_STRING) ? argv[0].strVal : "");
    n = strlen(buf);
    for (i = 0; i < n / 2; ++i) { char t = buf[i]; buf[i] = buf[n - 1 - i]; buf[n - 1 - i] = t; }
    setStr(&results[0], buf);
    return 1;
}

// repeat(text, count): count is clamped to 0..8; the result is cut at 255 bytes.
static int luaRepeat(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    static char buf[256];
    const char* s = (argc > 0 && argv[0].type == KUI_VAL_STRING && argv[0].strVal) ? argv[0].strVal : "";
    int n = (argc > 1 && argv[1].type == KUI_VAL_INT) ? clampInt((int)argv[1].intVal, 0, 8) : 1;
    size_t used = 0, len = strlen(s);
    int i;
    (void)element;
    if (maxResults < 1) return 0;
    buf[0] = '\0';
    for (i = 0; i < n && len; ++i) {
        size_t room = sizeof buf - 1 - used;
        size_t take = len < room ? len : room;
        memcpy(buf + used, s, take);
        used += take;
        buf[used] = '\0';
    }
    setStr(&results[0], buf);
    return 1;
}

static int luaWordCount(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    const char* s = (argc > 0 && argv[0].type == KUI_VAL_STRING && argv[0].strVal) ? argv[0].strVal : "";
    int words = 0, inWord = 0;
    (void)element;
    if (maxResults < 1) return 0;
    for (; *s; ++s) {
        int space = (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r');
        if (!space && !inWord) ++words;
        inWord = !space;
    }
    setInt(&results[0], words);
    return 1;
}

static int luaToggle(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element;
    if (maxResults < 1) return 0;
    if (argc > 0 && argv[0].type == KUI_VAL_BOOL) setBool(&results[0], !argv[0].boolVal);
    else results[0].type = KUI_VAL_NIL;
    return 1;
}

static int liveElements(void) {
    int i, n = 0;
    for (i = 0; i < kMaxElements; ++i) if (g_elements[i].element) ++n;
    return n;
}

// getStats() -> connected, disconnected, live, attributeChanges, paints, ticks (counters since load / resetStats;
// live is the number of <kui-hello> elements in the document right now)
static int luaGetStats(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 6) return 0;
    setInt(&results[0], g_connected);
    setInt(&results[1], g_disconnected);
    setInt(&results[2], liveElements());
    setInt(&results[3], g_attrChanges);
    setInt(&results[4], g_paints);
    setInt(&results[5], g_frameCount);
    return 6;
}

// getElementStats() -> paints, ticks, attributeChanges, frame of this element
static int luaGetElementStats(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    ElementState* st = stateOf(element, 0);
    (void)argc; (void)argv;
    if (maxResults < 4) return 0;
    setInt(&results[0], st ? st->paints : 0);
    setInt(&results[1], st ? st->ticks : 0);
    setInt(&results[2], st ? st->attrChanges : 0);
    setInt(&results[3], st ? st->frame : 0);
    return 4;
}

static int luaGetEventCount(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 1) return 0;
    setInt(&results[0], g_eventTotal);
    return 1;
}

// getEvent(index): 0 is the newest of the last 24 events; -> seq, kind, detail (nothing when out of range)
static int luaGetEvent(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    int index = (argc > 0 && argv[0].type == KUI_VAL_INT) ? (int)argv[0].intVal : -1;
    int kept = g_eventTotal < kEventCap ? g_eventTotal : kEventCap;
    const LifecycleEvent* ev;
    (void)element;
    if (maxResults < 3 || index < 0 || index >= kept) return 0;
    ev = &g_events[(g_eventTotal - 1 - index) % kEventCap];
    setInt(&results[0], ev->seq);
    setStr(&results[1], ev->kind);
    setStr(&results[2], ev->detail);
    return 3;
}

// resetStats(): zero the counters and the event log (the frame of an element and the notices stay).
static int luaResetStats(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    int i;
    (void)element; (void)argc; (void)argv; (void)results; (void)maxResults;
    g_frameCount = g_connected = g_disconnected = g_attrChanges = g_paints = 0;
    g_eventTotal = 0;
    for (i = 0; i < kMaxElements; ++i) {
        g_elements[i].ticks = g_elements[i].paints = g_elements[i].attrChanges = 0;
    }
    return 0;
}

// setFrame(frame): assigns this element's chart / spectrum frame (clamped to 0..1000000) and repaints. The `phase` attribute does the same
// when it changes, but a write of the value the attribute already has is not a change; the method always takes effect.
static int luaSetFrame(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    ElementState* st = stateOf(element, 1);
    (void)results; (void)maxResults;
    if (st && argc > 0 && argv[0].type == KUI_VAL_INT) st->frame = clampInt((int)argv[0].intVal, 0, 1000000);
    if (g_host && g_host->scheduleRepaint) g_host->scheduleRepaint(element);
    return 0;
}

// ---- data set ------------------------------------------------------------
static const char* const kNames[24] = {
    "Ada", "Alan", "Barbara", "Claude", "Dennis", "Edsger", "Frances", "Grace", "Guido", "Hedy", "Ivan", "Joan",
    "Ken", "Linus", "Margaret", "Niklaus", "Radia", "Richard", "Shafi", "Tim", "Ursula", "Vint", "Whitfield", "Yukihiro"};
static const char* const kTeams[4] = {"Compiler", "Kernel", "Network", "Graphics"};

static int rowCount(void) { return kRowBase + g_dataRevision % 4; }

// getRowCount() -> 10..13 rows, depending on the revision
static int luaGetRowCount(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 1) return 0;
    setInt(&results[0], rowCount());
    return 1;
}

// getRow(index) -> id, name, team, score (40..100), trend (-5.0..5.0, step 0.5), active (nothing when out of range)
static int luaGetRow(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    int i = (argc > 0 && argv[0].type == KUI_VAL_INT) ? (int)argv[0].intVal : -1;
    int rev = g_dataRevision;
    (void)element;
    if (maxResults < 6 || i < 0 || i >= rowCount()) return 0;
    setInt(&results[0], i + 1);
    setStr(&results[1], kNames[(i * 7 + rev * 5) % 24]);
    setStr(&results[2], kTeams[(i + rev) % 4]);
    setInt(&results[3], 40 + (i * 37 + rev * 53) % 61);
    setFloat(&results[4], (double)((i * 11 + rev * 17) % 21 - 10) / 2.0);
    setBool(&results[5], (i * 5 + rev * 3) % 7 != 0);
    return 6;
}

static int luaGetRevision(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 1) return 0;
    setInt(&results[0], g_dataRevision);
    return 1;
}

// refreshData() -> the new revision: every row changes
static int luaRefreshData(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    ++g_dataRevision;
    if (maxResults < 1) return 0;
    setInt(&results[0], g_dataRevision);
    return 1;
}

// ---- series and spectrum -------------------------------------------------
// getSeries(series, frame, count): `count` values (0..100) of waveform `series` at `frame`
static int luaGetSeries(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    int series = (argc > 0 && argv[0].type == KUI_VAL_INT) ? clampInt((int)argv[0].intVal, 0, 3) : 0;
    int frame = (argc > 1 && argv[1].type == KUI_VAL_INT) ? clampInt((int)argv[1].intVal, 0, 1000000) : 0;
    int count = (argc > 2 && argv[2].type == KUI_VAL_INT) ? (int)argv[2].intVal : 0;
    int i;
    (void)element;
    count = clampInt(count, 0, maxResults);
    for (i = 0; i < count; ++i) setInt(&results[i], waveValue(series, frame, i));
    return count;
}

// getSpectrum(frame, bands): `bands` values (0..97) at `frame`
static int luaGetSpectrum(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    int frame = (argc > 0 && argv[0].type == KUI_VAL_INT) ? clampInt((int)argv[0].intVal, 0, 1000000) : 0;
    int bands = (argc > 1 && argv[1].type == KUI_VAL_INT) ? clampInt((int)argv[1].intVal, 1, 24) : 12;
    int i;
    (void)element;
    if (bands > maxResults) bands = maxResults;
    for (i = 0; i < bands; ++i) setInt(&results[i], spectrumValue(frame, i, bands));
    return bands;
}

// ---- notices ---------------------------------------------------------------
// postNotice(level, text) -> id
static int luaPostNotice(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    const char* level = (argc > 0 && argv[0].type == KUI_VAL_STRING) ? argv[0].strVal : "info";
    const char* msg = (argc > 1 && argv[1].type == KUI_VAL_STRING) ? argv[1].strVal : "";
    int id = postNoticeText(level, msg);
    (void)element;
    if (maxResults < 1) return 0;
    setInt(&results[0], id);
    return 1;
}

static int luaNoticeCount(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    (void)element; (void)argc; (void)argv;
    if (maxResults < 1) return 0;
    setInt(&results[0], g_noticeCount);
    return 1;
}

// takeNotice() -> id, level, text of the oldest notice, which leaves the queue (nothing when it is empty)
static int luaTakeNotice(void* element, int argc, const KuiValue* argv, KuiValue* results, int maxResults) {
    static char level[12], msg[96];
    (void)element; (void)argc; (void)argv;
    if (maxResults < 3 || g_noticeCount == 0) return 0;
    setInt(&results[0], g_notices[0].id);
    copyText(level, sizeof level, g_notices[0].level);
    copyText(msg, sizeof msg, g_notices[0].text);
    setStr(&results[1], level);
    setStr(&results[2], msg);
    memmove(&g_notices[0], &g_notices[1], sizeof(Notice) * (size_t)(g_noticeCount - 1));
    --g_noticeCount;
    return 3;
}

// ---------------------------------------------------------------------------
// Lua / host method table
// ---------------------------------------------------------------------------
static const KuiExtLuaMethodDef g_luaMethods[] = {
    {"getFrameCount", luaGetFrameCount, 0, 0},
    {"greet", luaGreet, 0, 1},
    {"getVersion", luaGetVersion, 0, 0},
    {"add", luaAdd, 2, 2},
    {"describe", luaDescribe, 1, 1},
    {"upper", luaUpper, 1, 1},
    {"reverse", luaReverse, 1, 1},
    {"repeat", luaRepeat, 2, 2},
    {"wordCount", luaWordCount, 1, 1},
    {"toggle", luaToggle, 1, 1},
    {"getStats", luaGetStats, 0, 0},
    {"getElementStats", luaGetElementStats, 0, 0},
    {"getEventCount", luaGetEventCount, 0, 0},
    {"getEvent", luaGetEvent, 1, 1},
    {"resetStats", luaResetStats, 0, 0},
    {"setFrame", luaSetFrame, 1, 1},
    {"getRowCount", luaGetRowCount, 0, 0},
    {"getRow", luaGetRow, 1, 1},
    {"getRevision", luaGetRevision, 0, 0},
    {"refreshData", luaRefreshData, 0, 0},
    {"getSeries", luaGetSeries, 3, 3},
    {"getSpectrum", luaGetSpectrum, 2, 2},
    {"postNotice", luaPostNotice, 2, 2},
    {"noticeCount", luaNoticeCount, 0, 0},
    {"takeNotice", luaTakeNotice, 0, 0},
};

// ===========================================================================
// DLL exports
// ===========================================================================
KUI_EXT_API KuiExtPluginInfo kuiext_pluginInfo(void) {
    KuiExtPluginInfo info;
    info.major = HELLO_VERSION_MAJOR;
    info.minor = HELLO_VERSION_MINOR;
    info.patch = HELLO_VERSION_PATCH;
    info.name = "kui_ext_hello";
    info.tagName = "kui-hello";
    info.description = "Example extension for KUI: banner, chart and spectrum painting, lifecycle log, typed methods";
    info.author = "KUI Team";
    return info;
}

KUI_EXT_API KuiExtError kuiext_init(const KuiExtHostAPI* api) {
    if (!api) return KUI_EXT_ERR_INIT;
    if (api->apiVersion < 1) return KUI_EXT_ERR_VERSION;
    g_host = api;
    g_frameCount = g_connected = g_disconnected = g_attrChanges = g_paints = 0;
    g_eventTotal = 0;
    g_noticeCount = 0;
    g_noticeNextId = 1;
    g_dataRevision = 0;
    memset(g_elements, 0, sizeof g_elements);
    return KUI_EXT_OK;
}

KUI_EXT_API KuiExtRegistration kuiext_register(void) {
    KuiExtRegistration reg;
    memset(&reg, 0, sizeof(reg));

    reg.info = kuiext_pluginInfo();
    reg.onConnected = onConnected;
    reg.onDisconnected = onDisconnected;
    reg.onAttributeChanged = onAttributeChanged;
    reg.onPaint = onPaint;
    reg.onTick = onTick;
    reg.onNeedsTick = onNeedsTick;
    reg.onIntrinsicSize = onIntrinsicSize;

    reg.luaMethodCount = (int)(sizeof g_luaMethods / sizeof g_luaMethods[0]);
    reg.luaMethods = g_luaMethods;
    reg.onRegisterLua = NULL;

    return reg;
}

KUI_EXT_API void kuiext_shutdown(void) {
    g_host = NULL;
    g_frameCount = 0;
}

KUI_EXT_API const char* kuiext_getError(void) {
    return NULL;
}
