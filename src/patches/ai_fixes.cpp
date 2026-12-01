#include <dk2/MyComputerPlayer.h>
#include <dk2/CWorld.h>
#include <dk2/entities/data/MyRoomDataObj.h>
#include <dk2_globals.h>
#include <patches/ai_fixes.h>
#include <tools/flame_config.h>

flame_config::define_flame_option<bool> o_ai_mine_for_next_room(
        "flame:ai-mine-for-next-room", flame_config::OG_Config,
        "Skirmish/multiplayer AI keeps mining gold until it can afford the room it wants to build next\n"
        "(vanilla AI stops mining above a fixed amount, e.g. 9000, and can stall forever waiting\n"
        "for an expensive room such as the Temple).\n",
        true
);

namespace {
    template<typename T>
    T &at(void *obj, uint32_t offs) { return *(T *) ((uint8_t *) obj + offs); }

    constexpr uint8_t ROOM_PORTAL = 3;
    constexpr uint8_t ROOM_HEART = 5;

    uint32_t roomCost(uint8_t roomType, uint32_t tiles) {
        roomType &= 0x7F;
        if (roomType == 0 || roomType == ROOM_PORTAL || roomType == ROOM_HEART) return 0;
        if (dk2::g_pCWorld == nullptr) return 0;
        dk2::MyRoomDataObj *data = dk2::g_pCWorld->v_f98_50D0B0_getMyRoomDataObj(roomType);
        if (data == nullptr) return 0;
        return (uint32_t) data->moneyCost * tiles;
    }
}

uint32_t patch::ai_fixes::mineGoldUntil(dk2::MyComputerPlayer *cp) {
    uint32_t threshold = at<uint16_t>(cp, 0x4AF);  // tendancyMoney
    if (!*o_ai_mine_for_next_room) return threshold;
    uint32_t tiles = at<uint8_t>(cp, 0x4BF);  // defaultRoomSize (tiles)
    if (tiles == 0) tiles = 9;
    uint32_t cur = roomCost(at<uint8_t>(cp, 0x98), tiles);   // currentRoomToBuild
    uint32_t next = roomCost(at<uint8_t>(cp, 0x99), tiles);  // nextRoomToBuild
    if (cur > threshold) threshold = cur;
    if (next > threshold) threshold = next;
    return threshold;
}
