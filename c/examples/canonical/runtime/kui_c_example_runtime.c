/* Strict C11 (CMAKE_C_EXTENSIONS OFF) hides POSIX declarations in glibc: readlink
 * needs this before the first system header. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "kui_c_example_runtime.h"

#include <kui_c.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#define KUI_C_PATH_CAPACITY 32768

typedef struct ExampleRuntime {
    const KuiCExampleSpec* spec;
    KuiWindow* window;
    KuiWindow* second_window;
    KuiDocument* document;
    KuiDocument* second_document;
    KuiScriptEngine* script;
    KuiElement* status;
} ExampleRuntime;

static ExampleRuntime g_runtime;

static int status_ok(KuiStatus status, const char* expression) {
    if (status == KUI_OK) return 1;
    fprintf(stderr, "[%s] %s failed: %s (%d)\n",
            g_runtime.spec ? g_runtime.spec->canonical_target : "c-example",
            expression, kui_status_message(status), (int)status);
    return 0;
}

#define REQUIRE(expression)                                                   \
    do {                                                                      \
        if (!status_ok((expression), #expression)) return 0;                  \
    } while (0)

static int file_exists(const char* path) {
    FILE* stream = fopen(path, "rb");
    if (!stream) return 0;
    fclose(stream);
    return 1;
}

static void path_directory(char* path) {
    char* slash = strrchr(path, '\\');
    char* forward = strrchr(path, '/');
    if (forward && (!slash || forward > slash)) slash = forward;
    if (slash) *slash = '\0';
}

static int executable_directory(char* output, size_t capacity) {
#ifdef _WIN32
    DWORD length = GetModuleFileNameA(NULL, output, (DWORD)capacity);
    if (length == 0 || length >= capacity) return 0;
    output[length] = '\0';
#elif defined(__APPLE__)
    uint32_t length = (uint32_t)capacity;
    if (_NSGetExecutablePath(output, &length) != 0) return 0;
#else
    ssize_t length = readlink("/proc/self/exe", output, capacity - 1);
    if (length <= 0 || (size_t)length >= capacity) return 0;
    output[length] = '\0';
#endif
    path_directory(output);
    return 1;
}

static int join_path(char* output, size_t capacity,
                     const char* left, const char* right) {
    int written = snprintf(output, capacity, "%s/%s", left, right);
    return written > 0 && (size_t)written < capacity;
}

static int find_asset(const char* relative, char* output, size_t capacity) {
    char directory[KUI_C_PATH_CAPACITY];
    char candidate[KUI_C_PATH_CAPACITY];
    const char* prefixes[] = {"assets", "", "../assets", "../../assets"};
    size_t index;

    if (!relative || !*relative) return 0;
    if (file_exists(relative)) {
        snprintf(output, capacity, "%s", relative);
        return 1;
    }
    if (!executable_directory(directory, sizeof directory)) return 0;
    for (index = 0; index < sizeof prefixes / sizeof prefixes[0]; ++index) {
        char base[KUI_C_PATH_CAPACITY];
        if (prefixes[index][0]) {
            if (!join_path(base, sizeof base, directory, prefixes[index])) continue;
        } else {
            snprintf(base, sizeof base, "%s", directory);
        }
        if (!join_path(candidate, sizeof candidate, base, relative)) continue;
        if (file_exists(candidate)) {
            snprintf(output, capacity, "%s", candidate);
            return 1;
        }
    }
    return 0;
}

/* For the examples' own host code (see kui_c_example_runtime.h). */
int kui_c_example_find_asset(const char* relative, char* output, size_t capacity) {
    return find_asset(relative, output, capacity);
}

int kui_c_example_executable_directory(char* output, size_t capacity) {
    return executable_directory(output, capacity);
}

static void script_error(const char* error, size_t error_len,
                         const char* source, size_t source_len,
                         int line, void* user_data) {
    (void)user_data;
    fprintf(stderr, "[Lua] %.*s:%d: %.*s\n",
            (int)source_len, source, line, (int)error_len, error);
}

