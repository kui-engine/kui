/* native/advanced/01_dom_manipulation (C version). Same page (examples/native/advanced/01_dom_manipulation/page.html,
 * shared by every language) and the same host logic as the C++ master (main.cpp next to that page): #container holds a
 * row of numbered cards. The host appends one with createElement + appendChild (Append), inserts one in front with
 * insertBefore (Prepend), clones the last card with cloneNode(true) (Clone last; the copy gets the clone class), moves
 * the first card to the end with appendChild on a node that is already in the tree (Move first to end), removes the
 * selected card with removeChild and empties the container with innerHTML = "" (Clear all). Clicking a card selects it
 * (event delegation: one click listener on #container only, closest(".card") finds the card that was hit). The Read back
 * panel on the right is read from the DOM again after every operation: the element count (childElementCount), the first
 * and last card, the selection and the order got by walking nextElementSibling. Numbers never go back: after Clear all,
 * Append goes on from the last number; a clone keeps the number (data-n) of the card it copies.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#define KX_LOG_LINES 6
#define KX_LOG_LEN 96
#define KX_ATTR_CAP 64
#define KX_LABEL_CAP 96

static KuiDocument* g_doc;
static int g_next_id = 1; /* the number of the next new card */
static int g_seq = 1;     /* running number of the log lines (#1 start) */
static char g_log[KX_LOG_LINES][KX_LOG_LEN];
static int g_log_count;

/* Newest line first, at most KX_LOG_LINES lines. */
static void push_log(const char* reason) {
    char text[KX_LOG_LINES * KX_LOG_LEN + 16];
    size_t used = 0;
    int i;
    if (g_log_count < KX_LOG_LINES) g_log_count++;
    for (i = g_log_count - 1; i > 0; --i) memcpy(g_log[i], g_log[i - 1], sizeof g_log[i]);
    snprintf(g_log[0], sizeof g_log[0], "#%d %s", ++g_seq, reason);
    text[0] = '\0';
    for (i = 0; i < g_log_count; ++i) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%s%s", i ? "\n" : "", g_log[i]);
    }
    kuex_set_text(g_doc, "log", text);
}

/* Appends piece to the malloc'd string *text (*length bytes long); the piece is dropped when memory runs out. */
static void append_text(char** text, size_t* length, const char* piece) {
    const size_t add = strlen(piece);
    char* grown = (char*)realloc(*text, *length + add + 1);
    if (!grown) return;
    memcpy(grown + *length, piece, add + 1);
    *text = grown;
    *length += add;
}

/* #container, retained (kui_element_release it); NULL when the page has none. */
static KuiElement* container(void) {
    return kuex_by_id(g_doc, "container");
}

/* A card's number: its data-n attribute (empty when it is not set). */
static void number_of(KuiElement* card, char* number, size_t capacity) {
    size_t length = 0;
    number[0] = '\0';
    if (kui_element_get_attribute(card, "data-n", 0, number, capacity, &length) != KUI_OK) number[0] = '\0';
}

/* A card's display name: "Item #<number>", the number is taken from data-n. */
static void label_of(KuiElement* card, char* label, size_t capacity) {
    char number[KX_ATTR_CAP];
    number_of(card, number, sizeof number);
    snprintf(label, capacity, "Item #%s", number);
}

/* A new card: class card, data-n is the number, data-hue (number % 5) picks the colour of the left stripe. Retained, or
 * NULL when the element cannot be created. */
static KuiElement* make_card(int n) {
    KuiElement* card = NULL;
    char text[32];
    if (kui_document_create_element(g_doc, "div", 0, &card) != KUI_OK || !card) return NULL;
    kui_element_set_class_name(card, "card", 0);
    snprintf(text, sizeof text, "%d", n);
    kui_element_set_attribute(card, "data-n", 0, text, 0);
    snprintf(text, sizeof text, "%d", n % 5);
    kui_element_set_attribute(card, "data-hue", 0, text, 0);
    snprintf(text, sizeof text, "Item #%d", n);
    kui_element_set_text_content(card, text, 0);
    return card;
}

/* The card's display name in element #id, or "none" when there is no card. */
static void show_card(const char* id, KuiElement* card) {
    char label[KX_LABEL_CAP];
    if (card) {
        label_of(card, label, sizeof label);
    } else {
        snprintf(label, sizeof label, "none");
    }
    kuex_set_text(g_doc, id, label);
}

