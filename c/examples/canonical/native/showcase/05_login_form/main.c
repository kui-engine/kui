/* native/showcase/05_login_form (C version). Same page (examples/native/showcase/05_login_form/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): the host owns the account table (one demo
 * account ada@example.com, sign-up adds more), the sign-in state and the activity log, and every message on the page is
 * computed from the form. The sign-in / sign-up / reset panels are switched by the host (the hidden attribute); a successful
 * sign-in swaps them for the session panel. Validation: the email is trimmed and lower-cased and needs one @, a local part and
 * a dotted domain; the password may not be empty; sign-up needs a name, an unused email, a password of at least 8 characters
 * with a letter and a digit and a matching confirmation - a field with a problem gets one sentence under it and
 * aria-invalid, and the focus moves to the first of them. Three wrong sign-ins in a row lock the form (Sign in is disabled)
 * until a password reset succeeds; the password box is emptied after a failure. Show / Hide flips the password box between
 * type=password and type=text; Remember me keeps the email in the box after sign-out. The sign-up panel updates the strength
 * bar and the three requirements as you type; the social buttons only say they are not available in the demo. The activity
 * log (newest first) has emails and actions only - a typed password never reaches the page text or the log.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stddef.h>
#include <stdint.h>

#define KX_INPUT_COUNT 7
#define KX_MAX_ATTEMPTS 3
#define KX_ID_CAP 32
#define KX_KEY_CAP 32
#define KX_TYPE_CAP 32
#define KX_NOTE_CAP 64

/* The four panels, in the order of k_panes. */
enum { KX_MODE_SIGNIN, KX_MODE_SIGNUP, KX_MODE_FORGOT, KX_MODE_SESSION };

/* The indexes of the seven inputs: the error text of input N is g_errs[N], the page shows it in <id>Err. */
static const char* const k_input_ids[KX_INPUT_COUNT] = {"siEmail", "siPass",    "suName", "suEmail",
                                                        "suPass",  "suConfirm", "fgEmail"};
static const char* const k_strength_labels[5] = {"Enter a password", "Weak", "Fair", "Good", "Strong"};
static const char* const k_strength_classes[5] = {"fill", "fill lvl1", "fill lvl2", "fill lvl3", "fill lvl4"};
static const char* const k_panes[4] = {"paneSignin", "paneSignup", "paneForgot", "paneSession"};

typedef struct {
    char* name;
    char* email;
    char* pass;
} KxAccount;

/* A growable string: appends never overrun. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
} KxBuf;

static KuiDocument* g_doc;
static KxAccount* g_accounts; /* malloc'd array of malloc'd strings */
static size_t g_account_count;
static size_t g_account_capacity;
static int g_mode = KX_MODE_SIGNIN;
static int g_failures;
static int g_locked;
static int g_show_pass;
static int g_session = -1;
static int g_remembered;
static char g_msg_class[32]; /* "" = no message bar */
static char* g_msg_text;     /* malloc'd; NULL means "" */
static const char* g_errs[KX_INPUT_COUNT] = {"", "", "", "", "", "", ""}; /* literals; "" = no error */
static char** g_log;         /* malloc'd array of malloc'd lines, oldest first */
static size_t g_log_count;
static size_t g_log_capacity;

/* Memory: an allocation failure ends the example (every string here is short). */
static void* kx_realloc(void* old, size_t size) {
    void* grown = realloc(old, size);
    if (!grown) {
        fputs("login form: out of memory\n", stderr);
        exit(1);
    }
    return grown;
}

