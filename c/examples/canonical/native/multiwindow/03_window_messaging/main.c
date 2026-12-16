/* native/multiwindow/03_window_messaging (C version). Same page (examples/native/multiwindow/03_window_messaging/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): two windows (Window A /
 * Window B) with their own documents that cannot see each other's DOM, so the application is a small message bus between them.
 *   - Send hands the text in the input box to the other window (every message has a global sequence number), Ping sends a
 *     "ping". A message is not delivered at once: the bus uses kui_platform_set_timeout and delivers it 150 ms later, so the
 *     sent line first reads "(sending...)" and turns into "(delivered)" when the other window has it (the receipt);
 *   - the other window answers a ping with a "pong" (another message, delivered 150 ms later too), so one Ping shows
 *     messages in both directions;
 *   - while "Share theme" is ticked, switching the theme here sets the other window's theme to the same one;
 *   - once the other window has closed (close event) the state tag reads "Window X is closed", Send / Ping are greyed
 *     out, and messages to a closed window are recorded as not delivered.
 * Message text is always written with set_text_content, so markup (<b>...</b>) shows as typed. Each window loads the same
 * page.html and the host sets data-role (a / b) on its root element. DevTools test switch: window N (creation order)
 * listens on KUI_EXAMPLE_DEVTOOLS_PORT + N - 1.
 *
 * The runner creates the second window (MULTIWINDOW flag) with a placeholder page; this file gives it the same title, size,
 * position and page as the C++ master, and a script engine when the test switch is set. The windows, the first page and the
 * DevTools test switch come from the shared runtime (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_PANE_COUNT 2
#define KX_LIST_MAX 6
#define KX_DELIVERY_MS 150
#define KX_MSG_CAP 512        /* message text, including the NUL */
#define KX_ENTRY_TEXT_CAP 544 /* "to B: " / "from A: " plus the message text */
#define KX_STATE_CAP 64
#define KX_TEXT_CAP 64
#define KX_JOINED_CAP 4608 /* six lines of "[<seq>] <text> (<state>)" plus the line breaks */
#define KX_EMDASH "\xE2\x80\x94"   /* U+2014 */
#define KX_ELLIPSIS "\xE2\x80\xA6" /* U+2026 */

/* One line of a list: the sent list shows its state, the received list leaves it empty. */
typedef struct Entry {
    int seq;
    char text[KX_ENTRY_TEXT_CAP]; /* "to X: <text>" in the sent list, "from X: <text>" in the received list */
    char state[KX_STATE_CAP];     /* only the sent list: sending... / delivered / not delivered: window closed */
} Entry;

/* One window and what the example keeps about it; both lists are newest first, at most six lines. */
typedef struct Pane {
    KuiWindow* window;
    KuiDocument* doc;
    const char* name; /* "A" / "B" */
    const char* role; /* data-role: a / b */
    int sent;
    int received;
    int open; /* the window has not been closed yet */
    Entry outbox[KX_LIST_MAX];
    int outbox_count;
    Entry inbox[KX_LIST_MAX];
    int inbox_count;
} Pane;

/* A message on its way: lives on the heap until the timer delivers it. */
typedef struct Message {
    int from;
    int seq;
    int is_ping;
    char text[KX_MSG_CAP];
} Message;

static Pane g_panes[KX_PANE_COUNT];
static int g_seq;                        /* global message sequence number */
static KuiScriptEngine* g_second_script; /* only with KUI_EXAMPLE_DEVTOOLS_PORT; lives until the process ends */

static void post(int from, const char* text, int is_ping);

static Pane* pane_of(void* user_data) {
    return &g_panes[(int)(intptr_t)user_data];
}

static void set_text(Pane* pane, const char* id, const char* text) {
    kuex_set_text(pane->doc, id, text);
}

