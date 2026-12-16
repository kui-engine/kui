#ifndef KUI_C_EXAMPLE_RUNTIME_H
#define KUI_C_EXAMPLE_RUNTIME_H

#ifdef __cplusplus
#error "The canonical C examples must be compiled as C, not C++."
#endif

#include <kui_c.h>

/* Spec.flags. Every example is a hand-written entry, examples/c/<entry id>/main.c, that fills the Spec itself and keeps
 * its host logic (3D, media, network, extensions, script, tray, lottie, PDF ...) in its own ready / prepare / before_load
 * hook; the flags below are only the window and runtime options the runtime acts on before those hooks run. */
enum {
    KUI_C_EXAMPLE_EXTENSIONS = 1 << 0,
    KUI_C_EXAMPLE_DEVTOOLS = 1 << 1,
    KUI_C_EXAMPLE_FRAMELESS = 1 << 2,
    KUI_C_EXAMPLE_TRANSPARENT = 1 << 3,
    KUI_C_EXAMPLE_ALWAYS_ON_TOP = 1 << 4,
    /* 1 << 5 was "round corners"; no original sets a frame radius. */
    KUI_C_EXAMPLE_MULTIWINDOW = 1 << 6,
    /* 1 << 7 was "lottie" and 1 << 8 was "pdf": no entry set them; a page that needs either does it in its own ready hook. */
    /* 1 << 9 was "tray": apps/tray_icon_example now sets up its tray icon in its own entry. */
    KUI_C_EXAMPLE_FRAMELESS_SHADOW = 1 << 10,
    KUI_C_EXAMPLE_FRAMELESS_SIZEABLE = 1 << 11,
    /* 1 << 12 was "close together": apps/multi_window_animation creates and closes its own windows. */
};

/* What an example's host code gets once the page is loaded and the window is up (also given to
 * before_load, where the page is not loaded yet and the second window does not exist). The
 * runtime owns every handle here: use them, do not release them. */
typedef struct KuiCExampleHost {
    KuiWindow* window;
    KuiDocument* document;
    KuiWindow* second_window;     /* only with KUI_C_EXAMPLE_MULTIWINDOW, otherwise NULL */
    KuiDocument* second_document; /* idem */
    KuiScriptEngine* script;      /* bound to `document`; evaluates Lua (page scripts, form values) */
    int argc;                     /* the process's command line, as main() got it */
    char** argv;
} KuiCExampleHost;

/* The example's own host code (DOM lookups, event listeners, timers ...). Called once, on the
 * UI thread, after the page and the per-kind setup are done and before the event loop starts.
 * Return 0 on success; anything else aborts the example with exit code 9. */
typedef int (*KuiCExampleReadyFn)(const KuiCExampleHost* host);

/* Optional. Called once after the runtime has read the command line and before the platform and
 * the window exist: the place for environment variables KUI reads at start-up, the example's own
 * command line, and the window's creation properties (`props` is what kui_window_create gets).
 * Return 0 to go on; anything else ends the example right away with *exit_code (preset to 0),
 * e.g. after printing --help or --list. */
typedef int (*KuiCExamplePrepareFn)(int argc, char** argv, KuiWindowProps* props, int* exit_code);

/* Optional. Called once when the window, the document and the script engine exist (extensions
 * are initialised) but the page is not loaded yet: the place for custom elements, style
 * profiles, components. second_window / second_document are still NULL. Return 0 on success;
 * anything else aborts the example with exit code 9. */
typedef int (*KuiCExampleBeforeLoadFn)(const KuiCExampleHost* host);

typedef struct KuiCExampleSpec {
    const char* canonical_target;
    const char* title;
    int width;
    int height;
    unsigned flags;
    const char* asset;
    KuiCExampleReadyFn ready; /* NULL when the example is just the page */
    KuiCExamplePrepareFn prepare;       /* NULL unless the example defines it */
    KuiCExampleBeforeLoadFn before_load; /* idem */
} KuiCExampleSpec;

int kui_c_example_run(const KuiCExampleSpec* spec, int argc, char** argv);

/* Where the runtime looks for the example's own files, for host code that needs them too (the media
 * examples load native_media/sample.mp3 / .mp4): `relative` is tried as given, then under assets/ next
 * to the executable, next to the executable, and one and two directories up under assets/. Both return
 * 1 and fill `output` (NUL-terminated) on success, 0 when nothing was found / it does not fit. */
int kui_c_example_find_asset(const char* relative, char* output, size_t capacity);
/* The directory of the running executable (no trailing separator). */
int kui_c_example_executable_directory(char* output, size_t capacity);

#endif