static char* kx_dup_n(const char* text, size_t length) {
    char* copy = (char*)kx_realloc(NULL, length + 1);
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

static char* kx_dup(const char* text) {
    return kx_dup_n(text, strlen(text));
}

/* a + b + c as one malloc'd string. */
static char* kx_cat(const char* a, const char* b, const char* c) {
    const size_t la = strlen(a);
    const size_t lb = strlen(b);
    const size_t lc = strlen(c);
    char* out = (char*)kx_realloc(NULL, la + lb + lc + 1);
    memcpy(out, a, la);
    memcpy(out + la, b, lb);
    memcpy(out + la + lb, c, lc);
    out[la + lb + lc] = '\0';
    return out;
}

static void buf_add(KxBuf* buf, const char* text, size_t length) {
    const size_t need = buf->length + length + 1;
    if (need > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 256;
        while (capacity < need) capacity *= 2;
        buf->data = (char*)kx_realloc(buf->data, capacity);
        buf->capacity = capacity;
    }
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
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void remove_attr(const char* id, const char* name) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_remove_attribute(element, name, 0);
    kui_element_release(element);
}

static void set_hidden(const char* id, int hidden) {
    if (hidden) set_attr(id, "hidden", "");
    else remove_attr(id, "hidden");
}

static void set_disabled(const char* id, int disabled) {
    if (disabled) set_attr(id, "disabled", "");
    else remove_attr(id, "disabled");
}

/* The live value of a form control as a malloc'd string of any length ("" when the element is missing); free() it. */
static char* control_value(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    char* text = kuex_value_dup(element);
    if (element) kui_element_release(element);
    return text ? text : kx_dup("");
}

/* Sets a check box (no change event). */
static void set_control_checked(const char* id, int checked) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_checked(element, checked ? 1 : 0);
    kui_element_release(element);
}

/* Whether the check box with that id is checked right now. */
static int control_checked(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    int checked = 0;
    if (!element) return 0;
    if (kui_element_get_checked(element, &checked) != KUI_OK) checked = 0;
    kui_element_release(element);
    return checked != 0;
}

static void focus_by_id(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_focus(element);
    kui_element_release(element);
}

/* A copy without the spaces and tabs at both ends. */
static char* trim_dup(const char* text) {
    const char* begin = text;
    const char* end = text + strlen(text);
    while (begin < end && (*begin == ' ' || *begin == '\t')) ++begin;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t')) --end;
    return kx_dup_n(begin, (size_t)(end - begin));
}

/* Only A-Z become lower case. */
static void lower_ascii(char* text) {
    for (; *text; ++text) {
        if (*text >= 'A' && *text <= 'Z') *text = (char)(*text - 'A' + 'a');
    }
}

/* lower(trim(raw)) as a malloc'd string. */
static char* normalized_email(const char* raw) {
    char* email = trim_dup(raw);
    lower_ascii(email);
    return email;
}

/* One @, a non-empty local part, a domain of at least 3 characters with a dot (not first, not last, never two in a row), no
 * whitespace or control characters anywhere. */
static int valid_email(const char* email) {
    const char* p;
    const char* at;
    const char* domain;
    size_t domain_length;
    if (email[0] == '\0') return 0;
    for (p = email; *p; ++p) {
        if ((unsigned char)*p <= ' ' || (unsigned char)*p == 0x7f) return 0;
    }
    at = strchr(email, '@');
    if (!at || at == email || strchr(at + 1, '@')) return 0;
    domain = at + 1;
    domain_length = strlen(domain);
    if (domain_length < 3 || !strchr(domain, '.')) return 0;
    if (domain[0] == '.' || domain[domain_length - 1] == '.' || strstr(domain, "..")) return 0;
    return 1;
}

static int has_letter(const char* text) {
    for (; *text; ++text) {
        if ((*text >= 'a' && *text <= 'z') || (*text >= 'A' && *text <= 'Z')) return 1;
    }
    return 0;
}

static int has_digit(const char* text) {
    for (; *text; ++text) {
        if (*text >= '0' && *text <= '9') return 1;
    }
    return 0;
}

/* Password strength 0-4: 8 characters earn 1 point, a letter +1, a digit +1, 12 characters +1; under 8 characters it is at
 * most 1; the empty string is 0. */
static int strength_of(const char* pass) {
    const size_t size = strlen(pass);
    int score;
    if (size == 0) return 0;
    score = (size >= 8 ? 1 : 0) + (has_letter(pass) ? 1 : 0) + (has_digit(pass) ? 1 : 0) + (size >= 12 ? 1 : 0);
    if (size < 8 && score > 1) score = 1;
    return score;
}

/* The first letter of the name in upper case; "?" for an empty name. */
static void upper_first(const char* name, char out[2]) {
    char c;
    if (name[0] == '\0') {
        out[0] = '?';
        out[1] = '\0';
        return;
    }
    c = name[0];
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    out[0] = c;
    out[1] = '\0';
}

static void attempts_left(char* out, size_t capacity, int left) {
    snprintf(out, capacity, "%d %s", left, left == 1 ? "attempt left." : "attempts left.");
}

