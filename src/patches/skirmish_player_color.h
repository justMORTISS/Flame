#ifndef SKIRMISH_PLAYER_COLOR_H
#define SKIRMISH_PLAYER_COLOR_H

namespace dk2 {
    struct CFrontEndComponent;
}

namespace patch::skirmish_player_color {

    // Moves the human player from the first (red) slot to the slot selected in config
    // right before a skirmish starts. Returns local player id to use (3 + slot).
    int applyBeforeSkirmishStart(dk2::CFrontEndComponent *comp);

}

#endif //SKIRMISH_PLAYER_COLOR_H
