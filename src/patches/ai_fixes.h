#ifndef AI_FIXES_H
#define AI_FIXES_H

#include <cstdint>

namespace dk2 {
    struct MyComputerPlayer;
}

namespace patch::ai_fixes {
    // Gold amount below which the AI sends imps to mine.
    // Vanilla: tendancyMoney (Mistrz 9000). With the fix: at least the cost of the room the AI wants
    // to build next, so it doesn't sit between "too poor to build" and "too rich to mine".
    uint32_t mineGoldUntil(dk2::MyComputerPlayer *cp);

    // Called at the start of MyComputerPlayer::tick. Detects gold dig tasks that nobody works on
    // (e.g. unreachable tiles) while the dungeon doesn't grow, and triggers the AI's own
    // "untag all gold" routine so it can tag new gold.
    void onTick(dk2::MyComputerPlayer *cp);
}

#endif //AI_FIXES_H
