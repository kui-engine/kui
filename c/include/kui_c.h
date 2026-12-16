/* =========================================================================
 * kui_c.h - KUI C ABI Public Header
 *
 * Why this exists: the C++ SDK exposes STL types across the DLL boundary, so a
 * consumer must match the CRT flavour of the prebuilt binaries. This C ABI has
 * no CRT-matching constraint. The Windows GA matrix covers MSVC and clang-cl
 * with /MD, /MDd and /MTd consumers. Other compilers/platforms are deferred.
 * It is also the intended foundation for Go (cgo) and Rust (FFI) bindings.
 *
 * Status: Windows x64 Full Profile GA. Every KUI_C_API declaration in this
 * header (listed in sdk/c/abi/kui_c_3.exports) is implemented, exported and
 * covered by the product-major-3 ABI
 * freeze gate. The supported surface includes networking, Lua,
 * extension/media, Canvas/WebGL and the standalone 3D extension protocol.
 * Internal C++ implementation types and future native-only APIs are not part
 * of this compatibility claim.
 *
 * Design principles:
 *   - Opaque handles. No exposed struct layouts.
 *   - Status codes via KuiStatus. No exceptions cross the C ABI.
 *   - UTF-8 strings everywhere, with explicit length.
 *   - Explicit ownership, one rule with no exceptions: EVERY function that
 *     hands back a handle gives you a reference you must release. That applies
 *     to lookups (kui_document_get_element_by_id) exactly as it does to
 *     constructors (kui_document_create). See "Ownership" below.
 *   - Stable across product MAJOR version. The product-major export baseline is
 *     sdk/c/abi/kui_c_3.exports; existing functions, enum values and public
 *     structure layouts are immutable throughout 3.x.y.
 *
 * String conventions:
 *   - INPUT strings are (const char* ptr, size_t len). len == 0 means "use
 *     strlen(ptr)". NULL is accepted only where the individual function says
 *     so; required names, selectors, paths and source text reject NULL.
 *   - OUTPUT strings use the two-call pattern:
 *         kui_x_get_y(h, NULL, 0, &need);        // ask for the length
 *         buf = malloc(need + 1);                 // your allocator, your free
 *         kui_x_get_y(h, buf, need + 1, &need);   // fill it
 *     out_len always receives the byte length excluding the NUL terminator.
 *     A NUL is always written when buf_capacity > 0. If the buffer is too
 *     small the call returns KUI_ERR_BUFFER_TOO_SMALL, writes a truncated
 *     NUL-terminated string, and sets out_len to the length actually required.
 *     Nothing is ever allocated on your behalf, so nothing crosses the CRT
 *     heap boundary -- which is the whole point of this API.
 *
 * Ownership:
 *   Handles are reference-counted. A handle stays valid until you release it,
 *   even if the object leaves the DOM tree in the meantime -- so a KuiElement*
 *   never dangles the way a raw C++ Element* would. Releasing a handle does not
 *   destroy the underlying object unless yours was the last reference.
 *
 * Threading:
 *   Same rule as the C++ API: DOM mutation, layout and paint are main-thread
 *   only. Handle retain/release is atomic and safe from any thread.
 *
 * License: MIT (see LICENSE in the SDK package)
 * ========================================================================= */
#ifndef KUI_C_H_INCLUDED
#define KUI_C_H_INCLUDED

#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * Export macro
 *
 * Define KUI_C_STATIC when linking a static build of the C layer.
 * KUI_C_BUILDING_LIBRARY is defined by the kui_c build itself.
 * ------------------------------------------------------------------------- */
#if defined(KUI_C_STATIC)
    #define KUI_C_API
#elif defined(_WIN32)
    #if defined(KUI_C_BUILDING_LIBRARY)
        #define KUI_C_API __declspec(dllexport)
    #else
        #define KUI_C_API __declspec(dllimport)
    #endif
#elif defined(KUI_C_BUILDING_LIBRARY)
    #define KUI_C_API __attribute__((visibility("default")))
#else
    #define KUI_C_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Versioning
 * ------------------------------------------------------------------------- */
#define KUI_C_API_VERSION_MAJOR 3
#define KUI_C_API_VERSION_MINOR 62
#define KUI_C_API_VERSION_PATCH 0

/* Return library version (runtime, possibly different from compile-time macros). */
typedef struct {
    int major;
    int minor;
    int patch;
} KuiVersion;

/* [IMPLEMENTED] Runtime version of the loaded library. */
KUI_C_API KuiVersion kui_get_version(void);

/* ---------------------------------------------------------------------------
 * Status codes
 * ------------------------------------------------------------------------- */
typedef enum KuiStatus {
    KUI_OK                     = 0,
    KUI_ERR_INVALID_ARG        = 1,
    KUI_ERR_OUT_OF_MEMORY      = 2,
    KUI_ERR_NOT_FOUND          = 3,
    KUI_ERR_NOT_SUPPORTED      = 4,
    KUI_ERR_PARSE              = 5,
    KUI_ERR_IO                 = 6,
    KUI_ERR_PLUGIN_MISSING     = 7,
    /* An output buffer was too small. The call still wrote a truncated,
     * NUL-terminated string and set out_len to the length required. */
    KUI_ERR_BUFFER_TOO_SMALL   = 8,
    /* A C++ exception was caught at the ABI boundary. Exceptions never
     * propagate out of these functions. */
    KUI_ERR_INTERNAL           = 99
} KuiStatus;

/* [IMPLEMENTED] Static, never-NULL description. Does not allocate. */
KUI_C_API const char* kui_status_message(KuiStatus s);

/* ---------------------------------------------------------------------------
 * Opaque handle types
 * ------------------------------------------------------------------------- */
typedef struct KuiWindow      KuiWindow;
typedef struct KuiDocument    KuiDocument;
typedef struct KuiElement     KuiElement;
typedef struct KuiEvent       KuiEvent;

/* ---------------------------------------------------------------------------
 * 1. Platform: process lifecycle, event loop, timers            [IMPLEMENTED]
 *
 * There is no handle here, and no "application object". The draft declared a
 * KuiApplication* with kui_application_create/release, but KUI has no
 * Application class at all -- the corresponding C++ API is `kui::Platform`,
 * which is entirely static. Inventing a handle for it would have meant
 * fabricating an object the library does not have.
 *
 * Call order for a real GUI program:
 *     kui_platform_init();
 *     kui_window_create(&props, &win);
 *     kui_window_get_document(win, &doc);   // the window owns its document
 *     kui_document_load_html(doc, html, 0);
 *     kui_window_show(win);
 *     kui_platform_run(&exit_code);         // blocks until quit
 *     ... release handles ...
 *     kui_platform_shutdown();
 * ------------------------------------------------------------------------- */
KUI_C_API KuiStatus kui_platform_init(void);
KUI_C_API KuiStatus kui_platform_shutdown(void);

/* Runs the event loop until kui_platform_quit is called. BLOCKS. */
KUI_C_API KuiStatus kui_platform_run(int* out_exit_code);
KUI_C_API KuiStatus kui_platform_quit(int exit_code);

/* Pump whatever is pending and return immediately -- for embedding KUI in a
 * host that owns its own loop. */
KUI_C_API KuiStatus kui_platform_poll_events(void);
/* Block until an event arrives or timeout_seconds elapses (negative = forever). */
KUI_C_API KuiStatus kui_platform_wait_events(double timeout_seconds);

typedef void (*KuiTaskFn)(void* user_data);
typedef uint64_t KuiTimerId;

/* Timers and idle callbacks run on the main thread from inside the event loop,
 * so they only fire while kui_platform_run / poll_events is active. Like every
 * other function in this header except kui_platform_post_to_main_thread, they
 * must be called on the main thread (the one that called kui_platform_init);
 * from any other thread, hand the work over with kui_platform_post_to_main_thread.
 *
 * user_data is passed through untouched and is never freed by KUI -- keep it
 * alive at least until the timer is cleared. A one-shot timeout does not need
 * clearing after it fires; an interval does. */
KUI_C_API KuiStatus kui_platform_set_timeout (KuiTaskFn fn, void* user_data,
                                       uint32_t delay_ms, KuiTimerId* out_id);
KUI_C_API KuiStatus kui_platform_set_interval(KuiTaskFn fn, void* user_data,
                                       uint32_t interval_ms, KuiTimerId* out_id);
KUI_C_API KuiStatus kui_platform_clear_timer (KuiTimerId id);
/* Run once when the loop next goes idle. Main thread only. */
KUI_C_API KuiStatus kui_platform_request_idle(KuiTaskFn fn, void* user_data);

/* Hand fn over to the main thread. This is the one function in this header that
 * may be called from ANY thread (worker threads, foreign runtimes' threads); use
 * it to bring results of background work back to the UI instead of polling.
 *
 * fn runs once on the main thread from inside the event loop (kui_platform_run,
 * wait_events or poll_events -- on Windows also inside modal loops such as
 * dragging a window border). It always runs asynchronously, even when posted
 * from the main thread itself; callbacks posted from one thread run in posting
 * order. A loop that is waiting for events is woken immediately.
 *
 * Returns KUI_ERR_NOT_SUPPORTED while the platform is not initialised (before
 * kui_platform_init or once kui_platform_shutdown has started). Then neither fn
 * nor discard_fn is called and user_data stays with the caller.
 *
 * Callbacks still queued when kui_platform_shutdown runs are not executed;
 * discard_fn (optional) is called for each of them instead, from inside
 * kui_platform_shutdown on its thread, so callback state can be released.
 * discard_fn must not call KUI. After KUI_OK exactly one of fn and discard_fn
 * is eventually called -- never both, and never on a thread other than the
 * main thread. */
KUI_C_API KuiStatus kui_platform_post_to_main_thread(KuiTaskFn fn, KuiTaskFn discard_fn,
                                                     void* user_data);
KUI_C_API KuiStatus kui_platform_set_f12_devtools_enabled(int enabled);

typedef struct KuiCMonitorInfo {
    float bounds_x, bounds_y, bounds_width, bounds_height;
    float work_x, work_y, work_width, work_height;
    float scale;
    int is_primary;
} KuiCMonitorInfo;
KUI_C_API KuiStatus kui_platform_get_primary_monitor(KuiCMonitorInfo* out_monitor);
/* The primary monitor's name - what kui::Platform::primaryMonitor().name reports (KuiCMonitorInfo has no name
 * field; kui_platform_get_monitor and the *_from_point / *_from_window getters return the name through a buffer
 * the same way). Buffer convention as for every string getter: NULL / capacity 0 queries the length through
 * out_len, a short buffer is truncated, NUL-terminated and reports KUI_ERR_BUFFER_TOO_SMALL with the full length. */
KUI_C_API KuiStatus kui_platform_get_primary_monitor_name(char* buf, size_t capacity, size_t* out_len);

/* ---------------------------------------------------------------------------
 * 2. Window                                                     [IMPLEMENTED]
 *
 * LIFETIME -- a third model, distinct from both of the others in this header:
 *   A window is uniquely owned (the C++ side hands back a unique_ptr), so there
 *   is no retain and kui_window_release DESTROYS the window rather than dropping
 *   a reference. Release each window handle exactly once.
 *
 *   For contrast: Document/Element handles are reference counted (release just
 *   drops your reference), and a KuiEvent* is a borrowed pointer valid only
 *   inside its callback.
 *
 * A window creates and owns its document; there is no way to attach an
 * externally created one, so the draft's kui_window_set_document could not be
 * implemented. Use kui_window_get_document, which hands back a counted
 * reference -- that reference keeps the document alive even after the window is
 * released.
 *
 * Releasing the window ends what the document had bound to the window's GPU
 * context, while that context still exists: WebGL canvases become context-lost
 * (their GL objects are freed; later WebGL calls from scripts return the
 * lost-context values), native GL canvases get KUI_GLCANVAS_EVENT_LOST
 * (section 21), and the document's extensions are unloaded (as by
 * kui_document_unload_all_extensions). The document itself stays usable (DOM,
 * layout), and the window and document handles may be released in either order.
 * ------------------------------------------------------------------------- */
typedef struct {
    const char* title;      /* UTF-8; NULL keeps the library default */
    size_t title_len;       /* bytes; 0 = strlen */
    int    width;           /* 0 = library default */
    int    height;
    int    min_width, min_height;   /* 0 = no constraint */
    int    max_width, max_height;   /* 0 = no limit */
    /* These two are phrased negatively on purpose. The library defaults are
     * "resizable" and "decorated", and every other field here treats 0 as
     * "use the default" -- so a positively-named `resizable` field would make a
     * zero-initialized struct mean "not resizable", and there is no setter to
     * change either one after creation. Negating them keeps memset(0) == the
     * ordinary window while still allowing both to be turned off. */
    int    no_resize;       /* 1 = fixed size */
    int    no_decorations;  /* 1 = no title bar or borders */
    /* 1 = per-pixel alpha window (same meaning as Electron's transparent:true): where the page paints nothing the
     * desktop shows through and the page decides the window's shape. Not `opacity` (which fades the whole window).
     * Use it with `frameless`; `frameless_shadow` still belongs to the rectangular native frame (it does not follow a
     * shape the page draws), and fully transparent pixels still receive mouse events. Needs a GPU framebuffer with alpha and a compositing window
     * system (otherwise the window silently stays opaque). 0 = ordinary opaque window. */
    int    transparent;
    int    always_on_top;
    int    maximized;
    int    centered;
    int    frameless;
    int    frameless_shadow;
    float  opacity;         /* 0 is treated as 1.0 (fully opaque) */
} KuiWindowProps;

/* Zero-initialize KuiWindowProps and only set what you care about: every field
 * treats 0 as "use the library default", so memset(&props, 0, sizeof props)
 * yields a normal resizable decorated window. */
/* Measured: the window is already VISIBLE when this returns -- creation shows
 * it, there is no hidden-until-show step. Call kui_window_hide immediately if
 * you need to set things up off-screen first. */
KUI_C_API KuiStatus kui_window_create (const KuiWindowProps* props, KuiWindow** out);
/* Destroys the window. */
KUI_C_API KuiStatus kui_window_release(KuiWindow* w);
KUI_C_API KuiStatus kui_window_show   (KuiWindow* w);
KUI_C_API KuiStatus kui_window_hide   (KuiWindow* w);
KUI_C_API KuiStatus kui_window_is_visible(KuiWindow* w, int* out_visible);

/* Yields a counted reference to the window's own document. */
KUI_C_API KuiStatus kui_window_get_document(KuiWindow* w, KuiDocument** out);

KUI_C_API KuiStatus kui_window_get_title(KuiWindow* w, char* buf, size_t buf_capacity,
                                         size_t* out_len);
KUI_C_API KuiStatus kui_window_set_title(KuiWindow* w, const char* title, size_t len);
KUI_C_API KuiStatus kui_window_get_size(KuiWindow* w, int* out_width, int* out_height);
/* Actually resizes the OS window. */
KUI_C_API KuiStatus kui_window_resize   (KuiWindow* w, int width, int height);
KUI_C_API KuiStatus kui_window_get_position(KuiWindow* w, int* out_x, int* out_y);
KUI_C_API KuiStatus kui_window_set_position(KuiWindow* w, int x, int y);
KUI_C_API KuiStatus kui_window_minimize (KuiWindow* w);
KUI_C_API KuiStatus kui_window_maximize (KuiWindow* w);
KUI_C_API KuiStatus kui_window_restore  (KuiWindow* w);
KUI_C_API KuiStatus kui_window_set_always_on_top(KuiWindow* w, int on_top);
KUI_C_API KuiStatus kui_window_set_opacity(KuiWindow* w, float opacity);
KUI_C_API KuiStatus kui_window_get_device_pixel_ratio(KuiWindow* w, float* out_ratio);
KUI_C_API KuiStatus kui_window_is_minimized(KuiWindow* w, int* out_minimized);
KUI_C_API KuiStatus kui_window_is_maximized(KuiWindow* w, int* out_maximized);
/* Forced close: does not dispatch the cancelable "close" window event and cannot be vetoed; destroys the
 * window (Linux / macOS only set the should-close flag). Use it when the decision to close is already made
 * (a Quit menu item, a confirmed flow, cleanup). */
KUI_C_API KuiStatus kui_window_close(KuiWindow* w);
/* Close request: goes through the same decision as the system's own close request (Alt+F4 / the title
 * bar's X on Windows, WM_DELETE_WINDOW on X11, windowShouldClose: on macOS) - the cancelable "close"
 * window event is dispatched (kui_window_add_event_listener; a listener calling preventDefault vetoes) - and
 * the window closes only if nobody vetoed (as kui_window_close would). A self-drawn close button of a
 * frameless window should call this so that a "unsaved changes, really close?" confirmation can intervene.
 * `out_closed` may be NULL; otherwise it receives 1 when the window is closed (Linux / macOS: the
 * should-close flag is set) and 0 when the request was vetoed, or when a request was already being decided:
 * calling this again from a "close" listener does not recurse, it reports 0 (call kui_window_close there
 * to close for real). Call it on the window's own thread. */
KUI_C_API KuiStatus kui_window_request_close(KuiWindow* w, int* out_closed);
KUI_C_API KuiStatus kui_window_should_close(KuiWindow* w, int* out_should_close);

typedef void (*KuiWindowResizeFn)(uint32_t width, uint32_t height, void* user_data);
/* Replaces the current resize callback. Pass NULL to clear it. */
KUI_C_API KuiStatus kui_window_on_resize(KuiWindow* w, KuiWindowResizeFn fn,
                                         void* user_data);
KUI_C_API KuiStatus kui_window_start_devtools(KuiWindow* w, uint16_t port,
                                              int* out_started);
KUI_C_API KuiStatus kui_window_get_devtools_url(KuiWindow* w, char* buf,
                                                size_t buf_capacity, size_t* out_len);
/* HWND on Windows, the window's content NSView* on macOS (its NSWindow is
 * [view window]), X11 Window on Linux. */
KUI_C_API KuiStatus kui_window_get_native_handle(KuiWindow* w, void** out_handle);

/* ---------------------------------------------------------------------------
 * 3. Document & DOM
 *
 * [IMPLEMENTED] create / retain / release / loading / stylesheets / document
 *               structure / selectors / create_element
 * ------------------------------------------------------------------------- */
KUI_C_API KuiStatus kui_document_create   (KuiDocument** out);
/* Add a reference. Pair every retain with a release. */
KUI_C_API KuiStatus kui_document_retain   (KuiDocument*  doc);
/* Drop a reference. Releasing NULL is an error, not a no-op, so that
 * double-release shows up instead of passing silently. */
KUI_C_API KuiStatus kui_document_release  (KuiDocument*  doc);

KUI_C_API KuiStatus kui_document_load_html       (KuiDocument* doc, const char* html, size_t html_len);
/* Load an HTML file as the document's content. A relative path resolves against the process's
 * current directory (not the executable's directory); pass an absolute path when the program
 * may be started from elsewhere. KUI_ERR_IO when the file cannot be opened (missing, a
 * directory, no permission): the document is left exactly as it was, including its base path.
 * An empty file is a valid load. On success the document's base path becomes the file's
 * directory, so relative resources in the page resolve against it. */
KUI_C_API KuiStatus kui_document_load_html_file  (KuiDocument* doc, const char* path, size_t path_len);
KUI_C_API KuiStatus kui_document_add_stylesheet  (KuiDocument* doc, const char* css,  size_t css_len);
KUI_C_API KuiStatus kui_document_clear_stylesheets(KuiDocument* doc);

KUI_C_API KuiStatus kui_document_root            (KuiDocument* doc, KuiElement** out);
KUI_C_API KuiStatus kui_document_body            (KuiDocument* doc, KuiElement** out);
KUI_C_API KuiStatus kui_document_head            (KuiDocument* doc, KuiElement** out);

KUI_C_API KuiStatus kui_document_get_element_by_id(KuiDocument* doc, const char* id, size_t id_len,
                                         KuiElement** out);
KUI_C_API KuiStatus kui_document_query_selector  (KuiDocument* doc, const char* sel, size_t sel_len,
                                        KuiElement** out);

KUI_C_API KuiStatus kui_document_query_selector_all(KuiDocument* doc, const char* sel, size_t sel_len,
                                          KuiElement** out_buf, size_t buf_capacity,
                                          size_t* out_count);

KUI_C_API KuiStatus kui_document_create_element(KuiDocument* doc, const char* tag, size_t tag_len,
                                      KuiElement** out);

/* ---------------------------------------------------------------------------
 * 4. Element manipulation
 *
 * [IMPLEMENTED] retain / release / tag / id / attributes / text / innerHTML /
 *               class helpers / selectors / traversal / tree mutation
 * ------------------------------------------------------------------------- */
/* Every function that hands back a KuiElement* already gave you a reference;
 * retain only when you want an ADDITIONAL one. Release each reference exactly
 * once. A released handle must not be used again.
 *
 * A handle keeps the element alive on its own, so it stays valid even after the
 * element is removed from the document -- unlike a raw C++ Element*. */
KUI_C_API KuiStatus kui_element_retain (KuiElement* el);
KUI_C_API KuiStatus kui_element_release(KuiElement* el);