static void set_attr(Pane* pane, const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(pane->doc, id);
    if (!element) return;
    (void)kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(Pane* pane, const char* id, const char* name) {
    KuiElement* element = kuex_by_id(pane->doc, id);
    if (!element) return;
    (void)kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

static int is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Copies up to length bytes of src into dst (NUL-terminated); a cut never lands inside a UTF-8 character. */
static void copy_text(char* dst, size_t capacity, const char* src, size_t length) {
    if (length >= capacity) {
        length = capacity - 1;
        while (length > 0 && ((unsigned char)src[length] & 0xC0) == 0x80) --length;
    }
    memcpy(dst, src, length);
    dst[length] = '\0';
}

/* The text without leading / trailing spaces, tabs, carriage returns and line feeds. */
static void trim_into(char* dst, size_t capacity, const char* src) {
    const char* end;
    while (*src && is_blank(*src)) ++src;
    end = src + strlen(src);
    while (end > src && is_blank(end[-1])) --end;
    copy_text(dst, capacity, src, (size_t)(end - src));
}

/* Appends text to buf (always NUL-terminated, truncated when full). */
static void append_text(char* buf, size_t capacity, size_t* length, const char* text) {
    size_t room;
    size_t count = strlen(text);
    if (*length + 1 >= capacity) return;
    room = capacity - 1 - *length;
    if (count > room) count = room;
    memcpy(buf + *length, text, count);
    *length += count;
    buf[*length] = '\0';
}

/* Puts a new line at the front of a list; a seventh line pushes the oldest one out. */
static void push_entry(Entry* list, int* count, int seq, const char* direction, const char* peer_name,
                       const char* text, const char* state) {
    const int keep = *count < KX_LIST_MAX ? *count : KX_LIST_MAX - 1;
    memmove(&list[1], &list[0], (size_t)keep * sizeof(Entry));
    list[0].seq = seq;
    snprintf(list[0].text, sizeof list[0].text, "%s %s: %s", direction, peer_name, text);
    snprintf(list[0].state, sizeof list[0].state, "%s", state);
    *count = keep + 1;
}

/* Writes a whole list back to the page: at most six lines, newest first, a placeholder when there is nothing.
 * (A window that has been closed is never written to again: its page is gone.) */
static void render_box(Pane* pane, int outbox) {
    const Entry* entries = outbox ? pane->outbox : pane->inbox;
    const int count = outbox ? pane->outbox_count : pane->inbox_count;
    char joined[KX_JOINED_CAP];
    size_t length = 0;
    int i;
    if (!pane->open) return;
    joined[0] = '\0';
    for (i = 0; i < count; ++i) {
        char head[32];
        if (length > 0) append_text(joined, sizeof joined, &length, "\n");
        snprintf(head, sizeof head, "[%d] ", entries[i].seq);
        append_text(joined, sizeof joined, &length, head);
        append_text(joined, sizeof joined, &length, entries[i].text);
        if (outbox) {
            append_text(joined, sizeof joined, &length, " (");
            append_text(joined, sizeof joined, &length, entries[i].state);
            append_text(joined, sizeof joined, &length, ")");
        }
    }
    if (count == 0) snprintf(joined, sizeof joined, "%s", outbox ? "Nothing sent yet." : "Nothing received yet.");
    set_text(pane, outbox ? "outbox" : "inbox", joined);
}

static void render_counts(Pane* pane) {
    char text[KX_TEXT_CAP];
    if (!pane->open) return;
    snprintf(text, sizeof text, "%d", pane->sent);
    set_text(pane, "sentCount", text);
    snprintf(text, sizeof text, "%d", pane->received);
    set_text(pane, "receivedCount", text);
}

/* Is the other window still open: decides the state tag and whether Send / Ping can be clicked. */
static void render_peer(Pane* pane, const Pane* peer) {
    char text[KX_TEXT_CAP];
    if (!pane->open) return;
    kuex_set_class(pane->doc, "peerState", peer->open ? "kx-tag kx-tag-success" : "kx-tag kx-tag-danger");
    snprintf(text, sizeof text, "Window %s %s", peer->name, peer->open ? "is open" : "is closed");
    set_text(pane, "peerState", text);
    if (peer->open) {
        remove_attr(pane, "sendBtn", "disabled");
        remove_attr(pane, "pingBtn", "disabled");
    } else {
        set_attr(pane, "sendBtn", "disabled", "");
        set_attr(pane, "pingBtn", "disabled", "");
    }
}

/* Changes the state of one line in the sender's sent list and draws the list again. */
static void set_out_state(Pane* from, int seq, const char* state) {
    int i;
    for (i = 0; i < from->outbox_count; ++i) {
        if (from->outbox[i].seq == seq) snprintf(from->outbox[i].state, sizeof from->outbox[i].state, "%s", state);
    }
    render_box(from, 1);
}

/* Bus delivery: the other window is still open -> into its received list, a receipt for the sender; a ping also makes the
 * other window answer with a pong. */
static void deliver(int from, int seq, const char* text, int is_ping) {
    Pane* sender = &g_panes[from];
    Pane* receiver = &g_panes[1 - from];
    if (!receiver->open) {
        set_out_state(sender, seq, "not delivered: window closed");
        return;
    }
    receiver->received += 1;
    push_entry(receiver->inbox, &receiver->inbox_count, seq, "from", sender->name, text, "");
    render_box(receiver, 0);
    render_counts(receiver);
    set_out_state(sender, seq, "delivered");
    if (is_ping) post(1 - from, "pong", 0);
}

static void on_deliver(void* user_data) {
    Message* message = (Message*)user_data;
    deliver(message->from, message->seq, message->text, message->is_ping);
    free(message);
}

/* Sends a message: first into the sender's sent list (sending...), delivered 150 ms later. */
static void post(int from, const char* text, int is_ping) {
    Pane* sender = &g_panes[from];
    const int seq = ++g_seq;
    Message* message;
    KuiTimerId timer = 0;
    sender->sent += 1;
    push_entry(sender->outbox, &sender->outbox_count, seq, "to", g_panes[1 - from].name, text, "sending" KX_ELLIPSIS);
    render_box(sender, 1);
    render_counts(sender);
    message = (Message*)malloc(sizeof *message);
    if (!message) return;
    message->from = from;
    message->seq = seq;
    message->is_ping = is_ping;
    copy_text(message->text, sizeof message->text, text, strlen(text));
    if (kui_platform_set_timeout(on_deliver, message, KX_DELIVERY_MS, &timer) != KUI_OK) free(message);
}

static void on_window_close(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    (void)event;
    pane->open = 0;
    render_peer(&g_panes[1 - (int)(intptr_t)user_data], pane);
}

static void on_send(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    KuiElement* input = kuex_by_id(pane->doc, "msgInput");
    char* raw = input ? kuex_value_dup(input) : NULL;
    char text[KX_MSG_CAP];
    (void)event;
    trim_into(text, sizeof text, raw ? raw : "");
    free(raw);
    if (input) kui_element_release(input);
    if (text[0] == '\0') {
        set_text(pane, "hint", "Type a message first.");
        return;
    }
    set_text(pane, "hint", "");
    kuex_set_value(pane->doc, "msgInput", "");
    post((int)(intptr_t)user_data, text, 0);
}

static void on_ping(KuiEvent* event, void* user_data) {
    (void)event;
    set_text(pane_of(user_data), "hint", "");
    post((int)(intptr_t)user_data, "ping", 1);
}

/* The close request: the "close" event listener runs, nobody vetoes it, the window closes. */
static void on_close_button(KuiEvent* event, void* user_data) {
    int closed = 0;
    (void)event;
    (void)kui_window_request_close(pane_of(user_data)->window, &closed);
}

/* data-theme on this window's root and the label of its theme button. */
static void apply_theme(Pane* pane, const char* theme, const char* label) {
    KuiElement* root = NULL;
    if (kui_document_root(pane->doc, &root) == KUI_OK && root) {
        (void)kui_element_set_attribute(root, "data-theme", 0, theme, 0);
        kui_element_release(root);
    }
    set_text(pane, "themeBtn", label);
}

/* The theme switches this window; while "Share theme" is ticked and the other window is open, that one gets the same theme. */
static void on_theme(KuiEvent* event, void* user_data) {
    Pane* pane = pane_of(user_data);
    Pane* peer = &g_panes[1 - (int)(intptr_t)user_data];
    KuiElement* root = NULL;
    char current[16];
    size_t length = 0;
    int dark;
    const char* next;
    const char* label;
    (void)event;
    if (kui_document_root(pane->doc, &root) != KUI_OK || !root) return;
    current[0] = '\0';
    if (kui_element_get_attribute(root, "data-theme", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
    kui_element_release(root);
    dark = strcmp(current, "light") != 0;
    next = dark ? "light" : "dark";
    label = dark ? "Dark theme" : "Light theme";
    apply_theme(pane, next, label);
    if (peer->open) {
        KuiElement* sync = kuex_by_id(pane->doc, "syncTheme");
        int checked = 0;
        if (sync) {
            (void)kui_element_get_checked(sync, &checked);
            kui_element_release(sync);
        }
        if (checked) apply_theme(peer, next, label);
    }
}

/* data-role on the root tells the shared page which window it is in. */
static int set_role(Pane* pane) {
    KuiElement* root = NULL;
    if (kui_document_root(pane->doc, &root) != KUI_OK || !root) return 1;
    (void)kui_element_set_attribute(root, "data-role", 0, pane->role, 0);
    kui_element_release(root);
    return 0;
}

static int ready(const KuiCExampleHost* host) {
    static const char* const k_names[KX_PANE_COUNT] = {"A", "B"};
    static const char* const k_roles[KX_PANE_COUNT] = {"a", "b"};
    KuiCMonitorInfo monitor;
    char page[4096];
    const char* env_port;
    int top;
    int left;
    int i;
    if (!host->second_window || !host->second_document) return 1;

    /* The first window sits 60 px inside the work area's top left corner, the second one 24 px to the right of it. */
    memset(&monitor, 0, sizeof monitor);
    if (kui_platform_get_primary_monitor(&monitor) != KUI_OK) return 1;
    top = (int)monitor.work_y + 60;
    left = (int)monitor.work_x + 60;
    (void)kui_window_set_position(host->window, left, top);

    /* The runner's second window: title, size, position, then the same page as the first window. */
    (void)kui_window_set_title(host->second_window, "KUI " KX_EMDASH " Window B", 0);
    (void)kui_window_resize(host->second_window, 520, 640);
    (void)kui_window_set_position(host->second_window, left + 520 + 24, top);
    if (!kui_c_example_find_asset("native/multiwindow/03_window_messaging/page.html", page, sizeof page)) return 1;
    if (kui_document_load_html_file(host->second_document, page, 0) != KUI_OK) return 1;

    g_panes[0].window = host->window;
    g_panes[0].doc = host->document;
    g_panes[1].window = host->second_window;
    g_panes[1].doc = host->second_document;
    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        char who[KX_TEXT_CAP];
        pane->name = k_names[i];
        pane->role = k_roles[i];
        pane->sent = 0;
        pane->received = 0;
        pane->open = 1;
        pane->outbox_count = 0;
        pane->inbox_count = 0;
        if (set_role(pane)) return 1;
        snprintf(who, sizeof who, "Window %s", pane->name);
        set_text(pane, "who", who);
    }

    /* Test switch: the runner already started DevTools on the second window; the verifier reads it with Lua. */
    env_port = getenv("KUI_EXAMPLE_DEVTOOLS_PORT");
    if (env_port && *env_port) {
        if (kui_script_engine_create(&g_second_script) != KUI_OK) return 1;
        if (kui_script_engine_bind_document(g_second_script, host->second_document) != KUI_OK) return 1;
        if (kui_window_set_script_engine(host->second_window, g_second_script) != KUI_OK) return 1;
    }

    for (i = 0; i < KX_PANE_COUNT; ++i) {
        Pane* pane = &g_panes[i];
        void* tag = (void*)(intptr_t)i;
        render_peer(pane, &g_panes[1 - i]);
        render_counts(pane);

        /* The other window closes (close event, nobody vetoes it): this window's tag and buttons follow. */
        if (kui_window_add_event_listener(pane->window, "close", 0, on_window_close, tag, 0, NULL) != KUI_OK) return 1;

        if (kuex_on(pane->doc, "sendBtn", "click", on_send, tag)) return 1;
        if (kuex_on(pane->doc, "pingBtn", "click", on_ping, tag)) return 1;
        if (kuex_on(pane->doc, "closeBtn", "click", on_close_button, tag)) return 1;
        if (kuex_on(pane->doc, "themeBtn", "click", on_theme, tag)) return 1;
    }
    return 0;
}

static const KuiCExampleSpec k_example = {
    "native_multiwindow_03_window_messaging",
    "KUI — Window A",
    520, 640,
    KUI_C_EXAMPLE_MULTIWINDOW,
    "native/multiwindow/03_window_messaging/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
