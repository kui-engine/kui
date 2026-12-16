/* apps/interop_example (C version). Same page (examples/apps/interop_example/page.html, shared by every language) and the same
 * host logic as the C++ master (main.cpp next to that page): the host and the page's Lua call each other through the script
 * interface every language has.
 *
 * - Lua -> host: kui_script_engine_register_function makes host_add / host_reverse / host_sum / host_is_prime global Lua
 *   functions; a call with wrong arguments returns nil (counted as a failure).
 * - Host -> Lua: kui_script_engine_call_function calls the page's luaGreet / luaFactorial / luaFibonacci / luaUpper by name; a
 *   missing name comes back unsuccessful with the error text.
 * - Events and attributes: Lua writes data-op / data-value on #eventBox and fires host-request; the host answers in data-result
 *   and data-replies and fires host-reply back.
 * - Async tasks: host_schedule(n) queues "count the primes below n" and returns the task id; a 30 ms interval timer does 2000
 *   numbers per tick and reports to Lua's onTask(id, "running" | "done", done, total, found); host_cancel(id) drops an unfinished
 *   task and returns how many numbers it had done (false when it is not queued).
 * - Round trips: 10000 calls of luaAdd, then luaHostLoop calling host_add 10000 times, timed with kui_platform_now.
 * - Call counts: the host counts every call of its functions and of the Lua functions it calls (Reset clears them).
 *
 * The host functions are registered in before_load (the engine exists, the page's scripts have not run yet); the window, the page
 * and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime (examples/c/runtime). */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stdint.h>

#define TASK_BATCH 2000 /* numbers per tick */
#define TASK_INTERVAL_MS 30
#define TASK_MAX 1000000 /* largest n host_schedule accepts */
#define BENCH_CALLS 10000
#define MAX_TASKS 64

static KuiDocument* g_doc;
static KuiScriptEngine* g_script;

/* ---- Call counts, shown in a fixed order ---- */
typedef struct {
    const char* name;
    int calls;
    int failed;
} Counter;

static Counter g_host_counters[] = {{"host_add", 0, 0},    {"host_reverse", 0, 0},  {"host_sum", 0, 0},
                                    {"host_is_prime", 0, 0}, {"host_schedule", 0, 0}, {"host_cancel", 0, 0}};
static Counter g_lua_counters[] = {{"luaGreet", 0, 0}, {"luaFactorial", 0, 0},   {"luaFibonacci", 0, 0}, {"luaUpper", 0, 0},
                                   {"noSuchFunction", 0, 0}, {"luaAdd", 0, 0}, {"luaHostLoop", 0, 0},  {"onTask", 0, 0}};
#define HOST_COUNTERS (sizeof g_host_counters / sizeof g_host_counters[0])
#define LUA_COUNTERS (sizeof g_lua_counters / sizeof g_lua_counters[0])
static int g_stats_queued;

static Counter* counter(Counter* list, size_t count, const char* name) {
    size_t i;
    for (i = 0; i < count; ++i)
        if (strcmp(list[i].name, name) == 0) return &list[i];
    return &list[0]; /* only the names listed above are passed */
}

/* A growable string. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} Text;

static void text_add(Text* text, const char* format, ...) {
    va_list args;
    int needed;
    va_start(args, format);
    needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed < 0) return;
    if (text->length + (size_t)needed + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 256;
        char* grown;
        while (text->length + (size_t)needed + 1 > capacity) capacity *= 2;
        grown = (char*)realloc(text->data, capacity);
        if (!grown) return;
        text->data = grown;
        text->capacity = capacity;
    }
    va_start(args, format);
    vsnprintf(text->data + text->length, text->capacity - text->length, format, args);
    va_end(args);
    text->length += (size_t)needed;
}

static const char* text_str(const Text* text) { return text->data ? text->data : ""; }

static void add_group(Text* html, const char* title, const Counter* list, size_t count) {
    size_t i;
    text_add(html, "<tr class=\"group\"><td colspan=\"3\">%s</td></tr>", title);
    for (i = 0; i < count; ++i)
        text_add(html, "<tr id=\"stat-%s\"><td>%s</td><td class=\"num\">%d</td><td class=\"num\">%d</td></tr>", list[i].name,
                 list[i].name, list[i].calls, list[i].failed);
}

static void render_stats(void) {
    Text html = {0};
    g_stats_queued = 0;
    add_group(&html, "Lua \xE2\x86\x92 host", g_host_counters, HOST_COUNTERS);
    add_group(&html, "Host \xE2\x86\x92 Lua", g_lua_counters, LUA_COUNTERS);
    kuex_set_inner_html(g_doc, "statsBody", text_str(&html));
    free(html.data);
}

static void on_stats_timer(void* user_data) {
    (void)user_data;
    render_stats();
}

/* The counts change with every call (one measurement is 20000 calls), so the table is not redrawn per call: one redraw is
 * queued and runs in the next timer callback, after the current code has finished. */