/* The Read back panel: everything is read from the DOM again, nothing comes from numbers the host keeps. */
static void refresh(void) {
    KuiElement* box = container();
    KuiElement* first = NULL;
    KuiElement* last = NULL;
    KuiElement* selected = NULL;
    KuiElement* child;
    size_t count = 0;
    char text[32];
    char* order = NULL;
    size_t order_length = 0;
    if (!box) return;
    kui_element_child_count(box, &count);
    snprintf(text, sizeof text, "Elements: %lu", (unsigned long)count);
    kuex_set_text(g_doc, "counter", text);
    kui_element_first_child(box, &first);
    kui_element_last_child(box, &last);
    kui_element_query_selector(box, ".sel", 0, &selected);
    show_card("first", first);
    show_card("last", last);
    show_card("selected", selected);
    if (last) kui_element_release(last);
    if (selected) kui_element_release(selected);
    /* Walk the cards with next_sibling (this releases first as well) and write their numbers in DOM order. */
    for (child = first; child;) {
        KuiElement* next = NULL;
        char number[KX_ATTR_CAP];
        number_of(child, number, sizeof number);
        if (order_length) append_text(&order, &order_length, " > ");
        append_text(&order, &order_length, number);
        kui_element_next_sibling(child, &next);
        kui_element_release(child);
        child = next;
    }
    kuex_set_text(g_doc, "order", order_length ? order : "(empty)");
    free(order);
    kui_element_release(box);
}

/* Moves the selection to card (the card that already carries .sel is the previous selection: only one card has it). */
static void select_card(KuiElement* card) {
    KuiElement* box = container();
    KuiElement* previous = NULL;
    char label[KX_LABEL_CAP];
    char reason[KX_LABEL_CAP + 16];
    if (!box) return;
    kui_element_query_selector(box, ".sel", 0, &previous);
    if (previous) {
        int already = 0;
        kui_element_class_list_contains(card, "sel", 0, &already);
        if (!already) kui_element_class_list_remove(previous, "sel", 0);
        kui_element_release(previous);
        if (already) {
            kui_element_release(box);
            return;
        }
    }
    kui_element_class_list_add(card, "sel", 0);
    refresh();
    label_of(card, label, sizeof label);
    snprintf(reason, sizeof reason, "select %s", label);
    push_log(reason);
    kui_element_release(box);
}

/* A click on a card: only #container carries a listener (event delegation), the target's nearest .card is the one hit. */
static void on_container(KuiEvent* event, void* user_data) {
    KuiElement* target = NULL;
    KuiElement* card = NULL;
    (void)user_data;
    if (kui_event_get_target(event, &target) != KUI_OK || !target) return;
    if (kui_element_closest(target, ".card", 0, &card) == KUI_OK && card) {
        select_card(card);
        kui_element_release(card);
    }
    kui_element_release(target);
}

static void on_add(KuiEvent* event, void* user_data) {
    KuiElement* box = container();
    KuiElement* card;
    char label[KX_LABEL_CAP];
    char reason[KX_LABEL_CAP + 16];
    (void)event;
    (void)user_data;
    card = make_card(g_next_id++);
    if (!box || !card) {
        if (card) kui_element_release(card);
        if (box) kui_element_release(box);
        return;
    }
    kui_element_append_child(box, card);
    refresh();
    label_of(card, label, sizeof label);
    snprintf(reason, sizeof reason, "appendChild %s", label);
    push_log(reason);
    kui_element_release(card);
    kui_element_release(box);
}

static void on_prepend(KuiEvent* event, void* user_data) {
    KuiElement* box = container();
    KuiElement* card;
    KuiElement* first = NULL;
    char label[KX_LABEL_CAP];
    char reason[KX_LABEL_CAP + 16];
    (void)event;
    (void)user_data;
    card = make_card(g_next_id++);
    if (!box || !card) {
        if (card) kui_element_release(card);
        if (box) kui_element_release(box);
        return;
    }
    kui_element_first_child(box, &first); /* NULL when the container is empty: insert_before then appends */
    kui_element_insert_before(box, card, first);
    if (first) kui_element_release(first);
    refresh();
    label_of(card, label, sizeof label);
    snprintf(reason, sizeof reason, "insertBefore %s (first)", label);
    push_log(reason);
    kui_element_release(card);
    kui_element_release(box);
}