KUI_C_API KuiStatus kui_element_get_tag_name(KuiElement* el, char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_element_get_id      (KuiElement* el, char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_element_get_class_name(KuiElement* el, char* buf,
                                                size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_element_set_class_name(KuiElement* el, const char* value,
                                                size_t value_len);

KUI_C_API KuiStatus kui_element_set_attribute(KuiElement* el, const char* name, size_t name_len,
                                    const char* value, size_t value_len);
KUI_C_API KuiStatus kui_element_get_attribute(KuiElement* el, const char* name, size_t name_len,
                                    char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_element_has_attribute(KuiElement* el, const char* name, size_t name_len,
                                    int* out_has);
KUI_C_API KuiStatus kui_element_remove_attribute(KuiElement* el, const char* name, size_t name_len);

/* Current state of a form control -- what the user typed or picked -- as opposed to the content
 * attributes kui_element_get_attribute reads (the initial value="..." / checked / selected).
 *
 * kui_element_get_value / set_value: <input>, <textarea>, <select> and <output> use their value;
 * <progress> and <meter> use the numeric value as decimal text ("%.15g"; set_value parses it,
 * KUI_ERR_INVALID_ARG when it is not a number). Any other element: KUI_ERR_NOT_SUPPORTED (use the
 * attribute). Setting does not dispatch input / change events, like assigning the DOM property.
 * get_value follows the usual two-call string convention (see kui_element_get_attribute). */
KUI_C_API KuiStatus kui_element_get_value(KuiElement* el, char* buf, size_t buf_capacity,
                                          size_t* out_len);
KUI_C_API KuiStatus kui_element_set_value(KuiElement* el, const char* value, size_t value_len);
/* Checked state of an <input> (*out_checked is 0 or 1; meaningful for checkbox and radio).
 * set_checked does not dispatch events. Any other element: KUI_ERR_NOT_SUPPORTED. */
KUI_C_API KuiStatus kui_element_get_checked(KuiElement* el, int* out_checked);
KUI_C_API KuiStatus kui_element_set_checked(KuiElement* el, int checked);
/* Selected option of a <select> (-1 = none). set_selected_index clamps like the DOM and does not
 * dispatch a change event. Any other element: KUI_ERR_NOT_SUPPORTED.
 * <select multiple> has an independent selected state per option: get_selected_index (and kui_element_get_value)
 * report the FIRST selected option, set_selected_index / set_value leave only the target selected (like the DOM
 * setters; -1 or out of range selects nothing). set_value matches the option's value only -- the value attribute, or for an
 * option without one its text with whitespace stripped and collapsed -- not the displayed text (<option value="l">L</option>
 * answers to "l", not "L"); on any <select> with no matching option it selects nothing
 * (selected index -1, like assigning select.value in a browser); a single-select drop-down does not re-select its
 * first option until options are added / removed or the form is reset. Read the whole selection with
 * kui_element_query_selector_all(select, "option:checked"); there is no per-option setter in the C ABI (use the
 * option's "selected" attribute through script or the DOM-level APIs). */
KUI_C_API KuiStatus kui_element_get_selected_index(KuiElement* el, int32_t* out_index);
KUI_C_API KuiStatus kui_element_set_selected_index(KuiElement* el, int32_t index);

KUI_C_API KuiStatus kui_element_set_text_content(KuiElement* el, const char* text, size_t text_len);
KUI_C_API KuiStatus kui_element_get_text_content(KuiElement* el, char* buf, size_t buf_capacity,
                                       size_t* out_len);
KUI_C_API KuiStatus kui_element_set_inner_html(KuiElement* el, const char* html, size_t html_len);
KUI_C_API KuiStatus kui_element_get_inner_html(KuiElement* el, char* buf, size_t buf_capacity,
                                     size_t* out_len);

KUI_C_API KuiStatus kui_element_class_list_add   (KuiElement* el, const char* token, size_t len);
KUI_C_API KuiStatus kui_element_class_list_remove(KuiElement* el, const char* token, size_t len);
KUI_C_API KuiStatus kui_element_class_list_toggle(KuiElement* el, const char* token, size_t len);
KUI_C_API KuiStatus kui_element_class_list_contains(KuiElement* el, const char* token, size_t len,
                                          int* out_contains);

KUI_C_API KuiStatus kui_element_query_selector(KuiElement* el, const char* sel, size_t sel_len,
                                                KuiElement** out);
KUI_C_API KuiStatus kui_element_query_selector_all(KuiElement* el, const char* sel, size_t sel_len,
                                                    KuiElement** out_buf, size_t buf_capacity,
                                                    size_t* out_count);

KUI_C_API KuiStatus kui_element_parent           (KuiElement* el, KuiElement** out);
KUI_C_API KuiStatus kui_element_first_child      (KuiElement* el, KuiElement** out);
KUI_C_API KuiStatus kui_element_last_child       (KuiElement* el, KuiElement** out);
KUI_C_API KuiStatus kui_element_next_sibling     (KuiElement* el, KuiElement** out);
KUI_C_API KuiStatus kui_element_previous_sibling (KuiElement* el, KuiElement** out);
KUI_C_API KuiStatus kui_element_child_count(KuiElement* el, size_t* out_count);

/* A child already in a tree is moved. KUI_ERR_INVALID_ARG if child is parent itself or
 * one of its ancestors (the tree would become a cycle). */
KUI_C_API KuiStatus kui_element_append_child(KuiElement* parent, KuiElement* child);
KUI_C_API KuiStatus kui_element_remove_child(KuiElement* parent, KuiElement* child);
KUI_C_API KuiStatus kui_element_remove      (KuiElement* el);
KUI_C_API KuiStatus kui_element_set_scroll_position(KuiElement* el, float left, float top);
KUI_C_API KuiStatus kui_element_scroll_by(KuiElement* el, float dx, float dy);
/* Like HTML focus(): focuses el only if it is a focusable area -- a form control (input other
 * than type=hidden, select, textarea, button), an a with href, the first summary of a details,
 * a dialog, an editing host (contenteditable), or any element with a valid tabindex (including
 * a negative one) -- that is not disabled, is rendered (not display:none / visibility:hidden),
 * is in the document and is not outside an open modal dialog. Otherwise nothing happens: focus
 * stays where it was and no event fires, and the call still returns KUI_OK (check with
 * kui_element_has_focus). Pending style changes are applied first, so an element shown just
 * before the call can take focus. Give a plain div tabindex -1 to focus it from code without
 * putting it into the Tab order. */
KUI_C_API KuiStatus kui_element_focus(KuiElement* el);
KUI_C_API KuiStatus kui_element_blur(KuiElement* el);

typedef struct {
    float x, y, width, height;
} KuiRect;

/* kui_element_get_bounding_rect and the other geometry accessors live in
 * section 6b, where the layout caveat that applies to all of them is stated
 * once instead of per function. */

/* ---------------------------------------------------------------------------
 * 5. Events                                                    [IMPLEMENTED]
 *
 * LIFETIME, and it differs from every other handle in this header:
 *   A KuiEvent* is valid ONLY for the duration of the callback it is passed to.
 *   Do not store it, and do not release it -- there is no kui_event_release.
 *   The underlying C++ Event is a stack object owned by the dispatcher and is
 *   not reference counted, so a saved pointer dangles the moment the callback
 *   returns. Copy out whatever you need before returning.
 *
 *   Handles obtained FROM an event (kui_event_get_target) are ordinary
 *   reference-counted element handles and DO need releasing.
 *
 * Callbacks run on the main thread, inside dispatch. Mutating the DOM from a
 * listener is allowed, the same as in the C++ API.
 * ------------------------------------------------------------------------- */
typedef void (*KuiEventListenerFn)(KuiEvent* evt, void* user_data);
typedef uint64_t KuiListenerId;

KUI_C_API KuiStatus kui_element_add_event_listener(KuiElement* el, const char* event_name, size_t len,
                                         KuiEventListenerFn fn, void* user_data,
                                         KuiListenerId* out_id);
/* Like kui_element_add_event_listener with a phase: capture != 0 registers a capture-phase listener,
 * which runs while the event travels down from the root to the target (first at the target itself),
 * before any non-capture listener; capture == 0 is the plain listener (target and bubbling phases).
 * stopPropagation in a capture listener ends the descent. Remove either kind with
 * kui_element_remove_event_listener. Additive, 3.61.8. */
KUI_C_API KuiStatus kui_element_add_event_listener_ex(KuiElement* el, const char* event_name,
                                                      size_t len, KuiEventListenerFn fn,
                                                      void* user_data, int capture,
                                                      KuiListenerId* out_id);

/* Removal needs the event name as well as the id: listener ids are scoped per
 * event type in the underlying API, so an id alone is ambiguous. (The earlier
 * draft omitted the name, which could not have been implemented.) */
KUI_C_API KuiStatus kui_element_remove_event_listener(KuiElement* el,
                                         const char* event_name, size_t len,
                                         KuiListenerId id);
/* Remove every listener registered for one event name. */
KUI_C_API KuiStatus kui_element_remove_event_listeners(KuiElement* el,
                                         const char* event_name, size_t len);

/* Dispatch a synthetic event at an element, running the normal capture/bubble
 * path so registered listeners see it. Without this there would be no way to
 * drive events from C at all -- the C++ dispatcher is not otherwise reachable.
 *
 * out_not_canceled (optional) receives 1 when no listener called
 * kui_event_prevent_default, matching the C++ dispatchEvent return.
 *
 * The element must be attached to a document, i.e. reachable from the document
 * root. An element from kui_document_create_element that nobody has inserted
 * yet, or one whose own subtree (or an ancestor) was removed again, is not:
 * KUI_ERR_INVALID_ARG, no listener runs and out_not_canceled is left untouched.
 * This carries no coordinates or key state -- see the devtools section for
 * synthetic mouse and keyboard injection. */
KUI_C_API KuiStatus kui_element_dispatch_event(KuiElement* el,
                                         const char* event_name, size_t len,
                                         int bubbles, int cancelable,
                                         int* out_not_canceled);

KUI_C_API KuiStatus kui_event_get_type      (KuiEvent* evt, char* buf, size_t buf_capacity, size_t* out_len);
/* Yields a reference the caller must release. KUI_ERR_NOT_FOUND if the target
 * is not an element (a text node, for instance). */
KUI_C_API KuiStatus kui_event_get_target    (KuiEvent* evt, KuiElement** out);
KUI_C_API KuiStatus kui_event_get_current_target(KuiEvent* evt, KuiElement** out);
/* relatedTarget of mouse events (mouseover / mouseout / mouseenter / mouseleave; for a
 * <kui-context-menu>'s "menu-open" it is the right-clicked element) and focus events
 * (focus / blur). Yields a reference the caller must release. KUI_ERR_NOT_FOUND when the
 * event has none or is of another kind. */
KUI_C_API KuiStatus kui_event_get_related_target(KuiEvent* evt, KuiElement** out);
KUI_C_API KuiStatus kui_event_prevent_default (KuiEvent* evt);
KUI_C_API KuiStatus kui_event_stop_propagation(KuiEvent* evt);
KUI_C_API KuiStatus kui_event_get_flags     (KuiEvent* evt, int* out_bubbles,
                                             int* out_cancelable,
                                             int* out_default_prevented);

/* Mouse accessors. All return KUI_ERR_NOT_SUPPORTED when the event is not a
 * mouse event, so a listener registered for several types can probe safely.
 *
 * Three coordinate spaces are exposed separately rather than behind one vague
 * "get_xy": client is viewport-relative, page includes scroll offset, offset is
 * relative to the target's padding box. page = client + the viewport (root element)
 * scroll; inner scroll containers do not count. offset is measured from the target's
 * padding edge in the target's own untransformed space (2D transforms of the target and
 * its ancestors are undone, and it moves with the scroll containers the target is in);
 * when the target has no layout box (display:none) offset equals page. Every mouse,
 * wheel, pointer and drag event gets them, including events from
 * kui_devtools_dispatch_mouse_event. */
KUI_C_API KuiStatus kui_event_mouse_get_client_xy(KuiEvent* evt, float* x, float* y);
KUI_C_API KuiStatus kui_event_mouse_get_page_xy  (KuiEvent* evt, float* x, float* y);
KUI_C_API KuiStatus kui_event_mouse_get_offset_xy(KuiEvent* evt, float* x, float* y);
/* out_button receives a KuiCMouseButton value. */
KUI_C_API KuiStatus kui_event_mouse_get_button   (KuiEvent* evt, int* out_button);

/* Keyboard accessors, likewise KUI_ERR_NOT_SUPPORTED for non-key events.
 *   key  -- "a", "Enter", "ArrowUp" (what the keypress means)
 *   code -- "KeyA", "Enter", "ArrowUp" (which physical key)  */
KUI_C_API KuiStatus kui_event_key_get_key (KuiEvent* evt, char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_event_key_get_code(KuiEvent* evt, char* buf, size_t buf_capacity, size_t* out_len);
/* Any out_* may be NULL if that modifier is not of interest. */
KUI_C_API KuiStatus kui_event_key_get_modifiers(KuiEvent* evt, int* out_ctrl, int* out_shift,
                                                int* out_alt, int* out_meta);
/* The legacy numeric key fields (UI Events "legacy" part: KeyboardEvent.keyCode / charCode / which, which ported
 * code and old pages still read), likewise KUI_ERR_NOT_SUPPORTED for non-key events and KUI_ERR_INVALID_ARG for a
 * NULL event or out pointer. The values are the engine's own (the same table the C++ KeyboardEvent and the Lua
 * event object use), so they match a browser's:
 *   key_code  -- keydown / keyup: the virtual key code (65 for the A key regardless of case, 13 Enter, 27 Escape,
 *                186 for ';'); keypress: equal to char_code. KeyboardEvent.which is the same value as key_code
 *                (there is no separate export for it).
 *   char_code -- nonzero only on keypress: the UTF-16 code unit of the produced character (13 for Enter; for a
 *                character outside the BMP the first unit, i.e. the high surrogate); 0 on keydown / keyup. */
KUI_C_API KuiStatus kui_event_key_get_key_code (KuiEvent* evt, uint32_t* out_key_code);
KUI_C_API KuiStatus kui_event_key_get_char_code(KuiEvent* evt, uint32_t* out_char_code);

/* Input accessors, likewise KUI_ERR_NOT_SUPPORTED for events that are not InputEvents
 * (kui_event_get_type_tag() == KUI_C_EVENT_INPUT). The `beforeinput` / `input` events that a user's edit of an
 * <input> or <textarea> produces are InputEvents; so are the composition* events (whose data is the composition
 * string). The `input` events of range / checkbox / radio / <select> / the date and colour pickers are plain
 * events, as in a browser.
 *   data         -- the inserted text for insertText / insertFromPaste / insertCompositionText. Edits that insert
 *                   nothing (deletions, undo / redo, line breaks) read "" (a browser's InputEvent.data is null there).
 *   input_type   -- the Input Events value: "insertText" (typing), "insertFromPaste", "insertCompositionText"
 *                   (IME preview and commit), "insertLineBreak" (Enter in a <textarea>), "deleteContentBackward",
 *                   "deleteContentForward", "deleteWordBackward", "deleteWordForward", "deleteByCut",
 *                   "historyUndo", "historyRedo". (composition* events report "insertText": they have no inputType.)
 *   is_composing -- 1 while an IME composition is in progress (input_type "insertCompositionText"), else 0. */
KUI_C_API KuiStatus kui_event_input_get_data        (KuiEvent* evt, char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_event_input_get_input_type  (KuiEvent* evt, char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_event_input_get_is_composing(KuiEvent* evt, int* out_is_composing);

/* ---------------------------------------------------------------------------
 * 6. Inline style                                              [IMPLEMENTED]
 *
 * This is the element's own `style="..."` declaration, not its computed style.
 *
 * Values come back SERIALIZED, which is not always the string that went in.
 * Measured examples: setting `color: red` reads back as `#ff0000`; lengths keep
 * their unit (`100px` stays `100px`). Compare against the serialized form, or
 * keep your own copy of what you set.
 * ------------------------------------------------------------------------- */
/* important != 0 sets the declaration as !important. */
KUI_C_API KuiStatus kui_element_set_style_property(KuiElement* el, const char* prop, size_t prop_len,
                                         const char* value, size_t value_len,
                                         int important);
/* KUI_ERR_NOT_FOUND when the property is not set on this element. */
KUI_C_API KuiStatus kui_element_get_style_property(KuiElement* el, const char* prop, size_t prop_len,
                                         char* buf, size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_element_remove_style_property(KuiElement* el, const char* prop, size_t prop_len);
KUI_C_API KuiStatus kui_element_style_property_is_important(KuiElement* el,
                                         const char* prop, size_t prop_len,
                                         int* out_important);

/* The whole declaration as text, equivalent to the style attribute's value. */
KUI_C_API KuiStatus kui_element_get_style_text(KuiElement* el, char* buf, size_t buf_capacity,
                                         size_t* out_len);
KUI_C_API KuiStatus kui_element_set_style_text(KuiElement* el, const char* css, size_t css_len);

/* Enumerate the properties actually set, for inspection tools:
 *     kui_element_get_style_property_count(el, &n);
 *     for (i = 0; i < n; ++i)
 *         kui_element_get_style_property_name(el, i, buf, sizeof buf, &len);
 * Indices are only stable until the declaration is modified. */
KUI_C_API KuiStatus kui_element_get_style_property_count(KuiElement* el, size_t* out_count);
KUI_C_API KuiStatus kui_element_get_style_property_name(KuiElement* el, size_t index,
                                         char* buf, size_t buf_capacity, size_t* out_len);

/* ---------------------------------------------------------------------------
 * 6b. Geometry                                                 [IMPLEMENTED]
 *
 * All of these read laid-out geometry, so they are only meaningful after layout
 * has run. On a document that was never attached to a window and never laid out,
 * they succeed and report zeroes rather than failing -- there is no error to
 * report, the boxes genuinely have no size yet.
 *
 * Every out_* pointer is optional; pass NULL for the values you do not need.
 * Passing all-NULL is an error, since the call would have no effect.
 * ------------------------------------------------------------------------- */
KUI_C_API KuiStatus kui_element_get_bounding_rect(KuiElement* el, KuiRect* out);

/* Padding box: what the element's content area actually is (left/top are the
 * border widths, width/height exclude a rendered scrollbar). Like browsers, all
 * four values are whole pixels: floor(x + 0.5) of the exact value. Use
 * kui_element_get_bounding_rect() when sub-pixel geometry is needed. */
KUI_C_API KuiStatus kui_element_get_client_metrics(KuiElement* el, float* out_left, float* out_top,
                                         float* out_width, float* out_height);
/* Border box relative to the offset parent. Like browsers, all four values are
 * whole pixels: left/top are rounded from the exact offset to the offset parent,
 * width/height from the exact border-box size, each as floor(x + 0.5). Use
 * kui_element_get_bounding_rect() when sub-pixel geometry is needed. */
KUI_C_API KuiStatus kui_element_get_offset_metrics(KuiElement* el, float* out_left, float* out_top,
                                         float* out_width, float* out_height);
/* Scroll position and the full scrollable extent. Like browsers, out_width /
 * out_height are whole pixels (floor(x + 0.5) of the exact extent); out_left /
 * out_top are the current scroll offset and are not rounded. */
KUI_C_API KuiStatus kui_element_get_scroll_metrics(KuiElement* el, float* out_left, float* out_top,
                                         float* out_width, float* out_height);

/* ---------------------------------------------------------------------------
 * 7. DevTools automation (implemented in v3.3.0)
 *
 * These functions provide direct (in-process) access to the DevTools command
 * dispatcher, without requiring a WebSocket connection.  Intended for:
 *   - Embedded test harnesses (CI screenshot diff, UI regression)
 *   - Automated interaction drivers (robot-framework style)
 *   - Headless CI pipelines (no browser required)
 *
 * All functions are main-thread-only (same threading rule as the C++ handlers).
 * Do NOT call from background threads.
 * ------------------------------------------------------------------------- */

/* NOTE on why these three enums carry a "C" in their names.
 *
 * KUI has a second, older C ABI: the extension protocol in
 * <kui/extension/kui_extension_api.h>, currently at v11 and in production use by
 * the editor, PDF and 3D extensions. It already defines enums named
 * "KuiMouseEventType", "KuiMouseButton" and "KuiKeyEventType" (no C), and it
 * cannot be changed without breaking every shipped extension.
 *
 * The draft version of this header reused those exact names with different values
 * and different members. Mouse button 0 means LEFT in the extension ABI but NONE
 * in the draft, and the event enums do not even describe the same set of events
 * (element-level enter/leave there; synthetic injection with a wheel event here).
 * Same name, different meaning is the one collision that must never ship: a
 * translation unit seeing both headers would silently reinterpret the values.
 *
 * Hence the C in KuiCMouseButton and the KUI_C_ prefix on the enumerators. The
 * two ABIs keep separate namespaces, and the distinct spellings make it obvious
 * at any call site which protocol is in play.
 */
typedef enum KuiCMouseEventType {
    KUI_C_MOUSE_MOVED    = 0,
    KUI_C_MOUSE_PRESSED  = 1,
    KUI_C_MOUSE_RELEASED = 2,
    KUI_C_MOUSE_WHEEL    = 3,
} KuiCMouseEventType;

typedef enum KuiCMouseButton {
    KUI_C_MOUSE_BUTTON_NONE   = 0,
    KUI_C_MOUSE_BUTTON_LEFT   = 1,
    KUI_C_MOUSE_BUTTON_MIDDLE = 2,
    KUI_C_MOUSE_BUTTON_RIGHT  = 3,
} KuiCMouseButton;

typedef enum KuiCKeyEventType {
    KUI_C_KEY_DOWN = 0,
    KUI_C_KEY_UP   = 1,
    KUI_C_KEY_CHAR = 2,
} KuiCKeyEventType;

/**
 * Inject a synthetic mouse event at (x, y) in viewport coordinates.
 *
 * @param doc        Target document.
 * @param type       KUI_C_MOUSE_MOVED | KUI_C_MOUSE_PRESSED | KUI_C_MOUSE_RELEASED | KUI_C_MOUSE_WHEEL
 * @param x          X coordinate (CSS pixels, viewport-relative).
 * @param y          Y coordinate (CSS pixels, viewport-relative).
 * @param button     KUI_C_MOUSE_BUTTON_LEFT | _MIDDLE | _RIGHT | _NONE
 * @param modifiers  Bitmask: 1=Alt, 2=Ctrl, 4=Meta, 8=Shift
 * @param click_count  Click count of this press / release, used like CDP Input.dispatchMouseEvent's
 *                    clickCount: 1 for a click, 2 for the second click of a double-click (fires
 *                    dblclick), 3 for a triple click; it becomes the detail of mousedown / mouseup /
 *                    click, however quickly the injected clicks follow each other. 0 lets the engine
 *                    count clicks from timing and distance like real input. Ignored for
 *                    KUI_C_MOUSE_MOVED / KUI_C_MOUSE_WHEEL.
 * @param delta_x    Wheel X delta (KUI_C_MOUSE_WHEEL only, otherwise 0).
 * @param delta_y    Wheel Y delta (KUI_C_MOUSE_WHEEL only, otherwise 0).
 * @return KUI_OK on success; KUI_ERR_INVALID_ARG for a null document, a negative
 *         click_count or an unknown event type / button / modifier bit;
 *         KUI_ERR_NOT_FOUND if the document has no event dispatcher.
 *         Coordinates are not range-checked.
 */
KUI_C_API KuiStatus kui_devtools_dispatch_mouse_event(
    KuiDocument*      doc,
    KuiCMouseEventType type,
    float             x,
    float             y,
    KuiCMouseButton    button,
    int               modifiers,
    int               click_count,
    float             delta_x,
    float             delta_y
);

/**
 * Inject a synthetic keyboard event to the currently focused element.
 *
 * @param doc          Target document.
 * @param type         KUI_C_KEY_DOWN | KUI_C_KEY_UP | KUI_C_KEY_CHAR
 * @param key          DOM key name (UTF-8, e.g. "Enter", "ArrowDown", "a").
 * @param key_len      Byte length of key; 0 = null-terminated.
 * @param code         Physical key code (UTF-8, e.g. "KeyA", "Enter"); may be NULL.
 * @param code_len     Byte length of code; 0 = null-terminated.
 * @param modifiers    Same bitmask as dispatchMouseEvent.
 * @param text         Character to input (KUI_C_KEY_CHAR only); may be NULL otherwise.
 * @param text_len     Byte length of text; 0 = null-terminated.
 * @param is_auto_repeat  Non-zero for held-key repeat events.
 * @return KUI_OK on success.
 */
KUI_C_API KuiStatus kui_devtools_dispatch_key_event(
    KuiDocument*    doc,
    KuiCKeyEventType type,
    const char*     key,        size_t key_len,
    const char*     code,       size_t code_len,
    int             modifiers,
    const char*     text,       size_t text_len,
    int             is_auto_repeat
);

/**
 * Retrieve the four-vertex box model for the element matching selector.
 *
 * Writes 32 floats into out_quads (content, padding, border, margin × 8 floats each),
 * and the element width/height into out_width / out_height.
 *
 * @param doc        Target document.
 * @param selector   CSS selector (UTF-8, null-terminated).
 * @param out_quads  Output buffer for 32 floats [content(8), padding(8), border(8), margin(8)].
 * @param out_width  Output: element width in CSS pixels.
 * @param out_height Output: element height in CSS pixels.
 * @return KUI_OK on success; KUI_ERR_INVALID_ARG for a null argument;
 *         KUI_ERR_NOT_FOUND if selector matches nothing.
 */
KUI_C_API KuiStatus kui_devtools_get_box_model(
    KuiDocument* doc,
    const char*  selector,
    float        out_quads[32],
    float*       out_width,
    float*       out_height
);

/**
 * Execute a raw CDP JSON command in-process and receive the JSON response.
 *
 * Equivalent to sending the command over WebSocket but without network overhead.
 * The response string is written into buf; out_len receives the actual byte count.
 * If buf_capacity is too small, the response is truncated and out_len reflects the
 * full required capacity (caller should retry with a larger buffer).
 *
 * @param doc           Target document.
 * @param json_command  Null-terminated JSON-RPC command string.
 * @param buf           Output buffer for the JSON response.
 * @param buf_capacity  Byte capacity of buf.
 * @param out_len       Output: actual response length (may exceed buf_capacity).
 * @return KUI_OK on success; KUI_ERR_BUFFER_TOO_SMALL if truncated.
 */
KUI_C_API KuiStatus kui_devtools_dispatch_command(
    KuiDocument* doc,
    const char*  json_command,
    char*        buf,
    size_t       buf_capacity,
    size_t*      out_len
);

/* ---------------------------------------------------------------------------
 * 8. Windows x64 Full Profile (additive product-major-3 surface)
 *
 * These APIs deliberately reuse opaque handles and caller-owned buffers. They
 * expose the native SDK facilities used by the networking, Lua, extension,
 * media, Canvas/WebGL, PDF and 3D examples without passing STL, exceptions or
 * C++ vtables across the DLL boundary.
 * ------------------------------------------------------------------------- */

typedef struct KuiScriptEngine    KuiScriptEngine;
typedef struct KuiHttpClient      KuiHttpClient;
typedef struct KuiHttpResponse    KuiHttpResponse;
typedef struct KuiExtensionResult KuiExtensionResult;

/* -- Platform services ---------------------------------------------------- */
KUI_C_API KuiStatus kui_platform_get_monitor_count(size_t* out_count);
KUI_C_API KuiStatus kui_platform_get_monitor(size_t index,
                                              KuiCMonitorInfo* out_monitor,
                                              char* name_buf, size_t name_capacity,
                                              size_t* out_name_len);
KUI_C_API KuiStatus kui_platform_get_primary_monitor_physical_size(float* out_width,
                                                                    float* out_height);
KUI_C_API KuiStatus kui_platform_get_clipboard_text(char* buf, size_t capacity,
                                                     size_t* out_len);
KUI_C_API KuiStatus kui_platform_set_clipboard_text(const char* text, size_t len);
KUI_C_API KuiStatus kui_platform_has_clipboard_text(int* out_has_text);
KUI_C_API KuiStatus kui_platform_get_os_name(char* buf, size_t capacity, size_t* out_len);
KUI_C_API KuiStatus kui_platform_get_os_version(char* buf, size_t capacity, size_t* out_len);

/* default_path is a suggested path, read the way browsers and desktop programs read it: an existing folder opens
 * the dialog there; "<existing folder>/<name>" opens it there and pre-fills <name> (the Save dialog's default file
 * name; the Open dialog pre-selects that file); a bare name only pre-fills the name; a parent folder that does not
 * exist is ignored. It wins over the system's memory of "the folder this program used last". filters are glob
 * patterns ("*.html"; "*.txt;*.md" on Windows puts several into one drop-down entry), one drop-down entry each,
 * applied by the Open and the Save dialog alike. allow_multiple is kept for source compatibility and is not read by
 * kui_platform_open_file_dialog / kui_platform_save_file_dialog (they select exactly one path); the multi-selection
 * dialog is kui_platform_open_files_dialog. */
typedef struct KuiCFileDialogOptions {
    const char* title;
    size_t title_len;
    const char* default_path;
    size_t default_path_len;
    const char* const* filters;
    size_t filter_count;
    int allow_multiple;
} KuiCFileDialogOptions;

/* File-dialog output is a one-shot operation. A 32768-byte UTF-8 buffer is
 * sufficient for the Windows path namespace; cancellation returns NOT_FOUND. */
KUI_C_API KuiStatus kui_platform_open_file_dialog(const KuiCFileDialogOptions* options,
                                                   char* buf, size_t capacity,
                                                   size_t* out_len);
/* Multi-selection Open dialog (the chosen paths do not fit one buffer sensibly, so they are read one by one). Runs
 * the modal dialog and keeps the chosen paths until the next call of this function: `out_count` receives how many
 * were chosen - 0 together with KUI_ERR_NOT_FOUND on cancellation, as the single-file dialogs report it. Read them
 * with kui_platform_open_files_dialog_get_path (index 0 .. out_count - 1, in the order the system reports them); a
 * path that does not fit the buffer reports its full length with KUI_ERR_BUFFER_TOO_SMALL, so the read can simply be
 * repeated with a bigger buffer - unlike the dialog, which is one-shot. options->allow_multiple is ignored (this
 * dialog always allows several). Call it on the main thread, like the other dialogs. */
KUI_C_API KuiStatus kui_platform_open_files_dialog(const KuiCFileDialogOptions* options,
                                                    size_t* out_count);
KUI_C_API KuiStatus kui_platform_open_files_dialog_get_path(size_t index, char* buf,
                                                             size_t capacity, size_t* out_len);
KUI_C_API KuiStatus kui_platform_save_file_dialog(const KuiCFileDialogOptions* options,
                                                   char* buf, size_t capacity,
                                                   size_t* out_len);
KUI_C_API KuiStatus kui_platform_select_folder_dialog(const char* title, size_t title_len,
                                                       char* buf, size_t capacity,
                                                       size_t* out_len);

/* -- Window Full Profile -------------------------------------------------- */
KUI_C_API KuiStatus kui_window_set_frameless_sizeable(KuiWindow* window, int enabled);
KUI_C_API KuiStatus kui_window_set_frame_radius(KuiWindow* window, float radius);
KUI_C_API KuiStatus kui_window_clear_frame_radius(KuiWindow* window);
KUI_C_API KuiStatus kui_window_get_devtools_port(KuiWindow* window, uint16_t* out_port);

typedef void (*KuiWindowEventFn)(KuiEvent* event, void* user_data);
KUI_C_API KuiStatus kui_window_add_event_listener(KuiWindow* window,
                                                   const char* event_name, size_t len,
                                                   KuiWindowEventFn fn, void* user_data,
                                                   int once, KuiListenerId* out_id);
KUI_C_API KuiStatus kui_window_remove_event_listener(KuiWindow* window,
                                                      const char* event_name, size_t len,
                                                      KuiListenerId id);
KUI_C_API KuiStatus kui_window_remove_event_listeners(KuiWindow* window,
                                                       const char* event_name, size_t len);

/* -- Event extensions ----------------------------------------------------- */
typedef enum KuiCEventTypeTag {
    KUI_C_EVENT_BASE = 0,
    KUI_C_EVENT_MOUSE = 1,
    KUI_C_EVENT_WHEEL = 2,
    KUI_C_EVENT_POINTER = 3,
    KUI_C_EVENT_KEYBOARD = 4,
    KUI_C_EVENT_FOCUS = 5,
    KUI_C_EVENT_INPUT = 6,
    KUI_C_EVENT_DRAG = 7
} KuiCEventTypeTag;
KUI_C_API KuiStatus kui_event_get_type_tag(KuiEvent* event, KuiCEventTypeTag* out_tag);
KUI_C_API KuiStatus kui_event_drag_get_file_count(KuiEvent* event, size_t* out_count);
KUI_C_API KuiStatus kui_event_drag_get_file(KuiEvent* event, size_t index,
                                             char* buf, size_t capacity, size_t* out_len);

/* -- Element specializations --------------------------------------------- */
/* kui_element_position_relative_to: pass NULL for the library defaults (the C++ Element::PositioningOptions
 * defaults): flip on, clamp_to_viewport on, offset 0, viewport_margin 8. A struct you fill in is taken as
 * written -- a zero-initialized one means flip off, clamp off, margin 0 -- so set all four fields. */
typedef struct KuiCPositioningOptions {
    int flip;
    int clamp_to_viewport;
    float offset;
    float viewport_margin;
} KuiCPositioningOptions;
KUI_C_API KuiStatus kui_element_position_relative_to(KuiElement* element,
                                                      KuiElement* anchor,
                                                      const char* placement,
                                                      size_t placement_len,
                                                      const KuiCPositioningOptions* options);

KUI_C_API KuiStatus kui_media_play(KuiElement* element);
KUI_C_API KuiStatus kui_media_pause(KuiElement* element);
KUI_C_API KuiStatus kui_media_set_src(KuiElement* element, const char* src, size_t len);
KUI_C_API KuiStatus kui_media_set_controls(KuiElement* element, int enabled);
KUI_C_API KuiStatus kui_media_set_current_time(KuiElement* element, double seconds);
KUI_C_API KuiStatus kui_media_get_current_time(KuiElement* element, double* out_seconds);
KUI_C_API KuiStatus kui_media_get_duration(KuiElement* element, double* out_seconds);
KUI_C_API KuiStatus kui_media_set_volume(KuiElement* element, float volume);
KUI_C_API KuiStatus kui_media_get_volume(KuiElement* element, float* out_volume);
KUI_C_API KuiStatus kui_media_set_muted(KuiElement* element, int muted);
KUI_C_API KuiStatus kui_media_get_muted(KuiElement* element, int* out_muted);
KUI_C_API KuiStatus kui_media_get_paused(KuiElement* element, int* out_paused);
KUI_C_API KuiStatus kui_media_get_ready_state(KuiElement* element, int* out_state);
KUI_C_API KuiStatus kui_media_get_network_state(KuiElement* element, int* out_state);
KUI_C_API KuiStatus kui_media_is_available(KuiElement* element, int* out_available);

KUI_C_API KuiStatus kui_lottie_set_src(KuiElement* element, const char* src, size_t len);
KUI_C_API KuiStatus kui_lottie_play(KuiElement* element);
KUI_C_API KuiStatus kui_lottie_pause(KuiElement* element);
KUI_C_API KuiStatus kui_lottie_get_complete(KuiElement* element, int* out_complete);
KUI_C_API KuiStatus kui_lottie_get_natural_size(KuiElement* element,
                                                 float* out_width, float* out_height);

/* -- Script engine (Lua; also powers Canvas2D and WebGL examples) ---------- */
typedef void (*KuiScriptErrorFn)(const char* error, size_t error_len,
                                 const char* source, size_t source_len,
                                 int line, void* user_data);
KUI_C_API KuiStatus kui_script_engine_create(KuiScriptEngine** out_engine);
KUI_C_API KuiStatus kui_script_engine_release(KuiScriptEngine* engine);
KUI_C_API KuiStatus kui_script_engine_bind_document(KuiScriptEngine* engine,
                                                     KuiDocument* document);
KUI_C_API KuiStatus kui_script_engine_unbind_document(KuiScriptEngine* engine);
KUI_C_API KuiStatus kui_script_engine_eval(KuiScriptEngine* engine,
                                            const char* code, size_t code_len,
                                            const char* source, size_t source_len,
                                            int* out_success,
                                            char* error_buf, size_t error_capacity,
                                            size_t* out_error_len);
KUI_C_API KuiStatus kui_script_engine_execute_scripts(KuiScriptEngine* engine);
KUI_C_API KuiStatus kui_script_engine_set_error_handler(KuiScriptEngine* engine,
                                                         KuiScriptErrorFn fn,
                                                         void* user_data);
KUI_C_API KuiStatus kui_window_set_script_engine(KuiWindow* window,
                                                  KuiScriptEngine* engine);

/* -- HTTP ----------------------------------------------------------------- */
typedef void (*KuiHttpResponseFn)(KuiHttpResponse* response, void* user_data);
KUI_C_API KuiStatus kui_http_client_create(KuiHttpClient** out_client);
KUI_C_API KuiStatus kui_http_client_release(KuiHttpClient* client);
KUI_C_API KuiStatus kui_http_client_set_user_agent(KuiHttpClient* client,
                                                    const char* user_agent, size_t len);
KUI_C_API KuiStatus kui_http_client_fetch_sync(KuiHttpClient* client,
                                                const char* url, size_t len,
                                                double timeout_seconds,
                                                KuiHttpResponse** out_response);
/* fn runs on an HTTP worker thread, NOT the main thread. It owns the response
 * handle and may read and release it there, but anything else (DOM, windows,
 * timers) must be handed to the main thread with kui_platform_post_to_main_thread
 * -- or use kui_http_client_fetch_async_on_main_thread instead. fn receives NULL
 * only if the response object cannot be allocated. Cancelled or failed requests
 * still call fn once, with the error in the response. */
KUI_C_API KuiStatus kui_http_client_fetch_async(KuiHttpClient* client,
                                                 const char* url, size_t len,
                                                 double timeout_seconds,
                                                 KuiHttpResponseFn fn, void* user_data);
/* Same request, but fn runs on the main thread from inside the event loop (see
 * kui_platform_post_to_main_thread), so it may use any KUI API directly. fn owns
 * the response handle. It is called once with NULL if the response cannot be
 * allocated, or -- from inside kui_platform_shutdown -- if the result is still
 * queued when the platform shuts down; then it must not call KUI. If the request
 * finishes after kui_platform_shutdown has started, fn is never called (the
 * process is ending; user_data is not released). Returns KUI_ERR_NOT_SUPPORTED
 * while the platform is not initialised. fn is only ever called on the main
 * thread. */
KUI_C_API KuiStatus kui_http_client_fetch_async_on_main_thread(KuiHttpClient* client,
                                                                const char* url, size_t len,
                                                                double timeout_seconds,
                                                                KuiHttpResponseFn fn,
                                                                void* user_data);
KUI_C_API KuiStatus kui_http_client_cancel_all(KuiHttpClient* client);
KUI_C_API KuiStatus kui_http_response_release(KuiHttpResponse* response);
KUI_C_API KuiStatus kui_http_response_get_status(KuiHttpResponse* response,
                                                  int* out_status_code);
KUI_C_API KuiStatus kui_http_response_get_body(KuiHttpResponse* response,
                                                uint8_t* buf, size_t capacity,
                                                size_t* out_len);
KUI_C_API KuiStatus kui_http_response_get_content_type(KuiHttpResponse* response,
                                                        char* buf, size_t capacity,
                                                        size_t* out_len);
KUI_C_API KuiStatus kui_http_response_get_error(KuiHttpResponse* response,
                                                 char* buf, size_t capacity,
                                                 size_t* out_len);

/* -- Dynamic extensions and the standalone 3D protocol ------------------- */
typedef enum KuiCExtensionValueType {
    KUI_C_EXT_NIL = 0,
    KUI_C_EXT_INT = 1,
    KUI_C_EXT_FLOAT = 2,
    KUI_C_EXT_STRING = 3,
    KUI_C_EXT_BOOL = 4
} KuiCExtensionValueType;
typedef struct KuiCExtensionValue {
    KuiCExtensionValueType type;
    int64_t int_value;
    double float_value;
    const char* string_value;
    size_t string_len;
    int bool_value;
} KuiCExtensionValue;
typedef struct KuiCExtensionPerfStats {
    double last_tick_ms, last_paint_ms, max_tick_ms, max_paint_ms;
    uint64_t tick_count, paint_count;
    double total_tick_ms, total_paint_ms;
} KuiCExtensionPerfStats;

KUI_C_API KuiStatus kui_document_init_extensions(KuiDocument* document,
                                                  const char* directory, size_t len,
                                                  size_t* out_loaded_count);
KUI_C_API KuiStatus kui_document_extension_is_loaded(KuiDocument* document,
                                                      const char* tag_name, size_t len,
                                                      int* out_loaded);
KUI_C_API KuiStatus kui_document_extension_invoke(KuiDocument* document,
                                                   KuiElement* element,
                                                   const char* method, size_t method_len,
                                                   const KuiCExtensionValue* args,
                                                   size_t arg_count, size_t max_results,
                                                   KuiExtensionResult** out_result);
KUI_C_API KuiStatus kui_extension_result_release(KuiExtensionResult* result);
/* A KUI_OK from kui_document_extension_invoke only means the result object was
 * produced; whether the call itself succeeded is out_status here:
 *   0 success, 1 null element, 2 element of another document, 3 method not found,
 *   4 wrong argument count, 5 too many results, 6 the extension callback failed.
 * kui_extension_result_get_error carries the message for non-zero values. */
KUI_C_API KuiStatus kui_extension_result_get_status(KuiExtensionResult* result,
                                                     int* out_status);
KUI_C_API KuiStatus kui_extension_result_get_count(KuiExtensionResult* result,
                                                    size_t* out_count);
KUI_C_API KuiStatus kui_extension_result_get_value(KuiExtensionResult* result,
                                                    size_t index,
                                                    KuiCExtensionValue* out_value);
KUI_C_API KuiStatus kui_extension_result_get_string(KuiExtensionResult* result,
                                                     size_t index,
                                                     char* buf, size_t capacity,
                                                     size_t* out_len);
KUI_C_API KuiStatus kui_extension_result_get_error(KuiExtensionResult* result,
                                                    char* buf, size_t capacity,
                                                    size_t* out_len);
KUI_C_API KuiStatus kui_document_extension_get_perf_stats(KuiDocument* document,
                                                           const char* tag_name, size_t len,
                                                           KuiCExtensionPerfStats* out_stats);
KUI_C_API KuiStatus kui_document_extension_reset_perf_stats(KuiDocument* document);

/* -- Custom elements ------------------------------------------------------ */
typedef void (*KuiCustomElementLifecycleFn)(KuiElement* element, void* user_data);
typedef void (*KuiCustomElementAttributeFn)(KuiElement* element,
                                            const char* name, size_t name_len,
                                            const char* old_value, size_t old_len,
                                            const char* new_value, size_t new_len,
                                            void* user_data);
typedef struct KuiCCustomElementCallbacks {
    KuiCustomElementLifecycleFn connected;
    KuiCustomElementLifecycleFn disconnected;
    KuiCustomElementAttributeFn attribute_changed;
    const char* const* observed_attributes;
    size_t observed_attribute_count;
    void* user_data;
} KuiCCustomElementCallbacks;
KUI_C_API KuiStatus kui_document_define_custom_element(KuiDocument* document,
                                                        const char* tag_name, size_t len,
                                                        const KuiCCustomElementCallbacks* callbacks);
KUI_C_API KuiStatus kui_document_custom_element_is_defined(KuiDocument* document,
                                                            const char* tag_name, size_t len,
                                                            int* out_defined);

/* -- PDF ------------------------------------------------------------------ */
typedef struct KuiCPDFOptions {
    const char* title;
    const char* author;
    const char* subject;
    const char* keywords;
    const char* creator;
    const char* creation_date;
    float page_width_pt;
    float page_height_pt;
    int rasterize_fonts;
    int generate_outline;
} KuiCPDFOptions;
KUI_C_API KuiStatus kui_document_print_to_pdf(KuiDocument* document,
                                               const char* path, size_t path_len,
                                               const KuiCPDFOptions* options,
                                               int* out_written);

/* ---------------------------------------------------------------------------
 * 9. Common window, DOM and platform operations (additive, 3.61.8)
 *
 * Window close / focus notifications are not repeated here: register "close"
 * (cancelable -- kui_event_prevent_default keeps the window open), "focus" or
 * "blur" with kui_window_add_event_listener. Element listeners have no capture
 * option because the native API has none either.
 * ------------------------------------------------------------------------- */

/* -- Window: focus, cursor, fullscreen, frame ------------------------------ */
/* Values match the native CursorType (CSS cursor keywords). */
typedef enum KuiCCursor {
    KUI_C_CURSOR_AUTO = 0, KUI_C_CURSOR_DEFAULT, KUI_C_CURSOR_POINTER,
    KUI_C_CURSOR_CROSSHAIR, KUI_C_CURSOR_TEXT, KUI_C_CURSOR_MOVE,
    KUI_C_CURSOR_NOT_ALLOWED, KUI_C_CURSOR_GRAB, KUI_C_CURSOR_GRABBING,
    KUI_C_CURSOR_WAIT, KUI_C_CURSOR_PROGRESS, KUI_C_CURSOR_HELP,
    KUI_C_CURSOR_CONTEXT_MENU,
    KUI_C_CURSOR_N_RESIZE, KUI_C_CURSOR_E_RESIZE, KUI_C_CURSOR_S_RESIZE,
    KUI_C_CURSOR_W_RESIZE, KUI_C_CURSOR_NE_RESIZE, KUI_C_CURSOR_NW_RESIZE,
    KUI_C_CURSOR_SE_RESIZE, KUI_C_CURSOR_SW_RESIZE, KUI_C_CURSOR_EW_RESIZE,
    KUI_C_CURSOR_NS_RESIZE, KUI_C_CURSOR_NESW_RESIZE, KUI_C_CURSOR_NWSE_RESIZE,
    KUI_C_CURSOR_COL_RESIZE, KUI_C_CURSOR_ROW_RESIZE
} KuiCCursor;
KUI_C_API KuiStatus kui_window_focus(KuiWindow* window);
KUI_C_API KuiStatus kui_window_has_focus(KuiWindow* window, int* out_focused);
/* Switches the cursor immediately; the next hover change re-applies the CSS
 * `cursor` of the content under the pointer (as with script-set cursors). */
KUI_C_API KuiStatus kui_window_set_cursor(KuiWindow* window, KuiCCursor cursor);
KUI_C_API KuiStatus kui_window_set_cursor_visible(KuiWindow* window, int visible);
KUI_C_API KuiStatus kui_window_set_fullscreen(KuiWindow* window, int fullscreen);
KUI_C_API KuiStatus kui_window_is_fullscreen(KuiWindow* window, int* out_fullscreen);
/* Switch the frameless mode and its shadow after creation. */
KUI_C_API KuiStatus kui_window_set_frameless(KuiWindow* window, int frameless);
KUI_C_API KuiStatus kui_window_set_frameless_shadow(KuiWindow* window, int shadow);
/* Any out_* may be NULL. */
KUI_C_API KuiStatus kui_window_get_frame_state(KuiWindow* window, int* out_frameless,
                                                int* out_shadow, int* out_sizeable);
/* Per-corner radii in CSS px (kui_window_set_frame_radius sets all four). */
KUI_C_API KuiStatus kui_window_set_frame_radii(KuiWindow* window, float top_left,
                                                float top_right, float bottom_right,
                                                float bottom_left);
/* KUI_ERR_NOT_FOUND when no radius is set. */
KUI_C_API KuiStatus kui_window_get_frame_radii(KuiWindow* window, float* out_top_left,
                                                float* out_top_right,
                                                float* out_bottom_right,
                                                float* out_bottom_left);
/* Viewport pixels; moves the IME candidate window to follow a custom caret. */
KUI_C_API KuiStatus kui_window_set_ime_candidate_pos(KuiWindow* window, float x, float y);

/* -- DOM: tree editing, selectors, serialization -------------------------- */
/* Inserts child before ref_child; ref_child NULL appends. A child that is already
 * in a tree is moved. KUI_ERR_NOT_FOUND if ref_child is not a child of parent. */
KUI_C_API KuiStatus kui_element_insert_before(KuiElement* parent, KuiElement* child,
                                               KuiElement* ref_child);
/* KUI_ERR_NOT_FOUND if old_child is not a child of parent. */
KUI_C_API KuiStatus kui_element_replace_child(KuiElement* parent, KuiElement* new_child,
                                               KuiElement* old_child);
/* A detached copy; deep also copies the subtree. Yields a counted reference. */
KUI_C_API KuiStatus kui_element_clone(KuiElement* el, int deep, KuiElement** out);
KUI_C_API KuiStatus kui_element_matches(KuiElement* el, const char* sel, size_t sel_len,
                                         int* out_matches);
/* Nearest inclusive ancestor matching sel; KUI_ERR_NOT_FOUND if none. */
KUI_C_API KuiStatus kui_element_closest(KuiElement* el, const char* sel, size_t sel_len,
                                         KuiElement** out);
KUI_C_API KuiStatus kui_element_get_outer_html(KuiElement* el, char* buf,
                                                size_t buf_capacity, size_t* out_len);
/* getComputedStyle(el).getPropertyValue(name): the resolved value of a CSS
 * property by its kebab-case name ("display", "margin-inline-start" ...),
 * the same as Lua's getComputedStyle. Flushes pending style / layout first.
 * An unknown name or an element outside its document yields "" (KUI_OK). */
KUI_C_API KuiStatus kui_element_get_computed_style_value(KuiElement* el, const char* name,
                                                         size_t name_len, char* buf,
                                                         size_t buf_capacity,
                                                         size_t* out_len);
/* position: "beforebegin", "afterbegin", "beforeend" or "afterend". */
KUI_C_API KuiStatus kui_element_insert_adjacent_html(KuiElement* el,
                                                      const char* position, size_t position_len,
                                                      const char* html, size_t html_len);
/* Appends a text node (the C ABI has no handle type for text nodes). */
KUI_C_API KuiStatus kui_element_append_text(KuiElement* el, const char* text, size_t len);
KUI_C_API KuiStatus kui_element_has_focus(KuiElement* el, int* out_focused);
/* Pointer capture (Pointer Events): pointer moves and releases for pointer_id
 * keep going to el until released - together with the matching compatibility
 * "mousemove" / "mouseup" - and the "click" / "auxclick" that ends a press made
 * while it is captured is delivered to el too (not to the element under the
 * cursor). On release the order is pointerup, mouseup, lostpointercapture,
 * click. Pointer id 1 is the mouse. */
KUI_C_API KuiStatus kui_element_set_pointer_capture(KuiElement* el, int pointer_id);
KUI_C_API KuiStatus kui_element_release_pointer_capture(KuiElement* el, int pointer_id);
KUI_C_API KuiStatus kui_element_has_pointer_capture(KuiElement* el, int pointer_id,
                                                     int* out_captured);
/* Topmost element at a viewport point; KUI_ERR_NOT_FOUND if none. */
KUI_C_API KuiStatus kui_document_element_from_point(KuiDocument* doc, float x, float y,
                                                     KuiElement** out);
/* Same buffer protocol as kui_document_query_selector_all. class_name may hold
 * several space-separated classes (all must match). */
KUI_C_API KuiStatus kui_document_get_elements_by_class_name(KuiDocument* doc,
                                                             const char* class_name, size_t len,
                                                             KuiElement** out_buf,
                                                             size_t buf_capacity,
                                                             size_t* out_count);
KUI_C_API KuiStatus kui_document_get_elements_by_tag_name(KuiDocument* doc,
                                                           const char* tag_name, size_t len,
                                                           KuiElement** out_buf,
                                                           size_t buf_capacity,
                                                           size_t* out_count);

/* -- Platform: message box, URL, clock, monitor lookup -------------------- */
typedef enum KuiCMessageBoxType {
    KUI_C_MESSAGE_BOX_INFO = 0, KUI_C_MESSAGE_BOX_WARNING = 1,
    KUI_C_MESSAGE_BOX_ERROR = 2, KUI_C_MESSAGE_BOX_QUESTION = 3
} KuiCMessageBoxType;
typedef enum KuiCMessageBoxButtons {
    KUI_C_MESSAGE_BOX_OK = 0, KUI_C_MESSAGE_BOX_OK_CANCEL = 1,
    KUI_C_MESSAGE_BOX_YES_NO = 2, KUI_C_MESSAGE_BOX_YES_NO_CANCEL = 3
} KuiCMessageBoxButtons;
typedef enum KuiCMessageBoxResult {
    KUI_C_MESSAGE_BOX_RESULT_OK = 0, KUI_C_MESSAGE_BOX_RESULT_CANCEL = 1,
    KUI_C_MESSAGE_BOX_RESULT_YES = 2, KUI_C_MESSAGE_BOX_RESULT_NO = 3
} KuiCMessageBoxResult;
/* Modal; blocks until the user answers. out_result may be NULL. */
KUI_C_API KuiStatus kui_platform_message_box(const char* title, size_t title_len,
                                              const char* message, size_t message_len,
                                              KuiCMessageBoxType type,
                                              KuiCMessageBoxButtons buttons,
                                              KuiCMessageBoxResult* out_result);
/* Opens url with the system's default handler (browser, mail client...). */
KUI_C_API KuiStatus kui_platform_open_url(const char* url, size_t len);
/* Monotonic milliseconds since an arbitrary origin (the clock timers use). */
KUI_C_API KuiStatus kui_platform_now(double* out_ms);
/* The monitor containing a point in virtual-screen coordinates, or a window given
 * by its native handle (kui_window_get_native_handle), like the native API. */
KUI_C_API KuiStatus kui_platform_get_monitor_from_point(float x, float y,
                                                         KuiCMonitorInfo* out_monitor,
                                                         char* name_buf, size_t name_capacity,
                                                         size_t* out_name_len);
KUI_C_API KuiStatus kui_platform_get_monitor_from_window(void* native_window,
                                                          KuiCMonitorInfo* out_monitor,
                                                          char* name_buf, size_t name_capacity,
                                                          size_t* out_name_len);

/* ---------------------------------------------------------------------------
 * 10. Desktop integration (additive, 3.61.8): native menu bar, tray icon,
 *     keyboard shortcuts, toasts, screenshots
 *
 * Menus are described by plain structs. Every item carries an id chosen by the
 * caller; activating an item calls the menu's KuiMenuActivateFn with that id on
 * the main thread. The definition is copied, so the structs may be freed after
 * the call. kui_window_menu_set_checked / set_enabled update the copy and
 * rebuild the native menu. Callback user_data is never freed by KUI; it stays
 * referenced until the menu / tray / shortcut is replaced, removed or the
 * window is released.
 * ------------------------------------------------------------------------- */
typedef struct KuiCMenuItem {
    const char* text;               /* "&Open" -- & marks the mnemonic */
    size_t text_len;
    const char* shortcut_label;     /* display only, e.g. "Ctrl+O"; may be NULL */
    size_t shortcut_label_len;
    uint32_t id;                    /* passed to the activate callback */
    int separator;
    int disabled;
    int checkable;
    int checked;
    const struct KuiCMenuItem* children;  /* non-empty = submenu */
    size_t child_count;
} KuiCMenuItem;
typedef struct KuiCMenu {
    const char* text;               /* top-level title, e.g. "&File" */
    size_t text_len;
    const KuiCMenuItem* items;
    size_t item_count;
} KuiCMenu;
typedef void (*KuiMenuActivateFn)(uint32_t item_id, void* user_data);

/* Replaces the window's native menu bar. */
KUI_C_API KuiStatus kui_window_set_menu_bar(KuiWindow* window, const KuiCMenu* menus,
                                             size_t menu_count, KuiMenuActivateFn fn,
                                             void* user_data);
KUI_C_API KuiStatus kui_window_clear_menu_bar(KuiWindow* window);
/* KUI_ERR_NOT_FOUND if no item with item_id exists in the current menu bar. */
KUI_C_API KuiStatus kui_window_menu_set_checked(KuiWindow* window, uint32_t item_id,
                                                 int checked);
KUI_C_API KuiStatus kui_window_menu_set_enabled(KuiWindow* window, uint32_t item_id,
                                                 int enabled);

/* -- Tray icon (one per window) ------------------------------------------- */
typedef enum KuiCTrayEvent {
    KUI_C_TRAY_CLICK = 0, KUI_C_TRAY_DOUBLE_CLICK = 1, KUI_C_TRAY_RIGHT_CLICK = 2,
    KUI_C_TRAY_BALLOON_CLICK = 3
} KuiCTrayEvent;
typedef void (*KuiTrayEventFn)(KuiCTrayEvent event, void* user_data);
/* icon_path NULL / empty = the application icon. KUI_ERR_NOT_SUPPORTED when the
 * platform has no tray (or the shell refused the icon). */
KUI_C_API KuiStatus kui_window_tray_create(KuiWindow* window, const char* icon_path,
                                            size_t icon_path_len, const char* tooltip,
                                            size_t tooltip_len, int visible);
KUI_C_API KuiStatus kui_window_tray_destroy(KuiWindow* window);
KUI_C_API KuiStatus kui_window_tray_is_active(KuiWindow* window, int* out_active);
KUI_C_API KuiStatus kui_window_tray_set_visible(KuiWindow* window, int visible);
KUI_C_API KuiStatus kui_window_tray_is_visible(KuiWindow* window, int* out_visible);
KUI_C_API KuiStatus kui_window_tray_set_tooltip(KuiWindow* window, const char* tooltip,
                                                 size_t len);
KUI_C_API KuiStatus kui_window_tray_set_icon(KuiWindow* window, const char* icon_path,
                                              size_t len);
/* Right-click menu: the items of a single menu (same activate protocol). */
KUI_C_API KuiStatus kui_window_tray_set_context_menu(KuiWindow* window,
                                                      const KuiCMenuItem* items,
                                                      size_t item_count, KuiMenuActivateFn fn,
                                                      void* user_data);
KUI_C_API KuiStatus kui_window_tray_popup_context_menu(KuiWindow* window);
/* icon_type: 0 none, 1 info, 2 warning, 3 error (native TrayIcon::showBalloon). */
KUI_C_API KuiStatus kui_window_tray_show_balloon(KuiWindow* window, const char* title,
                                                  size_t title_len, const char* message,
                                                  size_t message_len, int icon_type,
                                                  int duration_ms);
/* One callback for all four tray events; NULL clears it. */
KUI_C_API KuiStatus kui_window_tray_set_event_callback(KuiWindow* window, KuiTrayEventFn fn,
                                                        void* user_data);
/* Fires the event as if the user did it (automation and tests). */
KUI_C_API KuiStatus kui_window_tray_simulate_event(KuiWindow* window, KuiCTrayEvent event);

/* -- Keyboard shortcuts (window-level) ----------------------------------- */
/* shortcut: "Ctrl+S", "Ctrl+Shift+F5", "Alt+Enter" ... (native ShortcutManager
 * syntax); KUI_ERR_INVALID_ARG if it cannot be parsed. fn runs on the main thread
 * when the window receives the key. Binding a combination that is already bound
 * replaces its callback and yields the same id; the previous user_data is then no
 * longer referenced. */
KUI_C_API KuiStatus kui_window_bind_shortcut(KuiWindow* window, const char* shortcut,
                                              size_t len, KuiTaskFn fn, void* user_data,
                                              uint32_t* out_id);
KUI_C_API KuiStatus kui_window_unbind_shortcut(KuiWindow* window, uint32_t id);
KUI_C_API KuiStatus kui_window_unbind_all_shortcuts(KuiWindow* window);
KUI_C_API KuiStatus kui_window_set_shortcuts_enabled(KuiWindow* window, int enabled);

/* -- Toasts (in-document notifications) ---------------------------------- */
typedef enum KuiCToastLevel {
    KUI_C_TOAST_INFO = 0, KUI_C_TOAST_SUCCESS = 1, KUI_C_TOAST_WARNING = 2,
    KUI_C_TOAST_ERROR = 3
} KuiCToastLevel;
typedef struct KuiCToastOptions {
    const char* message;     /* required */
    size_t message_len;
    const char* title;       /* optional */
    size_t title_len;
    KuiCToastLevel level;
    int duration_ms;         /* 0 = stays until dismissed */
    const char* position;    /* NULL = "bottom-right"; also top-left/-center/-right, bottom-left/-center */
    size_t position_len;
    int closable;
    const char* icon;        /* optional glyph; NULL = by level */
    size_t icon_len;
} KuiCToastOptions;
KUI_C_API KuiStatus kui_document_show_toast(KuiDocument* doc, const KuiCToastOptions* options,
                                             uint32_t* out_id);
KUI_C_API KuiStatus kui_document_dismiss_toast(KuiDocument* doc, uint32_t id);
KUI_C_API KuiStatus kui_document_dismiss_all_toasts(KuiDocument* doc);
KUI_C_API KuiStatus kui_document_get_toast_count(KuiDocument* doc, int* out_count);

/* -- Screenshot ----------------------------------------------------------- */
/* Renders a frame, reads it back and writes it as PNG (the window's current
 * content). out_saved (optional) is 0 when the renderer could not capture or
 * write the file. */
KUI_C_API KuiStatus kui_window_save_screenshot(KuiWindow* window, const char* path,
                                                size_t path_len, int* out_saved);

/* ---------------------------------------------------------------------------
 * 11. Application framework (additive, 3.61.8): router, data binding,
 *     animation state, Mutation / Resize / Intersection observers
 *
 * All of these are main-thread only, callbacks included. Every callback that
 * takes a release_fn (optional, may be NULL) calls it exactly once, when KUI no
 * longer references user_data: after the route / guard / subscription /
 * observer is removed and no longer running, or when the document (for router
 * entries) or the last handle (for observables and observers) goes away.
 * release_fn may run while a document is being destroyed, so it must not call
 * KUI. Element handles inside callback structs are borrowed: valid only during
 * the callback; kui_element_retain one to keep it. When a call fails,
 * release_fn is not called and user_data stays yours.
 * ------------------------------------------------------------------------- */

/* -- Router (one per document) ---------------------------------------------
 * A <kui-router-view> element in the page shows the current route's view (it
 * registers itself while it is in the document); any other container can be
 * registered with kui_document_router_register_view. A view's children are
 * replaced by the current route's view on every navigation.
 * Patterns use ":name" segments ("/users/:id"); "?a=1&b=2" is parsed as query. */
typedef struct KuiCKeyValue {
    const char* key;
    size_t key_len;
    const char* value;
    size_t value_len;
} KuiCKeyValue;
typedef struct KuiCRouteInfo {
    const char* path;      /* full path including the query, e.g. "/users/42?tab=1" */
    size_t path_len;
    const char* pattern;   /* matched pattern, empty when no route matched */
    size_t pattern_len;
    const char* query;     /* text after '?', empty if none */
    size_t query_len;
    const KuiCKeyValue* params;        /* ":name" segments */
    size_t param_count;
    const KuiCKeyValue* query_params;
    size_t query_param_count;
} KuiCRouteInfo;
/* Builds the view for the current route. Return a reference you own (for
 * example from kui_document_create_element); KUI takes it over. NULL leaves the
 * view empty. */
typedef KuiElement* (*KuiRouteViewFn)(KuiDocument* doc, const KuiCRouteInfo* route,
                                      void* user_data);
/* Return nonzero to allow the navigation, 0 to cancel it. Do not add or remove
 * guards from inside a guard. */
typedef int (*KuiRouteGuardFn)(const KuiCRouteInfo* from, const KuiCRouteInfo* to,
                               void* user_data);
typedef void (*KuiRouteInfoFn)(const KuiCRouteInfo* route, void* user_data);
typedef enum KuiCRouteGuardKind {
    KUI_C_ROUTE_GUARD_BEFORE_ENTER = 0, KUI_C_ROUTE_GUARD_BEFORE_LEAVE = 1
} KuiCRouteGuardKind;

/* KUI_ERR_INVALID_ARG for an empty or invalid pattern or one already added. */
KUI_C_API KuiStatus kui_document_router_add_route(KuiDocument* doc, const char* pattern,
                                                   size_t pattern_len, const char* name,
                                                   size_t name_len, KuiRouteViewFn fn,
                                                   void* user_data, KuiTaskFn release_fn);
/* KUI_ERR_NOT_FOUND if no route has this pattern. */
KUI_C_API KuiStatus kui_document_router_remove_route(KuiDocument* doc, const char* pattern,
                                                      size_t len);
KUI_C_API KuiStatus kui_document_router_clear_routes(KuiDocument* doc);
/* el must belong to doc. It is filled right away when a route is current, and
 * kept alive while registered. Loading a new page does not unregister it;
 * register the new page's container again. */
KUI_C_API KuiStatus kui_document_router_register_view(KuiDocument* doc, KuiElement* el);
/* KUI_ERR_NOT_FOUND if el is not registered. */
KUI_C_API KuiStatus kui_document_router_unregister_view(KuiDocument* doc, KuiElement* el);
KUI_C_API KuiStatus kui_document_router_has_route(KuiDocument* doc, const char* pattern,
                                                   size_t len, int* out_has);
KUI_C_API KuiStatus kui_document_router_get_route_count(KuiDocument* doc, uint32_t* out_count);
/* out_navigated (optional) is 0 when a guard cancelled the navigation. A path no
 * route matches still navigates (and empties the view), like the native API. */
KUI_C_API KuiStatus kui_document_router_push(KuiDocument* doc, const char* path, size_t len,
                                              int* out_navigated);
/* Same, replacing the current history entry. */
KUI_C_API KuiStatus kui_document_router_replace(KuiDocument* doc, const char* path, size_t len,
                                                 int* out_navigated);
/* Moves through history: -1 is back, 1 is forward. out_navigated is 0 when the
 * target is outside the history or a guard cancelled. */
KUI_C_API KuiStatus kui_document_router_go(KuiDocument* doc, int delta, int* out_navigated);
/* Calls fn once, synchronously, with the current route. */
KUI_C_API KuiStatus kui_document_router_get_current(KuiDocument* doc, KuiRouteInfoFn fn,
                                                     void* user_data);
KUI_C_API KuiStatus kui_document_router_get_current_path(KuiDocument* doc, char* buf,
                                                          size_t buf_capacity, size_t* out_len);
/* A ":name" parameter of the current route; KUI_ERR_NOT_FOUND if absent. */
KUI_C_API KuiStatus kui_document_router_get_param(KuiDocument* doc, const char* name,
                                                   size_t name_len, char* buf,
                                                   size_t buf_capacity, size_t* out_len);
/* out_index is -1 before the first navigation. Either pointer may be NULL. */
KUI_C_API KuiStatus kui_document_router_get_history(KuiDocument* doc, int* out_index,
                                                     int* out_size);
KUI_C_API KuiStatus kui_document_router_add_guard(KuiDocument* doc, KuiCRouteGuardKind kind,
                                                   KuiRouteGuardFn fn, void* user_data,
                                                   KuiTaskFn release_fn, uint32_t* out_id);
KUI_C_API KuiStatus kui_document_router_remove_guard(KuiDocument* doc, uint32_t id);
/* fn runs after every successful navigation, once the view is updated. */
KUI_C_API KuiStatus kui_document_router_add_navigated_callback(KuiDocument* doc,
                                                                KuiRouteInfoFn fn,
                                                                void* user_data,
                                                                KuiTaskFn release_fn,
                                                                uint32_t* out_id);
KUI_C_API KuiStatus kui_document_router_remove_navigated_callback(KuiDocument* doc,
                                                                   uint32_t id);

/* -- Data binding ------------------------------------------------------------
 * A KuiObservable holds a UTF-8 string value (the native Observable<T> binds
 * through its string form too: "true" / "1" count as true). Binding it to an
 * element property keeps the property in sync: "textContent", "innerHTML",
 * "className", "hidden", "disabled", "value", "checked", "valueAsNumber", or any
 * other name as an attribute. Binding sets the property right away; later
 * changes are batched and applied at the next frame (or
 * kui_document_flush_bindings). A two-way binding also writes the
 * input's "value" / "checked" back into the observable on user input.
 * An observable keeps the elements and documents it is bound to alive until it
 * is unbound; release the last reference on the main thread. */
typedef struct KuiObservable KuiObservable;
/* initial may be NULL (empty). */
KUI_C_API KuiStatus kui_observable_create(const char* initial, size_t len,
                                           KuiObservable** out);
KUI_C_API KuiStatus kui_observable_retain(KuiObservable* obs);
/* Dropping the last reference unbinds it everywhere and releases subscriptions. */
KUI_C_API KuiStatus kui_observable_release(KuiObservable* obs);
/* Notifies subscribers synchronously (only when the value changed). */
KUI_C_API KuiStatus kui_observable_set(KuiObservable* obs, const char* value, size_t len);
KUI_C_API KuiStatus kui_observable_get(KuiObservable* obs, char* buf, size_t buf_capacity,
                                        size_t* out_len);
/* fn runs after every change. */
KUI_C_API KuiStatus kui_observable_subscribe(KuiObservable* obs, KuiTaskFn fn, void* user_data,
                                              KuiTaskFn release_fn, uint32_t* out_id);
KUI_C_API KuiStatus kui_observable_unsubscribe(KuiObservable* obs, uint32_t id);
/* property: see above. KUI_ERR_INVALID_ARG when the element has no document or a
 * two-way binding is not possible for it. */
KUI_C_API KuiStatus kui_observable_bind(KuiObservable* obs, KuiElement* el,
                                         const char* property, size_t property_len,
                                         int two_way, uint32_t* out_binding_id);
/* KUI_ERR_NOT_FOUND if the id is not a live binding of this observable. */
KUI_C_API KuiStatus kui_observable_unbind(KuiObservable* obs, uint32_t binding_id);
KUI_C_API KuiStatus kui_observable_unbind_all(KuiObservable* obs);
/* Applies pending binding updates now instead of at the next frame. */
KUI_C_API KuiStatus kui_document_flush_bindings(KuiDocument* doc);

/* -- Animation state -------------------------------------------------------
 * Control CSS animations and transitions through CSS (class / inline style,
 * animation-play-state); their events ("animationstart", "animationiteration",
 * "animationend", "animationcancel", "transitionrun", "transitionstart",
 * "transitionend", "transitioncancel") reach kui_element_add_event_listener. */
/* Either pointer may be NULL. Nonzero while a CSS animation / transition runs. */
KUI_C_API KuiStatus kui_element_get_animation_state(KuiElement* el, int* out_animating,
                                                     int* out_transitioning);
KUI_C_API KuiStatus kui_document_get_animation_counts(KuiDocument* doc,
                                                       uint32_t* out_animations,
                                                       uint32_t* out_transitions);

/* -- Observers ---------------------------------------------------------------
 * A KuiObserver watches elements of whichever documents they belong to; the
 * targets stay alive while observed. Mutation records arrive synchronously after
 * each change; resize and intersection entries after the layout of a rendered
 * frame (the first observation always reports once). Calling disconnect or
 * release from inside the callback is allowed. Dropping the last reference
 * disconnects the observer; do it on the main thread. */
typedef struct KuiObserver KuiObserver;
typedef enum KuiCMutationType {
    KUI_C_MUTATION_CHILD_LIST = 0, KUI_C_MUTATION_ATTRIBUTES = 1,
    KUI_C_MUTATION_CHARACTER_DATA = 2
} KuiCMutationType;
/* Node fields are elements or NULL; *_node_type gives the DOM nodeType of the
 * underlying node (0 none, 1 element, 3 text, 8 comment), so a text node shows
 * as NULL with type 3. For CHARACTER_DATA the target is the text node's parent
 * element and target_node_type is 3. */
typedef struct KuiCMutationRecord {
    KuiCMutationType type;
    KuiElement* target;
    int target_node_type;
    KuiElement* added;
    int added_node_type;
    KuiElement* removed;
    int removed_node_type;
    KuiElement* previous_sibling;
    KuiElement* next_sibling;
    const char* attribute_name;     /* ATTRIBUTES only */
    size_t attribute_name_len;
    const char* old_value;          /* when requested in the options, else empty */
    size_t old_value_len;
} KuiCMutationRecord;
typedef struct KuiCMutationOptions {
    int child_list;
    int attributes;
    int character_data;
    int subtree;
    int attribute_old_value;
    int character_data_old_value;
    const char* const* attribute_filter;   /* NUL-terminated names; empty = all */
    size_t attribute_filter_count;
} KuiCMutationOptions;
typedef struct KuiCResizeEntry {
    KuiElement* target;
    float content_width;
    float content_height;
    float border_width;
    float border_height;
    float content_x;        /* content box offset inside the border box = border + padding */
    float content_y;        /* (the DOM contentRect.x / y is the padding alone, border excluded) */
} KuiCResizeEntry;
typedef struct KuiCIntersectionOptions {
    KuiElement* root;       /* NULL = the viewport */
    float margin_top;       /* grows (or, negative, shrinks) the root bounds */
    float margin_right;
    float margin_bottom;
    float margin_left;
    const float* thresholds;   /* ratios in [0, 1]; none = { 0 } */
    size_t threshold_count;
} KuiCIntersectionOptions;
typedef struct KuiCIntersectionEntry {
    KuiElement* target;
    KuiRect bounding_client_rect;
    KuiRect intersection_rect;
    KuiRect root_bounds;
    float intersection_ratio;
    int is_intersecting;
} KuiCIntersectionEntry;
typedef void (*KuiMutationFn)(const KuiCMutationRecord* records, size_t count, void* user_data);
typedef void (*KuiResizeFn)(const KuiCResizeEntry* entries, size_t count, void* user_data);
typedef void (*KuiIntersectionFn)(const KuiCIntersectionEntry* entries, size_t count,
                                  void* user_data);

KUI_C_API KuiStatus kui_mutation_observer_create(KuiMutationFn fn, void* user_data,
                                                  KuiTaskFn release_fn, KuiObserver** out);
KUI_C_API KuiStatus kui_resize_observer_create(KuiResizeFn fn, void* user_data,
                                                KuiTaskFn release_fn, KuiObserver** out);
/* options NULL = viewport root, no margin, threshold 0. */
KUI_C_API KuiStatus kui_intersection_observer_create(const KuiCIntersectionOptions* options,
                                                      KuiIntersectionFn fn, void* user_data,
                                                      KuiTaskFn release_fn, KuiObserver** out);
/* Mutation observers only. At least one of child_list / attributes /
 * character_data must be set. Observing the same target again replaces its
 * options. */
KUI_C_API KuiStatus kui_mutation_observer_observe(KuiObserver* obs, KuiElement* target,
                                                   const KuiCMutationOptions* options);
/* Resize and intersection observers (a mutation observer needs options:
 * KUI_ERR_INVALID_ARG). */
KUI_C_API KuiStatus kui_observer_observe(KuiObserver* obs, KuiElement* target);
/* Resize and intersection observers; KUI_ERR_NOT_SUPPORTED for mutation
 * observers (the native API has no per-target unobserve for them either). */
KUI_C_API KuiStatus kui_observer_unobserve(KuiObserver* obs, KuiElement* target);
/* Stops observing every target and drops undelivered records. */
KUI_C_API KuiStatus kui_observer_disconnect(KuiObserver* obs);
KUI_C_API KuiStatus kui_observer_retain(KuiObserver* obs);
KUI_C_API KuiStatus kui_observer_release(KuiObserver* obs);

/* ---------------------------------------------------------------------------
 * 12. Popups, input pickers and game audio (additive, 3.61.8)
 *
 * Main-thread only. Popups are the document's tooltip / context-menu layer
 * (drawn over the page, or as native popup windows in native mode); the input
 * picker is the date / time / colour panel of <input>; audio is the
 * document's AudioManager (needs the audio media plugin).
 * ------------------------------------------------------------------------- */

/* -- Popups ------------------------------------------------------------------ */
typedef enum KuiCPopupType {
    KUI_C_POPUP_TOOLTIP = 0, KUI_C_POPUP_CONTEXT_MENU = 1, KUI_C_POPUP_CUSTOM = 2
} KuiCPopupType;
typedef enum KuiCPopupPosition {
    KUI_C_POPUP_TOP = 0, KUI_C_POPUP_BOTTOM = 1, KUI_C_POPUP_LEFT = 2, KUI_C_POPUP_RIGHT = 3
} KuiCPopupPosition;
typedef enum KuiCPopupMode {
    KUI_C_POPUP_MODE_OVERLAY = 0, KUI_C_POPUP_MODE_NATIVE_WINDOW = 1
} KuiCPopupMode;
/* Colours are 0xRRGGBBAA. */
typedef struct KuiCTooltipTheme {
    uint32_t background;
    uint32_t foreground;
    uint32_t border;
    float radius;
} KuiCTooltipTheme;

/* anchor is in viewport coordinates; the tooltip is placed on the given side. */
KUI_C_API KuiStatus kui_document_show_tooltip(KuiDocument* doc, const char* text, size_t len,
                                               const KuiRect* anchor, KuiCPopupPosition position,
                                               uint32_t* out_id);
/* A context menu at (x, y): the items of one menu (KuiCMenuItem from section 10;
 * children and checkable are ignored). Choosing an item calls fn with its id;
 * release_fn follows section 11's rule and runs once the menu is gone. */
KUI_C_API KuiStatus kui_document_show_context_menu(KuiDocument* doc, float x, float y,
                                                    const KuiCMenuItem* items, size_t item_count,
                                                    KuiMenuActivateFn fn, void* user_data,
                                                    KuiTaskFn release_fn, uint32_t* out_id);
/* Unknown ids are ignored. */
KUI_C_API KuiStatus kui_document_dismiss_popup(KuiDocument* doc, uint32_t id);
KUI_C_API KuiStatus kui_document_dismiss_all_popups(KuiDocument* doc);
KUI_C_API KuiStatus kui_document_dismiss_popups_of_type(KuiDocument* doc, KuiCPopupType type);
KUI_C_API KuiStatus kui_document_has_popups(KuiDocument* doc, int* out_any);
KUI_C_API KuiStatus kui_document_has_popup_of_type(KuiDocument* doc, KuiCPopupType type,
                                                    int* out_has);
/* Hover delay before a title="" tooltip appears (default 500 ms). */
KUI_C_API KuiStatus kui_document_set_tooltip_delay(KuiDocument* doc, double ms);
KUI_C_API KuiStatus kui_document_get_tooltip_delay(KuiDocument* doc, double* out_ms);
KUI_C_API KuiStatus kui_document_set_tooltip_theme(KuiDocument* doc, const KuiCTooltipTheme* theme);
KUI_C_API KuiStatus kui_document_get_tooltip_theme(KuiDocument* doc, KuiCTooltipTheme* out_theme);
KUI_C_API KuiStatus kui_document_set_popup_mode(KuiDocument* doc, KuiCPopupMode mode);
/* The built-in default context menu (Cut / Copy / Paste / Select All on inputs, Copy / Select All
 * elsewhere) is OFF by default: right-click and the menu key still dispatch the "contextmenu" event and
 * menus you show yourself are unaffected. Enable it here (for the whole document, kept across
 * kui_document_load_html) or from the page with <html context-menu>. With DevTools' inspector on but the
 * default menu off, right-click shows only "Inspect Element". */
KUI_C_API KuiStatus kui_document_set_default_context_menu_enabled(KuiDocument* doc, int enabled);
KUI_C_API KuiStatus kui_document_get_default_context_menu_enabled(KuiDocument* doc, int* out_enabled);

/* -- DevTools inspector mode ("Inspect Element") ---------------------------------------------------
 * With the inspector on, right-clicking the page shows an "Inspect Element" menu item (alone when the built-in
 * default context menu is off, below the default items when it is on). Choosing it calls the inspect callback
 * with the element that was right-clicked and the viewport position of the right-click; the callback is where a
 * host starts the window's DevTools (kui_window_start_devtools), opens the browser
 * (kui_window_devtools_launch_browser) and shows the element there (kui_window_devtools_push_inspect_element).
 * The callback runs on the main thread. `element` is borrowed: valid only during the call (kui_element_retain
 * one to keep it); the element may have left the document since the right-click. Both the switch and the
 * callback belong to the document's event dispatcher: they survive kui_document_load_html and go away with the
 * document. The switch is off by default.
 * kui_document_set_inspect_callback replaces the previous callback; fn NULL clears it (user_data and release_fn
 * are then ignored). release_fn (optional) is called once with user_data when KUI no longer references it: after
 * the callback is replaced or cleared and no menu item still holds it, or when the document goes away -- so it
 * must not call KUI. When the call fails, release_fn is not called and user_data stays yours. */
typedef void (*KuiInspectFn)(KuiElement* element, float x, float y, void* user_data);
KUI_C_API KuiStatus kui_document_set_inspector_enabled(KuiDocument* doc, int enabled);
KUI_C_API KuiStatus kui_document_get_inspector_enabled(KuiDocument* doc, int* out_enabled);
KUI_C_API KuiStatus kui_document_set_inspect_callback(KuiDocument* doc, KuiInspectFn fn, void* user_data,
                                                       KuiTaskFn release_fn);

/* -- Input picker (date / time / colour panel of <input>) ------------------- */
typedef enum KuiCPickerMode {
    KUI_C_PICKER_NONE = 0, KUI_C_PICKER_DATE = 1, KUI_C_PICKER_TIME = 2,
    KUI_C_PICKER_DATETIME_LOCAL = 3, KUI_C_PICKER_COLOR = 4
} KuiCPickerMode;
typedef struct KuiCInputPickerState {
    int open;
    int enabled;
    KuiCPickerMode mode;
    int visible_year;     /* calendar page */
    int visible_month;    /* 1-12 */
    float color_h;        /* 0-360 */
    float color_s;        /* 0-1 */
    float color_v;        /* 0-1 */
    int hour;
    int minute;
} KuiCInputPickerState;
/* el must be an <input>. KUI_C_PICKER_NONE picks the panel from its type;
 * KUI_ERR_NOT_SUPPORTED when that type has no panel or the picker is disabled.
 * The date / time / datetime-local panels open at the input's own value: the time part follows
 * the HTML grammar (HH:MM, optional :SS and fraction; datetime-local is YYYY-MM-DDTHH:MM...,
 * a space also separates date and time), so "00:00" is a real midnight. A datetime-local input
 * whose value has no valid time opens at the current local time instead. */
KUI_C_API KuiStatus kui_element_open_input_picker(KuiElement* el, KuiCPickerMode mode);
KUI_C_API KuiStatus kui_document_close_input_picker(KuiDocument* doc);
/* Writes the panel's value into the input (firing input / change) and closes. */
KUI_C_API KuiStatus kui_document_commit_input_picker(KuiDocument* doc);
KUI_C_API KuiStatus kui_document_get_input_picker_state(KuiDocument* doc,
                                                         KuiCInputPickerState* out_state);
/* The input the picker is open for; KUI_ERR_NOT_FOUND when closed. */
KUI_C_API KuiStatus kui_document_get_input_picker_target(KuiDocument* doc, KuiElement** out);
KUI_C_API KuiStatus kui_document_set_input_picker_enabled(KuiDocument* doc, int enabled);
KUI_C_API KuiStatus kui_document_set_input_picker_month(KuiDocument* doc, int year, int month);
KUI_C_API KuiStatus kui_document_set_input_picker_color_hsv(KuiDocument* doc, float h, float s,
                                                             float v);
KUI_C_API KuiStatus kui_document_set_input_picker_time(KuiDocument* doc, int hour, int minute);

/* -- Game audio (the document's AudioManager) ------------------------------- */
typedef enum KuiCAudioGroup {
    KUI_C_AUDIO_MASTER = 0, KUI_C_AUDIO_MUSIC = 1, KUI_C_AUDIO_SFX = 2, KUI_C_AUDIO_UI = 3
} KuiCAudioGroup;
/* Pass -1 where a function takes "group or all". */
typedef struct KuiCAudioPlayOptions {
    KuiCAudioGroup group;  /* default SFX */
    float volume;          /* 0-1 before group / master scaling */
    float pan;             /* -1 (left) to 1 (right) */
    float pitch;           /* playback speed multiplier, 1 = normal */
    int loop;
    int preload_only;      /* load without playing */
} KuiCAudioPlayOptions;
typedef struct KuiCSoundInfo {
    KuiCAudioGroup group;
    float volume;
    float pan;
    float pitch;
    int playing;
    int looping;
    double current_time;   /* seconds */
    double duration;
} KuiCSoundInfo;
/* out_available is 0 without an audio device or media plugin. */
KUI_C_API KuiStatus kui_document_audio_is_available(KuiDocument* doc, int* out_available);
/* options NULL = SFX, volume 1, pan 0, pitch 1. KUI_ERR_NOT_SUPPORTED when audio
 * is unavailable, KUI_ERR_IO when the file could not be played. */
KUI_C_API KuiStatus kui_document_audio_play(KuiDocument* doc, const char* path, size_t len,
                                             const KuiCAudioPlayOptions* options,
                                             uint32_t* out_handle);
/* Unknown handles are ignored. */
KUI_C_API KuiStatus kui_document_audio_stop(KuiDocument* doc, uint32_t handle);
KUI_C_API KuiStatus kui_document_audio_set_paused(KuiDocument* doc, uint32_t handle, int paused);
KUI_C_API KuiStatus kui_document_audio_set_volume(KuiDocument* doc, uint32_t handle, float volume);
KUI_C_API KuiStatus kui_document_audio_set_pan(KuiDocument* doc, uint32_t handle, float pan);
KUI_C_API KuiStatus kui_document_audio_set_pitch(KuiDocument* doc, uint32_t handle, float pitch);
KUI_C_API KuiStatus kui_document_audio_seek(KuiDocument* doc, uint32_t handle, double seconds);
/* KUI_ERR_NOT_FOUND for an unknown or finished handle. */
KUI_C_API KuiStatus kui_document_audio_get_info(KuiDocument* doc, uint32_t handle,
                                                 KuiCSoundInfo* out_info);
KUI_C_API KuiStatus kui_document_audio_set_group(KuiDocument* doc, KuiCAudioGroup group,
                                                  float volume, int muted);
/* Either pointer may be NULL. */
KUI_C_API KuiStatus kui_document_audio_get_group(KuiDocument* doc, KuiCAudioGroup group,
                                                  float* out_volume, int* out_muted);
/* group -1 = every group. */
KUI_C_API KuiStatus kui_document_audio_stop_all(KuiDocument* doc, int group);
KUI_C_API KuiStatus kui_document_audio_set_all_paused(KuiDocument* doc, int group, int paused);
/* Loads count pooled instances; out_loaded (optional) is how many succeeded. */
KUI_C_API KuiStatus kui_document_audio_preload(KuiDocument* doc, const char* path, size_t len,
                                                uint32_t count, uint32_t* out_loaded);
/* path NULL unloads everything. */
KUI_C_API KuiStatus kui_document_audio_unload(KuiDocument* doc, const char* path, size_t len);
/* Playing sounds in group (-1 = all groups) and the size of the whole pool of
 * preloaded / finished instances. Either pointer may be NULL. */
KUI_C_API KuiStatus kui_document_audio_get_counts(KuiDocument* doc, int group,
                                                   uint32_t* out_active, uint32_t* out_pooled);

/* ---------------------------------------------------------------------------
 * 13. Media and Lottie playback control (additive, 3.61.8)
 *
 * Same element rules as section 8: KUI_ERR_NOT_SUPPORTED when the element is not
 * <audio> / <video> (kui_media_*) or <lottie-player> (kui_lottie_*).
 * ------------------------------------------------------------------------- */
/* Restarts loading the current src (HTMLMediaElement.load()). */
KUI_C_API KuiStatus kui_media_load(KuiElement* element);
KUI_C_API KuiStatus kui_media_set_loop(KuiElement* element, int loop);
KUI_C_API KuiStatus kui_media_set_autoplay(KuiElement* element, int autoplay);
/* Any pointer may be NULL. out_ended is nonzero once playback reached the end
 * without looping. */
KUI_C_API KuiStatus kui_media_get_playback_flags(KuiElement* element, int* out_loop,
                                                  int* out_autoplay, int* out_ended);
/* HTMLMediaElement.error (MediaError): why the last load failed. Same element rules as above.
 *   kui_media_get_error_code    -- 0 = no error (the element's `error` is null); otherwise the HTML MediaError.code:
 *                                  4 MEDIA_ERR_SRC_NOT_SUPPORTED  the file cannot be opened / is corrupt / has no playable
 *                                                                 stream, or the platform cannot play it (<video> before
 *                                                                 Windows 10 1703); what a browser reports for a failed
 *                                                                 first load (404 and corrupt files are both 4),
 *                                  3 MEDIA_ERR_DECODE             decoding resources could not be created (player limit,
 *                                                                 out of memory, audio device) or the decoder failed while
 *                                                                 playing,
 *                                  2 MEDIA_ERR_NETWORK            the plugin reported a timeout,
 *                                  1 MEDIA_ERR_ABORTED            reserved (a browser only reports it when the user aborts a
 *                                                                 download; KUI never does).
 *   kui_media_get_error_message -- diagnostic text, "MEDIA_ELEMENT_ERROR: <category>: <reason>"; "" when there is no error
 *                                  (string convention above).
 * A failed load still leaves networkState == 3 (NETWORK_NO_SOURCE) and fires exactly one `error` event, with the error
 * already readable inside the handler. kui_media_load() and every new src clear it. */
KUI_C_API KuiStatus kui_media_get_error_code(KuiElement* element, int* out_code);
KUI_C_API KuiStatus kui_media_get_error_message(KuiElement* element, char* buf, size_t buf_capacity,
                                                 size_t* out_len);

typedef enum KuiCLottieLoadState {
    KUI_C_LOTTIE_IDLE = 0, KUI_C_LOTTIE_LOADING = 1, KUI_C_LOTTIE_COMPLETE = 2,
    KUI_C_LOTTIE_ERROR = 3
} KuiCLottieLoadState;
typedef struct KuiCLottieState {
    int playing;
    int looping;
    int autoplay;
    float speed;
    double position;       /* 0-1 through the animation */
    KuiCLottieLoadState load_state;
} KuiCLottieState;
/* Stops and rewinds to the first frame (shown at the next frame). */
KUI_C_API KuiStatus kui_lottie_stop(KuiElement* element);
/* position is 0-1 through the animation; also works while paused. */
KUI_C_API KuiStatus kui_lottie_seek(KuiElement* element, double position);
/* Playback speed multiplier (the speed attribute); 0 or more. */
KUI_C_API KuiStatus kui_lottie_set_speed(KuiElement* element, float speed);
KUI_C_API KuiStatus kui_lottie_set_loop(KuiElement* element, int loop);
KUI_C_API KuiStatus kui_lottie_get_state(KuiElement* element, KuiCLottieState* out_state);

/* ---------------------------------------------------------------------------
 * 14. Extension and DevTools lifecycle (additive, 3.61.8)
 *
 * Extension calls need the document's extension manager: call
 * kui_document_init_extensions first (an empty directory is fine), otherwise
 * they return KUI_ERR_NOT_SUPPORTED. Hot reload watches a directory on a
 * background thread; the reload itself happens on the main thread during the
 * next frame. DevTools: the access token is part of kui_window_get_devtools_url.
 * ------------------------------------------------------------------------- */
/* out_loaded (optional) is 0 when the DLL could not be loaded. */
KUI_C_API KuiStatus kui_document_load_extension(KuiDocument* doc, const char* path, size_t len,
                                                 int* out_loaded);
/* By custom-element tag (e.g. "kui-3d-view"); KUI_ERR_NOT_FOUND if not loaded. */
KUI_C_API KuiStatus kui_document_unload_extension(KuiDocument* doc, const char* tag_name,
                                                   size_t len);
/* Unloads the DLL's extension and loads the file again. */
KUI_C_API KuiStatus kui_document_reload_extension(KuiDocument* doc, const char* path, size_t len,
                                                   int* out_reloaded);
KUI_C_API KuiStatus kui_document_unload_all_extensions(KuiDocument* doc);
/* directory NULL stops watching. */
KUI_C_API KuiStatus kui_document_watch_extensions(KuiDocument* doc, const char* directory,
                                                   size_t len);
/* Either pointer may be NULL. */
KUI_C_API KuiStatus kui_document_get_extension_state(KuiDocument* doc, size_t* out_count,
                                                      int* out_watching);
/* Stops the window's DevTools server; kui_window_start_devtools starts it again. */
KUI_C_API KuiStatus kui_window_stop_devtools(KuiWindow* w);
/* Any pointer may be NULL; port and clients are 0 while stopped. */
KUI_C_API KuiStatus kui_window_get_devtools_state(KuiWindow* w, int* out_running,
                                                   uint16_t* out_port, uint32_t* out_clients);
/* Both need the window's DevTools server to be running (kui_window_start_devtools); otherwise
 * KUI_ERR_NOT_FOUND. See "DevTools inspector mode" for how they pair with kui_document_set_inspect_callback.
 * push: tells every connected DevTools client to switch to the Elements panel and select `element` (queued for
 *       the clients; with no client connected nothing happens, so a host that has just opened the browser waits
 *       for kui_window_get_devtools_state's out_clients to become non-zero, or a moment, before pushing).
 * launch: opens kui_window_get_devtools_url in the system's default browser (the access token is in the URL). */
KUI_C_API KuiStatus kui_window_devtools_push_inspect_element(KuiWindow* w, KuiElement* element);
KUI_C_API KuiStatus kui_window_devtools_launch_browser(KuiWindow* w);

/* ---------------------------------------------------------------------------
 * 15. Drag-and-drop data (additive, 3.61.8)
 *
 * For drag events ("dragstart", "dragover", "drop", ...; KUI_ERR_NOT_SUPPORTED
 * for other events). An element with draggable="true" starts an in-page drag:
 * set the data in its "dragstart" listener, call kui_event_prevent_default in
 * the target's "dragover" listener to allow the drop, and read the data in
 * "drop". Files dropped from the OS are read with kui_event_drag_get_file*.
 * ------------------------------------------------------------------------- */
typedef enum KuiCDropEffect {
    KUI_C_DROP_NONE = 0, KUI_C_DROP_COPY = 1, KUI_C_DROP_MOVE = 2, KUI_C_DROP_LINK = 3
} KuiCDropEffect;
typedef enum KuiCEffectAllowed {
    KUI_C_EFFECT_NONE = 0, KUI_C_EFFECT_COPY = 1, KUI_C_EFFECT_MOVE = 2, KUI_C_EFFECT_LINK = 3,
    KUI_C_EFFECT_COPY_MOVE = 4, KUI_C_EFFECT_COPY_LINK = 5, KUI_C_EFFECT_MOVE_LINK = 6,
    KUI_C_EFFECT_ALL = 7, KUI_C_EFFECT_UNINITIALIZED = 8
} KuiCEffectAllowed;
/* format is a MIME type such as "text/plain". */
KUI_C_API KuiStatus kui_event_drag_set_data(KuiEvent* event, const char* format, size_t format_len,
                                             const char* data, size_t data_len);
/* KUI_ERR_NOT_FOUND when no data of that format was set. */
KUI_C_API KuiStatus kui_event_drag_get_data(KuiEvent* event, const char* format, size_t format_len,
                                             char* buf, size_t buf_capacity, size_t* out_len);
/* format NULL clears every format. */
KUI_C_API KuiStatus kui_event_drag_clear_data(KuiEvent* event, const char* format, size_t format_len);
/* The formats set so far, in order (DataTransfer.types). */
KUI_C_API KuiStatus kui_event_drag_get_type_count(KuiEvent* event, size_t* out_count);
KUI_C_API KuiStatus kui_event_drag_get_type(KuiEvent* event, size_t index, char* buf,
                                             size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_event_drag_set_drop_effect(KuiEvent* event, KuiCDropEffect effect);
KUI_C_API KuiStatus kui_event_drag_get_drop_effect(KuiEvent* event, KuiCDropEffect* out_effect);
KUI_C_API KuiStatus kui_event_drag_set_effect_allowed(KuiEvent* event, KuiCEffectAllowed effect);
KUI_C_API KuiStatus kui_event_drag_get_effect_allowed(KuiEvent* event,
                                                       KuiCEffectAllowed* out_effect);

/* ---------------------------------------------------------------------------
 * 16. Script engine control (additive, 3.61.8)
 *
 * Values cross the ABI as KuiCScriptValue (native kui::ScriptValue): nil,
 * boolean, integer, float, string, function and light userdata. Lua tables
 * have no ScriptValue form and arrive as nil (same as native).
 *
 * Input values (arguments, globals) are copied by KUI before the call returns,
 * a callback's result right after the callback returns. Output values are
 * borrowed: a result's string and
 * function stay valid until the next kui_script_* call on the same engine, and
 * a callback's arguments only during the callback. kui_script_function_retain
 * keeps a function. Strings carry their length and are NUL-terminated on
 * output; on input string_len 0 means NUL-terminated.
 *
 * Main-thread only, callbacks included. release_fn follows the rule of
 * section 11: called exactly once, when KUI no longer references user_data;
 * not called when the call fails. An engine released inside one of its own
 * callbacks is freed after that callback returns.
 * ------------------------------------------------------------------------- */
typedef struct KuiScriptFunction KuiScriptFunction;
typedef enum KuiCScriptValueType {
    KUI_C_SCRIPT_NIL = 0, KUI_C_SCRIPT_BOOL = 1, KUI_C_SCRIPT_INT = 2, KUI_C_SCRIPT_FLOAT = 3,
    KUI_C_SCRIPT_STRING = 4, KUI_C_SCRIPT_FUNCTION = 5, KUI_C_SCRIPT_USERDATA = 6
} KuiCScriptValueType;
typedef struct KuiCScriptValue {
    KuiCScriptValueType type;
    int bool_value;                    /* KUI_C_SCRIPT_BOOL: 0 or 1 */
    int64_t int_value;                 /* KUI_C_SCRIPT_INT */
    double float_value;                /* KUI_C_SCRIPT_FLOAT */
    const char* string_value;          /* KUI_C_SCRIPT_STRING */
    size_t string_len;
    KuiScriptFunction* function_value; /* KUI_C_SCRIPT_FUNCTION */
    void* userdata;                    /* KUI_C_SCRIPT_USERDATA (Lua light userdata) */
} KuiCScriptValue;
/* A C function callable from Lua. *out_result starts as nil. KUI copies it
 * right after the callback returns, so its string / function must outlive the
 * return (a static buffer, or one owned by user_data, works; KUI does not read
 * it again). Return KUI_OK, or another status to raise a Lua error whose
 * message is out_result's string (a generic message when it is not a string). */
typedef KuiStatus (*KuiScriptFunctionFn)(const KuiCScriptValue* args, size_t arg_count,
                                         KuiCScriptValue* out_result, void* user_data);
typedef void (*KuiScriptPrintFn)(const char* message, size_t message_len, void* user_data);

/* Like kui_script_engine_eval, plus the chunk's first return value. The error
 * text of a failed run is read with kui_script_engine_get_last_error. */
KUI_C_API KuiStatus kui_script_engine_eval_value(KuiScriptEngine* engine, const char* code,
                                                 size_t code_len, const char* source,
                                                 size_t source_len, int* out_success,
                                                 KuiCScriptValue* out_value);
KUI_C_API KuiStatus kui_script_engine_eval_file(KuiScriptEngine* engine, const char* path,
                                                size_t path_len, int* out_success,
                                                KuiCScriptValue* out_value);
/* Calls a global Lua function; *out_success 0 when it is missing or raised. */
KUI_C_API KuiStatus kui_script_engine_call_function(KuiScriptEngine* engine, const char* name,
                                                    size_t name_len, const KuiCScriptValue* args,
                                                    size_t arg_count, int* out_success,
                                                    KuiCScriptValue* out_value);
/* Error text of the last failed run on this engine (eval, eval_value,
 * eval_file, call_function, kui_script_function_call); empty after a
 * successful one. */
KUI_C_API KuiStatus kui_script_engine_get_last_error(KuiScriptEngine* engine, char* buf,
                                                     size_t buf_capacity, size_t* out_len);
/* Sets a global Lua function. release_fn runs once Lua no longer references it
 * (the global was replaced and collected, or the engine went away). */
KUI_C_API KuiStatus kui_script_engine_register_function(KuiScriptEngine* engine,
                                                        const char* name, size_t name_len,
                                                        KuiScriptFunctionFn fn, void* user_data,
                                                        KuiTaskFn release_fn);
KUI_C_API KuiStatus kui_script_engine_set_global(KuiScriptEngine* engine, const char* name,
                                                 size_t name_len, const KuiCScriptValue* value);
KUI_C_API KuiStatus kui_script_engine_get_global(KuiScriptEngine* engine, const char* name,
                                                 size_t name_len, KuiCScriptValue* out_value);
/* Receives Lua print() output (tab-separated, as Lua prints it); NULL restores
 * the default (DevTools console only). Replacing the handler releases the old one. */
KUI_C_API KuiStatus kui_script_engine_set_print_handler(KuiScriptEngine* engine,
                                                        KuiScriptPrintFn fn, void* user_data,
                                                        KuiTaskFn release_fn);
/* 0 lifts the limit. Defaults: 256 MiB and 100 000 000 instructions per run;
 * the instruction limit applies from the next eval. */
KUI_C_API KuiStatus kui_script_engine_set_memory_limit(KuiScriptEngine* engine, size_t bytes);
KUI_C_API KuiStatus kui_script_engine_set_instruction_limit(KuiScriptEngine* engine,
                                                            uint64_t max_instructions);
/* Any pointer may be NULL; a limit of 0 means none. */
KUI_C_API KuiStatus kui_script_engine_get_resource_usage(KuiScriptEngine* engine,
                                                         size_t* out_memory_bytes,
                                                         size_t* out_memory_limit,
                                                         uint64_t* out_instruction_limit);
/* A Lua-callable function that is not a global (pass it as an argument, return
 * it from a callback, or store it with set_global). Owned: release it with
 * kui_script_function_release; release_fn runs once neither the handle nor Lua
 * references it. */
KUI_C_API KuiStatus kui_script_function_create(KuiScriptEngine* engine, KuiScriptFunctionFn fn,
                                               void* user_data, KuiTaskFn release_fn,
                                               KuiScriptFunction** out_function);
/* *out_success 0 when a C function returned an error (message in
 * kui_script_engine_get_last_error). A Lua error inside a Lua function yields
 * nil, as in native C++. KUI_ERR_INVALID_ARG once the engine is gone. */
KUI_C_API KuiStatus kui_script_function_call(KuiScriptFunction* function,
                                             const KuiCScriptValue* args, size_t arg_count,
                                             int* out_success, KuiCScriptValue* out_value);
/* Turns a borrowed (or owned) function into a new owned handle. */
KUI_C_API KuiStatus kui_script_function_retain(KuiScriptFunction* function,
                                               KuiScriptFunction** out_owned);
/* Owned handles only (KUI_ERR_INVALID_ARG for a borrowed one). */
KUI_C_API KuiStatus kui_script_function_release(KuiScriptFunction* function);

/* ---------------------------------------------------------------------------
 * 17. Custom element paint, tick and input (additive, 3.61.8)
 *
 * kui_document_define_custom_element_ex defines a custom element with the
 * lifecycle callbacks of KuiCCustomElementCallbacks plus custom painting,
 * a tick and keyboard / mouse / wheel / IME callbacks (native
 * CustomElementDefinition). All callbacks share callbacks.user_data;
 * release_fn (may be NULL) is called once when the definition goes away with
 * its document, so it must not call KUI. Main-thread only.
 *
 * Input callbacks return 1 when they consumed the event (KUI then skips its
 * default handling), 0 to let it continue. Keyboard and IME callbacks reach
 * the focused element (tabindex + kui_element_focus); mouse and wheel
 * coordinates are in the element's content box. modifiers is a
 * KuiCInputModifier mask -- note it differs from the DevTools injection bits.
 *
 * The paint callback draws into a KuiPaintContext valid only during the call,
 * in content-box CSS pixels. Colours are 0xRRGGBBAA. The callback runs inside
 * a save / restore pair, so its transforms, clips and opacity end with it (a
 * save left open is restored too). Request repaints with
 * kui_element_request_repaint / kui_element_invalidate_rect after state that
 * the painting depends on changes. Native intrinsic-size callbacks are not
 * offered: KUI layout does not consult them yet.
 * ------------------------------------------------------------------------- */
typedef struct KuiPaintContext KuiPaintContext;
typedef enum KuiCInputModifier {
    KUI_C_INPUT_MOD_CTRL = 1, KUI_C_INPUT_MOD_SHIFT = 2, KUI_C_INPUT_MOD_ALT = 4,
    KUI_C_INPUT_MOD_META = 8
} KuiCInputModifier;
typedef enum KuiCCustomKeyType { KUI_C_CUSTOM_KEY_DOWN = 0, KUI_C_CUSTOM_KEY_UP = 1 } KuiCCustomKeyType;
typedef enum KuiCCustomMouseType {
    KUI_C_CUSTOM_MOUSE_DOWN = 0, KUI_C_CUSTOM_MOUSE_UP = 1, KUI_C_CUSTOM_MOUSE_MOVE = 2,
    KUI_C_CUSTOM_MOUSE_ENTER = 3, KUI_C_CUSTOM_MOUSE_LEAVE = 4
} KuiCCustomMouseType;
typedef enum KuiCImeEventType {
    KUI_C_IME_START = 0, KUI_C_IME_UPDATE = 1, KUI_C_IME_COMMIT = 2, KUI_C_IME_CANCEL = 3
} KuiCImeEventType;
typedef enum KuiCDecorationStyle {
    KUI_C_DECORATION_SOLID = 0, KUI_C_DECORATION_DOUBLE = 1, KUI_C_DECORATION_DOTTED = 2,
    KUI_C_DECORATION_DASHED = 3, KUI_C_DECORATION_WAVY = 4
} KuiCDecorationStyle;
typedef struct KuiCCustomKeyEvent {
    KuiCCustomKeyType type;
    const char* key;      /* "a", "Enter", ... */
    size_t key_len;
    const char* code;     /* "KeyA", "Enter", ... */
    size_t code_len;
    int modifiers;
    int is_repeat;
} KuiCCustomKeyEvent;
typedef struct KuiCCustomMouseEvent {
    KuiCCustomMouseType type;
    float x, y;           /* content-box CSS pixels */
    int button;           /* 0 left, 1 middle, 2 right; -1 for move / enter / leave */
    int buttons;          /* pressed buttons */
    int modifiers;
    int click_count;
} KuiCCustomMouseEvent;
typedef struct KuiCCustomWheelEvent {
    float x, y;
    float delta_x, delta_y;
    int modifiers;
} KuiCCustomWheelEvent;
typedef struct KuiCCustomImeEvent {
    KuiCImeEventType type;
    const char* text;     /* composition text (UPDATE) */
    size_t text_len;
    int caret_pos;        /* byte offset in text (UPDATE) */
    const char* committed_text;  /* COMMIT */
    size_t committed_len;
} KuiCCustomImeEvent;
typedef void (*KuiCustomElementPaintFn)(KuiElement* element, KuiPaintContext* paint, void* user_data);
/* delta_seconds since the previous tick. A connected element ticks about every
 * 250 ms; a tick that requests a repaint (kui_element_request_repaint /
 * kui_element_invalidate_rect) is followed by a tick on the next frame. */
typedef void (*KuiCustomElementTickFn)(KuiElement* element, double delta_seconds, void* user_data);
typedef int (*KuiCustomElementNeedsTickFn)(KuiElement* element, void* user_data);
typedef int (*KuiCustomElementKeyFn)(KuiElement* element, const KuiCCustomKeyEvent* event,
                                     void* user_data);
typedef int (*KuiCustomElementMouseFn)(KuiElement* element, const KuiCCustomMouseEvent* event,
                                       void* user_data);
typedef int (*KuiCustomElementWheelFn)(KuiElement* element, const KuiCCustomWheelEvent* event,
                                       void* user_data);
typedef int (*KuiCustomElementImeFn)(KuiElement* element, const KuiCCustomImeEvent* event,
                                     void* user_data);
typedef struct KuiCCustomElementDefinition {
    KuiCCustomElementCallbacks callbacks;  /* lifecycle, observed attributes, user_data */
    KuiCustomElementPaintFn paint;
    KuiCustomElementTickFn tick;
    KuiCustomElementNeedsTickFn needs_tick;  /* NULL = tick every frame while connected */
    KuiCustomElementKeyFn key;
    KuiCustomElementMouseFn mouse;
    KuiCustomElementWheelFn wheel;
    KuiCustomElementImeFn ime;
    KuiTaskFn release_fn;  /* releases callbacks.user_data */
} KuiCCustomElementDefinition;
typedef struct KuiCTextStyle {
    const char* font_family;  /* CSS font-family list, NUL-terminated; NULL = sans-serif */
    float font_size;          /* px; 0 = 14 */
    uint16_t font_weight;     /* 100..900; 0 = 400 */
    int italic;
    float letter_spacing;
    float word_spacing;
} KuiCTextStyle;
/* Elliptical corners (horizontal, vertical radius each). */
typedef struct KuiCCornerRadii {
    float top_left_x, top_left_y, top_right_x, top_right_y;
    float bottom_right_x, bottom_right_y, bottom_left_x, bottom_left_y;
} KuiCCornerRadii;
typedef struct KuiCTextMetrics {
    float width;              /* advance width */
    float ascent, descent;    /* positive distances from the baseline */
    float line_height;        /* CSS "normal" line height */
} KuiCTextMetrics;

/* KUI_ERR_INVALID_ARG for a malformed tag or definition, or a tag already defined. */
KUI_C_API KuiStatus kui_document_define_custom_element_ex(
    KuiDocument* document, const char* tag_name, size_t len,
    const KuiCCustomElementDefinition* definition);
KUI_C_API KuiStatus kui_paint_get_info(KuiPaintContext* paint, float* out_width,
                                       float* out_height, float* out_device_pixel_ratio);
KUI_C_API KuiStatus kui_paint_fill_rect(KuiPaintContext* paint, float x, float y, float width,
                                        float height, uint32_t rgba);
KUI_C_API KuiStatus kui_paint_fill_rounded_rect(KuiPaintContext* paint, float x, float y,
                                                float width, float height,
                                                const KuiCCornerRadii* radii, uint32_t rgba);
KUI_C_API KuiStatus kui_paint_stroke_rect(KuiPaintContext* paint, float x, float y, float width,
                                          float height, float line_width, uint32_t rgba);
KUI_C_API KuiStatus kui_paint_stroke_rounded_rect(KuiPaintContext* paint, float x, float y,
                                                  float width, float height,
                                                  const KuiCCornerRadii* radii, float line_width,
                                                  uint32_t rgba);
/* (x, baseline_y) is the top-left of the text's line box, NOT the baseline: the glyphs hang below it
 * and the baseline lies at y + ascent (ascent from kui_element_measure_text for the same style).
 * The parameter keeps its historical name, which is part of the frozen signature digest.
 * style NULL = sans-serif 14px. */
KUI_C_API KuiStatus kui_paint_draw_text(KuiPaintContext* paint, const char* text, size_t len,
                                        float x, float baseline_y, const KuiCTextStyle* style,
                                        uint32_t rgba);
/* pixels: width * height premultiplied 0xAARRGGBB words, scaled into the rectangle. */
KUI_C_API KuiStatus kui_paint_draw_pixels(KuiPaintContext* paint, const uint32_t* pixels,
                                          uint32_t width, uint32_t height, float x, float y,
                                          float dest_width, float dest_height);
/* An image file (same loading and cache as <img>); src in image pixels. */
KUI_C_API KuiStatus kui_paint_draw_image(KuiPaintContext* paint, const char* path, size_t len,
                                         const KuiRect* src, const KuiRect* dest);
KUI_C_API KuiStatus kui_paint_draw_decoration_line(KuiPaintContext* paint, float x, float y,
                                                   float width, float thickness,
                                                   KuiCDecorationStyle style, uint32_t rgba);
/* restore without a matching save: KUI_ERR_INVALID_ARG. */
KUI_C_API KuiStatus kui_paint_save(KuiPaintContext* paint);
KUI_C_API KuiStatus kui_paint_restore(KuiPaintContext* paint);
KUI_C_API KuiStatus kui_paint_translate(KuiPaintContext* paint, float dx, float dy);
KUI_C_API KuiStatus kui_paint_scale(KuiPaintContext* paint, float sx, float sy);
KUI_C_API KuiStatus kui_paint_rotate(KuiPaintContext* paint, float degrees);
/* Multiplies the opacity of what is drawn next (0..1), until the matching restore. */
KUI_C_API KuiStatus kui_paint_set_opacity(KuiPaintContext* paint, float opacity);
KUI_C_API KuiStatus kui_paint_clip_rect(KuiPaintContext* paint, float x, float y, float width,
                                        float height);
KUI_C_API KuiStatus kui_paint_clip_rounded_rect(KuiPaintContext* paint, float x, float y,
                                                float width, float height,
                                                const KuiCCornerRadii* radii);
/* Same shaping as KUI's own text. KUI_ERR_NOT_SUPPORTED before the element's
 * document has a renderer (no window yet). */
KUI_C_API KuiStatus kui_element_measure_text(KuiElement* element, const char* text, size_t len,
                                             const KuiCTextStyle* style,
                                             KuiCTextMetrics* out_metrics);
/* Repaints the element on the next frame. */
KUI_C_API KuiStatus kui_element_request_repaint(KuiElement* element);
/* Repaints only this content-box rectangle (whole document before the first layout). */
KUI_C_API KuiStatus kui_element_invalidate_rect(KuiElement* element, float x, float y,
                                                float width, float height);
/* Injects an IME composition step at the focused element, as the platform IME
 * would: START, UPDATE (text = composition), COMMIT (text = final text), CANCEL. */
KUI_C_API KuiStatus kui_devtools_dispatch_ime_event(KuiDocument* document, KuiCImeEventType type,
                                                    const char* text, size_t len);

/* ---------------------------------------------------------------------------
 * 18. Components (additive, 3.61.8): built-in custom elements, themes,
 *     VirtualList, ListView, TreeView
 *
 * The native C++ components, main-thread only, callbacks included. Each
 * component handle owns its component; releasing it removes the component's
 * listeners from the container (the rendered rows stay until the container is
 * cleared). A handle released inside one of its own callbacks is freed after
 * that callback returns. release_fn follows the rule of section 11.
 * ------------------------------------------------------------------------- */
/* <kui-dialog>, <kui-tabs>, <kui-tooltip>, <kui-badge>, <kui-tree>, <kui-table>,
 * <kui-menu> and friends. */
KUI_C_API KuiStatus kui_document_register_builtin_components(KuiDocument* document);

/* -- Themes: named sets of CSS custom properties ("light" and "dark" built in) */
typedef struct KuiThemeManager KuiThemeManager;
KUI_C_API KuiStatus kui_theme_manager_create(KuiThemeManager** out_manager);
KUI_C_API KuiStatus kui_theme_manager_release(KuiThemeManager* manager);
/* Adds or replaces a theme; each variable is a custom property ("--bg" = "#fff"). */
KUI_C_API KuiStatus kui_theme_manager_register(KuiThemeManager* manager, const char* name,
                                               size_t name_len, const KuiCKeyValue* variables,
                                               size_t variable_count);
/* Sets the theme's variables as inline custom properties on <html>.
 * KUI_ERR_NOT_FOUND for an unknown theme. */
KUI_C_API KuiStatus kui_theme_manager_apply(KuiThemeManager* manager, const char* name,
                                            size_t name_len, KuiDocument* document);
/* The last theme applied; empty before the first. */
KUI_C_API KuiStatus kui_theme_manager_get_active(KuiThemeManager* manager, char* buf,
                                                 size_t buf_capacity, size_t* out_len);
KUI_C_API KuiStatus kui_theme_manager_get_theme_count(KuiThemeManager* manager,
                                                      size_t* out_count);
KUI_C_API KuiStatus kui_theme_manager_get_theme_name(KuiThemeManager* manager, size_t index,
                                                     char* buf, size_t buf_capacity,
                                                     size_t* out_len);
/* A theme's variables, in no particular order. KUI_ERR_NOT_FOUND for an
 * unknown theme or index. */
KUI_C_API KuiStatus kui_theme_manager_get_variable_count(KuiThemeManager* manager,
                                                         const char* theme, size_t theme_len,
                                                         size_t* out_count);
KUI_C_API KuiStatus kui_theme_manager_get_variable(KuiThemeManager* manager, const char* theme,
                                                   size_t theme_len, size_t index, char* name_buf,
                                                   size_t name_capacity, size_t* out_name_len,
                                                   char* value_buf, size_t value_capacity,
                                                   size_t* out_value_len);

/* -- VirtualList: only the rows in view (plus overscan) are in the DOM ----- */
typedef struct KuiVirtualList KuiVirtualList;
typedef enum KuiCScrollUnit { KUI_C_SCROLL_PIXEL = 0, KUI_C_SCROLL_LINE = 1 } KuiCScrollUnit;
/* Returns a new element for row index (kui_document_create_element, or
 * kui_element_retain on an element you keep); KUI takes that reference. */
typedef KuiElement* (*KuiVirtualListRenderFn)(KuiDocument* document, uint32_t index,
                                              void* user_data);
typedef float (*KuiVirtualListHeightFn)(uint32_t index, void* user_data);
typedef void (*KuiVirtualListFocusFn)(int32_t old_index, int32_t new_index, void* user_data);
typedef void (*KuiIndexFn)(uint32_t index, void* user_data);
typedef struct KuiCVirtualListConfig {
    uint32_t total_items;
    float item_height;                      /* fixed row height (px); 0 = 32 */
    uint32_t overscan;                      /* extra rows above / below the viewport */
    uint32_t recycle_pool_max;              /* deprecated since 3.62.0, ignored (the recycle pool was removed) */
    KuiCScrollUnit scroll_unit;
    int enable_keyboard;                    /* arrows / Home / End / PageUp / PageDown / Enter */
    KuiVirtualListRenderFn render_item;     /* required */
    KuiVirtualListHeightFn height_for_item; /* NULL = item_height for every row */
    KuiVirtualListFocusFn on_focus_change;  /* focused index changed (keyboard, set_focused_index, or a dataset change) */
    KuiIndexFn on_activate;                 /* Enter / Space on the focused row */
    void* user_data;
    KuiTaskFn release_fn;
} KuiCVirtualListConfig;
typedef struct KuiCVirtualListState {
    uint32_t visible_start, visible_end;    /* rendered rows [start, end) */
    uint32_t total_items;
    uint32_t recycle_pool_size;             /* deprecated since 3.62.0: always 0 */
    int32_t focused_index;                  /* -1 = none */
    float total_height;
    float item_height;
    KuiCScrollUnit scroll_unit;
} KuiCVirtualListState;
/* Sets the container up for virtual scrolling (overflow, spacer) and renders
 * the first rows before returning. */
KUI_C_API KuiStatus kui_virtual_list_create(KuiElement* container,
                                            const KuiCVirtualListConfig* config,
                                            KuiVirtualList** out_list);
KUI_C_API KuiStatus kui_virtual_list_release(KuiVirtualList* list);
KUI_C_API KuiStatus kui_virtual_list_get_state(KuiVirtualList* list,
                                               KuiCVirtualListState* out_state);
/* Dataset changes keep the focused index valid: the focused row moves with its row (inserting or
 * removing rows before it shifts the index); when the focused row itself is removed the focus goes to
 * the first surviving row after the removed range (clamped to the last row, -1 when the list is empty);
 * set_total_items cannot know which rows changed, so it only clamps to the new range. on_focus_change is
 * called after the list is consistent again whenever the index changes this way; the view is not scrolled
 * to the focus. Shrinking below the scroll position, or to 0, renders the rows that remain (none for 0). */
KUI_C_API KuiStatus kui_virtual_list_set_total_items(KuiVirtualList* list, uint32_t count);
/* Rows at index.. shift down by count (index <= total_items, else KUI_ERR_INVALID_ARG). */
KUI_C_API KuiStatus kui_virtual_list_insert_items(KuiVirtualList* list, uint32_t index,
                                                  uint32_t count);
/* Rows [index, index + count) go away; out of range is KUI_ERR_INVALID_ARG. */
KUI_C_API KuiStatus kui_virtual_list_remove_items(KuiVirtualList* list, uint32_t index,
                                                  uint32_t count);
/* Re-renders the rows in view (after their data changed). */
KUI_C_API KuiStatus kui_virtual_list_refresh(KuiVirtualList* list);
KUI_C_API KuiStatus kui_virtual_list_scroll_to_index(KuiVirtualList* list, uint32_t index);
KUI_C_API KuiStatus kui_virtual_list_scroll_to_top(KuiVirtualList* list);
KUI_C_API KuiStatus kui_virtual_list_scroll_to_bottom(KuiVirtualList* list);
KUI_C_API KuiStatus kui_virtual_list_set_scroll_unit(KuiVirtualList* list, KuiCScrollUnit unit);
/* Clamped to the rows; -1 clears. Calls on_focus_change when it changes. */
KUI_C_API KuiStatus kui_virtual_list_set_focused_index(KuiVirtualList* list, int32_t index);
KUI_C_API KuiStatus kui_virtual_list_move_focus(KuiVirtualList* list, int32_t delta);

/* -- VirtualList pool mode (appended in 3.62.0) ------------------------------
 * A fixed set of row elements is created once and re-bound in place while scrolling: no DOM node is
 * added, removed or reordered after the first render. Fixed row height only (no height callback). The
 * handle is the same KuiVirtualList; every kui_virtual_list_* call above works on it.
 *
 * The list owns each row's geometry (position:absolute, left, right, top, height, box-sizing, visibility
 * as inline styles); bind_row must overwrite everything that depends on the index (text, classes,
 * selection / focus marks), because the row still holds what its previous binding left. The pool has
 * min(total_items, ceil(viewport height / item_height) + 1 + 2 * overscan) slots (it only ever grows);
 * data index i always lives in slot i % pool_size. Calling a mutating kui_virtual_list_* function (set_total_items, insert_items, remove_items, refresh,
 * refresh_index, scroll_to_*) from inside create_row / bind_row / unbind_row is ignored (returns KUI_OK
 * and does nothing); read-only calls are fine. */
/* Returns a new element for pool slot `slot` (kui_document_create_element, or kui_element_retain on an
 * element you keep); KUI takes that reference. Called once per slot, when the pool is built or grows. */
typedef KuiElement* (*KuiVirtualListCreateRowFn)(KuiDocument* document, uint32_t slot,
                                                 void* user_data);
/* The row now shows data index `index`. `row` is borrowed: valid only for the duration of the call
 * (kui_element_retain it to keep it). */
typedef void (*KuiVirtualListBindRowFn)(KuiElement* row, uint32_t slot, uint32_t index,
                                        void* user_data);
/* The row stops showing any data (the list became shorter than the pool, or empty); it is hidden.
 * Not called when a row is simply re-bound to another index. `row` is borrowed as above. */
typedef void (*KuiVirtualListUnbindRowFn)(KuiElement* row, uint32_t slot, void* user_data);
typedef struct KuiCVirtualListPoolConfig {
    uint32_t total_items;
    float item_height;                      /* fixed row height (px); <= 0 = 32 */
    uint32_t overscan;                      /* extra rows above / below the viewport */
    KuiCScrollUnit scroll_unit;
    int enable_keyboard;                    /* arrows / Home / End / PageUp / PageDown / Enter */
    KuiVirtualListCreateRowFn create_row;   /* required */
    KuiVirtualListBindRowFn bind_row;       /* required */
    KuiVirtualListUnbindRowFn unbind_row;   /* optional (NULL = nothing to do when a row goes idle) */
    KuiVirtualListFocusFn on_focus_change;  /* same as KuiCVirtualListConfig */
    KuiIndexFn on_activate;                 /* same as KuiCVirtualListConfig */
    void* user_data;
    KuiTaskFn release_fn;
} KuiCVirtualListPoolConfig;
/* Counters since creation; pool_size / pool_mode describe the current pool. */
typedef struct KuiCVirtualListStats {
    uint64_t rows_created;                  /* create_row calls (render_item mode: render_item calls) */
    uint64_t row_binds;                     /* bind_row calls (render_item mode: equal to rows_created) */
    uint64_t window_updates;                /* times the visible window changed */
    uint32_t pool_size;                     /* pooled row elements; 0 outside pool mode */
    int32_t pool_mode;                      /* 1 = pool mode, 0 = render_item mode */
} KuiCVirtualListStats;
/* Like kui_virtual_list_create but in pool mode: the first pool is built and bound before returning.
 * create_row and bind_row are both required (else KUI_ERR_INVALID_ARG). */
KUI_C_API KuiStatus kui_virtual_list_create_pooled(KuiElement* container,
                                                   const KuiCVirtualListPoolConfig* config,
                                                   KuiVirtualList** out_list);
/* Re-renders only row `index` (pool mode: bind_row again on its slot; render_item mode: render_item
 * again, the new element replaces the old one in place). No-op when the row is not currently rendered. */
KUI_C_API KuiStatus kui_virtual_list_refresh_index(KuiVirtualList* list, uint32_t index);
/* Maps an element back to its data index: *out_index is the index of the rendered row that is, or contains,
 * `element`; -1 when it is not inside a rendered row (still KUI_OK). Lets one listener on the container
 * serve every row. Works in both modes. */
KUI_C_API KuiStatus kui_virtual_list_index_of_element(KuiVirtualList* list, KuiElement* element,
                                                      int64_t* out_index);
KUI_C_API KuiStatus kui_virtual_list_get_stats(KuiVirtualList* list,
                                               KuiCVirtualListStats* out_stats);

/* -- ListView: a selectable list on a VirtualList --------------------------- */
typedef struct KuiListView KuiListView;
typedef enum KuiCSelectionMode {
    KUI_C_SELECTION_NONE = 0, KUI_C_SELECTION_SINGLE = 1, KUI_C_SELECTION_MULTI = 2
} KuiCSelectionMode;
typedef struct KuiCListViewItem {
    const char* text;
    size_t text_len;
    const char* subtitle;   /* optional second line */
    size_t subtitle_len;
    const char* icon;       /* optional icon text (emoji or a character) */
    size_t icon_len;
    int disabled;
} KuiCListViewItem;
/* Fills *out_item (zeroed). KUI copies it right after the callback returns, so
 * the strings must outlive the return. */
typedef void (*KuiListViewItemFn)(uint32_t index, KuiCListViewItem* out_item, void* user_data);
typedef struct KuiCListViewConfig {
    uint32_t item_count;
    float item_height;               /* 0 = 36 */
    uint32_t overscan;
    KuiCScrollUnit scroll_unit;
    KuiCSelectionMode selection_mode;
    /* CSS colours, NUL-terminated; NULL keeps the default (dark theme). */
    const char* item_bg;
    const char* item_hover_bg;
    const char* item_selected_bg;
    const char* item_text_color;
    const char* item_sub_color;
    KuiListViewItemFn item_provider; /* required */
    KuiIndexFn on_select;            /* click / keyboard selection */
    KuiIndexFn on_activate;          /* double click / Enter */
    void* user_data;
    KuiTaskFn release_fn;
} KuiCListViewConfig;
KUI_C_API KuiStatus kui_list_view_create(KuiElement* container, const KuiCListViewConfig* config,
                                         KuiListView** out_list);
KUI_C_API KuiStatus kui_list_view_release(KuiListView* list);
KUI_C_API KuiStatus kui_list_view_select(KuiListView* list, uint32_t index);
KUI_C_API KuiStatus kui_list_view_deselect(KuiListView* list, uint32_t index);
KUI_C_API KuiStatus kui_list_view_clear_selection(KuiListView* list);
/* Adds rows [start, end) to the selection. */
KUI_C_API KuiStatus kui_list_view_select_range(KuiListView* list, uint32_t start, uint32_t end);
KUI_C_API KuiStatus kui_list_view_is_selected(KuiListView* list, uint32_t index, int* out_selected);
/* Selected indices in ascending order (two-call: buf NULL for the count). */
KUI_C_API KuiStatus kui_list_view_get_selected(KuiListView* list, uint32_t* buf,
                                               size_t buf_capacity, size_t* out_count);
KUI_C_API KuiStatus kui_list_view_get_focused_index(KuiListView* list, int32_t* out_index);
/* Drops selected rows past count and clamps the focused row to the last row (-1 when count is 0). */
KUI_C_API KuiStatus kui_list_view_set_item_count(KuiListView* list, uint32_t count);
KUI_C_API KuiStatus kui_list_view_refresh(KuiListView* list);
KUI_C_API KuiStatus kui_list_view_scroll_to_index(KuiListView* list, uint32_t index);
KUI_C_API KuiStatus kui_list_view_scroll_to_top(KuiListView* list);
KUI_C_API KuiStatus kui_list_view_scroll_to_bottom(KuiListView* list);
KUI_C_API KuiStatus kui_list_view_set_scroll_unit(KuiListView* list, KuiCScrollUnit unit);
/* The state of the list's VirtualList. */
KUI_C_API KuiStatus kui_list_view_get_state(KuiListView* list, KuiCVirtualListState* out_state);

/* -- TreeView: an expandable tree on a VirtualList -------------------------- */
typedef struct KuiTreeView KuiTreeView;
typedef void (*KuiTreeToggleFn)(uint32_t node, int expanded, void* user_data);
/* selected: ascending node indices, valid during the callback. */
typedef void (*KuiTreeSelectionFn)(const uint32_t* selected, size_t count, void* user_data);
typedef struct KuiCTreeViewConfig {
    float item_height;               /* 0 = 28 */
    float indent_width;              /* 0 = 20 */
    uint32_t overscan;
    KuiCScrollUnit scroll_unit;
    const char* item_bg;             /* CSS colours; NULL keeps the default */
    const char* item_hover_bg;
    const char* item_selected_bg;
    const char* item_text_color;
    int multi_select;                /* Ctrl+click toggles, Shift+click selects a range */
    KuiIndexFn on_select;
    KuiTreeToggleFn on_toggle;
    KuiTreeSelectionFn on_selection_changed;  /* multi_select only */
    void* user_data;
    KuiTaskFn release_fn;
} KuiCTreeViewConfig;
/* Strings are borrowed until the next call on this tree. */
typedef struct KuiCTreeNode {
    const char* text;
    size_t text_len;
    const char* icon;
    size_t icon_len;
    int expanded;
    int disabled;
    int32_t parent;                  /* -1 = root level */
    size_t child_count;
} KuiCTreeNode;
/* An empty tree: add nodes, then kui_tree_view_setup (nodes added later appear
 * after kui_tree_view_refresh). */
KUI_C_API KuiStatus kui_tree_view_create(KuiTreeView** out_tree);
KUI_C_API KuiStatus kui_tree_view_release(KuiTreeView* tree);
KUI_C_API KuiStatus kui_tree_view_add_node(KuiTreeView* tree, const char* text, size_t text_len,
                                           const char* icon, size_t icon_len, uint32_t* out_index);
KUI_C_API KuiStatus kui_tree_view_add_child(KuiTreeView* tree, uint32_t parent, const char* text,
                                            size_t text_len, const char* icon, size_t icon_len,
                                            uint32_t* out_index);
KUI_C_API KuiStatus kui_tree_view_get_node_count(KuiTreeView* tree, uint32_t* out_count);
KUI_C_API KuiStatus kui_tree_view_get_node(KuiTreeView* tree, uint32_t index, KuiCTreeNode* out_node);
KUI_C_API KuiStatus kui_tree_view_get_node_child(KuiTreeView* tree, uint32_t index,
                                                 size_t position, uint32_t* out_child);
/* text / icon NULL keep the current value; refresh to show the change. */
KUI_C_API KuiStatus kui_tree_view_set_node(KuiTreeView* tree, uint32_t index, const char* text,
                                           size_t text_len, const char* icon, size_t icon_len,
                                           int disabled);
KUI_C_API KuiStatus kui_tree_view_setup(KuiTreeView* tree, KuiElement* container,
                                        const KuiCTreeViewConfig* config);
KUI_C_API KuiStatus kui_tree_view_expand(KuiTreeView* tree, uint32_t index);
KUI_C_API KuiStatus kui_tree_view_collapse(KuiTreeView* tree, uint32_t index);
KUI_C_API KuiStatus kui_tree_view_toggle(KuiTreeView* tree, uint32_t index);
KUI_C_API KuiStatus kui_tree_view_expand_all(KuiTreeView* tree);
KUI_C_API KuiStatus kui_tree_view_collapse_all(KuiTreeView* tree);
KUI_C_API KuiStatus kui_tree_view_select(KuiTreeView* tree, uint32_t index);
KUI_C_API KuiStatus kui_tree_view_clear_selection(KuiTreeView* tree);
/* Multi-select: Ctrl+click toggles one node, Shift+click selects from the anchor. */
KUI_C_API KuiStatus kui_tree_view_toggle_select(KuiTreeView* tree, uint32_t index);
KUI_C_API KuiStatus kui_tree_view_select_range(KuiTreeView* tree, uint32_t index);
/* Selects every node in the current flat list; nodes under collapsed parents are not in it and stay unselected. */
KUI_C_API KuiStatus kui_tree_view_select_all(KuiTreeView* tree);
KUI_C_API KuiStatus kui_tree_view_is_selected(KuiTreeView* tree, uint32_t index, int* out_selected);
/* -1 when nothing is selected. */
KUI_C_API KuiStatus kui_tree_view_get_selected_index(KuiTreeView* tree, int32_t* out_index);
/* The same answer as is_selected, in ascending order: the selected set of a
 * multi-select tree, the selected node otherwise (two-call: buf NULL for the count). */
KUI_C_API KuiStatus kui_tree_view_get_selected(KuiTreeView* tree, uint32_t* buf,
                                               size_t buf_capacity, size_t* out_count);
KUI_C_API KuiStatus kui_tree_view_refresh(KuiTreeView* tree);
KUI_C_API KuiStatus kui_tree_view_scroll_to_node(KuiTreeView* tree, uint32_t index);
KUI_C_API KuiStatus kui_tree_view_set_scroll_unit(KuiTreeView* tree, KuiCScrollUnit unit);
/* Rows currently shown (expanded nodes and their visible descendants). */
KUI_C_API KuiStatus kui_tree_view_get_visible_row_count(KuiTreeView* tree, uint32_t* out_count);

/* ---------------------------------------------------------------------------
 * 19. Document style profile (additive, 3.61.8)
 *
 * NATIVE_GUI (the default) keeps KUI's GUI defaults; BROWSER_COMPAT uses the
 * browser's document defaults (the default font is serif), as a page written
 * for browsers expects. Author styles override either. Set it before loading
 * the page; changing it reloads the user-agent stylesheet.
 * ------------------------------------------------------------------------- */
typedef enum KuiCStyleProfile {
    KUI_C_STYLE_NATIVE_GUI = 0, KUI_C_STYLE_BROWSER_COMPAT = 1
} KuiCStyleProfile;
KUI_C_API KuiStatus kui_document_set_style_profile(KuiDocument* document, KuiCStyleProfile profile);
KUI_C_API KuiStatus kui_document_get_style_profile(KuiDocument* document,
                                                   KuiCStyleProfile* out_profile);

/* ---------------------------------------------------------------------------
 * 20. Canvas 2D (additive, 3.62.0): the HTML canvas 2D drawing API on <canvas> elements
 *
 * One context per <canvas>: kui_canvas2d_get returns the same context (same state, same pixels)
 * every time and the same one a Lua script's getContext("2d") sees. The bitmap is persistent and
 * drawing is immediate -- draw whenever you like on the main thread (event callbacks, timers, a
 * custom element's tick); every drawing call marks the canvas dirty and the next frame shows it.
 * Like the rest of this API, canvas functions are main-thread only and the library does not check
 * (debug builds assert).
 *
 * Handles. KuiCanvas2D, KuiCanvasPath, KuiCanvasGradient, KuiCanvasPattern and KuiCanvasImage are
 * reference counted like every other handle: each *_get / *_create / *_load_* / *_clone / *_from_* / *_to_*
 * call returns one reference you release with the matching *_release. A KuiCanvas2D keeps its <canvas>
 * alive, and the context lives as long as the element, so a handle never dangles; drawing on a canvas
 * that was removed from the page or whose document was reloaded is legal and simply invisible. (The one
 * exception is an offscreen canvas, kui_canvas_offscreen_create: its handle is the only reference and
 * kui_canvas2d_release destroys it.) Gradients, patterns, paths and images you pass to a call are used
 * (or copied) during that call or kept by the context -- releasing your own reference right after setting
 * a gradient as a style does not change the style.
 *
 * Errors. KUI_ERR_INVALID_ARG: NULL handle, a NaN / infinite number, or a value the canvas
 *   specification rejects or ignores (negative radius, line width <= 0, global alpha outside [0, 1],
 *   negative shadow blur, a color stop offset outside [0, 1], ...); the call changes nothing.
 * KUI_ERR_PARSE: a CSS color / font string, SVG path data or encoded image bytes that do not parse;
 *   nothing changes.
 * KUI_ERR_NOT_SUPPORTED: the <canvas> is locked to another context type (WebGL), or the document has no
 *   renderer yet (no window).
 * KUI_ERR_BUFFER_TOO_SMALL: a pixel buffer smaller than the call needs; nothing is written. (The state
 *   getters follow the string and array conventions written next to them instead.)
 * KUI_ERR_IO: kui_canvas_image_load_file could not read or decode the file.
 * KUI_ERR_NOT_FOUND: an <img> used as an image source has no picture yet.
 *
 * Numbers. Coordinates, sizes and angles (radians) are float, in the context's user space (the
 * current transformation matrix applies, exactly like the browser API). Colors are 0xRRGGBBAA
 * (non-premultiplied), like kui_paint_*; the *_css variants take any CSS color string. A path built
 * with kui_canvas2d_* keeps the transform that was current when each point was added.
 *
 * Pixel buffers. The caller provides every pixel buffer and KUI never keeps a pointer past the call.
 * stride is the byte distance between rows and 0 means width * 4; a buffer needs
 * stride * (height - 1) + width * 4 bytes (the last row has no padding). Two layouts:
 *   KUI_CANVAS_PIXEL_RGBA8_UNPREMUL  R G B A bytes, straight (non-premultiplied) alpha -- ImageData.
 *   KUI_CANVAS_PIXEL_BGRA8_PREMUL    B G R A bytes, premultiplied alpha -- the in-memory layout of
 *                                    the canvas bitmap on Windows, so reading and writing it needs no
 *                                    conversion. Not the same as kui_paint_draw_pixels, whose words are
 *                                    premultiplied 0xAARRGGBB (the same bytes only on little-endian).
 * ------------------------------------------------------------------------- */
typedef struct KuiCanvas2D       KuiCanvas2D;
typedef struct KuiCanvasPath     KuiCanvasPath;
typedef struct KuiCanvasGradient KuiCanvasGradient;
typedef struct KuiCanvasImage    KuiCanvasImage;

typedef enum KuiCanvasLineCap  { KUI_CANVAS_LINE_CAP_BUTT = 0, KUI_CANVAS_LINE_CAP_ROUND = 1,
                                 KUI_CANVAS_LINE_CAP_SQUARE = 2 } KuiCanvasLineCap;
typedef enum KuiCanvasLineJoin { KUI_CANVAS_LINE_JOIN_MITER = 0, KUI_CANVAS_LINE_JOIN_ROUND = 1,
                                 KUI_CANVAS_LINE_JOIN_BEVEL = 2 } KuiCanvasLineJoin;
typedef enum KuiCanvasFillRule { KUI_CANVAS_FILL_NONZERO = 0, KUI_CANVAS_FILL_EVENODD = 1 } KuiCanvasFillRule;
typedef enum KuiCanvasTextAlign {
    KUI_CANVAS_TEXT_ALIGN_START = 0, KUI_CANVAS_TEXT_ALIGN_END = 1, KUI_CANVAS_TEXT_ALIGN_LEFT = 2,
    KUI_CANVAS_TEXT_ALIGN_RIGHT = 3, KUI_CANVAS_TEXT_ALIGN_CENTER = 4
} KuiCanvasTextAlign;
typedef enum KuiCanvasTextBaseline {
    KUI_CANVAS_TEXT_BASELINE_TOP = 0, KUI_CANVAS_TEXT_BASELINE_HANGING = 1,
    KUI_CANVAS_TEXT_BASELINE_MIDDLE = 2, KUI_CANVAS_TEXT_BASELINE_ALPHABETIC = 3,
    KUI_CANVAS_TEXT_BASELINE_IDEOGRAPHIC = 4, KUI_CANVAS_TEXT_BASELINE_BOTTOM = 5
} KuiCanvasTextBaseline;
/* globalCompositeOperation, in the order of the canvas specification's table. */
typedef enum KuiCanvasCompositeOp {
    KUI_CANVAS_COMPOSITE_SOURCE_OVER = 0, KUI_CANVAS_COMPOSITE_SOURCE_IN = 1,
    KUI_CANVAS_COMPOSITE_SOURCE_OUT = 2, KUI_CANVAS_COMPOSITE_SOURCE_ATOP = 3,
    KUI_CANVAS_COMPOSITE_DESTINATION_OVER = 4, KUI_CANVAS_COMPOSITE_DESTINATION_IN = 5,
    KUI_CANVAS_COMPOSITE_DESTINATION_OUT = 6, KUI_CANVAS_COMPOSITE_DESTINATION_ATOP = 7,
    KUI_CANVAS_COMPOSITE_LIGHTER = 8, KUI_CANVAS_COMPOSITE_COPY = 9, KUI_CANVAS_COMPOSITE_XOR = 10,
    KUI_CANVAS_COMPOSITE_MULTIPLY = 11, KUI_CANVAS_COMPOSITE_SCREEN = 12,
    KUI_CANVAS_COMPOSITE_OVERLAY = 13, KUI_CANVAS_COMPOSITE_DARKEN = 14,
    KUI_CANVAS_COMPOSITE_LIGHTEN = 15, KUI_CANVAS_COMPOSITE_COLOR_DODGE = 16,
    KUI_CANVAS_COMPOSITE_COLOR_BURN = 17, KUI_CANVAS_COMPOSITE_HARD_LIGHT = 18,
    KUI_CANVAS_COMPOSITE_SOFT_LIGHT = 19, KUI_CANVAS_COMPOSITE_DIFFERENCE = 20,
    KUI_CANVAS_COMPOSITE_EXCLUSION = 21, KUI_CANVAS_COMPOSITE_HUE = 22,
    KUI_CANVAS_COMPOSITE_SATURATION = 23, KUI_CANVAS_COMPOSITE_COLOR = 24,
    KUI_CANVAS_COMPOSITE_LUMINOSITY = 25
} KuiCanvasCompositeOp;
typedef enum KuiCanvasPixelFormat {
    KUI_CANVAS_PIXEL_RGBA8_UNPREMUL = 0, KUI_CANVAS_PIXEL_BGRA8_PREMUL = 1
} KuiCanvasPixelFormat;

/* x' = a*x + c*y + e, y' = b*x + d*y + f (DOMMatrix a..f). Plain data, layout never changes. */
typedef struct KuiCanvasMatrix { float a, b, c, d, e, f; } KuiCanvasMatrix;

/* measureText. actual_* is the real glyph bounding box relative to the anchor point (ascent grows up,
 * descent down; left / right are distances to the left / right of the anchor and follow textAlign;
 * all 0 for empty or blank text); font_* belongs to the font and ignores the text. */
typedef struct KuiCanvasTextMetrics {
    size_t struct_size;       /* sizeof(KuiCanvasTextMetrics); later versions append fields */
    float  width;
    float  actual_left, actual_right, actual_ascent, actual_descent;
    float  font_ascent, font_descent;
} KuiCanvasTextMetrics;

/* --- Canvas element and context handle ----------------------------------- */

/* The 2D context of a <canvas> element. The first call locks the canvas to the 2D type; if it is
 * already locked to WebGL or a native GL canvas (section 21): KUI_ERR_NOT_SUPPORTED. A non-canvas
 * element: KUI_ERR_INVALID_ARG. */
KUI_C_API KuiStatus kui_canvas2d_get(KuiElement* canvas, KuiCanvas2D** out_ctx);
KUI_C_API KuiStatus kui_canvas2d_release(KuiCanvas2D* ctx);

/* The drawing bitmap's size in pixels, which is the canvas width / height attribute (default 300 x
 * 150) and not the CSS size. Changing it clears the bitmap to transparent black, resets the context
 * state and lays the element out again; setting the size the canvas already has does nothing (unlike
 * a browser, which also clears then -- TODO T-BUG-CANVAS-SAME-SIZE-WIDTH-ASSIGNMENT-DOES-NOT-CLEAR-THE-CANVAS;
 * kui_canvas2d_reset clears explicitly). Each side at most 32768. Works on any <canvas>. */
KUI_C_API KuiStatus kui_canvas_set_backing_size(KuiElement* canvas, uint32_t width, uint32_t height);
/* kui_canvas_get_backing_size reports the bitmap's real size, which for a native GL canvas with auto_size
 * is the content box times the device pixel ratio (and 0 x 0 while its context is lost). */
KUI_C_API KuiStatus kui_canvas_get_backing_size(KuiElement* canvas, uint32_t* out_width,
                                                uint32_t* out_height);
/* Reads the whole bitmap of the canvas. out_width / out_height (either may be NULL, not both when dst
 * is NULL) always receive the size. dst NULL with dst_capacity 0 only reports the size. A canvas
 * nobody has drawn on reads as transparent black. A WebGL canvas: KUI_ERR_NOT_SUPPORTED (this
 * version reads 2D and native GL canvases only). A native GL canvas (section 21) is read from its
 * framebuffer -- a synchronous GPU readback, for screenshots and tests rather than every frame --
 * and KUI_ERR_NOT_SUPPORTED while its context is lost. */
KUI_C_API KuiStatus kui_canvas_read_pixels(KuiElement* canvas, KuiCanvasPixelFormat format, void* dst,
                                           size_t dst_capacity, size_t dst_stride,
                                           uint32_t* out_width, uint32_t* out_height);

/* --- State stack and transform ------------------------------------------- */

/* save / restore push and pop the whole drawing state (styles, line, shadow, text, transform, clip).
 * restore on an empty stack does nothing. reset clears the bitmap to transparent black and returns
 * everything -- state, stack, current path, transform, clip -- to its initial value (canvas.reset()). */
KUI_C_API KuiStatus kui_canvas2d_save(KuiCanvas2D* ctx);
KUI_C_API KuiStatus kui_canvas2d_restore(KuiCanvas2D* ctx);
KUI_C_API KuiStatus kui_canvas2d_reset(KuiCanvas2D* ctx);

KUI_C_API KuiStatus kui_canvas2d_translate(KuiCanvas2D* ctx, float x, float y);
KUI_C_API KuiStatus kui_canvas2d_rotate(KuiCanvas2D* ctx, float radians);
KUI_C_API KuiStatus kui_canvas2d_scale(KuiCanvas2D* ctx, float sx, float sy);
/* Multiplies the current matrix by m. set_transform replaces it. */
KUI_C_API KuiStatus kui_canvas2d_transform(KuiCanvas2D* ctx, const KuiCanvasMatrix* m);
KUI_C_API KuiStatus kui_canvas2d_set_transform(KuiCanvas2D* ctx, const KuiCanvasMatrix* m);
KUI_C_API KuiStatus kui_canvas2d_reset_transform(KuiCanvas2D* ctx);
KUI_C_API KuiStatus kui_canvas2d_get_transform(KuiCanvas2D* ctx, KuiCanvasMatrix* out_matrix);

/* --- Fill and stroke styles ---------------------------------------------- */

KUI_C_API KuiStatus kui_canvas2d_set_fill_color(KuiCanvas2D* ctx, uint32_t rgba);
KUI_C_API KuiStatus kui_canvas2d_set_stroke_color(KuiCanvas2D* ctx, uint32_t rgba);
/* Any CSS color ("#336699", "rgba(0, 0, 0, 0.5)", "tomato"); KUI_ERR_PARSE leaves the style as it was. */
KUI_C_API KuiStatus kui_canvas2d_set_fill_style_css(KuiCanvas2D* ctx, const char* css, size_t len);
KUI_C_API KuiStatus kui_canvas2d_set_stroke_style_css(KuiCanvas2D* ctx, const char* css, size_t len);
/* The context keeps its own reference; the gradient may still get color stops afterwards. */
KUI_C_API KuiStatus kui_canvas2d_set_fill_gradient(KuiCanvas2D* ctx, KuiCanvasGradient* gradient);
KUI_C_API KuiStatus kui_canvas2d_set_stroke_gradient(KuiCanvas2D* ctx, KuiCanvasGradient* gradient);

/* --- Line style ---------------------------------------------------------- */

KUI_C_API KuiStatus kui_canvas2d_set_line_width(KuiCanvas2D* ctx, float width);       /* > 0 */
KUI_C_API KuiStatus kui_canvas2d_set_line_cap(KuiCanvas2D* ctx, KuiCanvasLineCap cap);
KUI_C_API KuiStatus kui_canvas2d_set_line_join(KuiCanvas2D* ctx, KuiCanvasLineJoin join);
KUI_C_API KuiStatus kui_canvas2d_set_miter_limit(KuiCanvas2D* ctx, float limit);      /* > 0 */
/* count 0 (segments may be NULL) clears the dash. Every segment must be >= 0; an odd count repeats the
 * list, as in the browser. */
KUI_C_API KuiStatus kui_canvas2d_set_line_dash(KuiCanvas2D* ctx, const float* segments, size_t count);
KUI_C_API KuiStatus kui_canvas2d_set_line_dash_offset(KuiCanvas2D* ctx, float offset);

/* --- Compositing, shadow, smoothing -------------------------------------- */

KUI_C_API KuiStatus kui_canvas2d_set_global_alpha(KuiCanvas2D* ctx, float alpha);     /* [0, 1] */
KUI_C_API KuiStatus kui_canvas2d_set_composite_op(KuiCanvas2D* ctx, KuiCanvasCompositeOp op);
/* shadowBlur (>= 0), shadowOffsetX / Y and shadowColor in one call; a color with alpha 0 turns the
 * shadow off. */
KUI_C_API KuiStatus kui_canvas2d_set_shadow(KuiCanvas2D* ctx, float blur, float offset_x,
                                            float offset_y, uint32_t rgba);
KUI_C_API KuiStatus kui_canvas2d_set_image_smoothing(KuiCanvas2D* ctx, int enabled);

/* --- Rectangles ---------------------------------------------------------- */

KUI_C_API KuiStatus kui_canvas2d_fill_rect(KuiCanvas2D* ctx, float x, float y, float width, float height);
KUI_C_API KuiStatus kui_canvas2d_stroke_rect(KuiCanvas2D* ctx, float x, float y, float width, float height);
KUI_C_API KuiStatus kui_canvas2d_clear_rect(KuiCanvas2D* ctx, float x, float y, float width, float height);

/* --- The current path ----------------------------------------------------- */

KUI_C_API KuiStatus kui_canvas2d_begin_path(KuiCanvas2D* ctx);
KUI_C_API KuiStatus kui_canvas2d_close_path(KuiCanvas2D* ctx);
KUI_C_API KuiStatus kui_canvas2d_move_to(KuiCanvas2D* ctx, float x, float y);
KUI_C_API KuiStatus kui_canvas2d_line_to(KuiCanvas2D* ctx, float x, float y);
KUI_C_API KuiStatus kui_canvas2d_quadratic_curve_to(KuiCanvas2D* ctx, float cpx, float cpy, float x,
                                                    float y);
KUI_C_API KuiStatus kui_canvas2d_bezier_curve_to(KuiCanvas2D* ctx, float cp1x, float cp1y, float cp2x,
                                                 float cp2y, float x, float y);
/* radius >= 0. counterclockwise != 0 draws against the clockwise default. */
KUI_C_API KuiStatus kui_canvas2d_arc(KuiCanvas2D* ctx, float x, float y, float radius,
                                     float start_angle, float end_angle, int counterclockwise);
KUI_C_API KuiStatus kui_canvas2d_arc_to(KuiCanvas2D* ctx, float x1, float y1, float x2, float y2,
                                        float radius);
KUI_C_API KuiStatus kui_canvas2d_rect(KuiCanvas2D* ctx, float x, float y, float width, float height);
/* rx, ry >= 0. Like arc, the ellipse is joined to the previous point with a straight line in the
 * browser; this version starts a new sub-path instead (see TODO T-BUG-CANVAS-ELLIPSE-DOES-NOT-CONNECT-TO-THE-PREVIOUS-POINT). */
KUI_C_API KuiStatus kui_canvas2d_ellipse(KuiCanvas2D* ctx, float x, float y, float rx, float ry,
                                         float rotation, float start_angle, float end_angle,
                                         int counterclockwise);
/* radii_count 1..4, every value >= 0, CSS corner order: 1 = all corners; 2 = {top-left and
 * bottom-right, top-right and bottom-left}; 3 = {top-left, top-right and bottom-left, bottom-right};
 * 4 = {top-left, top-right, bottom-right, bottom-left}. Radii that do not fit are scaled down together. */
KUI_C_API KuiStatus kui_canvas2d_round_rect(KuiCanvas2D* ctx, float x, float y, float width,
                                            float height, const float* radii, size_t radii_count);
KUI_C_API KuiStatus kui_canvas2d_fill(KuiCanvas2D* ctx, KuiCanvasFillRule rule);
KUI_C_API KuiStatus kui_canvas2d_stroke(KuiCanvas2D* ctx);
KUI_C_API KuiStatus kui_canvas2d_clip(KuiCanvas2D* ctx, KuiCanvasFillRule rule);

/* --- Path objects and batched path building ------------------------------- */

/* A path is a stream of verbs, each taking a fixed number of floats from `points` in order:
 *   MOVE_TO x y | LINE_TO x y | QUAD_TO cpx cpy x y | CUBIC_TO cp1x cp1y cp2x cp2y x y |
 *   ARC x y radius start end ccw(0 or 1) | ARC_TO x1 y1 x2 y2 radius |
 *   ELLIPSE x y rx ry rotation start end ccw | RECT x y w h |
 *   ROUND_RECT x y w h r_top_left r_top_right r_bottom_right r_bottom_left | CLOSE (no floats)
 * The whole stream is checked first (unknown verb, wrong float count, NaN, a negative radius:
 * KUI_ERR_INVALID_ARG) and nothing is added when it is rejected. One call replaces thousands of
 * single calls for language bindings where each call is expensive. */
typedef enum KuiCanvasPathVerb {
    KUI_CANVAS_PATH_MOVE_TO = 0, KUI_CANVAS_PATH_LINE_TO = 1, KUI_CANVAS_PATH_QUAD_TO = 2,
    KUI_CANVAS_PATH_CUBIC_TO = 3, KUI_CANVAS_PATH_ARC = 4, KUI_CANVAS_PATH_ARC_TO = 5,
    KUI_CANVAS_PATH_ELLIPSE = 6, KUI_CANVAS_PATH_RECT = 7, KUI_CANVAS_PATH_ROUND_RECT = 8,
    KUI_CANVAS_PATH_CLOSE = 9
} KuiCanvasPathVerb;

/* A reusable path (Path2D). */
KUI_C_API KuiStatus kui_canvas_path_create(KuiCanvasPath** out_path);
KUI_C_API KuiStatus kui_canvas_path_release(KuiCanvasPath* path);
KUI_C_API KuiStatus kui_canvas_path_append(KuiCanvasPath* path, const uint8_t* verbs, size_t verb_count,
                                           const float* points, size_t point_float_count);
/* Appends SVG path data ("M10 10 L 90 10 ..."): M L H V C S Q T Z and their lower-case forms.
 * Malformed data: KUI_ERR_PARSE and the path is unchanged. The elliptical-arc command A is parsed but
 * drawn as a straight line to its end point (TODO T-BUG-CANVAS-PATH2D-SVG-ARC-COMMAND-BECOMES-A-STRAIGHT-LINE). */
KUI_C_API KuiStatus kui_canvas_path_add_svg(KuiCanvasPath* path, const char* svg, size_t len);
/* The same verb stream, appended to the context's current path (with the current transform applied
 * to each point, like the single-call functions). */
KUI_C_API KuiStatus kui_canvas2d_append_path(KuiCanvas2D* ctx, const uint8_t* verbs, size_t verb_count,
                                             const float* points, size_t point_float_count);
/* Fill / stroke / clip with a path object instead of the current path. The path is drawn in the
 * current transform; it is not changed and the current path is not touched. */
KUI_C_API KuiStatus kui_canvas2d_fill_path(KuiCanvas2D* ctx, const KuiCanvasPath* path,
                                           KuiCanvasFillRule rule);
KUI_C_API KuiStatus kui_canvas2d_stroke_path(KuiCanvas2D* ctx, const KuiCanvasPath* path);
KUI_C_API KuiStatus kui_canvas2d_clip_path(KuiCanvas2D* ctx, const KuiCanvasPath* path,
                                           KuiCanvasFillRule rule);

/* --- Gradients ------------------------------------------------------------ */

KUI_C_API KuiStatus kui_canvas_gradient_create_linear(float x0, float y0, float x1, float y1,
                                                      KuiCanvasGradient** out_gradient);
/* Two-circle radial gradient; r0, r1 >= 0. */
KUI_C_API KuiStatus kui_canvas_gradient_create_radial(float x0, float y0, float r0, float x1, float y1,
                                                      float r1, KuiCanvasGradient** out_gradient);
/* A conic (sweep) gradient around (x, y), starting at start_angle radians. */
KUI_C_API KuiStatus kui_canvas_gradient_create_conic(float start_angle, float x, float y,
                                                     KuiCanvasGradient** out_gradient);
/* offset in [0, 1]. */
KUI_C_API KuiStatus kui_canvas_gradient_add_color_stop(KuiCanvasGradient* gradient, float offset,
                                                       uint32_t rgba);
KUI_C_API KuiStatus kui_canvas_gradient_release(KuiCanvasGradient* gradient);

/* --- Text ----------------------------------------------------------------- */

/* A CSS font shorthand ("italic 600 18px 'Segoe UI', sans-serif"); KUI_ERR_PARSE keeps the old font.
 * Fonts come from the system font manager, not from the document's @font-face. */
KUI_C_API KuiStatus kui_canvas2d_set_font(KuiCanvas2D* ctx, const char* css, size_t len);
KUI_C_API KuiStatus kui_canvas2d_set_text_align(KuiCanvas2D* ctx, KuiCanvasTextAlign align);
KUI_C_API KuiStatus kui_canvas2d_set_text_baseline(KuiCanvas2D* ctx, KuiCanvasTextBaseline baseline);
/* max_width <= 0 means no limit; otherwise wider text is squeezed horizontally to max_width around the
 * anchor point. */
KUI_C_API KuiStatus kui_canvas2d_fill_text(KuiCanvas2D* ctx, const char* text, size_t len, float x,
                                           float y, float max_width);
KUI_C_API KuiStatus kui_canvas2d_stroke_text(KuiCanvas2D* ctx, const char* text, size_t len, float x,
                                             float y, float max_width);
/* out_metrics->struct_size must be set to sizeof(KuiCanvasTextMetrics). */
KUI_C_API KuiStatus kui_canvas2d_measure_text(KuiCanvas2D* ctx, const char* text, size_t len,
                                              KuiCanvasTextMetrics* out_metrics);

/* --- Images and pixels ----------------------------------------------------- */

/* An image from the caller's pixels (copied). width and height >= 1. */
KUI_C_API KuiStatus kui_canvas_image_create_rgba(const void* pixels, uint32_t width, uint32_t height,
                                                 size_t stride, KuiCanvasPixelFormat format,
                                                 KuiCanvasImage** out_image);
/* An image from a local file or a data: URL, through the same loader and cache as <img> (relative
 * paths resolve against the document's base path). The context only tells KUI which document, and
 * so which renderer, to use (an offscreen canvas has none: KUI_ERR_NOT_SUPPORTED; decode the bytes with
 * kui_canvas_image_create_encoded instead). http(s) URLs: KUI_ERR_NOT_SUPPORTED (nothing downloads
 * synchronously); unreadable or undecodable: KUI_ERR_IO. */
KUI_C_API KuiStatus kui_canvas_image_load_file(KuiCanvas2D* ctx, const char* path, size_t len,
                                               KuiCanvasImage** out_image);
KUI_C_API KuiStatus kui_canvas_image_get_size(KuiCanvasImage* image, uint32_t* out_width,
                                              uint32_t* out_height);
KUI_C_API KuiStatus kui_canvas_image_release(KuiCanvasImage* image);
/* drawImage in all three forms: src NULL = the whole image, dst NULL = drawn at (0, 0) at the source
 * rectangle's size. The transform, alpha, composite operation, shadow and clip apply. */
KUI_C_API KuiStatus kui_canvas2d_draw_image(KuiCanvas2D* ctx, KuiCanvasImage* image,
                                            const KuiRect* src, const KuiRect* dst);

/* getImageData: reads the w x h block at (x, y) into dst. Parts outside the canvas read as
 * transparent black. width and height >= 1. */
KUI_C_API KuiStatus kui_canvas2d_get_image_data(KuiCanvas2D* ctx, int32_t x, int32_t y, uint32_t width,
                                                uint32_t height, KuiCanvasPixelFormat format,
                                                void* dst, size_t dst_capacity, size_t dst_stride);
/* putImageData: writes the block to (dx, dy), ignoring the transform, alpha, composite operation,
 * shadow and clip -- the block replaces what is there. dirty (may be NULL) is the sub-rectangle of the
 * block to write, in block pixels (values are truncated to whole pixels; a negative width / height
 * flips the rectangle, and the part outside the block is cut away); it still lands at
 * (dx + dirty.x, dy + dirty.y). */
KUI_C_API KuiStatus kui_canvas2d_put_image_data(KuiCanvas2D* ctx, const void* src, uint32_t width,
                                                uint32_t height, size_t src_stride,
                                                KuiCanvasPixelFormat format, int32_t dx, int32_t dy,
                                                const KuiRect* dirty);

/* --- Patterns and filters (appended in 3.62.0) ------------------------------------ */

typedef struct KuiCanvasPattern KuiCanvasPattern;

/* createPattern's repetition: repeat in both directions, one, or none (the rest stays transparent). */
typedef enum KuiCanvasRepetition {
    KUI_CANVAS_REPEAT = 0, KUI_CANVAS_REPEAT_X = 1, KUI_CANVAS_REPEAT_Y = 2, KUI_CANVAS_NO_REPEAT = 3
} KuiCanvasRepetition;

/* A pattern that tiles image; it keeps its own reference to the image. The tiles start at the origin of
 * the user space in effect when something is filled or stroked with it (the transform applies). To tile
 * a <canvas>, an <img> or an offscreen canvas, take an image of it first (kui_canvas_image_from_element,
 * kui_canvas_offscreen_to_image). */
KUI_C_API KuiStatus kui_canvas_pattern_create(KuiCanvasImage* image, KuiCanvasRepetition repetition,
                                              KuiCanvasPattern** out_pattern);
KUI_C_API KuiStatus kui_canvas_pattern_release(KuiCanvasPattern* pattern);
/* The context keeps its own reference, like a gradient. */
KUI_C_API KuiStatus kui_canvas2d_set_fill_pattern(KuiCanvas2D* ctx, KuiCanvasPattern* pattern);
KUI_C_API KuiStatus kui_canvas2d_set_stroke_pattern(KuiCanvas2D* ctx, KuiCanvasPattern* pattern);

/* ctx.filter: "none" or a list of CSS filter functions -- blur(), brightness(), contrast(), grayscale(),
 * sepia(), saturate(), hue-rotate(), invert(), opacity(), drop-shadow() -- applied to the fills, strokes
 * and text drawn afterwards; it is part of the saved state. This version keeps the string as given and
 * skips, when drawing, what it does not understand: it never returns KUI_ERR_PARSE (a later version may,
 * for a string that does not parse). Known gaps: images (draw_image, draw_element, put_image_data) are
 * drawn without the filter (TODO T-BUG-CANVAS-DRAW-IMAGE-IGNORES-CTX-FILTER), and drop-shadow() always
 * casts a black shadow (its color argument is ignored). */
KUI_C_API KuiStatus kui_canvas2d_set_filter_css(KuiCanvas2D* ctx, const char* css, size_t len);

/* --- Hit testing (appended in 3.62.0) ------------------------------------------------ */

/* isPointInPath(x, y, fillRule) for the current path. (x, y) is in canvas pixels: the transform does not
 * apply to the point (the path already carries the transform it was built under). *out_inside is 1 or 0. */
KUI_C_API KuiStatus kui_canvas2d_is_point_in_path(KuiCanvas2D* ctx, float x, float y, KuiCanvasFillRule rule,
                                                  int* out_inside);
/* isPointInStroke(x, y): is the point inside what stroke() would cover with the current line width and
 * transform. This version measures the distance from the point to the path's segments (a curve counts as
 * a few straight pieces) and ignores line caps, joins and the dash pattern, so it answers like a round
 * cap and join (TODO T-BUG-CANVAS-IS-POINT-IN-STROKE-IS-A-COARSE-POLYLINE-APPROXIMATION). */
KUI_C_API KuiStatus kui_canvas2d_is_point_in_stroke(KuiCanvas2D* ctx, float x, float y, int* out_inside);
/* The same two questions for a path object, which is taken to be in the current user space (as fill_path
 * draws it): the point is mapped through the inverse of the current transform; a transform that cannot be
 * inverted answers 0. */
KUI_C_API KuiStatus kui_canvas2d_is_point_in_path_object(KuiCanvas2D* ctx, const KuiCanvasPath* path, float x,
                                                         float y, KuiCanvasFillRule rule, int* out_inside);
KUI_C_API KuiStatus kui_canvas2d_is_point_in_stroke_object(KuiCanvas2D* ctx, const KuiCanvasPath* path, float x,
                                                           float y, int* out_inside);

/* --- Copying and combining path objects (appended in 3.62.0) -------------------------- */

/* A new path with the same contents (new Path2D(path)). */
KUI_C_API KuiStatus kui_canvas_path_clone(const KuiCanvasPath* path, KuiCanvasPath** out_path);
/* Path2D.addPath(other, transform): appends other with every point mapped through transform (NULL = the
 * identity). other may be path itself. */
KUI_C_API KuiStatus kui_canvas_path_add_path(KuiCanvasPath* path, const KuiCanvasPath* other,
                                             const KuiCanvasMatrix* transform);

/* --- Images from encoded bytes and from elements (appended in 3.62.0) -------------------- */

/* An image decoded from PNG / JPEG / BMP / GIF (first frame) / WebP bytes in memory, by the same decoder
 * <img> uses (EXIF orientation applied), so the same bytes draw the same pixels both ways. The bytes are
 * copied. Needs no window. KUI_ERR_PARSE: not an image this build can decode (SVG is not decoded here --
 * load it with kui_canvas_image_load_file). */
KUI_C_API KuiStatus kui_canvas_image_create_encoded(const void* data, size_t size, KuiCanvasImage** out_image);
/* A snapshot of an element as an image: a <canvas> gives its current 2D bitmap (later drawing does not
 * change the image), an <img> its decoded picture. KUI_ERR_INVALID_ARG: neither a <canvas> nor an <img>.
 * KUI_ERR_NOT_FOUND: an <img> that has no picture yet (still loading, failed, or no src). KUI_ERR_NOT_SUPPORTED:
 * a WebGL or native GL canvas (this version takes 2D canvases only; read those with kui_canvas_read_pixels and
 * kui_canvas_image_create_rgba), or a canvas whose document has no renderer yet. */
KUI_C_API KuiStatus kui_canvas_image_from_element(KuiElement* source, KuiCanvasImage** out_image);
/* drawImage with a <canvas> or <img> element as the source, in the same three forms and with the same rules
 * as kui_canvas2d_draw_image (src / dst NULL, transform, alpha, composite operation, shadow, clip), without
 * taking an image of it first. The source may be the context's own canvas. Errors as for
 * kui_canvas_image_from_element; nothing is drawn then. */
KUI_C_API KuiStatus kui_canvas2d_draw_element(KuiCanvas2D* ctx, KuiElement* source, const KuiRect* src,
                                              const KuiRect* dst);

/* --- Offscreen canvases (appended in 3.62.0) ----------------------------------------- */

/* An offscreen canvas: a width x height bitmap (each side 1..32768) that belongs to no document, cleared to
 * transparent black, with its own 2D context. The handle is a KuiCanvas2D, so every kui_canvas2d_* call works
 * on it (draw_element included; kui_canvas_image_load_file has no document to resolve against and returns
 * KUI_ERR_NOT_SUPPORTED). It is the only reference: kui_canvas2d_release destroys the canvas, and the handle
 * must not be used afterwards. The size is fixed -- create another one to change it. Needs no window. */
KUI_C_API KuiStatus kui_canvas_offscreen_create(uint32_t width, uint32_t height, KuiCanvas2D** out_ctx);
/* A snapshot of an offscreen canvas as an image. The canvas keeps its content and its state (unlike
 * transferToImageBitmap; call kui_canvas2d_reset afterwards for that). The context of a <canvas> element:
 * KUI_ERR_INVALID_ARG (use kui_canvas_image_from_element). */
KUI_C_API KuiStatus kui_canvas_offscreen_to_image(KuiCanvas2D* offscreen, KuiCanvasImage** out_image);

/* --- Reading the state back (appended in 3.62.0) --------------------------------------- */

/* The numeric and enumerated part of the drawing state (the transform: kui_canvas2d_get_transform). */
typedef struct KuiCanvas2DState {
    size_t                struct_size;      /* sizeof(KuiCanvas2DState); later versions append fields */
    uint32_t              width, height;    /* the bitmap size in pixels */
    float                 line_width;
    KuiCanvasLineCap      line_cap;
    KuiCanvasLineJoin     line_join;
    float                 miter_limit;
    float                 line_dash_offset;
    uint32_t              line_dash_count;  /* entries kui_canvas2d_get_line_dash returns */
    float                 global_alpha;
    KuiCanvasCompositeOp  composite_op;
    float                 shadow_blur, shadow_offset_x, shadow_offset_y;
    uint32_t              shadow_color;     /* 0xRRGGBBAA */
    int                   image_smoothing;  /* 1 = on */
    KuiCanvasTextAlign    text_align;
    KuiCanvasTextBaseline text_baseline;
} KuiCanvas2DState;

/* The string-valued part of the state, as the browser's getters serialize it. */
typedef enum KuiCanvas2DStateString {
    KUI_CANVAS_STATE_FONT         = 0,  /* canvas.font: "[italic ][bold |<weight> ]<size>px <families>" */
    KUI_CANVAS_STATE_FILTER       = 1,  /* "none" or the filter string as set */
    KUI_CANVAS_STATE_FILL_STYLE   = 2,  /* "#rrggbb", "rgba(r,g,b,a)", "[CanvasGradient]" or "[CanvasPattern]" */
    KUI_CANVAS_STATE_STROKE_STYLE = 3
} KuiCanvas2DStateString;

/* out_state->struct_size must be sizeof(KuiCanvas2DState). */
KUI_C_API KuiStatus kui_canvas2d_get_state(KuiCanvas2D* ctx, KuiCanvas2DState* out_state);
/* Two-call string convention (see the top of this header): buf NULL / capacity 0 reports the length. */
KUI_C_API KuiStatus kui_canvas2d_get_state_string(KuiCanvas2D* ctx, KuiCanvas2DStateString which, char* buf,
                                                  size_t buf_capacity, size_t* out_len);
/* getLineDash: the dash list as the context uses it (an odd list set with set_line_dash comes back doubled).
 * *out_count always receives the length; buf NULL asks only for it. A buffer with fewer than *out_count entries
 * gets the first buf_capacity of them and KUI_ERR_BUFFER_TOO_SMALL. */
KUI_C_API KuiStatus kui_canvas2d_get_line_dash(KuiCanvas2D* ctx, float* buf, size_t buf_capacity,
                                               size_t* out_count);

/* ---------------------------------------------------------------------------
 * 21. Native GL canvas (additive, 3.62.0): draw into a <canvas> with your own OpenGL calls
 *
 * The canvas is backed by a framebuffer object KUI owns; you draw into it with plain OpenGL (a
 * compatibility context, GL 2.1 plus framebuffer objects -- ask kui_glcanvas_get_info for what the
 * driver really gives) and KUI composites the result into the page like any other canvas, without
 * copying pixels when the GPU allows it. This is the 3D / game / video path; kui_canvas2d_* (section
 * 20) is the 2D drawing path. A canvas is either 2D, WebGL or a native GL canvas, never two of them.
 *
 * Platforms. Windows (WGL) and Linux (X11 / GLX). kui_glcanvas_is_supported reports 0 and
 * kui_glcanvas_get returns KUI_ERR_NOT_SUPPORTED on macOS, and on Windows / Linux whenever the window
 * has no real GPU renderer: KUI_FORCE_CPU=1, a failed GPU probe, or a software OpenGL (GDI Generic,
 * Mesa llvmpipe / softpipe / swrast, a remote desktop session or a virtual machine without a GPU).
 * The environment variable KUI_GL_CANVAS_ALLOW_SOFTWARE_GL=1 lets a software OpenGL through, on
 * every platform alike; it is meant for tests and diagnostics (CI under Xvfb, a VM) and is slow --
 * do not ship with it. Check first and fall back to kui_canvas2d_* when it says 0.
 *
 * When you may draw. OpenGL needs a current context, and KUI owns it, so you draw in exactly two places:
 *   1. The draw callback (kui_glcanvas_set_draw_callback). KUI calls it on the main thread once per
 *      frame after the page is laid out and before it is painted, with the context current and the
 *      canvas framebuffer bound, but only when you asked for a frame: kui_glcanvas_request_frame (one
 *      shot, like requestAnimationFrame -- ask again inside the callback to keep animating) or
 *      kui_glcanvas_set_continuous (every frame; the window then never goes idle).
 *   2. Between kui_glcanvas_begin and kui_glcanvas_end, to draw right now from an event or timer
 *      callback. No nesting, and not inside the draw callback or while KUI paints
 *      (KUI_ERR_NOT_SUPPORTED); end in the same call stack.
 * Never call GL anywhere else, never make another context current, never SwapBuffers, and never
 * delete or replace the canvas framebuffer or its texture (KUI owns both). OpenGL objects you create
 * (shaders, buffers, textures) belong to a context that every window on the same thread shares, so
 * they work in the canvases of all those windows.
 *
 * State. On entry (callback or begin) the canvas framebuffer is bound, the viewport is the whole
 * canvas, scissor / blend / depth / stencil / cull are off, no program, vertex array, buffer or
 * texture is bound, unpack and pack alignment are 4 and the GL error flag is clear. When you return
 * (or call end) KUI unbinds all that again, resolves multisampling and makes Skia reload its own
 * state, so you may leave the state as you like but must not change the settings the next paragraph
 * lists. The color buffer is RGBA8 with premultiplied alpha as KUI composites it, row 0 at the
 * bottom (origin_bottom_left is always 1; KUI flips it when compositing). Its content survives
 * between frames until the size changes, so you may draw only what changed.
 * Forbidden (undefined behaviour): GL_FRAMEBUFFER_SRGB, glPolygonMode other than fill, client-side
 * vertex arrays, glDrawBuffer / glReadBuffer on the default framebuffer.
 *
 * Size. The bitmap is the canvas width / height attribute (kui_canvas_set_backing_size) unless
 * auto_size is set: then it is the content box times the window's device pixel ratio and follows
 * layout and DPI changes by itself (width / height attributes are then not used). Whatever changes
 * the size discards the old content and fires KUI_GLCANVAS_EVENT_RESIZED; draw again.
 * kui_canvas_get_backing_size reports the real size (also for auto_size). kui_canvas_read_pixels works
 * on native GL canvases: it reads what has been drawn, a synchronous GPU read, so use it for
 * screenshots, not every frame.
 *
 * Losing the context. When the window (or its renderer) goes away the canvas gets
 * KUI_GLCANVAS_EVENT_LOST: stop issuing GL calls, every GL object you made in KUI's context is gone.
 * kui_window_release itself sends it, from inside the call and while the GL context still exists, to every
 * native GL canvas of the window's document -- also when you release the window long after the function
 * that installed the event callback returned (see user_data below).
 * Calls on the handle are safe and do nothing until a new renderer arrives (KUI_GLCANVAS_EVENT_RESTORED);
 * then context_generation has gone up by one: rebuild every GL object you own. Compare
 * context_generation with the value you built your objects for at the start of each draw callback.
 *
 * Handles and threads. A KuiGLCanvas is reference counted like every handle: kui_glcanvas_get
 * returns one reference, kui_glcanvas_release drops it; the handle keeps the <canvas> alive and the
 * context lives as long as the element. A second kui_glcanvas_get on the same canvas returns the
 * same context and ignores the options. Main thread only, like the rest of this API (debug builds
 * assert). Every callback takes user_data and an optional release_fn, which runs exactly once when
 * KUI no longer references user_data (callback replaced or cleared, canvas destroyed); it may run
 * while a document is being destroyed, so it must not call KUI. When a call fails release_fn is not
 * called and user_data stays yours. Passing fn = NULL clears the callback.
 * user_data must stay valid until KUI lets go of it (callback cleared or replaced, or release_fn has
 * run): the callbacks belong to the canvas element, so kui_glcanvas_release does not remove them, and
 * the event callback is still called with LOST when the window is released. A user_data that points at
 * a local variable is only safe if you clear the callback (fn = NULL) before that variable goes out of
 * scope; otherwise give it static or heap storage and free it in release_fn.
 * ------------------------------------------------------------------------- */
typedef struct KuiGLCanvas KuiGLCanvas;

typedef struct KuiGLCanvasOptions {
    size_t   struct_size;     /* sizeof(KuiGLCanvasOptions) */
    int      depth_stencil;   /* nonzero: 24-bit depth + 8-bit stencil attachment (extra memory) */
    int      auto_size;       /* nonzero: bitmap = content box x device pixel ratio, kept up to date */
    uint32_t msaa_samples;    /* 0 = single sampled; N asks for N-sample multisampling, clamped to what
                                 the driver supports (kui_glcanvas_get_info reports the result) */
} KuiGLCanvasOptions;

typedef struct KuiGLCanvasFrame {
    size_t   struct_size;         /* sizeof(KuiGLCanvasFrame) */
    uint32_t framebuffer;         /* the framebuffer to draw into -- already bound; with multisampling it
                                     is the multisampled one, KUI resolves it afterwards */
    uint32_t color_texture;       /* the single-sampled color texture behind it (read-only use) */
    uint32_t width, height;       /* bitmap size in device pixels */
    float    device_pixel_ratio;  /* window DPR (1.0, 1.25, 2.0 ...) */
    double   time_ms;             /* milliseconds since the document's time origin, performance.now() style */
    int      origin_bottom_left;  /* always 1 */
    uint32_t context_generation;  /* starts at 1, +1 every time the context was lost and rebuilt */
} KuiGLCanvasFrame;

typedef enum KuiGLCanvasEvent {
    KUI_GLCANVAS_EVENT_LOST     = 0,  /* GL context gone: no more GL calls; width / height are 0 */
    KUI_GLCANVAS_EVENT_RESTORED = 1,  /* new context ready: rebuild your GL objects; width / height = size */
    KUI_GLCANVAS_EVENT_RESIZED  = 2   /* bitmap size changed, old content discarded: draw again */
} KuiGLCanvasEvent;

typedef struct KuiGLCanvasInfo {
    size_t   struct_size;         /* sizeof(KuiGLCanvasInfo) */
    char     gl_version[96];      /* glGetString(GL_VERSION), NUL-terminated, cut if longer */
    char     gl_renderer[96];     /* glGetString(GL_RENDERER) */
    char     gl_vendor[96];       /* glGetString(GL_VENDOR) */
    uint32_t max_texture_size;    /* GL_MAX_TEXTURE_SIZE */
    uint32_t max_samples;         /* GL_MAX_SAMPLES; 0 = the driver has no multisampling */
    uint32_t samples;             /* the multisampling this canvas really uses (0 = none) */
} KuiGLCanvasInfo;

/* Called on the main thread with the GL context current and the canvas framebuffer bound; see the state
 * guarantees above. */
typedef void (*KuiGLCanvasDrawFn)(KuiGLCanvas* canvas, const KuiGLCanvasFrame* frame, void* user_data);
/* width / height: the new bitmap size (RESIZED, RESTORED) or 0 (LOST). */
typedef void (*KuiGLCanvasEventFn)(KuiGLCanvas* canvas, KuiGLCanvasEvent event, uint32_t width,
                                   uint32_t height, void* user_data);

/* *out_supported = 1 when kui_glcanvas_get can work for canvases in this window (see Platforms), else 0.
 * Call it after the window exists; it does not touch any canvas. */
KUI_C_API KuiStatus kui_glcanvas_is_supported(KuiWindow* window, int* out_supported);

/* The native GL context of a <canvas>. options may be NULL (defaults: no depth / stencil, bitmap from the
 * width / height attributes, no multisampling); otherwise struct_size must be sizeof(KuiGLCanvasOptions).
 * The first call locks the canvas to the native GL type and creates the framebuffer (cleared to
 * transparent black). KUI_ERR_INVALID_ARG: NULL argument, not a <canvas>, a bad options struct.
 * KUI_ERR_NOT_SUPPORTED: kui_glcanvas_is_supported would say 0, the document has no renderer yet, the
 * canvas is already a 2D / WebGL canvas, or the framebuffer could not be created (for example a
 * bitmap larger than the driver allows); the canvas stays usable for another context type then. */
KUI_C_API KuiStatus kui_glcanvas_get(KuiElement* canvas, const KuiGLCanvasOptions* options,
                                     KuiGLCanvas** out_ctx);
KUI_C_API KuiStatus kui_glcanvas_release(KuiGLCanvas* ctx);

KUI_C_API KuiStatus kui_glcanvas_set_draw_callback(KuiGLCanvas* ctx, KuiGLCanvasDrawFn fn,
                                                   void* user_data, KuiTaskFn release_fn);
KUI_C_API KuiStatus kui_glcanvas_set_event_callback(KuiGLCanvas* ctx, KuiGLCanvasEventFn fn,
                                                    void* user_data, KuiTaskFn release_fn);

/* Asks for one draw callback in the next frame and wakes an idle window. */
KUI_C_API KuiStatus kui_glcanvas_request_frame(KuiGLCanvas* ctx);
/* Nonzero: a draw callback every frame until switched off. */
KUI_C_API KuiStatus kui_glcanvas_set_continuous(KuiGLCanvas* ctx, int enabled);

/* Draw right now, outside the draw callback: begin makes the GL context current, binds the canvas
 * framebuffer, sets the default state and fills *out (may be NULL; otherwise out->struct_size must be
 * sizeof(KuiGLCanvasFrame)); end finishes (resolve, reset, repaint request) and restores the context that
 * was current before begin. KUI_ERR_NOT_SUPPORTED: already between begin and end, inside the draw callback
 * or while KUI paints, or there is no context (see Losing the context). end without begin:
 * KUI_ERR_NOT_FOUND. */
KUI_C_API KuiStatus kui_glcanvas_begin(KuiGLCanvas* ctx, KuiGLCanvasFrame* out);
KUI_C_API KuiStatus kui_glcanvas_end(KuiGLCanvas* ctx);

/* The address of an OpenGL function (core or extension), for loaders such as glad; *out is NULL when
 * the lookup finds nothing (KUI_ERR_NOT_FOUND). Works anywhere on the main thread -- it makes the
 * context current for the lookup and restores the previous one -- and the pointer stays valid as long
 * as the window lives. On Windows a name the driver does not have gives NOT_FOUND. On Linux the lookup
 * is glXGetProcAddress, which may return a non-NULL entry point for any name (a GLX rule; glvnd / Mesa
 * do so), so success does not prove the driver has the function: check the GL version or extension
 * string before calling an optional one. */
KUI_C_API KuiStatus kui_glcanvas_get_proc_address(KuiGLCanvas* ctx, const char* name, void** out);
/* out->struct_size must be sizeof(KuiGLCanvasInfo). KUI_ERR_NOT_SUPPORTED while the context is lost. */
KUI_C_API KuiStatus kui_glcanvas_get_info(KuiGLCanvas* ctx, KuiGLCanvasInfo* out);

/* ---------------------------------------------------------------------------
 * Host integration additions (appended in 3.x, nothing above changes).
 * ------------------------------------------------------------------------- */

/* Starts an inertial scroll of the element, velocity in px/ms (positive y scrolls down). */
KUI_C_API KuiStatus kui_element_start_momentum_scroll(KuiElement* el, float velocity_x,
                                                      float velocity_y);
/* Scrolls the nearest scrollable ancestors so the element is visible; align_to_top != 0 aligns
 * its top edge with the container's top, 0 aligns the bottom edge. */
KUI_C_API KuiStatus kui_element_scroll_into_view(KuiElement* el, int align_to_top);

/* The wheel delta of a "wheel" event (the event must be a WheelEvent, else KUI_ERR_NOT_SUPPORTED).
 * Either pointer may be NULL. */
KUI_C_API KuiStatus kui_event_wheel_get_delta(KuiEvent* evt, float* out_delta_x, float* out_delta_y);

/* Runs the Lua engine's due timers (setTimeout / setInterval) and sets the engine's clock to `now_ms`
 * (milliseconds; pass kui_platform_now each frame). A timer is due `delay` after the engine's clock
 * as it was when the script scheduled it -- 0 before the first tick -- so timers scheduled by a script
 * that ran before the first tick fire on that first tick. The engine does not tick itself: a host
 * that loads scripts with timers calls this once per frame. KUI_ERR_NOT_SUPPORTED when scripting is
 * not built in. */
KUI_C_API KuiStatus kui_script_engine_tick_timers(KuiScriptEngine* engine, double now_ms);

/* The directory relative resource paths (images, stylesheets, scripts) of the document resolve
 * against; end it with a path separator. set_base_path does not reload anything. */
KUI_C_API KuiStatus kui_document_set_base_path(KuiDocument* doc, const char* path, size_t path_len);
KUI_C_API KuiStatus kui_document_get_base_path(KuiDocument* doc, char* buf, size_t buf_capacity,
                                               size_t* out_len);
/* Sets the render backend's device pixel ratio (the scale the page is rasterized at).
 * KUI_ERR_NOT_SUPPORTED before the document has a renderer (no window yet). */
KUI_C_API KuiStatus kui_document_set_render_device_pixel_ratio(KuiDocument* doc, float dpr);

/* kui_window_create with the options KuiWindowProps does not have. struct_size must be
 * sizeof(KuiWindowPropsEx) (later versions append fields and accept the smaller struct). Zero
 * fields keep the library default, like KuiWindowProps. */
typedef struct KuiWindowPropsEx {
    size_t struct_size;
    KuiWindowProps base;     /* everything kui_window_create takes */
    int    sizeable;         /* frameless windows: resize by dragging the edges */
    int    hidden;           /* create without showing; call kui_window_show later */
    int    has_frame_radius; /* 1 = frame_radius is used, 0 = the platform default */
    float  frame_radius;     /* corner radius of the top-level window, CSS px / DIP */
} KuiWindowPropsEx;
KUI_C_API KuiStatus kui_window_create_ex(const KuiWindowPropsEx* props, KuiWindow** out);

/* Enables or disables mouse and keyboard input to the window (a modal parent). Windows only; other
 * platforms return KUI_ERR_NOT_SUPPORTED. */
KUI_C_API KuiStatus kui_window_set_enabled(KuiWindow* w, int enabled);
KUI_C_API KuiStatus kui_window_is_enabled(KuiWindow* w, int* out_enabled);
/* Handles pending events, updates the document and paints one frame now (what the platform loop
 * does each frame). Typical use: render the first frame while the window is still hidden. */
KUI_C_API KuiStatus kui_window_process_frame(KuiWindow* w);
/* Turns the DevTools WebSocket token check on or off. The window's DevTools server must be
 * running (kui_window_start_devtools), else KUI_ERR_NOT_FOUND. With the check off, any local
 * client may connect -- only for tools that cannot pass the token. */
KUI_C_API KuiStatus kui_window_set_devtools_token_auth(KuiWindow* w, int enabled);

/* Turns the operating system's input method (IME) off for the calling thread, so letter and space
 * keys are never taken by a Chinese / Japanese / Korean input method. Windows only; other
 * platforms return KUI_ERR_NOT_SUPPORTED. */
KUI_C_API KuiStatus kui_platform_disable_ime(void);

/* The in-process console (log messages shown by DevTools). */
typedef enum KuiCLogLevel {
    KUI_C_LOG_DEBUG = 0, KUI_C_LOG_INFO = 1, KUI_C_LOG_WARN = 2, KUI_C_LOG_ERROR = 3
} KuiCLogLevel;
KUI_C_API KuiStatus kui_console_set_enabled(int enabled);
/* Prints every message to stderr as it arrives. */
KUI_C_API KuiStatus kui_console_set_stderr_output(int enabled);
/* Messages below this level are dropped. */
KUI_C_API KuiStatus kui_console_set_min_level(KuiCLogLevel level);

/* Crash diagnostics. Install once near the top of main, before starting threads. */
enum { KUI_C_STACK_TRACE_FILE = 1, KUI_C_STACK_TRACE_STDERR = 2, KUI_C_STACK_TRACE_MESSAGE_BOX = 4 };
typedef struct KuiCStackTraceConfig {
    size_t      struct_size;     /* sizeof(KuiCStackTraceConfig) */
    unsigned    output_mode;     /* KUI_C_STACK_TRACE_* bits; 0 = FILE | STDERR */
    const char* log_file_path;   /* NULL / "" = the library default */
    int         max_frames;      /* 0 = 64 */
    const char* app_name;        /* NULL = "kui_app" */
    int         write_mini_dump; /* Windows: also write a .dmp */
    const char* dump_dir;        /* NULL / "" = the library default */
} KuiCStackTraceConfig;
/* Installs the unhandled-exception / signal stack trace writer. config NULL = defaults.
 * *out_installed (optional) is 1 when installed. */
KUI_C_API KuiStatus kui_stack_trace_install(const KuiCStackTraceConfig* config, int* out_installed);
KUI_C_API KuiStatus kui_stack_trace_uninstall(void);
typedef struct KuiCCrashReporterConfig {
    size_t      struct_size;     /* sizeof(KuiCCrashReporterConfig) */
    const char* handler_exe;     /* NULL / "" = crashpad_handler next to the executable */
    const char* dump_dir;        /* NULL / "" = <exe dir>/crashes */
    const char* app_name;        /* NULL = "kui_app" */
    const char* app_version;     /* NULL = "0.0.0" */
    const char* report_url;      /* NULL / "" = never upload */
    int         enable_upload;
} KuiCCrashReporterConfig;
/* Installs the Crashpad crash handler. *out_installed is 0 when the handler could not start (for
 * example crashpad_handler is missing); the call itself still returns KUI_OK then. */
KUI_C_API KuiStatus kui_crash_reporter_install(const KuiCCrashReporterConfig* config, int* out_installed);
KUI_C_API KuiStatus kui_crash_reporter_uninstall(void);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif  /* KUI_C_H_INCLUDED */
