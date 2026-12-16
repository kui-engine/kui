/* native/showcase/02_chat_app (C version). Same page (examples/native/showcase/02_chat_app/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a chat app. The host owns the four
 * contacts' conversations (every message is {sent by me / sent by them, text, HH:MM time}), the unread counts, the drafts that
 * were not sent and the number of replies still on their way.
 * Sending: Enter (without Shift) or the Send button; a text that is empty after the leading and trailing spaces are cut does
 * nothing; a sent message carries this machine's current local time as HH:MM, the box is emptied and the list scrolls to the
 * bottom; Send is disabled while the box is empty (after the spaces are cut). The other side answers 900 ms later (each contact
 * has a fixed set of three replies that are used in turn); until the reply arrives the status at the top says typing...; when a
 * reply arrives and you have already switched to another contact, that contact's preview is updated, its unread badge goes up
 * by one and so does the total next to the side bar title.
 * Clicking a contact switches the conversation: the text left in the box is first saved as the current conversation's draft,
 * then the conversation changes, the target's draft is restored and its unread count is cleared; the contacts are ready-made
 * buttons and the host only changes the preview / time / badge inside them. Message text is shown as plain text (<b> and the
 * like appear as typed, they are not taken as markup).
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define KX_CONTACTS 4
#define KX_REPLY_DELAY_MS 900
#define KX_TEXT_CAP 64
#define KX_ID_CAP 16
#define KX_KEY_CAP 32
#define KX_ATTR_CAP 16
#define KX_TIME_CAP 16

static const char* const k_names[KX_CONTACTS] = {"Alice Liu", "Bob Kim", "Carol Wang", "Dave Miller"};
static const char* const k_initials[KX_CONTACTS] = {"AL", "BK", "CW", "DM"};
static const char* const k_status[KX_CONTACTS] = {"online", "online", "away", "online"};
static const char* const k_replies[KX_CONTACTS][3] = {
    {"Sounds good!", "Let me take a look.", "Great, thanks for the update."},
    {"On it.", "The build is green again.", "I'll review it after lunch."},
    {"Nice idea!", "Can you send the mockups?", "Let's discuss it tomorrow."},
    {"Deployed.", "Rolling back now.", "Everything looks fine in staging."},
};

typedef struct {
    int mine;
    char* text; /* malloc'd, NUL-terminated */
    char time[KX_TIME_CAP];
} KxMessage;

typedef struct {
    KxMessage* items;
    size_t count;
    size_t capacity;
} KxThread;

/* A growable string: appends never overrun, an allocation failure only cuts the text. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxBuf;

static KuiDocument* g_doc;
static KxThread g_threads[KX_CONTACTS];
static int g_unread[KX_CONTACTS];
static char* g_drafts[KX_CONTACTS]; /* malloc'd; NULL means "" */
static int g_pending[KX_CONTACTS];  /* sent, reply not here yet */
static int g_replies_sent[KX_CONTACTS];
static int g_active;

static int buf_reserve(KxBuf* buf, size_t extra) {
    const size_t need = buf->length + extra + 1;
    if (buf->failed) return 0;
    if (need > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 256;
        char* grown;
        while (capacity < need) capacity *= 2;
        grown = (char*)realloc(buf->data, capacity);
        if (!grown) {
            buf->failed = 1;
            return 0;
        }
        buf->data = grown;
        buf->capacity = capacity;
    }
    return 1;
}

static void buf_add(KxBuf* buf, const char* text, size_t length) {
    if (!buf_reserve(buf, length)) return;
    memcpy(buf->data + buf->length, text, length);
    buf->length += length;
    buf->data[buf->length] = '\0';
}

static void buf_puts(KxBuf* buf, const char* text) {
    buf_add(buf, text, strlen(text));
}

/* & < > " become &amp; &lt; &gt; &quot; */
static void buf_escaped(KxBuf* buf, const char* text) {
    for (; *text; ++text) {
        switch (*text) {
            case '&': buf_puts(buf, "&amp;"); break;
            case '<': buf_puts(buf, "&lt;"); break;
            case '>': buf_puts(buf, "&gt;"); break;
            case '"': buf_puts(buf, "&quot;"); break;
            default: buf_add(buf, text, 1);
        }
    }
}