static void fields_need(char* out, size_t capacity, int count) {
    snprintf(out, capacity, "%d %s", count, count == 1 ? "field needs attention" : "fields need attention");
}

static void add_account(const char* name, const char* email, const char* pass) {
    KxAccount* slot;
    if (g_account_count == g_account_capacity) {
        g_account_capacity = g_account_capacity ? g_account_capacity * 2 : 4;
        g_accounts = (KxAccount*)kx_realloc(g_accounts, g_account_capacity * sizeof *g_accounts);
    }
    slot = &g_accounts[g_account_count++];
    slot->name = kx_dup(name);
    slot->email = kx_dup(email);
    slot->pass = kx_dup(pass);
}

/* The index of the account with that email; -1 when there is none. */
static int find_account(const char* email) {
    size_t i;
    for (i = 0; i < g_account_count; ++i) {
        if (strcmp(g_accounts[i].email, email) == 0) return (int)i;
    }
    return -1;
}

/* Takes ownership of `text`. */
static void push_log(char* text) {
    if (g_log_count == g_log_capacity) {
        g_log_capacity = g_log_capacity ? g_log_capacity * 2 : 32;
        g_log = (char**)kx_realloc(g_log, g_log_capacity * sizeof *g_log);
    }
    g_log[g_log_count++] = text;
}

static void add_log(const char* text) {
    push_log(kx_dup(text));
}

static void add_log3(const char* a, const char* b, const char* c) {
    push_log(kx_cat(a, b, c));
}

static void set_msg(const char* cls, const char* a, const char* b, const char* c) {
    snprintf(g_msg_class, sizeof g_msg_class, "msg %s", cls);
    free(g_msg_text);
    g_msg_text = kx_cat(a, b, c);
}

static void clear_msg(void) {
    g_msg_class[0] = '\0';
    free(g_msg_text);
    g_msg_text = NULL;
}

static void clear_errors(void) {
    int i;
    for (i = 0; i < KX_INPUT_COUNT; ++i) g_errs[i] = "";
}

/* The Sign in password box follows g_show_pass; the type attribute is only written when it differs (every keystroke
 * renders). */
static void sync_pass_type(void) {
    KuiElement* input = kuex_by_id(g_doc, "siPass");
    const char* want = g_show_pass ? "text" : "password";
    char current[KX_TYPE_CAP];
    size_t length = 0;
    int has = 0;
    if (!input) return;
    current[0] = '\0';
    if (kui_element_has_attribute(input, "type", 0, &has) == KUI_OK && has) {
        if (kui_element_get_attribute(input, "type", 0, current, sizeof current, &length) != KUI_OK) current[0] = '\0';
        current[sizeof current - 1] = '\0';
    }
    if (strcmp(current, want) != 0) kui_element_set_attribute(input, "type", 0, want, 0);
    kui_element_release(input);
}