static void queue_stats(void) {
    KuiTimerId id;
    if (g_stats_queued) return;
    g_stats_queued = 1;
    kui_platform_set_timeout(on_stats_timer, NULL, 0, &id);
}

/* ---- Script values ---- */
static KuiCScriptValue sv_nil(void) {
    KuiCScriptValue value;
    memset(&value, 0, sizeof value);
    value.type = KUI_C_SCRIPT_NIL;
    return value;
}

static KuiCScriptValue sv_bool(int on) {
    KuiCScriptValue value = sv_nil();
    value.type = KUI_C_SCRIPT_BOOL;
    value.bool_value = on ? 1 : 0;
    return value;
}

static KuiCScriptValue sv_int(int64_t number) {
    KuiCScriptValue value = sv_nil();
    value.type = KUI_C_SCRIPT_INT;
    value.int_value = number;
    return value;
}

static KuiCScriptValue sv_float(double number) {
    KuiCScriptValue value = sv_nil();
    value.type = KUI_C_SCRIPT_FLOAT;
    value.float_value = number;
    return value;
}

static KuiCScriptValue sv_string(const char* text, size_t length) {
    KuiCScriptValue value = sv_nil();
    value.type = KUI_C_SCRIPT_STRING;
    value.string_value = text;
    value.string_len = length;
    return value;
}

static int is_number(const KuiCScriptValue* value) {
    return value->type == KUI_C_SCRIPT_INT || value->type == KUI_C_SCRIPT_FLOAT;
}

static double as_float(const KuiCScriptValue* value) {
    return value->type == KUI_C_SCRIPT_INT ? (double)value->int_value : value->float_value;
}

/* One host function: `body` fills *out (nil = wrong arguments, counted as a failure). */
typedef void (*HostBody)(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out);

typedef struct {
    const char* name;
    HostBody body;
} HostFunction;

static KuiStatus host_entry(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out, void* user_data) {
    const HostFunction* function = (const HostFunction*)user_data;
    Counter* item = counter(g_host_counters, HOST_COUNTERS, function->name);
    item->calls++;
    *out = sv_nil();
    function->body(args, count, out);
    if (out->type == KUI_C_SCRIPT_NIL) item->failed++;
    queue_stats();
    return KUI_OK;
}

/* A host call into Lua: counted, a failure when it does not succeed. The result is borrowed until the next script call. */
static int call_lua(const char* name, const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    Counter* item = counter(g_lua_counters, LUA_COUNTERS, name);
    int success = 0;
    item->calls++;
    *out = sv_nil();
    if (kui_script_engine_call_function(g_script, name, 0, args, count, &success, out) != KUI_OK) success = 0;
    if (!success) item->failed++;
    queue_stats();
    return success;
}

static int is_prime(int64_t n) {
    int64_t d;
    if (n < 2) return 0;
    for (d = 2; d * d <= n; ++d)
        if (n % d == 0) return 0;
    return 1;
}

/* Length in bytes of the UTF-8 code point starting with `lead` (reversing and counting go by code points). */
static size_t point_length(unsigned char lead) {
    if (lead >= 0xF0) return 4;
    if (lead >= 0xE0) return 3;
    if (lead >= 0xC0) return 2;
    return 1;
}

static size_t point_count(const char* text, size_t length) {
    size_t i = 0, points = 0;
    while (i < length) {
        size_t step = point_length((unsigned char)text[i]);
        i += step < length - i ? step : length - i;
        points++;
    }
    return points;
}

/* ---- Host functions for Lua ---- */

