#include <dk2/MyComputerPlayer.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <patches/logging.h>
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

flame_config::define_flame_option<bool> o_ai_untag_stuck_gold(
        "flame:ai-untag-stuck-gold", flame_config::OG_Config,
        "Skirmish/multiplayer AI drops gold dig tasks nobody works on (e.g. unreachable tiles)\n"
        "after ~3 minutes without dungeon growth, so it can start mining elsewhere.\n",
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

namespace {
    struct StuckState {
        void *cp = nullptr;
        int digTasks = -1;
        int area = -1;
        uint32_t sinceTick = 0;
    };
    StuckState g_stuck[16];
    constexpr uint32_t STUCK_TICKS = 3 * 60 * 4;  // ~3 min (about 4 AI ticks per second)
}

void patch::ai_fixes::onTick(dk2::MyComputerPlayer *cp) {
    if (!*o_ai_untag_stuck_gold) return;
    if (dk2::g_pCWorld == nullptr) return;
    dk2::CPlayer *pl = at<dk2::CPlayer *>(cp, 0xE);
    if (pl == nullptr || pl->taskStack == nullptr) return;
    uint8_t pid = at<uint8_t>(pl, 0x10FC);
    StuckState &st = g_stuck[pid & 0xF];
    uint32_t tick = dk2::g_pCWorld->getGameTick();
    int digTasks = (int) pl->taskStack->numberInTaskList[2];
    int area = at<int32_t>(pl, 0xB3F);
    if (st.cp != cp || digTasks == 0 || digTasks != st.digTasks || area > st.area + 2 || tick < st.sinceTick) {
        st.cp = cp;
        st.digTasks = digTasks;
        st.area = area;
        st.sinceTick = tick;
        return;
    }
    if (tick - st.sinceTick < STUCK_TICKS) return;
    // let the vanilla untag routine in MyComputerPlayer::tick drop all gold dig tasks
    cp->untagGoldCounter = 1;
    patch::log::dbg("(ai fix) player %d: %d stuck gold dig tasks dropped", pid, digTasks);
    st.sinceTick = tick;
    st.digTasks = -1;
}
