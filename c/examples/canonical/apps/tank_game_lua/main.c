/* apps/tank_game_lua (C version). Same page (examples/apps/tank_game_lua/page.html, shared by every language) and the same behaviour as
 * the C++ master (main.cpp next to that page): the whole game is the page's own Lua script on a <canvas> 2D context.
 * The player's tank drives with W / S, turns with A / D, aims the turret with Q / E and fires with Space; P pauses. The AI tank
 * patrols, chases and attacks; five hits destroy a tank, which respawns three seconds later. The world advances in fixed ticks
 * (1/60 s) and depends only on the seed, the tick count and the keys of each tick, so "New round" replays the same game and
 * "+1 tick" / "+1 s" step it while paused. The 800 x 600 canvas is scaled to fit the battlefield area.
 *
 * There is no host code to write: the shared runtime (examples/c/runtime) creates the script engine, binds it to the document and runs the
 * page's scripts for every example, and starts the DevTools test switch (KUI_EXAMPLE_DEVTOOLS_PORT); this file is the whole example. */
#include "kui_c_example_dom.h"

static const KuiCExampleSpec k_example = {
    "kui_tank_game_lua",
    "KUI \xe2\x80\x94 Tank Game (Lua)",
    900, 700,
    0,
    "apps/tank_game_lua/page.html",
    NULL
};

int main(int argc, char** argv) {
    return kui_c_example_run(&k_example, argc, argv);
}