/* Two integers add up to an integer; with a fraction they add as floats; anything else is nil. */
static void host_add(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    if (count != 2 || !is_number(&args[0]) || !is_number(&args[1])) return;
    if (args[0].type == KUI_C_SCRIPT_INT && args[1].type == KUI_C_SCRIPT_INT)
        *out = sv_int(args[0].int_value + args[1].int_value);
    else
        *out = sv_float(as_float(&args[0]) + as_float(&args[1]));
}

static char* g_reverse_buffer; /* the result string has to outlive the callback; KUI copies it right after */

static void host_reverse(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    const char* text;
    size_t length, i;
    char* buffer;
    if (count != 1 || args[0].type != KUI_C_SCRIPT_STRING) return;
    text = args[0].string_value ? args[0].string_value : "";
    length = args[0].string_len;
    buffer = (char*)realloc(g_reverse_buffer, length + 1);
    if (!buffer) return;
    g_reverse_buffer = buffer;
    for (i = 0; i < length;) {
        size_t step = point_length((unsigned char)text[i]);
        if (step > length - i) step = length - i;
        memcpy(buffer + length - i - step, text + i, step);
        i += step;
    }
    buffer[length] = '\0';
    *out = sv_string(buffer, length);
}

/* Any number of numbers; all integers give an integer. */
static void host_sum(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    int64_t whole = 0;
    double real = 0;
    int all_int = 1;
    size_t i;
    for (i = 0; i < count; ++i) {
        if (!is_number(&args[i])) return;
        if (args[i].type == KUI_C_SCRIPT_INT)
            whole += args[i].int_value;
        else
            all_int = 0;
        real += as_float(&args[i]);
    }
    *out = all_int ? sv_int(whole) : sv_float(real);
}

/* Integers 0 .. 2^31-1 only (trial division up to the square root). */
static void host_is_prime(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    if (count != 1 || args[0].type != KUI_C_SCRIPT_INT) return;
    if (args[0].int_value < 0 || args[0].int_value > 2147483647) return;
    *out = sv_bool(is_prime(args[0].int_value));
}

/* ---- Async tasks: queued, done in batches by a timer, progress reported to Lua's onTask ---- */
typedef struct {
    int id;
    int total;
    int done;
    int found;
} Task;

static Task g_tasks[MAX_TASKS];
static int g_task_count;
static int g_next_task = 1;
static KuiTimerId g_task_timer;

static void stop_task_timer(void) {
    if (g_task_timer) kui_platform_clear_timer(g_task_timer);
    g_task_timer = 0;
}

static void remove_task(int index) {
    memmove(&g_tasks[index], &g_tasks[index + 1], (size_t)(g_task_count - index - 1) * sizeof(Task));
    g_task_count--;
}

static void on_task_timer(void* user_data) {
    Task task;
    int end, n, finished;
    KuiCScriptValue args[5], result;
    (void)user_data;
    if (g_task_count == 0) {
        stop_task_timer();
        return;
    }
    task = g_tasks[0];
    end = task.done + TASK_BATCH < task.total ? task.done + TASK_BATCH : task.total;
    for (n = task.done; n < end; ++n)
        if (is_prime(n)) task.found++;
    task.done = end;
    finished = task.done == task.total;
    if (finished)
        remove_task(0);
    else
        g_tasks[0] = task;
    if (g_task_count == 0) stop_task_timer();
    args[0] = sv_int(task.id);
    args[1] = sv_string(finished ? "done" : "running", finished ? 4 : 7);
    args[2] = sv_int(task.done);
    args[3] = sv_int(task.total);
    args[4] = sv_int(task.found);
    call_lua("onTask", args, 5, &result);
}

static void host_schedule(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    if (count != 1 || args[0].type != KUI_C_SCRIPT_INT) return;
    if (args[0].int_value < 2 || args[0].int_value > TASK_MAX || g_task_count == MAX_TASKS) return;
    g_tasks[g_task_count].id = g_next_task;
    g_tasks[g_task_count].total = (int)args[0].int_value;
    g_tasks[g_task_count].done = 0;
    g_tasks[g_task_count].found = 0;
    g_task_count++;
    if (!g_task_timer) kui_platform_set_interval(on_task_timer, NULL, TASK_INTERVAL_MS, &g_task_timer);
    *out = sv_int(g_next_task++);
}

