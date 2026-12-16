/* native/showcase/08_game_ui (C version). Same page (examples/native/showcase/08_game_ui/page.html, shared by every
 * language) and the same host logic as the C++ master (main.cpp next to that page): a game HUD driven by a small turn-based
 * game. The host owns the player (position on the 10x10 minimap, HP / MP, shield, the cooldowns of the potion and of focus),
 * three fire elementals that never move and the quest progress; the health / mana bars, the score, the minimap, the enemy
 * frames, the quest, the combat log and the hotbar on the page are all a mapping of that state; the layout is one flex tree
 * with no overlapping boxes (the score sits above the minimap).
 * Controls: the arrow keys or WASD walk one cell on the minimap (off the map or into an enemy does not move); a click on the
 * hotbar or the keys 1-8 cast: 1 Sword (every adjacent enemy takes 60), 2 Shield (blocks all the damage of the next turn),
 * 3 Potion (+250 HP, 3 s cooldown), 4 Fire (100 MP, the nearest enemy within 4 cells takes 80), 5 Frost (80 MP, every enemy
 * within 3 cells takes 40), 6 Lightning (120 MP, the nearest enemy within 6 cells takes 100), 7 Heal (150 MP, +300 HP),
 * 8 Focus (+100 MP, 5 s cooldown). Moving and attacking (1, 4, 5, 6) end the turn: every adjacent enemy hits for 40 (the
 * shield blocks the whole turn and is used up); HP at 0 ends the game; a defeated enemy gives its damage as score + 500, all
 * three down completes the quest for another + 1000; R or Play again starts over. A resident 100 ms timer counts the two
 * cooldowns down and redraws only the hotbar.
 *
 * The window, the page and the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT) come from the shared runtime
 * (examples/c/runtime); this file is the whole example. */
#include "kui_c_example_dom.h"

#include <stdarg.h>
#include <stddef.h>

#define KX_GRID 10
#define KX_CELL 12
#define KX_ENEMIES 3
#define KX_SLOTS 8
#define KX_MAX_HP 1000
#define KX_MAX_MP 500
#define KX_ENEMY_MAX_HP 100
#define KX_ENEMY_DAMAGE 40
#define KX_POTION_MS 3000
#define KX_FOCUS_MS 5000
#define KX_TICK_MS 100
#define KX_FEED_LINES 4
#define KX_LOG_MAX 256 /* the combat log keeps the newest entries, the page only shows the last four */
#define KX_LOG_LINE 96
#define KX_HTML_CAP 4096
#define KX_TEXT_CAP 128
#define KX_LABEL_CAP 32
#define KX_ID_CAP 32
#define KX_KEY_CAP 32
#define KX_ATTR_CAP 32
#define KX_WELCOME "Move with the arrow keys or WASD. Use the hotbar (1-8)."

typedef struct {
    int x;
    int y;
    int hp;
} KxEnemy;

typedef struct {
    char* data;
    size_t capacity;
    size_t used;
} KxBuffer;

static const char* const k_enemy_names[KX_ENEMIES] = {"Fire Elemental I", "Fire Elemental II", "Fire Elemental III"};
static const int k_enemy_start[KX_ENEMIES][2] = {{8, 2}, {2, 7}, {8, 4}};
static const int k_mp_cost[KX_SLOTS] = {0, 0, 0, 100, 80, 120, 150, 0};

static KuiDocument* g_doc;
static int g_hp = 750;
static int g_mp = 300;
static int g_px = 5;
static int g_py = 5;
static KxEnemy g_enemies[KX_ENEMIES];
static int g_score;
static int g_kills;
static int g_shield;
static int g_cd_potion;
static int g_cd_focus;
static int g_active;
static int g_over;
static int g_won;
static char g_log[KX_LOG_MAX][KX_LOG_LINE];
static int g_log_count;

static int min_int(int a, int b) {
    return a < b ? a : b;
}