/* Pushes the whole state back to the page. */
static void render(void) {
    char id[KX_ID_CAP];
    char text[KX_NOTE_CAP];
    char avatar[2];
    char* pass;
    KuiElement* element;
    KxBuf html = {NULL, 0, 0};
    size_t pass_size;
    size_t i;
    int score;
    int field;

    for (field = 0; field < 4; ++field) set_hidden(k_panes[field], g_mode != field);

    element = kuex_by_id(g_doc, "msg");
    if (element) {
        if (!g_msg_text || g_msg_text[0] == '\0') {
            kui_element_set_class_name(element, "msg", 0);
            kui_element_set_attribute(element, "hidden", 0, "", 0);
            kui_element_set_text_content(element, "", 0);
        } else {
            kui_element_set_class_name(element, g_msg_class, 0);
            kui_element_remove_attribute(element, "hidden", 0);
            kui_element_set_text_content(element, g_msg_text, 0);
        }
        kui_element_release(element);
    }

    for (field = 0; field < KX_INPUT_COUNT; ++field) {
        snprintf(id, sizeof id, "%sErr", k_input_ids[field]);
        kuex_set_text(g_doc, id, g_errs[field]);
        if (g_errs[field][0] == '\0') remove_attr(k_input_ids[field], "aria-invalid");
        else set_attr(k_input_ids[field], "aria-invalid", "true");
    }

    /* Sign-in panel: Sign in is disabled while locked; Show / Hide password. */
    set_disabled("siSubmit", g_locked);
    sync_pass_type();
    set_attr("siToggle", "aria-pressed", g_show_pass ? "true" : "false");
    set_attr("siToggle", "aria-label", g_show_pass ? "Hide password" : "Show password");
    kuex_set_text(g_doc, "siToggle", g_show_pass ? "Hide" : "Show");

    /* Sign-up panel: the strength bar and the three requirements, worked out from what is in the password box now. */
    pass = control_value("suPass");
    pass_size = strlen(pass);
    score = strength_of(pass);
    kuex_set_class(g_doc, "strengthFill", k_strength_classes[score]);
    kuex_set_text(g_doc, "strengthLabel", k_strength_labels[score]);
    kuex_set_class(g_doc, "reqLen", pass_size >= 8 ? "req ok" : "req");
    kuex_set_class(g_doc, "reqLetter", has_letter(pass) ? "req ok" : "req");
    kuex_set_class(g_doc, "reqDigit", has_digit(pass) ? "req ok" : "req");
    free(pass);

    /* Session panel. */
    if (g_session >= 0) {
        const KxAccount* account = &g_accounts[g_session];
        const char* space = strchr(account->name, ' ');
        KxBuf welcome = {NULL, 0, 0};
        upper_first(account->name, avatar);
        kuex_set_text(g_doc, "avatar", avatar);
        buf_puts(&welcome, "Welcome back, ");
        buf_add(&welcome, account->name, space ? (size_t)(space - account->name) : strlen(account->name));
        kuex_set_text(g_doc, "welcome", buf_cstr(&welcome));
        buf_free(&welcome);
        kuex_set_text(g_doc, "sessEmail", account->email);
        set_hidden("sessRemember", !g_remembered);
    }

    /* The activity log: newest first. */
    for (i = g_log_count; i > 0; --i) {
        snprintf(text, sizeof text, "%lu", (unsigned long)i);
        buf_puts(&html, "<div class=\"kx-log-line\"><span class=\"kx-log-time\">#");
        buf_puts(&html, text);
        buf_puts(&html, "</span>");
        buf_escaped(&html, g_log[i - 1]);
        buf_puts(&html, "</div>");
    }
    kuex_set_inner_html(g_doc, "log", buf_cstr(&html));
    buf_free(&html);
    snprintf(text, sizeof text, "%lu %s", (unsigned long)g_log_count, g_log_count == 1 ? "event" : "events");
    kuex_set_text(g_doc, "logCount", text);
}

static void show_mode(int mode) {
    g_mode = mode;
    g_show_pass = 0;
    clear_msg();
    clear_errors();
    render();
    if (mode == KX_MODE_SIGNIN) focus_by_id("siEmail");
    else if (mode == KX_MODE_SIGNUP) focus_by_id("suName");
    else if (mode == KX_MODE_FORGOT) focus_by_id("fgEmail");
}

static const char* email_error(const char* email) {
    if (email[0] == '\0') return "Enter your email address.";
    if (!valid_email(email)) return "Enter a valid email address.";
    return "";
}

static int count_errors(int first, int last) {
    int count = 0;
    int i;
    for (i = first; i <= last; ++i) {
        if (g_errs[i][0] != '\0') ++count;
    }
    return count;
}

/* The id of the first input in first..last that has an error (the first one when none has; callers check count_errors). */
static const char* first_invalid(int first, int last) {
    int i;
    for (i = first; i <= last; ++i) {
        if (g_errs[i][0] != '\0') return k_input_ids[i];
    }
    return k_input_ids[first];
}

static void sign_in_with(const char* email, const char* pass) {
    char note[KX_NOTE_CAP];
    int bad;
    int found;
    g_errs[0] = email_error(email);
    g_errs[1] = pass[0] == '\0' ? "Enter your password." : "";
    bad = count_errors(0, 1);
    if (bad > 0) {
        fields_need(note, sizeof note, bad);
        clear_msg();
        add_log3("Sign-in blocked: ", note, "");
        render();
        focus_by_id(first_invalid(0, 1));
        return;
    }
    clear_errors();
    found = find_account(email);
    if (found >= 0 && strcmp(g_accounts[found].pass, pass) == 0) {
        g_failures = 0;
        g_session = found;
        g_remembered = control_checked("siRemember");
        g_mode = KX_MODE_SESSION;
        g_show_pass = 0;
        clear_msg();
        kuex_set_value(g_doc, "siPass", "");
        add_log3("Signed in as ", email, "");
        render();
        return;
    }
    ++g_failures;
    kuex_set_value(g_doc, "siPass", "");
    snprintf(note, sizeof note, " (attempt %d of %d)", g_failures, KX_MAX_ATTEMPTS);
    add_log3("Sign-in failed for ", email, note);
    if (g_failures >= KX_MAX_ATTEMPTS) {
        g_locked = 1;
        set_msg("msg-err", "Too many failed attempts. Reset your password to unlock sign-in.", "", "");
        snprintf(note, sizeof note, "Sign-in locked after %d failed attempts", KX_MAX_ATTEMPTS);
        add_log(note);
        render();
        return;
    }
    attempts_left(note, sizeof note, KX_MAX_ATTEMPTS - g_failures);
    set_msg("msg-err", "Incorrect email or password. ", note, "");
    render();
    focus_by_id("siPass");
}