static void host_cancel(const KuiCScriptValue* args, size_t count, KuiCScriptValue* out) {
    int i;
    if (count != 1 || args[0].type != KUI_C_SCRIPT_INT) return;
    for (i = 0; i < g_task_count; ++i) {
        if (g_tasks[i].id != args[0].int_value) continue;
        *out = sv_int(g_tasks[i].done);
        remove_task(i);
        if (g_task_count == 0) stop_task_timer();
        return;
    }
    *out = sv_bool(0);
}

static const HostFunction k_host_functions[] = {
    {"host_add", host_add},           {"host_reverse", host_reverse},   {"host_sum", host_sum},
    {"host_is_prime", host_is_prime}, {"host_schedule", host_schedule}, {"host_cancel", host_cancel},
};

/* ---- Host -> Lua ---- */

/* How a result reads in the log: strings quoted, integers as they are, a failure as "failed: <error>". */
static void add_result(Text* log, const char* call, int success, const KuiCScriptValue* value) {
    if (log->length) text_add(log, "\n");
    if (!success) {
        char error[512];
        size_t length = 0;
        error[0] = '\0';
        kui_script_engine_get_last_error(g_script, error, sizeof error, &length);
        text_add(log, "%s failed: %s", call, error);
        return;
    }
    switch (value->type) {
    case KUI_C_SCRIPT_STRING:
        text_add(log, "%s = \"%.*s\"", call, (int)value->string_len, value->string_value ? value->string_value : "");
        break;
    case KUI_C_SCRIPT_INT: text_add(log, "%s = %lld", call, (long long)value->int_value); break;
    case KUI_C_SCRIPT_BOOL: text_add(log, "%s = %s", call, value->bool_value ? "true" : "false"); break;
    case KUI_C_SCRIPT_NIL: text_add(log, "%s = nil", call); break;
    default: text_add(log, "%s = (other)", call); break;
    }
}

static void on_host_run(KuiEvent* event, void* user_data) {
    Text log = {0};
    KuiCScriptValue arg, result;
    int ok;
    (void)event;
    (void)user_data;
    arg = sv_string("KUI", 3);
    ok = call_lua("luaGreet", &arg, 1, &result);
    add_result(&log, "luaGreet(\"KUI\")", ok, &result);
    arg = sv_int(10);
    ok = call_lua("luaFactorial", &arg, 1, &result);
    add_result(&log, "luaFactorial(10)", ok, &result);
    arg = sv_int(20);
    ok = call_lua("luaFibonacci", &arg, 1, &result);
    add_result(&log, "luaFibonacci(20)", ok, &result);
    arg = sv_string("hello world", 11);
    ok = call_lua("luaUpper", &arg, 1, &result);
    add_result(&log, "luaUpper(\"hello world\")", ok, &result);
    ok = call_lua("noSuchFunction", NULL, 0, &result);
    add_result(&log, "noSuchFunction()", ok, &result);
    kuex_set_text(g_doc, "hostLog", text_str(&log));
    free(log.data);
}

/* ---- Events and attributes ---- */

/* An attribute of any length, malloc'd (empty string when absent); free() it. */
static char* attr_dup(KuiElement* element, const char* name) {
    size_t length = 0;
    char* text;
    if (kui_element_get_attribute(element, name, 0, NULL, 0, &length) != KUI_OK) length = 0;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    text[0] = '\0';
    if (length && kui_element_get_attribute(element, name, 0, text, length + 1, NULL) != KUI_OK) text[0] = '\0';
    return text;
}

static int g_replies;

