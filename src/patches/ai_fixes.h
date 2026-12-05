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

    // Wrap the AI calls that pick gold deposits (vanilla picks the 4 gold areas nearest to ANY
    // owned room, so a claimed Portal in the map centre drags imps into enemy/hero land).
    // begin: hides claimed Portals from the player's room list; end: restores the list and drops
    // deposits that already failed (see onTick).
    void beginGoldSearch(dk2::MyComputerPlayer *cp);
    void endGoldSearch(dk2::MyComputerPlayer *cp);

    // Wrap the AI's room planning call (it also picks neutral Portals/rooms to capture).
    // A weak AI (few fighters) only captures neutral rooms near its Dungeon Heart, so it doesn't
    // dig into a hero-guarded map centre too early. Includes begin/endGoldSearch.
    void beginRoomPlanning(dk2::MyComputerPlayer *cp);
    void endRoomPlanning(dk2::MyComputerPlayer *cp);

    // number of creatures that are not imps
    int fighters(dk2::MyComputerPlayer *cp);

    // gold kept for paydays (flame:ai-wage-reserve x fighters), 0 = off
    uint32_t wageReserve(dk2::MyComputerPlayer *cp);
    // less gold than the reserve: skip room/portal planning, just mine
    bool goldEmergency(dk2::MyComputerPlayer *cp);
}

#endif //AI_FIXES_H