static void sign_in(void) {
    char* raw;
    char* email;
    char* pass;
    if (g_locked) return;
    raw = control_value("siEmail");
    email = normalized_email(raw);
    free(raw);
    pass = control_value("siPass");
    sign_in_with(email, pass);
    free(email);
    free(pass);
}

static void sign_up_with(const char* name, const char* email, const char* pass, const char* confirm) {
    const size_t pass_size = strlen(pass);
    char note[KX_NOTE_CAP];
    int bad;
    g_errs[2] = name[0] == '\0' ? "Enter your name." : "";
    g_errs[3] = email_error(email);
    if (g_errs[3][0] == '\0' && find_account(email) >= 0) g_errs[3] = "An account with this email already exists.";
    if (pass_size == 0) g_errs[4] = "Enter a password.";
    else if (pass_size < 8) g_errs[4] = "Use at least 8 characters.";
    else if (!has_letter(pass) || !has_digit(pass)) g_errs[4] = "Include a letter and a digit.";
    else g_errs[4] = "";
    g_errs[5] = strcmp(confirm, pass) != 0 ? "Passwords do not match." : "";
    bad = count_errors(2, 5);
    if (bad > 0) {
        fields_need(note, sizeof note, bad);
        clear_msg();
        add_log3("Sign-up blocked: ", note, "");
        render();
        focus_by_id(first_invalid(2, 5));
        return;
    }
    add_account(name, email, pass);
    clear_errors();
    kuex_set_value(g_doc, "suName", "");
    kuex_set_value(g_doc, "suEmail", "");
    kuex_set_value(g_doc, "suPass", "");
    kuex_set_value(g_doc, "suConfirm", "");
    kuex_set_value(g_doc, "siEmail", email);
    kuex_set_value(g_doc, "siPass", "");
    g_mode = KX_MODE_SIGNIN;
    g_show_pass = 0;
    set_msg("msg-ok", "Account created. Sign in to continue.", "", "");
    add_log3("Account created for ", email, "");
    render();
    focus_by_id("siPass");
}

static void sign_up(void) {
    char* raw_name = control_value("suName");
    char* raw_email = control_value("suEmail");
    char* name = trim_dup(raw_name);
    char* email = normalized_email(raw_email);
    char* pass = control_value("suPass");
    char* confirm = control_value("suConfirm");
    sign_up_with(name, email, pass, confirm);
    free(raw_name);
    free(raw_email);
    free(name);
    free(email);
    free(pass);
    free(confirm);
}

static void reset_password_with(const char* email) {
    char note[KX_NOTE_CAP];
    g_errs[6] = email_error(email);
    if (g_errs[6][0] != '\0') {
        fields_need(note, sizeof note, 1);
        clear_msg();
        add_log3("Reset blocked: ", note, "");
        render();
        focus_by_id("fgEmail");
        return;
    }
    clear_errors();
    g_failures = 0;
    g_locked = 0;
    g_mode = KX_MODE_SIGNIN;
    g_show_pass = 0;
    kuex_set_value(g_doc, "fgEmail", "");
    kuex_set_value(g_doc, "siEmail", email);
    set_msg("msg-info", "If an account exists for ", email, ", a reset link is on its way.");
    add_log3("Reset link requested for ", email, "");
    render();
    focus_by_id("siPass");
}

static void reset_password(void) {
    char* raw = control_value("fgEmail");
    char* email = normalized_email(raw);
    reset_password_with(email);
    free(raw);
    free(email);
}