static void on_host_request(KuiEvent* event, void* user_data) {
    KuiElement* box = kuex_by_id(g_doc, "eventBox");
    char* op;
    char* value;
    char number[32];
    (void)event;
    (void)user_data;
    if (!box) return;
    op = attr_dup(box, "data-op");
    value = attr_dup(box, "data-value");
    if (op && value) {
        const size_t length = strlen(value);
        if (strcmp(op, "upper") == 0) {
            size_t i;
            for (i = 0; i < length; ++i)
                if (value[i] >= 'a' && value[i] <= 'z') value[i] = (char)(value[i] - 'a' + 'A');
            kui_element_set_attribute(box, "data-result", 0, value, length);
        } else if (strcmp(op, "length") == 0) {
            snprintf(number, sizeof number, "%zu", point_count(value, length));
            kui_element_set_attribute(box, "data-result", 0, number, 0);
        } else if (strcmp(op, "words") == 0) {
            int words = 0, in_word = 0;
            size_t i;
            for (i = 0; i < length; ++i) {
                const char c = value[i];
                const int space = c == ' ' || c == '\t' || c == '\n' || c == '\r';
                if (!space && !in_word) words++;
                in_word = !space;
            }
            snprintf(number, sizeof number, "%d", words);
            kui_element_set_attribute(box, "data-result", 0, number, 0);
        } else {
            kui_element_set_attribute(box, "data-result", 0, "unknown op", 0);
        }
        snprintf(number, sizeof number, "%d", ++g_replies);
        kui_element_set_attribute(box, "data-replies", 0, number, 0);
        kui_element_dispatch_event(box, "host-reply", 0, 0, 0, NULL);
    }
    free(op);
    free(value);
    kui_element_release(box);
}

/* ---- Round trips ---- */
static void set_timing(const char* id, const char* direction, const char* name, double ms, int ok) {
    char text[200];
    snprintf(text, sizeof text, "%s: %d calls of %s in %.1f ms (%.2f \xC2\xB5s per call)%s", direction, BENCH_CALLS, name, ms,
             ms * 1000.0 / BENCH_CALLS, ok ? "" : ", wrong results");
    kuex_set_text(g_doc, id, text);
}

static void on_bench(KuiEvent* event, void* user_data) {
    double start = 0, end = 0;
    int ok = 1, i;
    KuiCScriptValue args[2], result;
    (void)event;
    (void)user_data;
    kui_platform_now(&start);
    for (i = 0; i < BENCH_CALLS; ++i) {
        args[0] = sv_int(i);
        args[1] = sv_int(1);
        if (!call_lua("luaAdd", args, 2, &result) || result.type != KUI_C_SCRIPT_INT || result.int_value != i + 1) ok = 0;
    }
    kui_platform_now(&end);
    set_timing("benchHost", "host \xE2\x86\x92 Lua", "luaAdd", end - start, ok);
    kui_platform_now(&start);
    args[0] = sv_int(BENCH_CALLS);
    ok = call_lua("luaHostLoop", args, 1, &result) && result.type == KUI_C_SCRIPT_INT && result.int_value == BENCH_CALLS;
    kui_platform_now(&end);
    set_timing("benchLua", "Lua \xE2\x86\x92 host", "host_add", end - start, ok);
}

static void on_stats_reset(KuiEvent* event, void* user_data) {
    size_t i;
    (void)event;
    (void)user_data;
    for (i = 0; i < HOST_COUNTERS; ++i) g_host_counters[i].calls = g_host_counters[i].failed = 0;
    for (i = 0; i < LUA_COUNTERS; ++i) g_lua_counters[i].calls = g_lua_counters[i].failed = 0;
    render_stats();
}

/* The two themes differ only by data-theme on <html>. */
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

/* Before the page loads: the host functions have to exist when the page's scripts run. */
static int before_load(const KuiCExampleHost* host) {
    size_t i;
    g_script = host->script;
    for (i = 0; i < sizeof k_host_functions / sizeof k_host_functions[0]; ++i) {
        if (kui_script_engine_register_function(g_script, k_host_functions[i].name, 0, host_entry, (void*)&k_host_functions[i],
                                                NULL) != KUI_OK)
            return 1;
    }
    return 0;
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    render_stats();
    if (kuex_on(g_doc, "hostRun", "click", on_host_run, NULL)) return 1;
    if (kuex_on(g_doc, "eventBox", "host-request", on_host_request, NULL)) return 1;
    if (kuex_on(g_doc, "benchRun", "click", on_bench, NULL)) return 1;
    if (kuex_on(g_doc, "statsReset", "click", on_stats_reset, NULL)) return 1;
    return kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "kui_interop_example",
    "KUI \xe2\x80\x94 Lua Interop",
    900, 700,
    0,
    "apps/interop_example/page.html",
    ready,
    NULL,
    before_load
};

int main(int argc, char** argv) {
    int code = kui_c_example_run(&k_example, argc, argv);
    stop_task_timer();
    free(g_reverse_buffer);
    return code;
}