static int max_int(int a, int b) {
    return a > b ? a : b;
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

static void set_width(const char* id, int percent) {
    char text[KX_LABEL_CAP];
    snprintf(text, sizeof text, "width: %d%%", percent);
    set_attr(id, "style", text);
}

/* Appends printf-style text; once the buffer is full nothing more is added (the text stays NUL-terminated). */
static void buffer_addf(KxBuffer* buffer, const char* format, ...) {
    va_list args;
    int written;
    if (buffer->used >= buffer->capacity) return;
    va_start(args, format);
    written = vsnprintf(buffer->data + buffer->used, buffer->capacity - buffer->used, format, args);
    va_end(args);
    if (written < 0) return;
    if ((size_t)written >= buffer->capacity - buffer->used) buffer->used = buffer->capacity;
    else buffer->used += (size_t)written;
}

static void say(const char* format, ...) {
    va_list args;
    if (g_log_count >= KX_LOG_MAX) {
        memmove(g_log[0], g_log[1], (size_t)(KX_LOG_MAX - 1) * KX_LOG_LINE);
        g_log_count = KX_LOG_MAX - 1;
    }
    va_start(args, format);
    vsnprintf(g_log[g_log_count], KX_LOG_LINE, format, args);
    va_end(args);
    ++g_log_count;
}

static void reset(void) {
    int i;
    g_hp = 750;
    g_mp = 300;
    g_px = 5;
    g_py = 5;
    for (i = 0; i < KX_ENEMIES; ++i) {
        g_enemies[i].x = k_enemy_start[i][0];
        g_enemies[i].y = k_enemy_start[i][1];
        g_enemies[i].hp = KX_ENEMY_MAX_HP;
    }
    g_score = 0;
    g_kills = 0;
    g_shield = 0;
    g_cd_potion = 0;
    g_cd_focus = 0;
    g_active = 0;
    g_over = 0;
    g_won = 0;
    g_log_count = 0;
    say("%s", KX_WELCOME);
}

/* Groups of three digits with a comma: 12450 -> 12,450. */
static void with_commas(int value, char* out, size_t capacity) {
    char digits[16];
    size_t count;
    size_t used = 0;
    size_t i;
    if (capacity == 0) return;
    snprintf(digits, sizeof digits, "%d", value);
    count = strlen(digits);
    for (i = 0; i < count && used + 2 < capacity; ++i) {
        if (i > 0 && (count - i) % 3 == 0) out[used++] = ',';
        out[used++] = digits[i];
    }
    out[used] = '\0';
}

static int distance_to(const KxEnemy* enemy) {
    return max_int(abs(enemy->x - g_px), abs(enemy->y - g_py));
}

/* The nearest living enemy within range (the lower index wins a tie); -1 when there is none. */
static int nearest_within(int range) {
    int best = -1;
    int i;
    for (i = 0; i < KX_ENEMIES; ++i) {
        if (g_enemies[i].hp <= 0 || distance_to(&g_enemies[i]) > range) continue;
        if (best < 0 || distance_to(&g_enemies[i]) < distance_to(&g_enemies[best])) best = i;
    }
    return best;
}

static void cooldown_text(int ms, char* buf, size_t capacity) {
    if (ms > 0) snprintf(buf, capacity, "%ds", (ms + 999) / 1000);
    else buf[0] = '\0';
}

/* The hotbar: the slot used last carries active, one the mana cannot pay for carries low, one cooling down carries cooling
 * and shows the seconds left. */
static void render_slots(void) {
    char id[KX_ID_CAP];
    char class_name[KX_TEXT_CAP];
    char text[KX_LABEL_CAP];
    int i;
    for (i = 0; i < KX_SLOTS; ++i) {
        const int cooling = (i == 2 && g_cd_potion > 0) || (i == 7 && g_cd_focus > 0);
        const int low = k_mp_cost[i] > 0 && g_mp < k_mp_cost[i];
        snprintf(id, sizeof id, "slot%d", i);
        snprintf(class_name, sizeof class_name, "slot%s%s%s", i == g_active ? " active" : "", low ? " low" : "",
                 cooling ? " cooling" : "");
        kuex_set_class(g_doc, id, class_name);
        snprintf(id, sizeof id, "cd%d", i);
        if (i == 2) cooldown_text(g_cd_potion, text, sizeof text);
        else if (i == 7) cooldown_text(g_cd_focus, text, sizeof text);
        else text[0] = '\0';
        kuex_set_text(g_doc, id, text);
    }
}

/* Pushes the whole state back to the page. */
static void render(void) {
    char id[KX_ID_CAP];
    char text[KX_TEXT_CAP];
    char commas[KX_LABEL_CAP];
    char dots_html[KX_HTML_CAP];
    char feed_html[KX_HTML_CAP];
    KxBuffer dots;
    KxBuffer feed;
    int first;
    int i;

    set_width("hpFill", g_hp * 100 / KX_MAX_HP);
    kuex_set_class(g_doc, "hpFill", g_hp * 4 <= KX_MAX_HP ? "fill fill-hp low" : "fill fill-hp");
    snprintf(text, sizeof text, "%d/%d", g_hp, KX_MAX_HP);
    kuex_set_text(g_doc, "hpNum", text);
    set_width("mpFill", g_mp * 100 / KX_MAX_MP);
    snprintf(text, sizeof text, "%d/%d", g_mp, KX_MAX_MP);
    kuex_set_text(g_doc, "mpNum", text);
    with_commas(g_score, commas, sizeof commas);
    snprintf(text, sizeof text, "Score: %s", commas);
    kuex_set_text(g_doc, "score", text);

    dots.data = dots_html;
    dots.capacity = sizeof dots_html;
    dots.used = 0;
    dots_html[0] = '\0';
    buffer_addf(&dots, "<div class=\"dot player\" style=\"left: %dpx; top: %dpx\"></div>", g_px * KX_CELL + 2,
                g_py * KX_CELL + 2);
    for (i = 0; i < KX_ENEMIES; ++i) {
        const KxEnemy* enemy = &g_enemies[i];
        snprintf(id, sizeof id, "enemyFill%d", i);
        set_width(id, enemy->hp);
        snprintf(id, sizeof id, "enemyNum%d", i);
        if (enemy->hp > 0) snprintf(text, sizeof text, "%d/%d", enemy->hp, KX_ENEMY_MAX_HP);
        else snprintf(text, sizeof text, "Defeated");
        kuex_set_text(g_doc, id, text);
        snprintf(id, sizeof id, "enemy%d", i);
        kuex_set_class(g_doc, id, enemy->hp > 0 ? "enemy" : "enemy dead");
        if (enemy->hp > 0) {
            buffer_addf(&dots, "<div class=\"dot enemy\" data-i=\"%d\" style=\"left: %dpx; top: %dpx\"></div>", i,
                        enemy->x * KX_CELL + 2, enemy->y * KX_CELL + 2);
        }
    }
    kuex_set_inner_html(g_doc, "minimap", dots_html);

    if (g_won) snprintf(text, sizeof text, "Quest complete!");
    else snprintf(text, sizeof text, "Defeat the fire elementals (%d/%d)", g_kills, KX_ENEMIES);
    kuex_set_text(g_doc, "questText", text);
    set_width("questFill", g_kills * 100 / KX_ENEMIES);

    feed.data = feed_html;
    feed.capacity = sizeof feed_html;
    feed.used = 0;
    feed_html[0] = '\0';
    first = g_log_count > KX_FEED_LINES ? g_log_count - KX_FEED_LINES : 0;
    for (i = first; i < g_log_count; ++i) buffer_addf(&feed, "<div class=\"feed-line\">%s</div>", g_log[i]);
    kuex_set_inner_html(g_doc, "feed", feed_html);

    if (g_over || g_won) {
        remove_attr("overlay", "hidden");
        kuex_set_text(g_doc, "overTitle", g_won ? "Quest complete!" : "Game over");
        snprintf(text, sizeof text, "%s%s",
                 g_won ? "All three elementals are down. Score: " : "You were defeated. Score: ", commas);
        kuex_set_text(g_doc, "overSub", text);
    } else {
        set_attr("overlay", "hidden", "");
    }
    render_slots();
}

/* Deals damage to enemy i (no more than it has left): the damage counts as score, a defeat adds 500, all three down
 * completes the quest and adds 1000. */
static void hit(int i, int damage, const char* verb) {
    KxEnemy* enemy = &g_enemies[i];
    const int dealt = min_int(damage, enemy->hp);
    enemy->hp -= dealt;
    g_score += dealt;
    say("%s hits %s for %d", verb, k_enemy_names[i], dealt);
    if (enemy->hp > 0) return;
    ++g_kills;
    g_score += 500;
    say("%s defeated! +500", k_enemy_names[i]);
    if (g_kills == KX_ENEMIES) {
        g_won = 1;
        g_score += 1000;
        say("Quest complete! +1000");
    }
}

/* End of the turn: every adjacent (distance <= 1) living enemy hits for 40; the shield blocks the whole turn and is used up. */
static void end_turn(void) {
    int adjacent = 0;
    int first_index = -1;
    int damage;
    int i;
    for (i = 0; i < KX_ENEMIES; ++i) {
        if (g_enemies[i].hp > 0 && distance_to(&g_enemies[i]) <= 1) {
            ++adjacent;
            if (first_index < 0) first_index = i;
        }
    }
    if (adjacent == 0) return;
    if (g_shield) {
        g_shield = 0;
        say("Shield absorbs %d %s", adjacent, adjacent == 1 ? "hit" : "hits");
        return;
    }
    damage = KX_ENEMY_DAMAGE * adjacent;
    g_hp = max_int(0, g_hp - damage);
    if (adjacent == 1) say("%s hits you for %d", k_enemy_names[first_index], KX_ENEMY_DAMAGE);
    else say("%d enemies hit you for %d", adjacent, damage);
    if (g_hp == 0) {
        g_over = 1;
        say("You were defeated");
    }
}

static void use_slot(int slot) {
    if (g_over || g_won) return;
    g_active = slot;
    switch (slot) {
        case 0: { /* Sword */
            int any = 0;
            int i;
            for (i = 0; i < KX_ENEMIES; ++i) {
                if (g_enemies[i].hp > 0 && distance_to(&g_enemies[i]) <= 1) {
                    any = 1;
                    hit(i, 60, "Sword");
                }
            }
            if (!any) say("Sword: nothing in reach");
            else if (!g_won) end_turn();
            break;
        }
        case 1: /* Shield */
            if (g_shield) {
                say("Shield is already up");
            } else {
                g_shield = 1;
                say("Shield raised");
            }
            break;
        case 2: /* Potion */
            if (g_cd_potion > 0) {
                say("Potion is cooling down");
            } else {
                const int healed = min_int(250, KX_MAX_HP - g_hp);
                g_hp += healed;
                g_cd_potion = KX_POTION_MS;
                say("Potion restores %d HP", healed);
            }
            break;
        case 3:   /* Fire */
        case 5: { /* Lightning */
            const int fire = slot == 3;
            const char* name = fire ? "Fire" : "Lightning";
            int target;
            if (g_mp < k_mp_cost[slot]) {
                say("Not enough mana for %s", name);
                break;
            }
            target = nearest_within(fire ? 4 : 6);
            if (target < 0) {
                say("%s: no target in range", name);
                break;
            }
            g_mp -= k_mp_cost[slot];
            hit(target, fire ? 80 : 100, name);
            if (!g_won) end_turn();
            break;
        }
        case 4: { /* Frost */
            int targets[KX_ENEMIES];
            int count = 0;
            int i;
            if (g_mp < k_mp_cost[4]) {
                say("Not enough mana for Frost");
                break;
            }
            for (i = 0; i < KX_ENEMIES; ++i) {
                if (g_enemies[i].hp > 0 && distance_to(&g_enemies[i]) <= 3) targets[count++] = i;
            }
            if (count == 0) {
                say("Frost: no target in range");
                break;
            }
            g_mp -= k_mp_cost[4];
            for (i = 0; i < count; ++i) hit(targets[i], 40, "Frost");
            if (!g_won) end_turn();
            break;
        }
        case 6: { /* Heal */
            int healed;
            if (g_mp < k_mp_cost[6]) {
                say("Not enough mana for Heal");
                break;
            }
            g_mp -= k_mp_cost[6];
            healed = min_int(300, KX_MAX_HP - g_hp);
            g_hp += healed;
            say("Heal restores %d HP", healed);
            break;
        }
        case 7: { /* Focus */
            if (g_cd_focus > 0) {
                say("Focus is cooling down");
            } else {
                const int gained = min_int(100, KX_MAX_MP - g_mp);
                g_mp += gained;
                g_cd_focus = KX_FOCUS_MS;
                say("Focus restores %d MP", gained);
            }
            break;
        }
        default: break;
    }
    render();
}

static void move_player(int dx, int dy) {
    int nx;
    int ny;
    int i;
    if (g_over || g_won) return;
    nx = g_px + dx;
    ny = g_py + dy;
    if (nx < 0 || nx >= KX_GRID || ny < 0 || ny >= KX_GRID) return;
    for (i = 0; i < KX_ENEMIES; ++i) {
        if (g_enemies[i].hp > 0 && g_enemies[i].x == nx && g_enemies[i].y == ny) {
            say("Blocked by %s", k_enemy_names[i]);
            render();
            return;
        }
    }
    g_px = nx;
    g_py = ny;
    end_turn();
    render();
}

static void on_tick(void* user_data) {
    (void)user_data;
    if (g_cd_potion <= 0 && g_cd_focus <= 0) return;
    g_cd_potion = max_int(0, g_cd_potion - KX_TICK_MS);
    g_cd_focus = max_int(0, g_cd_focus - KX_TICK_MS);
    render_slots();
}

/* Event delegation: copies the attribute `name` of the target's nearest ancestor (or itself) that matches `selector`.
 * Returns 0 when there is none or it has no such attribute. The handles are released before the caller draws again. */
static int closest_attr(KuiEvent* event, const char* selector, const char* name, char* value, size_t capacity) {
    KuiElement* target = NULL;
    KuiElement* hit_element = NULL;
    size_t length = 0;
    int has = 0;
    int found = 0;
    if (capacity == 0 || kui_event_get_target(event, &target) != KUI_OK || !target) return 0;
    if (kui_element_closest(target, selector, 0, &hit_element) == KUI_OK && hit_element) {
        value[0] = '\0';
        if (kui_element_has_attribute(hit_element, name, 0, &has) == KUI_OK && has &&
            kui_element_get_attribute(hit_element, name, 0, value, capacity, &length) == KUI_OK) {
            value[capacity - 1] = '\0';
            found = 1;
        }
        kui_element_release(hit_element);
    }
    kui_element_release(target);
    return found;
}

/* Keyboard: the listener sits on the root element, so it hears the keys wherever the focus is. */
static void on_key_down(KuiEvent* event, void* user_data) {
    char key[KX_KEY_CAP];
    size_t length = 0;
    (void)user_data;
    key[0] = '\0';
    if (kui_event_key_get_key(event, key, sizeof key, &length) != KUI_OK) key[0] = '\0';
    key[sizeof key - 1] = '\0';
    if (strcmp(key, "r") == 0 || strcmp(key, "R") == 0) {
        kui_event_prevent_default(event);
        reset();
        render();
    } else if (key[1] == '\0' && key[0] >= '1' && key[0] <= '8') {
        kui_event_prevent_default(event);
        use_slot(key[0] - '1');
    } else if (strcmp(key, "ArrowUp") == 0 || strcmp(key, "w") == 0 || strcmp(key, "W") == 0) {
        kui_event_prevent_default(event);
        move_player(0, -1);
    } else if (strcmp(key, "ArrowDown") == 0 || strcmp(key, "s") == 0 || strcmp(key, "S") == 0) {
        kui_event_prevent_default(event);
        move_player(0, 1);
    } else if (strcmp(key, "ArrowLeft") == 0 || strcmp(key, "a") == 0 || strcmp(key, "A") == 0) {
        kui_event_prevent_default(event);
        move_player(-1, 0);
    } else if (strcmp(key, "ArrowRight") == 0 || strcmp(key, "d") == 0 || strcmp(key, "D") == 0) {
        kui_event_prevent_default(event);
        move_player(1, 0);
    }
}

/* A click on the hotbar (event delegation): the nearest button.slot carries the slot number in data-slot. */
static void on_hotbar_click(KuiEvent* event, void* user_data) {
    char value[KX_ATTR_CAP];
    (void)user_data;
    if (!closest_attr(event, "button.slot", "data-slot", value, sizeof value)) return;
    use_slot(atoi(value));
}

static void on_restart(KuiEvent* event, void* user_data) {
    (void)event;
    (void)user_data;
    reset();
    render();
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

static int listen_on_root(void) {
    KuiElement* root = NULL;
    KuiStatus status;
    if (kui_document_root(g_doc, &root) != KUI_OK || !root) return 1;
    status = kui_element_add_event_listener(root, "keydown", 0, on_key_down, NULL, NULL);
    kui_element_release(root);
    return status == KUI_OK ? 0 : 1;
}

static int ready(const KuiCExampleHost* host) {
    g_doc = host->document;
    reset();
    render();

    if (listen_on_root() || kuex_on(g_doc, "hotbar", "click", on_hotbar_click, NULL) ||
        kuex_on(g_doc, "restartBtn", "click", on_restart, NULL) ||
        kuex_on(g_doc, "themeBtn", "click", on_theme, NULL)) {
        return 1;
    }

    /* The timer stays for the whole run: while both cooldowns are 0, a tick does nothing. */
    return kui_platform_set_interval(on_tick, NULL, KX_TICK_MS, NULL) != KUI_OK;
}

static const KuiCExampleSpec k_example = {
    "native_showcase_08_game_ui",
    "KUI — Game UI",
    900, 600,
    0,
    "native/showcase/08_game_ui/page.html",
    ready
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
