/* native/showcase/06_kanban_board (C version). Same page (examples/native/showcase/06_kanban_board/page.html, shared by
 * every language) and the same host logic as the C++ master (main.cpp next to that page): a kanban board. The host owns
 * every card (id, title, description, tag, priority, column; the order of the list is the order inside a column), and the
 * four columns and every card are worked out from that data.
 * Drag and drop: a card is draggable="true"; dragstart puts the card id into the DataTransfer and fades the card; a column
 * accepts the drag in dragenter / dragover (preventDefault) and is highlighted; on drop the id is read back: dropped on a
 * card it goes in front of that card, dropped on the column header / empty space it goes to the end of the column; dropped
 * on itself, or when the result is the same as before, nothing changes. "In Progress" holds at most 3 cards (the WIP
 * limit): a full column turns red, the drop is refused and the status line says why (a move inside the column is never
 * limited). Keyboard: focus a card, Left / Right move it to the neighbouring column (to its end, with the same WIP limit),
 * Up / Down reorder it inside the column; the focus stays on the card. The In Progress counter reads n/3. The box at the top
 * + the tag drop-down + Add card (Enter works too) put a new card into Todo; the x at the top right of a card deletes it.
 * The counts of the columns, the total and the done percentage (integer division) and the progress bar follow, and the
 * status line says what happened last.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_COLS 4
#define KX_DOING 1
#define KX_DONE 3
#define KX_WIP_LIMIT 3
#define KX_ID_CAP 32
#define KX_ATTR_CAP 32
#define KX_KEY_CAP 32
#define KX_CLASS_CAP 64
#define KX_TIMES "\xC3\x97" /* U+00D7, the delete button's glyph; kept in its own literal so no hex digit can run into it */
#define KX_DOT "\xC2\xB7"   /* U+00B7 middle dot */

static const char* const k_col_ids[KX_COLS] = {"todo", "doing", "review", "done"};
static const char* const k_col_names[KX_COLS] = {"Todo", "In Progress", "Review", "Done"};
static const char* const k_tag_values[3] = {"feature", "bug", "docs"};
static const char* const k_tag_labels[3] = {"Feature", "Bug", "Docs"};
static const char* const k_tag_classes[3] = {"t-feat", "t-bug", "t-docs"};
static const char* const k_prio_labels[3] = {"High", "Medium", "Low"};

typedef struct {
    int id;
    char* title; /* malloc'd, NUL-terminated */
    char* desc;  /* malloc'd, NUL-terminated */
    int tag;     /* 0 Feature / 1 Bug / 2 Docs */
    int prio;    /* 0 High / 1 Medium / 2 Low */
    int col;
} KxCard;

static KuiDocument* g_doc;
static KxCard* g_cards; /* the order of the array is the order inside a column */
static int g_count;
static int g_capacity;
static int g_next_id = 9;
static int g_drag_id = -1; /* the card being dragged (a dragover cannot read the DataTransfer data, so the host remembers it) */
static char* g_status;     /* malloc'd; the text of the status line */

/* A string that grows as it is written to (every piece is measured first, so nothing is ever cut); when memory runs out the
 * buffer is marked failed and the rest of the writes are dropped. data is NULL until something has been written. */
typedef struct {
    char* data;
    size_t length;
    size_t capacity;
    int failed;
} KxBuf;

