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
}

#endif //AI_FIXES_H