static const char* buf_cstr(const KxBuf* buf) {
    return buf->data ? buf->data : "";
}

static void buf_free(KxBuf* buf) {
    free(buf->data);
    buf->data = NULL;
    buf->length = 0;
    buf->capacity = 0;
    buf->failed = 0;
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void set_disabled(const char* id, int disabled) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    if (disabled) kui_element_set_attribute(element, "disabled", 0, "", 0);
    else kui_element_remove_attribute(element, "disabled", 0);
    kui_element_release(element);
}

static char* dup_range(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

/* Narrows [*text, *text + *length) past the ASCII spaces at both ends (the range is narrowed, not copied). */
static void trim_spaces(const char** text, size_t* length) {
    const char* begin = *text;
    const char* end = begin + *length;
    while (begin < end && *begin == ' ') ++begin;
    while (end > begin && end[-1] == ' ') --end;
    *text = begin;
    *length = (size_t)(end - begin);
}

/* The message box's value as a malloc'd string of any length ("" when the box is missing); NULL when memory runs out.
 * free() the result. */
static char* input_dup(void) {
    KuiElement* input = kuex_by_id(g_doc, "msgInput");
    char* text = kuex_value_dup(input);
    if (input) kui_element_release(input);
    if (text) return text;
    text = (char*)malloc(1);
    if (text) text[0] = '\0';
    return text;
}

/* This machine's local time as HH:MM. */
static void now_stamp(char* out, size_t capacity) {
    const time_t now = time(NULL);
    struct tm local;
    memset(&local, 0, sizeof local);
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    snprintf(out, capacity, "%02d:%02d", local.tm_hour, local.tm_min);
}

static int push_message(int c, int mine, const char* text, size_t length, const char* stamp) {
    KxThread* thread = &g_threads[c];
    KxMessage* slot;
    char* copy;
    if (thread->count == thread->capacity) {
        const size_t capacity = thread->capacity ? thread->capacity * 2 : 16;
        KxMessage* grown = (KxMessage*)realloc(thread->items, capacity * sizeof *grown);
        if (!grown) return 0;
        thread->items = grown;
        thread->capacity = capacity;
    }
    copy = dup_range(text, length);
    if (!copy) return 0;
    slot = &thread->items[thread->count++];
    slot->mine = mine;
    slot->text = copy;
    snprintf(slot->time, sizeof slot->time, "%s", stamp);
    return 1;
}

static void seed_message(int c, int mine, const char* text, const char* stamp) {
    push_message(c, mine, text, strlen(text), stamp);
}

static void set_draft(int c, const char* text) {
    char* copy = dup_range(text, strlen(text));
    free(g_drafts[c]);
    g_drafts[c] = copy;
}

static void seed(void) {
    seed_message(0, 0, "Hey! Have you seen the new KUI dashboard?", "10:30");
    seed_message(0, 1, "Yes! The layout looks great. Using flex + grid?", "10:31");
    seed_message(0, 0, "Exactly! And the Skia renderer makes it super smooth.", "10:32");
    seed_message(0, 1, "Nice. Let me check the component examples too.", "10:33");
    seed_message(0, 0, "Sure, the tabs and accordion are interactive now!", "10:34");
    seed_message(1, 0, "The build is passing now", "09:12");
    seed_message(1, 1, "Great, thanks for fixing it.", "09:14");
    seed_message(1, 0, "No problem. Tests are green on all three platforms.", "09:15");
    seed_message(2, 0, "Design review tomorrow at 10.", "08:05");
    seed_message(2, 1, "I'll bring the new mockups.", "08:20");
    seed_message(2, 0, "Perfect, see you then.", "08:21");
    seed_message(3, 0, "Deployed to staging.", "07:40");
    seed_message(3, 0, "Can you smoke-test the login page?", "07:41");
    g_unread[2] = 1;
    g_unread[3] = 2;
}

/* The side bar: each contact's preview (the last message, "You: " in front when I sent it), time and unread badge; the total
 * next to the title; aria-current on the current contact. */
static void render_contacts(void) {
    char id[KX_ID_CAP];
    char text[KX_TEXT_CAP];
    int total = 0;
    int c;
    for (c = 0; c < KX_CONTACTS; ++c) {
        const KxThread* thread = &g_threads[c];
        snprintf(id, sizeof id, "prev%d", c);
        if (thread->count == 0) {
            kuex_set_text(g_doc, id, "");
            snprintf(id, sizeof id, "time%d", c);
            kuex_set_text(g_doc, id, "");
        } else {
            const KxMessage* last = &thread->items[thread->count - 1];
            KxBuf preview = {NULL, 0, 0, 0};
            if (last->mine) buf_puts(&preview, "You: ");
            buf_puts(&preview, last->text);
            kuex_set_text(g_doc, id, buf_cstr(&preview));
            buf_free(&preview);
            snprintf(id, sizeof id, "time%d", c);
            kuex_set_text(g_doc, id, last->time);
        }
        snprintf(id, sizeof id, "badge%d", c);
        snprintf(text, sizeof text, "%d", g_unread[c]);
        kuex_set_text(g_doc, id, text);
        kuex_set_class(g_doc, id, g_unread[c] > 0 ? "kx-tag kx-tag-accent" : "kx-tag kx-tag-accent kx-hidden");
        snprintf(id, sizeof id, "c%d", c);
        set_attr(id, "aria-current", c == g_active ? "true" : "false");
        total += g_unread[c];
    }
    snprintf(text, sizeof text, "%d", total);
    kuex_set_text(g_doc, "unreadTotal", text);
    kuex_set_class(g_doc, "unreadTotal", total > 0 ? "kx-tag kx-tag-accent" : "kx-tag kx-tag-accent kx-hidden");
}

/* The top: the current contact's name, avatar, status (typing... while a reply is on its way) and message count. */
static void render_header(void) {
    const int c = g_active;
    const int typing = g_pending[c] > 0;
    const size_t count = g_threads[c].count;
    char text[KX_TEXT_CAP];
    kuex_set_text(g_doc, "chatName", k_names[c]);
    kuex_set_text(g_doc, "chatAv", k_initials[c]);
    snprintf(text, sizeof text, "av c%d", c);
    kuex_set_class(g_doc, "chatAv", text);
    kuex_set_text(g_doc, "chatStatus", typing ? "typing..." : k_status[c]);
    snprintf(text, sizeof text, "dot %s", typing ? "online" : k_status[c]);
    kuex_set_class(g_doc, "chatDot", text);
    snprintf(text, sizeof text, "%lu %s", (unsigned long)count, count == 1 ? "message" : "messages");
    kuex_set_text(g_doc, "chatCount", text);
}

/* The message list is drawn again as a whole, then scrolled to the bottom. */
static void render_messages(void) {
    const KxThread* thread = &g_threads[g_active];
    KxBuf html = {NULL, 0, 0, 0};
    KuiElement* list;
    size_t i;
    for (i = 0; i < thread->count; ++i) {
        const KxMessage* message = &thread->items[i];
        buf_puts(&html, "<div class=\"msg ");
        buf_puts(&html, message->mine ? "sent" : "recv");
        buf_puts(&html, "\"><div class=\"text\">");
        buf_escaped(&html, message->text);
        buf_puts(&html, "</div><div class=\"time\">");
        buf_puts(&html, message->time);
        buf_puts(&html, "</div></div>");
    }
    if (thread->count == 0) buf_puts(&html, "<div class=\"empty-thread\">No messages yet</div>");
    list = kuex_by_id(g_doc, "msgs");
    if (list) {
        float left = 0.0f;
        float top = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        kui_element_set_inner_html(list, buf_cstr(&html), 0);
        /* The engine clamps the position to the largest one, so the total scroll height scrolls to the bottom. */
        if (kui_element_get_scroll_metrics(list, &left, &top, &width, &height) == KUI_OK) {
            kui_element_set_scroll_position(list, 0.0f, height);
        }
        kui_element_release(list);
    }
    buf_free(&html);
}

/* Send is disabled while the box is empty once the spaces at both ends are cut. */
static void sync_send(void) {
    char* text = input_dup();
    const char* begin = text ? text : "";
    size_t length = strlen(begin);
    trim_spaces(&begin, &length);
    set_disabled("sendBtn", length == 0);
    free(text);
}

static void render_all(void) {
    render_contacts();
    render_header();
    render_messages();
    sync_send();
}

static void select_contact(int c) {
    char* draft;
    const char* restored;
    if (c == g_active) return;
    draft = input_dup();
    set_draft(g_active, draft ? draft : ""); /* the draft keeps the spaces */
    free(draft);
    g_active = c;
    g_unread[c] = 0;
    restored = g_drafts[c] ? g_drafts[c] : "";
    kuex_set_value(g_doc, "msgInput", restored); /* setting the value fires no input event */
    render_all();
}

static void deliver_reply(int c) {
    char stamp[KX_TIME_CAP];
    const char* text = k_replies[c][g_replies_sent[c] % 3];
    --g_pending[c];
    ++g_replies_sent[c];
    now_stamp(stamp, sizeof stamp);
    push_message(c, 0, text, strlen(text), stamp);
    if (c != g_active) ++g_unread[c];
    render_contacts();
    render_header();
    if (c == g_active) render_messages();
}

/* One-shot timer: the contact number the message was sent to travels in user_data. */
static void on_reply_due(void* user_data) {
    deliver_reply((int)(intptr_t)user_data);
}

static void send_message(void) {
    char* raw = input_dup();
    const char* text = raw ? raw : "";
    size_t length = strlen(text);
    const int c = g_active;
    char stamp[KX_TIME_CAP];
    KuiTimerId timer = 0;
    trim_spaces(&text, &length);
    if (length == 0) { /* nothing to send: the box is left as it is */
        free(raw);
        return;
    }
    now_stamp(stamp, sizeof stamp);
    push_message(c, 1, text, length, stamp);
    free(raw);
    kuex_set_value(g_doc, "msgInput", "");
    set_draft(c, "");
    ++g_pending[c];
    (void)kui_platform_set_timeout(on_reply_due, (void*)(intptr_t)c, KX_REPLY_DELAY_MS, &timer);
    render_all();
}

/* Event delegation: the target's nearest .contact carries the contact number in data-id; -1 when there is none. */
static int contact_of(KuiEvent* event) {
    KuiElement* target = NULL;
    KuiElement* item = NULL;
    int result = -1;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return -1;
    if (kui_element_closest(target, ".contact", 0, &item) == KUI_OK && item) {
        char value[KX_ATTR_CAP];
        size_t length = 0;
        int has = 0;
        value[0] = '\0';
        if (kui_element_has_attribute(item, "data-id", 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(item, "data-id", 0, value, sizeof value, &length) == KUI_OK) {
            char* end = NULL;
            long parsed;
            value[sizeof value - 1] = '\0';
            parsed = strtol(value, &end, 10);
            if (end != value && *end == '\0' && parsed >= 0 && parsed < KX_CONTACTS) result = (int)parsed;
        }
        kui_element_release(item);
    }
    kui_element_release(target);
    return result;
}

static void on_contacts_click(KuiEvent* event, void* user_data) {
    const int c = contact_of(event); /* the handles are released before the page is drawn again */
    (void)user_data;
    if (c >= 0) select_contact(c);
}

static void on_input(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    sync_send();
}

/* Enter without Shift sends (preventDefault); Shift+Enter and every other key are left alone. */
static void on_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    int shift = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") != 0) return;
    if (kui_event_key_get_modifiers(event, NULL, &shift, NULL, NULL) != KUI_OK) shift = 0;
    if (shift) return;
    kui_event_prevent_default(event);
    send_message();
}

static void on_send_click(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    send_message();
}

/* The two themes differ only by data-theme on <html>; every colour comes from the shared style's --kx-* tokens. */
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
    g_doc = host->document;
    seed();
    render_all();
    return kuex_on(g_doc, "contacts", "click", on_contacts_click, NULL) ||
           kuex_on(g_doc, "msgInput", "input", on_input, NULL) ||
           kuex_on(g_doc, "msgInput", "keydown", on_key_down, NULL) ||
           kuex_on(g_doc, "sendBtn", "click", on_send_click, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_showcase_02_chat_app",
    "KUI — Chat App",
    800, 600,
    0,
    "native/showcase/02_chat_app/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