static int buf_reserve(KxBuf* buf, size_t extra) {
    const size_t needed = buf->length + extra + 1;
    if (buf->failed) return 0;
    if (needed > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 1024;
        char* grown;
        while (capacity < needed) capacity *= 2;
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

static void add(KxBuf* buf, const char* text) {
    buf_add(buf, text, strlen(text));
}

/* & < > " become &amp; &lt; &gt; &quot;. */
static void add_escaped(KxBuf* buf, const char* text) {
    for (; *text; ++text) {
        switch (*text) {
            case '&': add(buf, "&amp;"); break;
            case '<': add(buf, "&lt;"); break;
            case '>': add(buf, "&gt;"); break;
            case '"': add(buf, "&quot;"); break;
            default: buf_add(buf, text, 1);
        }
    }
}

static void buf_free(KxBuf* buf) {
    free(buf->data);
    buf->data = NULL;
    buf->length = 0;
    buf->capacity = 0;
    buf->failed = 0;
}

static char* dup_range(const char* text, size_t length) {
    char* copy = (char*)malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

static char* dup_text(const char* text) {
    return dup_range(text, strlen(text));
}

/* The text of the status line (the old text is dropped; when memory runs out the old text stays). */
static void set_status(const char* text) {
    char* copy = dup_text(text);
    if (!copy) return;
    free(g_status);
    g_status = copy;
}

/* printf into the status line. */
static void set_statusf(const char* format, ...) {
    va_list args;
    va_list measure;
    int needed;
    char* text;
    va_start(args, format);
    va_copy(measure, args);
    needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed >= 0) {
        text = (char*)malloc((size_t)needed + 1);
        if (text) {
            vsnprintf(text, (size_t)needed + 1, format, args);
            free(g_status);
            g_status = text;
        }
    }
    va_end(args);
}

static void show_status(void) {
    kuex_set_text(g_doc, "status", g_status ? g_status : "");
}

static void set_attr(const char* id, const char* name, const char* value) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_set_attribute(element, name, 0, value, 0);
    kui_element_release(element);
}

static void focus_element(const char* id) {
    KuiElement* element = kuex_by_id(g_doc, id);
    if (!element) return;
    kui_element_focus(element);
    kui_element_release(element);
}

/* Narrows [*text, *text + *length) past the spaces and tabs at both ends (the range is narrowed, not copied). */
static void trim_blanks(const char** text, size_t* length) {
    const char* begin = *text;
    const char* end = begin + *length;
    while (begin < end && (*begin == ' ' || *begin == '\t')) ++begin;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t')) --end;
    *text = begin;
    *length = (size_t)(end - begin);
}

static int push_card(int id, const char* title, const char* desc, int tag, int prio, int col) {
    KxCard* slot;
    char* title_copy;
    char* desc_copy;
    if (g_count == g_capacity) {
        const int capacity = g_capacity ? g_capacity * 2 : 16;
        KxCard* grown = (KxCard*)realloc(g_cards, (size_t)capacity * sizeof *grown);
        if (!grown) return 0;
        g_cards = grown;
        g_capacity = capacity;
    }
    title_copy = dup_text(title);
    desc_copy = dup_text(desc);
    if (!title_copy || !desc_copy) {
        free(title_copy);
        free(desc_copy);
        return 0;
    }
    slot = &g_cards[g_count++];
    slot->id = id;
    slot->title = title_copy;
    slot->desc = desc_copy;
    slot->tag = tag;
    slot->prio = prio;
    slot->col = col;
    return 1;
}

static int index_of_card(int id) {
    int i;
    for (i = 0; i < g_count; ++i) {
        if (g_cards[i].id == id) return i;
    }
    return -1;
}

/* The ids of the cards in column `col`, in order, in a malloc'd array (room for every card); NULL when memory runs out.
 * free() the result. */
static int* ids_alloc(int col, int* count) {
    int* ids = (int*)malloc(((size_t)g_count + 1) * sizeof *ids);
    int i;
    *count = 0;
    if (!ids) return NULL;
    for (i = 0; i < g_count; ++i) {
        if (g_cards[i].col == col) ids[(*count)++] = g_cards[i].id;
    }
    return ids;
}

static int count_in(int col) {
    int count = 0;
    int i;
    for (i = 0; i < g_count; ++i) {
        if (g_cards[i].col == col) ++count;
    }
    return count;
}

static int col_of_name(const char* id) {
    int c;
    for (c = 0; c < KX_COLS; ++c) {
        if (strcmp(id, k_col_ids[c]) == 0) return c;
    }
    return -1;
}

/* "column", plus " at-limit" for a full In Progress, plus " over" (and " full") while a drag hovers over it. */
static void column_class(int col, int over, int full, char* out, size_t capacity) {
    snprintf(out, capacity, "column%s%s", (col == KX_DOING && count_in(KX_DOING) >= KX_WIP_LIMIT) ? " at-limit" : "",
             over ? (full ? " over full" : " over") : "");
}

/* Pushes the whole state back to the page: the cards, counts and the full-column style of the four columns, the total /
 * done percentage / progress bar at the top, and the status line. */
static void render(void) {
    char element_id[KX_ID_CAP];
    char text[KX_CLASS_CAP];
    int total;
    int done;
    int percent;
    int c;
    int i;

    for (c = 0; c < KX_COLS; ++c) {
        KxBuf html = {NULL, 0, 0, 0};
        int count = 0;
        for (i = 0; i < g_count; ++i) {
            const KxCard* card = &g_cards[i];
            char id[KX_ID_CAP];
            if (card->col != c) continue;
            ++count;
            snprintf(id, sizeof id, "%d", card->id);
            add(&html, "<div class=\"task\" id=\"card-");
            add(&html, id);
            add(&html, "\" data-id=\"");
            add(&html, id);
            add(&html, "\" draggable=\"true\" tabindex=\"0\" role=\"listitem\">");
            add(&html, "<div class=\"task-top\"><h4>");
            add_escaped(&html, card->title);
            add(&html, "</h4><button class=\"task-del\" type=\"button\" data-id=\"");
            add(&html, id);
            add(&html, "\" aria-label=\"Delete ");
            add_escaped(&html, card->title);
            add(&html, "\">" KX_TIMES "</button></div>");
            add(&html, "<p>");
            add_escaped(&html, card->desc);
            add(&html, "</p>");
            add(&html, "<div class=\"task-meta\"><span class=\"kx-tag ");
            add(&html, k_tag_classes[card->tag]);
            add(&html, "\">");
            add(&html, k_tag_labels[card->tag]);
            add(&html, "</span><span class=\"priority\">");
            add(&html, k_prio_labels[card->prio]);
            add(&html, "</span></div></div>");
        }
        snprintf(element_id, sizeof element_id, "cards-%s", k_col_ids[c]);
        kuex_set_inner_html(g_doc, element_id,
                            count == 0 ? "<div class=\"empty\">Drop a card here</div>" : (html.data ? html.data : ""));
        buf_free(&html);
        snprintf(element_id, sizeof element_id, "count-%s", k_col_ids[c]);
        if (c == KX_DOING) snprintf(text, sizeof text, "%d/%d", count, KX_WIP_LIMIT);
        else snprintf(text, sizeof text, "%d", count);
        kuex_set_text(g_doc, element_id, text);
        snprintf(element_id, sizeof element_id, "col-%s", k_col_ids[c]);
        column_class(c, 0, 0, text, sizeof text);
        kuex_set_class(g_doc, element_id, text);
    }
    total = g_count;
    done = count_in(KX_DONE);
    percent = total == 0 ? 0 : done * 100 / total;
    snprintf(text, sizeof text, "%d %s " KX_DOT " %d done (%d%%)", total, total == 1 ? "card" : "cards", done, percent);
    kuex_set_text(g_doc, "summary", text);
    snprintf(text, sizeof text, "width: %d%%", percent);
    set_attr("barFill", "style", text);
    show_status();
}

/* Moves card `id` to column to_col: with before_id >= 0 it goes in front of that card, otherwise to the end of the column.
 * Returns "the order inside the column changed". A move refused by the WIP limit only changes the status line (the page is
 * not drawn again). */
static int move_card(int id, int to_col, int before_id) {
    const int index = index_of_card(id);
    KxCard card;
    int same_column;
    int before_count = 0;
    int after_count = 0;
    int position;
    int unchanged;
    int* before;
    int* after;

    if (index < 0) return 0;
    card = g_cards[index];
    if (before_id == id) return 0;
    if (to_col == KX_DOING && card.col != KX_DOING && count_in(KX_DOING) >= KX_WIP_LIMIT) {
        set_statusf("%s is full (%d cards max).", k_col_names[KX_DOING], KX_WIP_LIMIT);
        show_status();
        return 0;
    }
    same_column = card.col == to_col;
    before = ids_alloc(to_col, &before_count);
    if (!before) return 0;
    /* Take the card out of the array (the strings travel with it), then put it back in front of before_id or at the end. */
    memmove(g_cards + index, g_cards + index + 1, (size_t)(g_count - index - 1) * sizeof *g_cards);
    --g_count;
    card.col = to_col;
    position = before_id >= 0 ? index_of_card(before_id) : -1;
    if (position >= 0) {
        memmove(g_cards + position + 1, g_cards + position, (size_t)(g_count - position) * sizeof *g_cards);
        g_cards[position] = card;
    } else {
        g_cards[g_count] = card;
    }
    ++g_count;
    after = ids_alloc(to_col, &after_count);
    unchanged = same_column && after && after_count == before_count &&
                memcmp(before, after, (size_t)before_count * sizeof *before) == 0;
    free(before);
    free(after);
    if (unchanged) return 0;
    set_statusf("%s \"%s\" %s %s", same_column ? "Reordered" : "Moved", card.title, same_column ? "in" : "to",
                k_col_names[to_col]);
    return 1;
}

static void focus_card(int id) {
    char element_id[KX_ID_CAP];
    snprintf(element_id, sizeof element_id, "card-%d", id);
    focus_element(element_id);
}

/* Copies attribute `name` of the element into out (empty when it has none); returns whether it has the attribute. */
static int attr_of(KuiElement* element, const char* name, char* out, size_t capacity) {
    int has = 0;
    size_t length = 0;
    if (capacity == 0) return 0;
    out[0] = '\0';
    if (!element || kui_element_has_attribute(element, name, 0, &has) != KUI_OK || !has) return 0;
    if (kui_element_get_attribute(element, name, 0, out, capacity, &length) != KUI_OK) out[0] = '\0';
    out[capacity - 1] = '\0';
    return 1;
}

/* The card id in the element's data-id; -1 when there is no element or no data-id. */
static int card_id_of(KuiElement* element) {
    char value[KX_ATTR_CAP];
    if (!attr_of(element, "data-id", value, sizeof value)) return -1;
    return atoi(value);
}

/* The column number a .column element stands for (its data-col); -1 when it does not name a column. */
static int col_of_element(KuiElement* column) {
    char value[KX_ATTR_CAP];
    attr_of(column, "data-col", value, sizeof value);
    return col_of_name(value);
}

/* The event's target (a counted reference) or NULL. */
static KuiElement* event_target(KuiEvent* event) {
    KuiElement* target = NULL;
    if (kui_event_get_target(event, &target) != KUI_OK) return NULL;
    return target;
}

/* The nearest ancestor (or the element itself) that matches `selector` (a counted reference), or NULL. */
static KuiElement* closest_of(KuiElement* element, const char* selector) {
    KuiElement* hit = NULL;
    if (!element || kui_element_closest(element, selector, 0, &hit) != KUI_OK) return NULL;
    return hit;
}

static void release(KuiElement* element) {
    if (element) kui_element_release(element);
}

/* The data-id of the nearest ancestor of the event's target (or the target itself) matching `selector`; -1 when there is
 * none. The handles are released before the caller draws again. */
static int closest_id(KuiEvent* event, const char* selector) {
    KuiElement* target = event_target(event);
    KuiElement* hit = closest_of(target, selector);
    const int id = card_id_of(hit);
    release(hit);
    release(target);
    return id;
}

/* The drag data of `format` as a malloc'd string of any length; NULL when none was set. free() the result. */
static char* drag_data_dup(KuiEvent* event, const char* format) {
    const size_t format_len = strlen(format);
    size_t length = 0;
    KuiStatus status = kui_event_drag_get_data(event, format, format_len, NULL, 0, &length);
    char* text;
    if (status != KUI_OK && status != KUI_ERR_BUFFER_TOO_SMALL) return NULL;
    text = (char*)malloc(length + 1);
    if (!text) return NULL;
    if (kui_event_drag_get_data(event, format, format_len, text, length + 1, &length) != KUI_OK) {
        free(text);
        return NULL;
    }
    return text;
}

/* Adds a card to Todo from the box at the top; an empty title (after the blanks at both ends are cut) only says so. */
static void add_card(void) {
    KuiElement* input = kuex_by_id(g_doc, "newTitle");
    char* raw = kuex_value_dup(input);
    const char* text = raw ? raw : "";
    size_t length = strlen(text);
    char tag_value[KX_ATTR_CAP];
    char* title;
    int tag = 0;
    int i;
    release(input);
    trim_blanks(&text, &length);
    if (length == 0) {
        free(raw);
        set_status("Enter a title for the new card.");
        show_status();
        focus_element("newTitle");
        return;
    }
    title = dup_range(text, length);
    free(raw);
    if (!title) return;
    kuex_get_value(g_doc, "newTag", tag_value, sizeof tag_value);
    for (i = 0; i < 3; ++i) {
        if (strcmp(tag_value, k_tag_values[i]) == 0) tag = i;
    }
    push_card(g_next_id++, title, "No description yet.", tag, 1, 0);
    kuex_set_value(g_doc, "newTitle", ""); /* setting the value fires no input event */
    set_statusf("Added \"%s\" to Todo", title);
    free(title);
    render();
    focus_element("newTitle");
}

/* The column highlight while dragging: only the hovered column gets over, and a full In Progress (the dragged card is not
 * its own) also gets full. */
static void highlight_column(int hovered) {
    const int drag_index = index_of_card(g_drag_id);
    const int full = hovered == KX_DOING && drag_index >= 0 && g_cards[drag_index].col != KX_DOING &&
                     count_in(KX_DOING) >= KX_WIP_LIMIT;
    char element_id[KX_ID_CAP];
    char cls[KX_CLASS_CAP];
    int c;
    for (c = 0; c < KX_COLS; ++c) {
        column_class(c, c == hovered, c == hovered && full, cls, sizeof cls);
        snprintf(element_id, sizeof element_id, "col-%s", k_col_ids[c]);
        kuex_set_class(g_doc, element_id, cls);
    }
}

/* dragenter / dragover: a drag over a column is accepted (the drop only comes after preventDefault) and highlights it. */
static void accept_drop(KuiEvent* event) {
    KuiElement* target = event_target(event);
    KuiElement* column = closest_of(target, ".column");
    int hovered;
    release(target);
    if (!column || g_drag_id < 0) {
        release(column);
        return;
    }
    kui_event_prevent_default(event);
    hovered = col_of_element(column);
    release(column);
    highlight_column(hovered);
}

static void on_dragstart(KuiEvent* event, void* user_data) {
    KuiElement* target = event_target(event);
    KuiElement* task = closest_of(target, ".task");
    const int id = card_id_of(task);
    char text[KX_ID_CAP];
    char element_id[KX_ID_CAP];
    (void)user_data;
    release(task);
    release(target);
    if (id < 0) return;
    g_drag_id = id;
    snprintf(text, sizeof text, "%d", id);
    kui_event_drag_set_data(event, "text/plain", strlen("text/plain"), text, strlen(text));
    snprintf(element_id, sizeof element_id, "card-%d", id);
    kuex_set_class(g_doc, element_id, "task dragging");
}

static void on_dragenter(KuiEvent* event, void* user_data) {
    (void)user_data;
    accept_drop(event);
}

static void on_dragover(KuiEvent* event, void* user_data) {
    (void)user_data;
    accept_drop(event);
}

/* Everything that is read from the event is read first; then the state changes and the page is drawn again (the draw
 * rebuilds the dragged card and the event's target, so the event is not touched after it). */
static void on_drop(KuiEvent* event, void* user_data) {
    KuiElement* target = event_target(event);
    KuiElement* column = closest_of(target, ".column");
    KuiElement* task;
    char* data;
    int id;
    int to_col;
    int before_id;
    (void)user_data;
    if (!column) {
        release(target);
        return;
    }
    kui_event_prevent_default(event);
    data = drag_data_dup(event, "text/plain");
    id = (data && data[0] != '\0') ? atoi(data) : -1;
    free(data);
    to_col = col_of_element(column);
    task = closest_of(target, ".task");
    before_id = card_id_of(task);
    release(task);
    release(column);
    release(target);
    g_drag_id = -1;
    if (id >= 0 && to_col >= 0) move_card(id, to_col, before_id);
    render();
}

static void on_dragend(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    g_drag_id = -1;
    render();
}

/* A click on a card's delete button: the card goes away. */
static void on_board_click(KuiEvent* event, void* user_data) {
    const int id = closest_id(event, "button.task-del");
    const int index = index_of_card(id);
    (void)user_data;
    if (index < 0) return;
    set_statusf("Deleted \"%s\"", g_cards[index].title);
    free(g_cards[index].title);
    free(g_cards[index].desc);
    memmove(g_cards + index, g_cards + index + 1, (size_t)(g_count - index - 1) * sizeof *g_cards);
    --g_count;
    render();
}

/* Left / Right move the focused card to the neighbouring column, Up / Down reorder it inside the column; the focus stays on
 * the card. */
static void on_board_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    KuiElement* target;
    int has_id;
    int has_label;
    int id;
    int index;
    int col;
    int changed = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_get_target(event, &target) != KUI_OK) target = NULL;
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "ArrowLeft") != 0 && strcmp(key, "ArrowRight") != 0 && strcmp(key, "ArrowUp") != 0 &&
        strcmp(key, "ArrowDown") != 0) {
        release(target);
        return;
    }
    if (!target) return;
    /* Only the card itself is handled; the delete button also has a data-id but carries an aria-label. */
    has_id = 0;
    has_label = 0;
    kui_element_has_attribute(target, "data-id", 0, &has_id);
    kui_element_has_attribute(target, "aria-label", 0, &has_label);
    id = card_id_of(target);
    release(target);
    if (!has_id || has_label) return;
    index = index_of_card(id);
    if (index < 0) return;
    kui_event_prevent_default(event);
    col = g_cards[index].col;
    if (strcmp(key, "ArrowLeft") == 0 || strcmp(key, "ArrowRight") == 0) {
        const int to_col = col + (strcmp(key, "ArrowLeft") == 0 ? -1 : 1);
        if (to_col < 0 || to_col >= KX_COLS) return;
        changed = move_card(id, to_col, -1);
    } else {
        int n = 0;
        int p = 0;
        int* ids = ids_alloc(col, &n);
        if (!ids) return;
        while (p < n && ids[p] != id) ++p;
        if (p == n) {
            free(ids);
            return;
        }
        if (strcmp(key, "ArrowUp") == 0) {
            if (p == 0) {
                free(ids);
                return;
            }
            changed = move_card(id, col, ids[p - 1]);
        } else {
            if (p == n - 1) {
                free(ids);
                return;
            }
            changed = move_card(id, col, p + 2 < n ? ids[p + 2] : -1);
        }
        free(ids);
    }
    if (!changed) return;
    render();
    focus_card(id);
}