static void on_clone(KuiEvent* event, void* user_data) {
    KuiElement* box = container();
    KuiElement* last = NULL;
    KuiElement* copy = NULL;
    char label[KX_LABEL_CAP];
    char reason[KX_LABEL_CAP + 16];
    (void)event;
    (void)user_data;
    if (!box) return;
    kui_element_last_child(box, &last);
    if (!last) {
        push_log("cloneNode: nothing to clone");
        kui_element_release(box);
        return;
    }
    if (kui_element_clone(last, 1, &copy) == KUI_OK && copy) {
        kui_element_class_list_remove(copy, "sel", 0); /* the selection is not copied */
        kui_element_class_list_add(copy, "clone", 0);
        kui_element_append_child(box, copy);
        refresh();
        label_of(copy, label, sizeof label);
        snprintf(reason, sizeof reason, "cloneNode %s", label);
        push_log(reason);
        kui_element_release(copy);
    }
    kui_element_release(last);
    kui_element_release(box);
}

/* appendChild on a node that is already in the tree moves it to the end (it is not a copy). */
static void on_rotate(KuiEvent* event, void* user_data) {
    KuiElement* box = container();
    KuiElement* first = NULL;
    KuiElement* next = NULL;
    char label[KX_LABEL_CAP];
    char reason[KX_LABEL_CAP + 32];
    (void)event;
    (void)user_data;
    if (!box) return;
    kui_element_first_child(box, &first);
    if (first) kui_element_next_sibling(first, &next); /* the first card is the last one when it has no next sibling */
    if (!first || !next) {
        push_log("appendChild: need two cards to move one");
    } else {
        label_of(first, label, sizeof label);
        kui_element_append_child(box, first);
        refresh();
        snprintf(reason, sizeof reason, "appendChild moved %s to the end", label);
        push_log(reason);
    }
    if (next) kui_element_release(next);
    if (first) kui_element_release(first);
    kui_element_release(box);
}

static void on_remove(KuiEvent* event, void* user_data) {
    KuiElement* box = container();
    KuiElement* selected = NULL;
    char label[KX_LABEL_CAP];
    char reason[KX_LABEL_CAP + 16];
    (void)event;
    (void)user_data;
    if (!box) return;
    kui_element_query_selector(box, ".sel", 0, &selected);
    if (!selected) {
        push_log("removeChild: select a card first");
    } else {
        label_of(selected, label, sizeof label);
        kui_element_remove_child(box, selected);
        refresh();
        snprintf(reason, sizeof reason, "removeChild %s", label);
        push_log(reason);
        kui_element_release(selected);
    }
    kui_element_release(box);
}

static void on_clear(KuiEvent* event, void* user_data) {
    KuiElement* box = container();
    (void)event;
    (void)user_data;
    if (!box) return;
    kui_element_set_inner_html(box, "", 0);
    refresh();
    push_log("innerHTML = \"\"");
    kui_element_release(box);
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
    KuiElement* box;
    size_t count = 0;
    g_doc = host->document;
    g_log_count = 1;
    snprintf(g_log[0], sizeof g_log[0], "#1 start");
    box = container();
    if (!box) {
        fprintf(stderr, "example port: no element with id 'container'\n");
        return 1;
    }
    kui_element_child_count(box, &count);
    kui_element_release(box);
    g_next_id = (int)count + 1;
    refresh();
    /* One click listener on the container itself (event delegation), not one per card. */
    return kuex_on(g_doc, "container", "click", on_container, NULL) ||
           kuex_on(g_doc, "addBtn", "click", on_add, NULL) ||
           kuex_on(g_doc, "prependBtn", "click", on_prepend, NULL) ||
           kuex_on(g_doc, "cloneBtn", "click", on_clone, NULL) ||
           kuex_on(g_doc, "rotateBtn", "click", on_rotate, NULL) ||
           kuex_on(g_doc, "removeBtn", "click", on_remove, NULL) ||
           kuex_on(g_doc, "clearBtn", "click", on_clear, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_advanced_01_dom_manipulation",
    "KUI — DOM Manipulation",
    800, 600,
    0,
    "native/advanced/01_dom_manipulation/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