static void sign_out(void) {
    char* email;
    int keep;
    if (g_session < 0) return; /* the button only exists in the session panel */
    email = kx_dup(g_accounts[g_session].email);
    keep = g_remembered;
    g_session = -1;
    g_remembered = 0;
    g_mode = KX_MODE_SIGNIN;
    g_show_pass = 0;
    clear_msg();
    clear_errors();
    kuex_set_value(g_doc, "siEmail", keep ? email : "");
    kuex_set_value(g_doc, "siPass", "");
    set_control_checked("siRemember", keep);
    add_log("Signed out");
    render();
    focus_by_id("siEmail");
    free(email);
}

static void social(const char* provider) {
    set_msg("msg-info", provider, " sign-in isn't available in this demo.", "");
    add_log3(provider, " sign-in is not available in the demo", "");
    render();
}

/* The index of the input whose id the keydown's target carries; -1 when the target is not one of the seven inputs (a check
 * box, a button, ...). The handles are released before the caller acts. */
static int target_input_index(KuiEvent* event) {
    KuiElement* target = NULL;
    char id[KX_ID_CAP];
    size_t length = 0;
    int has = 0;
    int result = -1;
    int i;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return -1;
    id[0] = '\0';
    if (kui_element_has_attribute(target, "id", 0, &has) == KUI_OK && has &&
        kui_element_get_attribute(target, "id", 0, id, sizeof id, &length) == KUI_OK) {
        id[sizeof id - 1] = '\0';
        for (i = 0; i < KX_INPUT_COUNT; ++i) {
            if (strcmp(id, k_input_ids[i]) == 0) {
                result = i;
                break;
            }
        }
    }
    kui_element_release(target);
    return result;
}

static void on_sign_in(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    sign_in();
}

static void on_sign_up(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    sign_up();
}

static void on_reset(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset_password();
}

static void on_sign_out(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    sign_out();
}

static void on_to_forgot(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_mode(KX_MODE_FORGOT);
}

static void on_to_signup(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_mode(KX_MODE_SIGNUP);
}

static void on_to_signin(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    show_mode(KX_MODE_SIGNIN);
}

static void on_google(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    social("Google");
}

static void on_github(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    social("GitHub");
}

static void on_toggle(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_show_pass = !g_show_pass;
    render();
}

/* Typing clears this field's error (the strength bar follows through render()); user_data is the input's index. */
static void on_field_input(KuiEvent* event, void* user_data) {
    (void)event;
    g_errs[(int)(intptr_t)user_data] = "";
    render();
}

/* Enter submits: whichever panel's input it is pressed in, that panel is submitted. */
static void on_card_keydown(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    int index;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") != 0) return;
    index = target_input_index(event);
    if (index < 0) return;
    kui_event_prevent_default(event);
    if (index <= 1) sign_in();
    else if (index <= 5) sign_up();
    else reset_password();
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
    int i;
    g_doc = host->document;
    add_account("Ada Lovelace", "ada@example.com", "kui-demo-1");
    render();
    if (kuex_on(g_doc, "siSubmit", "click", on_sign_in, NULL) || kuex_on(g_doc, "suSubmit", "click", on_sign_up, NULL) ||
        kuex_on(g_doc, "fgSubmit", "click", on_reset, NULL) || kuex_on(g_doc, "signOut", "click", on_sign_out, NULL) ||
        kuex_on(g_doc, "toForgot", "click", on_to_forgot, NULL) || kuex_on(g_doc, "toSignup", "click", on_to_signup, NULL) ||
        kuex_on(g_doc, "toSignin", "click", on_to_signin, NULL) || kuex_on(g_doc, "fgBack", "click", on_to_signin, NULL) ||
        kuex_on(g_doc, "googleBtn", "click", on_google, NULL) || kuex_on(g_doc, "githubBtn", "click", on_github, NULL) ||
        kuex_on(g_doc, "siToggle", "click", on_toggle, NULL)) {
        return 1;
    }
    for (i = 0; i < KX_INPUT_COUNT; ++i) {
        if (kuex_on(g_doc, k_input_ids[i], "input", on_field_input, (void*)(intptr_t)i)) return 1;
    }
    return kuex_on(g_doc, "card", "keydown", on_card_keydown, NULL) || kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_showcase_05_login_form",
    "KUI — Login Form",
    800, 600,
    0,
    "native/showcase/05_login_form/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