static void on_add_click(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    add_card();
}

/* Enter in the title box adds the card too. */
static void on_title_key(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "Enter") != 0) return;
    kui_event_prevent_default(event);
    add_card();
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
    set_status("Drag a card to another column, or focus it and use the arrow keys.");
    push_card(1, "Implement CSS grid auto-flow", "Add dense packing algorithm for grid layout.", 0, 0, 0);
    push_card(2, "Update API documentation", "Document new Platform methods and examples.", 2, 1, 0);
    push_card(3, "Fix scrollbar overlap", "Scrollbar overlaps content in overflow containers.", 1, 0, 0);
    push_card(4, "Add backdrop-filter support", "Implement CSS backdrop-filter with Skia.", 0, 0, 1);
    push_card(5, "Optimize paint invalidation", "Reduce unnecessary repaints on DOM changes.", 0, 1, 1);
    push_card(6, "Multi-column layout engine", "CSS multi-column with column-span support.", 0, 1, 2);
    push_card(7, "Flexbox gap property", "Added row-gap and column-gap support.", 0, 0, 3);
    push_card(8, "Fix margin collapse bug", "Adjacent margins now collapse correctly.", 1, 0, 3);
    render();
    return kuex_on(g_doc, "board", "dragstart", on_dragstart, NULL) ||
           kuex_on(g_doc, "board", "dragenter", on_dragenter, NULL) ||
           kuex_on(g_doc, "board", "dragover", on_dragover, NULL) || kuex_on(g_doc, "board", "drop", on_drop, NULL) ||
           kuex_on(g_doc, "board", "dragend", on_dragend, NULL) || kuex_on(g_doc, "board", "click", on_board_click, NULL) ||
           kuex_on(g_doc, "board", "keydown", on_board_key, NULL) || kuex_on(g_doc, "addBtn", "click", on_add_click, NULL) ||
           kuex_on(g_doc, "newTitle", "keydown", on_title_key, NULL) ||
           kuex_on(g_doc, "themeBtn", "click", on_theme, NULL);
}

static const KuiCExampleSpec k_example = {
    "native_showcase_06_kanban_board",
    "KUI — Kanban Board",
    1000, 650,
    0,
    "native/showcase/06_kanban_board/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