static int bind_script(ExampleRuntime* runtime) {
    REQUIRE(kui_script_engine_create(&runtime->script));
    REQUIRE(kui_script_engine_set_error_handler(runtime->script, script_error, NULL));
    REQUIRE(kui_script_engine_bind_document(runtime->script, runtime->document));
    REQUIRE(kui_window_set_script_engine(runtime->window, runtime->script));
    return 1;
}

static int init_extensions(ExampleRuntime* runtime) {
    char directory[KUI_C_PATH_CAPACITY];
    size_t loaded = 0;
    if (!executable_directory(directory, sizeof directory)) return 0;
    if (!status_ok(kui_document_init_extensions(
                       runtime->document, directory, 0, &loaded),
                   "kui_document_init_extensions")) {
        return 0;
    }
    fprintf(stderr, "[%s] extensions loaded=%zu from %s\n",
            runtime->spec->canonical_target, loaded, directory);
    return 1;
}

static int load_document(ExampleRuntime* runtime) {
    char path[KUI_C_PATH_CAPACITY];
    const char* requested = runtime->spec->asset;
    if (!find_asset(requested, path, sizeof path)) {
        fprintf(stderr, "[%s] asset not found: %s\n",
                runtime->spec->canonical_target, requested ? requested : "(null)");
        return 0;
    }
    REQUIRE(kui_document_load_html_file(runtime->document, path, 0));
    fprintf(stderr, "[%s] loaded %s\n", runtime->spec->canonical_target, path);
    return 1;
}

static void cleanup_runtime(ExampleRuntime* runtime) {
    if (runtime->status) kui_element_release(runtime->status);
    if (runtime->script) kui_script_engine_release(runtime->script);
    if (runtime->second_document) kui_document_release(runtime->second_document);
    if (runtime->document) kui_document_release(runtime->document);
    if (runtime->second_window) kui_window_release(runtime->second_window);
    if (runtime->window) kui_window_release(runtime->window);
    kui_platform_shutdown();
    memset(runtime, 0, sizeof *runtime);
}

static void fill_host(KuiCExampleHost* host, int argc, char** argv) {
    host->window = g_runtime.window;
    host->document = g_runtime.document;
    host->second_window = g_runtime.second_window;
    host->second_document = g_runtime.second_document;
    host->script = g_runtime.script;
    host->argc = argc;
    host->argv = argv;
}

int kui_c_example_run(const KuiCExampleSpec* spec, int argc, char** argv) {
    KuiWindowProps props;
    int devtools_port = 0;
    int env_devtools = 0;   /* KUI_EXAMPLE_DEVTOOLS_PORT was set */
    int exit_code = 0;
    int started = 0;
    int load_ok;

    if (!spec || !spec->canonical_target || !spec->title) return 2;
    memset(&g_runtime, 0, sizeof g_runtime);
    g_runtime.spec = spec;
    /* The command line belongs to the example's prepare hook (html_loader: sample name, --file,
     * window shape ...); the runtime always loads the packaged page first. */

    memset(&props, 0, sizeof props);
    props.title = spec->title;
    props.width = spec->width;
    props.height = spec->height;
    props.centered = 1;
    props.frameless = (spec->flags & KUI_C_EXAMPLE_FRAMELESS) != 0;
    props.no_decorations = props.frameless;
    props.transparent = (spec->flags & KUI_C_EXAMPLE_TRANSPARENT) != 0;
    props.always_on_top = (spec->flags & KUI_C_EXAMPLE_ALWAYS_ON_TOP) != 0;
    props.frameless_shadow = (spec->flags & KUI_C_EXAMPLE_FRAMELESS_SHADOW) != 0;
    if (spec->prepare) {
        int prepare_exit = 0;
        if (spec->prepare(argc, argv, &props, &prepare_exit) != 0) {
            fflush(stdout);
            return prepare_exit;
        }
    }

    if (!status_ok(kui_platform_init(), "kui_platform_init")) return 3;
    if (!status_ok(kui_window_create(&props, &g_runtime.window),
                   "kui_window_create")) {
        kui_platform_shutdown();
        return 4;
    }
    if (!status_ok(kui_window_get_document(g_runtime.window, &g_runtime.document),
                   "kui_window_get_document")) {
        cleanup_runtime(&g_runtime);
        return 5;
    }
    if (spec->flags & KUI_C_EXAMPLE_FRAMELESS_SIZEABLE) {
        kui_window_set_frameless_sizeable(g_runtime.window, 1);
    }
    /* Extensions before the script engine: the engine learns an extension element's Lua methods (<kui-editor>'s setValue,
     * getLanguage, ...) when it binds the document, so the extension directory has to be installed first, as in the C++ masters. */
    if (spec->flags & KUI_C_EXAMPLE_EXTENSIONS) init_extensions(&g_runtime);
    if (!bind_script(&g_runtime)) {
        cleanup_runtime(&g_runtime);
        return 6;
    }
    if (spec->before_load) {
        KuiCExampleHost host;
        fill_host(&host, argc, argv);
        if (spec->before_load(&host) != 0) {
            fprintf(stderr, "[%s] example before-load code failed\n", spec->canonical_target);
            cleanup_runtime(&g_runtime);
            return 9;
        }
    }
    load_ok = load_document(&g_runtime);
    if (!load_ok) {
        cleanup_runtime(&g_runtime);
        return 7;
    }
    kui_script_engine_execute_scripts(g_runtime.script);

    {
        /* Test hook shared with the Go and Rust runners: KUI_EXAMPLE_DEVTOOLS_PORT=<port>
         * starts DevTools (also for examples that start it themselves, overriding their port)
         * so scripts/verify_example_ports.py can click and read the DOM. */
        const char* env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
        int from_env = env_port && *env_port;
        env_devtools = from_env;
        if (from_env) devtools_port = atoi(env_port);
        if ((spec->flags & KUI_C_EXAMPLE_DEVTOOLS) || from_env) {
            kui_window_start_devtools(g_runtime.window, (unsigned short)devtools_port,
                                      &started);
            fprintf(stderr, "[%s] devtools started=%d\n",
                    spec->canonical_target, started);
        }
    }
    if (spec->flags & KUI_C_EXAMPLE_MULTIWINDOW) {
        KuiWindowProps second = props;
        second.title = "KUI C — second window";
        second.centered = 0;
        if (kui_window_create(&second, &g_runtime.second_window) == KUI_OK &&
            kui_window_get_document(g_runtime.second_window,
                                    &g_runtime.second_document) == KUI_OK) {
            kui_document_load_html(g_runtime.second_document,
                "<html><body style='padding:32px;background:#172554;color:white;font-family:sans-serif'>"
                "<h2>Second window through the C ABI</h2></body></html>", 0);
            kui_window_set_position(g_runtime.second_window, 80, 80);
            if (env_devtools) {
                /* Test hook (see the DevTools block above): window N listens on port + N - 1, so
                 * scripts/verify_example_ports.py can read the second window's DOM too. */
                int second_started = 0;
                kui_window_start_devtools(g_runtime.second_window,
                                          (unsigned short)(devtools_port + 1), &second_started);
                fprintf(stderr, "[%s] second window devtools started=%d port=%d\n",
                        spec->canonical_target, second_started, devtools_port + 1);
            }
        }
    }

    if (spec->ready) {
        KuiCExampleHost host;
        fill_host(&host, argc, argv);
        if (spec->ready(&host) != 0) {
            fprintf(stderr, "[%s] example host code failed\n", spec->canonical_target);
            cleanup_runtime(&g_runtime);
            return 9;
        }
    }

    if (!status_ok(kui_platform_run(&exit_code), "kui_platform_run")) exit_code = 8;
    cleanup_runtime(&g_runtime);
    return exit_code;
}
