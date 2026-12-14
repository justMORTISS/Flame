#include <dk2/MyComputerPlayer.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/utils/Pos2us.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <patches/logging.h>
#include <dk2/CWorld.h>
#include <dk2/entities/data/MyRoomDataObj.h>
#include <dk2_globals.h>
#include <patches/ai_fixes.h>
#include <patches/ai_debug_log.h>
#include <tools/flame_config.h>

flame_config::define_flame_option<bool> o_ai_mine_for_next_room(
        "flame:ai-mine-for-next-room", flame_config::OG_Config,
        "Skirmish/multiplayer AI keeps mining gold until it can afford the room it wants to build next\n"
        "(vanilla AI stops mining above a fixed amount, e.g. 9000, and can stall forever waiting\n"
        "for an expensive room such as the Temple).\n",
        true
);

flame_config::define_flame_option<bool> o_ai_gold_ignore_portals(
        "flame:ai-gold-ignore-portals", flame_config::OG_Config,
        "Skirmish/multiplayer AI looks for gold near its own rooms but not near claimed Portals\n"
        "(vanilla counts a claimed Portal in the map centre as part of the dungeon and sends imps\n"
        "to mine next to the enemies/heroes there).\n",
        true
);

flame_config::define_flame_option<bool> o_ai_smaller_room_when_poor(
        "flame:ai-smaller-room-when-poor", flame_config::OG_Config,
        "Skirmish/multiplayer AI that can't afford its next room for ~2 minutes builds a smaller one\n"
        "(at least 3x3) instead of waiting forever, e.g. for a 25-tile Temple (75000 gold).\n",
        true
);

flame_config::define_flame_option<int> o_ai_far_portal_min_fighters(
        "flame:ai-far-portal-min-fighters", flame_config::OG_Config,
        "Skirmish/multiplayer AI captures neutral Portals/rooms further than 20 tiles from its\n"
        "Dungeon Heart only with at least this many creatures (not counting imps). Until then it\n"
        "also mines only gold within 20 (else 30) tiles of its heart, unless it is low on gold.\n"
        "Vanilla digs to the nearest neutral Portal at any time, e.g. into the hero-guarded centre.\n"
        "0 = vanilla behaviour.\n",
        15
);

flame_config::define_flame_option<int> o_ai_wage_reserve(
        "flame:ai-wage-reserve", flame_config::OG_Config,
        "Skirmish/multiplayer AI keeps this much gold per creature (not counting imps) for paydays:\n"
        "it doesn't spend it on rooms, mines until it has it, and when it has less it stops planning\n"
        "rooms/portals and only mines (vanilla spends to 0 and lets creatures leave unpaid).\n"
        "0 = vanilla behaviour.\n",
        150
);

flame_config::define_flame_option<bool> o_ai_enlarge_when_idle(
        "flame:ai-enlarge-when-idle", flame_config::OG_Config,
        "Skirmish/multiplayer AI that has built every room it wants and has spare gold enlarges rooms\n"
        "(first the ones it had to build smaller, then Lair, Hatchery, Training, Library, Workshop)\n"
        "instead of sitting on its gold (vanilla then only retries capturing portals).\n",
        true
);

flame_config::define_flame_option<bool> o_ai_untag_stuck_gold(
        "flame:ai-untag-stuck-gold", flame_config::OG_Config,
        "Skirmish/multiplayer AI drops gold dig tasks nobody works on (e.g. unreachable tiles)\n"
        "after ~3 minutes without dungeon growth or gold income, skips that gold area for ~10 minutes\n"
        "and starts mining elsewhere.\n",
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

uint32_t patch::ai_fixes::wageReserve(dk2::MyComputerPlayer *cp) {
    int perCreature = *o_ai_wage_reserve;
    if (perCreature <= 0) return 0;
    return (uint32_t) fighters(cp) * (uint32_t) perCreature;
}

bool patch::ai_fixes::goldEmergency(dk2::MyComputerPlayer *cp) {
    uint32_t reserve = wageReserve(cp);
    if (reserve == 0) return false;
    dk2::CPlayer *pl = at<dk2::CPlayer *>(cp, 0xE);
    if (pl == nullptr) return false;
    return at<uint32_t>(pl, 0x7E) < reserve;
}

uint32_t patch::ai_fixes::mineGoldUntil(dk2::MyComputerPlayer *cp) {
    uint32_t threshold = at<uint16_t>(cp, 0x4AF);  // tendancyMoney
    uint32_t reserve = wageReserve(cp);
    if (!*o_ai_mine_for_next_room) return threshold + reserve;
    uint32_t tiles = at<uint8_t>(cp, 0x4BF);  // defaultRoomSize (tiles)
    if (tiles == 0) tiles = 9;
    uint32_t cur = roomCost(at<uint8_t>(cp, 0x98), tiles);   // currentRoomToBuild
    uint32_t next = roomCost(at<uint8_t>(cp, 0x99), tiles);  // nextRoomToBuild
    if (cur > threshold) threshold = cur;
    if (next > threshold) threshold = next;
    return threshold + reserve;
}

namespace {
    constexpr uint32_t TICKS_PER_MIN = 60 * 4;  // about 4 AI ticks per second
    constexpr uint32_t STUCK_TICKS = 3 * TICKS_PER_MIN;
    constexpr uint32_t POOR_TICKS = 2 * TICKS_PER_MIN;
    constexpr uint32_t BLACKLIST_TICKS = 10 * TICKS_PER_MIN;
    constexpr int BLACKLIST_RADIUS = 5;
    constexpr int BLACKLIST_SIZE = 8;
    constexpr uint8_t MIN_ROOM_TILES = 9;

    struct BadGold {
        uint16_t x = 0, y = 0;
        uint32_t untilTick = 0;
    };

    struct AiState {
        void *cp = nullptr;
        // stuck gold
        int digTasks = -1;
        int area = -1;
        uint32_t moneyLow = 0;
        uint32_t sinceTick = 0;
        uint16_t mineX = 0, mineY = 0;  // last gold area sent to mine
        BadGold bad[BLACKLIST_SIZE];
        // room too expensive
        uint8_t origRoomSize = 0;
        uint8_t shrunkRoom = 0;
        uint32_t poorSinceTick = 0;
        // hidden portals: (room, original next) pairs
        int hiddenCount = 0;
        uint8_t *hiddenNode[16];
        uint16_t hiddenNext[16];
        bool hiddenHead = false;
        uint16_t origHead = 0;
        // build area clamp while weak
        bool areaClamped = false;
        int32_t origArea[4];
        bool lastWeak = false;
        uint32_t moneyHidden = 0;
        bool lastEmergency = false;
        // rooms built smaller than the preset size (bit per room type) and enlargements done
        uint32_t shrunkTypes = 0;
        uint8_t enlarged[32] = {};
        int idlePlans = 0;  // planning calls in a row that picked no room to buy
    };
    AiState g_ai[16];

    uint32_t gameTick() { return dk2::g_pCWorld ? dk2::g_pCWorld->getGameTick() : 0; }

    dk2::CPlayer *cplayerOf(dk2::MyComputerPlayer *cp) { return at<dk2::CPlayer *>(cp, 0xE); }

    uint8_t pidOf(dk2::CPlayer *pl) { return at<uint8_t>(pl, 0x10FC); }

    AiState &stateOf(dk2::MyComputerPlayer *cp, dk2::CPlayer *pl) {
        AiState &st = g_ai[pidOf(pl) & 0xF];
        if (st.cp != cp) {
            st = AiState();
            st.cp = cp;
            st.origRoomSize = at<uint8_t>(cp, 0x4BF);  // defaultRoomSize from the AI preset
        }
        return st;
    }

    uint8_t *sceneObj(uint16_t idx) {
        if (idx == 0) return nullptr;
        return (uint8_t *) dk2::sceneObjects[idx];
    }

    // gold area slots: MyComputerPlayer+0x2E, 4 x {u16 x, u16 y, u32 amount}
    struct GoldSlot {
        uint16_t x, y;
        uint32_t amount;
    };
    GoldSlot *goldSlots(dk2::MyComputerPlayer *cp) { return (GoldSlot *) ((uint8_t *) cp + 0x2E); }

    bool isBad(AiState &st, uint16_t x, uint16_t y, uint32_t tick) {
        for (auto &b: st.bad) {
            if (b.untilTick == 0 || tick >= b.untilTick) continue;
            int dx = (int) x - b.x, dy = (int) y - b.y;
            if (dx * dx + dy * dy <= BLACKLIST_RADIUS * BLACKLIST_RADIUS) return true;
        }
        return false;
    }

    void markBad(AiState &st, uint16_t x, uint16_t y, uint32_t tick) {
        BadGold *slot = &st.bad[0];
        for (auto &b: st.bad) {
            if (b.untilTick == 0 || tick >= b.untilTick) { slot = &b; break; }
            if (b.untilTick < slot->untilTick) slot = &b;
        }
        slot->x = x;
        slot->y = y;
        slot->untilTick = tick + BLACKLIST_TICKS;
    }

    constexpr int NEAR_HEART_TILES = 20;
    constexpr int MID_HEART_TILES = 30;

    int heartDist2(dk2::CPlayer *pl, uint16_t x, uint16_t y) {
        dk2::Pos2us *heart = pl->getDungeonHeartPosition();
        if (heart == nullptr) return 0;
        int dx = (int) x - heart->x, dy = (int) y - heart->y;
        return dx * dx + dy * dy;
    }

    bool isWeak(dk2::MyComputerPlayer *cp) {
        int minFighters = *o_ai_far_portal_min_fighters;
        if (minFighters <= 0) return false;
        return patch::ai_fixes::fighters(cp) < minFighters;
    }

    // drop gold areas that already failed; a weak AI also keeps only gold near its heart
    // (20 tiles, else 30 tiles, else nothing - unless it has less than two wage reserves, then anything)
    void filterGold(dk2::MyComputerPlayer *cp, AiState &st) {
        uint32_t tick = gameTick();
        GoldSlot *g = goldSlots(cp);
        GoldSlot kept[4] = {};
        int n = 0;
        bool changed = false;
        for (int i = 0; i < 4; ++i) {
            if (g[i].amount == 0) continue;
            if (*o_ai_untag_stuck_gold && isBad(st, g[i].x, g[i].y, tick)) { changed = true; continue; }
            kept[n++] = g[i];
        }
        dk2::CPlayer *pl = at<dk2::CPlayer *>(cp, 0xE);
        if (pl != nullptr && n > 0 && isWeak(cp)) {
            const int radii[2] = {NEAR_HEART_TILES, MID_HEART_TILES};
            bool done = false;
            for (int r: radii) {
                GoldSlot inRange[4] = {};
                int m = 0;
                for (int i = 0; i < n; ++i) {
                    if (heartDist2(pl, kept[i].x, kept[i].y) <= r * r) inRange[m++] = kept[i];
                }
                if (m > 0) {
                    if (m != n) changed = true;
                    for (int i = 0; i < 4; ++i) kept[i] = inRange[i];
                    n = m;
                    done = true;
                    break;
                }
            }
            uint32_t money = at<uint32_t>(pl, 0x7E);
            bool lowGold = money < 2 * patch::ai_fixes::wageReserve(cp);  // under two paydays: go for far gold
            if (!done && !lowGold) {
                // only far gold left and money is fine: wait for an army instead of digging into enemies
                for (auto &k: kept) k = GoldSlot{};
                n = 0;
                changed = true;
            }
        }
        if (!changed) return;
        for (int i = 0; i < 4; ++i) g[i] = kept[i];
        if (at<uint8_t>(cp, 0x9A) >= 4 || g[at<uint8_t>(cp, 0x9A)].amount == 0) at<uint8_t>(cp, 0x9A) = 0;
    }
}

void patch::ai_fixes::beginGoldSearch(dk2::MyComputerPlayer *cp) {
    dk2::CPlayer *pl = cplayerOf(cp);
    if (pl == nullptr) return;
    AiState &st = stateOf(cp, pl);
    st.hiddenCount = 0;
    st.hiddenHead = false;
    filterGold(cp, st);
    // remember the gold area the AI is about to send imps to (if it decides to mine)
    {
        GoldSlot *g = goldSlots(cp);
        uint8_t idx = at<uint8_t>(cp, 0x9A);
        if (idx < 4 && g[idx].amount != 0) {
            st.mineX = g[idx].x;
            st.mineY = g[idx].y;
        }
    }
    if (!*o_ai_gold_ignore_portals) return;
    // player's room list: CPlayer+0x36 head index, CRoom+8 next index, CRoom+0x18 room type
    uint16_t &head = at<uint16_t>(pl, 0x36);
    uint8_t *prev = nullptr;
    uint16_t idx = head;
    int guard = 0;
    int nonPortal = 0;
    for (uint16_t i = head; i != 0 && guard < 4096; ++guard) {
        uint8_t *room = sceneObj(i);
        if (room == nullptr) break;
        if ((at<uint8_t>(room, 0x18) & 0x7F) != ROOM_PORTAL) nonPortal++;
        i = at<uint16_t>(room, 8);
    }
    if (nonPortal == 0) return;  // keep vanilla behaviour if only portals are owned
    guard = 0;
    while (idx != 0 && guard < 4096) {
        ++guard;
        uint8_t *room = sceneObj(idx);
        if (room == nullptr) break;
        uint16_t next = at<uint16_t>(room, 8);
        if ((at<uint8_t>(room, 0x18) & 0x7F) == ROOM_PORTAL) {
            if (prev == nullptr) {
                if (!st.hiddenHead) {
                    st.hiddenHead = true;
                    st.origHead = head;
                }
                head = next;
            } else if (st.hiddenCount < 16) {
                st.hiddenNode[st.hiddenCount] = prev;
                st.hiddenNext[st.hiddenCount] = at<uint16_t>(prev, 8);
                st.hiddenCount++;
                at<uint16_t>(prev, 8) = next;
            } else {
                break;
            }
        } else {
            prev = room;
        }
        idx = next;
    }
}

void patch::ai_fixes::endGoldSearch(dk2::MyComputerPlayer *cp) {
    dk2::CPlayer *pl = cplayerOf(cp);
    if (pl == nullptr) return;
    AiState &st = stateOf(cp, pl);
    // restore in reverse order
    for (int i = st.hiddenCount - 1; i >= 0; --i) at<uint16_t>(st.hiddenNode[i], 8) = st.hiddenNext[i];
    st.hiddenCount = 0;
    if (st.hiddenHead) at<uint16_t>(pl, 0x36) = st.origHead;
    st.hiddenHead = false;
    filterGold(cp, st);
}

namespace {
    void tickStuckGold(dk2::MyComputerPlayer *cp, dk2::CPlayer *pl, AiState &st, uint32_t tick) {
        if (!*o_ai_untag_stuck_gold) return;
        if (pl->taskStack == nullptr) return;
        int digTasks = (int) pl->taskStack->numberInTaskList[2];
        int area = at<int32_t>(pl, 0xB3F);
        uint32_t money = at<uint32_t>(pl, 0x7E);
        if (money < st.moneyLow) st.moneyLow = money;  // wages: count income from the lowest point
        bool progress = area > st.area + 2 || money >= st.moneyLow + 1000;
        if (digTasks == 0 || progress || tick < st.sinceTick) {
            st.digTasks = digTasks;
            st.area = area;
            st.moneyLow = money;
            st.sinceTick = tick;
            return;
        }
        if (tick - st.sinceTick < STUCK_TICKS) return;
        uint8_t pid = pidOf(pl);
        if (st.mineX || st.mineY) markBad(st, st.mineX, st.mineY, tick);
        // let the vanilla untag routine in MyComputerPlayer::tick drop all gold dig tasks
        cp->untagGoldCounter = 1;
        patch::log::dbg("(ai fix) player %d: %d stuck gold dig tasks dropped", pid, digTasks);
        patch::ai_debug_log::event("p%d stuck gold: dropped %d dig tasks, skip gold near (%d,%d) for 10 min",
                                   pid, digTasks, st.mineX, st.mineY);
        filterGold(cp, st);
        st.sinceTick = tick;
        st.area = area;
        st.moneyLow = money;
    }

    void tickRoomTooExpensive(dk2::MyComputerPlayer *cp, dk2::CPlayer *pl, AiState &st, uint32_t tick) {
        if (!*o_ai_smaller_room_when_poor) return;
        uint8_t &size = at<uint8_t>(cp, 0x4BF);
        uint8_t room = at<uint8_t>(cp, 0x98) & 0x7F;  // currentRoomToBuild
        if (room == 0 || room == ROOM_PORTAL || room == ROOM_HEART || room == 0x19 || room == 0x65) {
            return;  // not a room to buy: don't count, don't reset
        }
        if (st.shrunkRoom != 0 && room != st.shrunkRoom) {
            // the AI moved on to another room: back to the preset size
            size = st.origRoomSize;
            st.shrunkRoom = 0;
            st.poorSinceTick = tick;
        }
        uint32_t perTile = roomCost(room, 1);
        uint32_t money = at<uint32_t>(pl, 0x7E);
        uint32_t reserve = patch::ai_fixes::wageReserve(cp);
        money = money > reserve ? money - reserve : 0;
        if (perTile == 0 || money >= perTile * size || tick < st.poorSinceTick) {
            st.poorSinceTick = tick;
            return;
        }
        if (tick - st.poorSinceTick < POOR_TICKS) return;
        uint32_t can = money / perTile;
        if (can >= MIN_ROOM_TILES && can < size) {
            patch::ai_debug_log::event("p%d room %d too expensive (%u x %u, has %u): building %u tiles",
                                       pidOf(pl), room, perTile, size, money, can);
            size = (uint8_t) can;
            st.shrunkRoom = room;
            st.shrunkTypes |= 1u << (room & 0x1F);
        }
        st.poorSinceTick = tick;
    }
}

void patch::ai_fixes::onTick(dk2::MyComputerPlayer *cp) {
    if (dk2::g_pCWorld == nullptr) return;
    dk2::CPlayer *pl = cplayerOf(cp);
    if (pl == nullptr) return;
    AiState &st = stateOf(cp, pl);
    uint32_t tick = gameTick();
    tickStuckGold(cp, pl, st, tick);
    tickRoomTooExpensive(cp, pl, st, tick);
    bool emergency = goldEmergency(cp);
    if (emergency != st.lastEmergency) {
        st.lastEmergency = emergency;
        patch::ai_debug_log::event(emergency ? "p%d low gold (%u < reserve %u): mining only"
                                             : "p%d gold ok again (%u >= reserve %u)",
                                   pidOf(pl), at<uint32_t>(pl, 0x7E), wageReserve(cp));
    }
}

int patch::ai_fixes::fighters(dk2::MyComputerPlayer *cp) {
    dk2::CPlayer *pl = cplayerOf(cp);
    if (pl == nullptr) return 0;
    int all = pl->totalNumberOfOwnedThings[0];
    int imps = pl->GetNumberOfCreaturesOfType(1u);
    return all > imps ? all - imps : 0;
}

void patch::ai_fixes::beginRoomPlanning(dk2::MyComputerPlayer *cp) {
    beginGoldSearch(cp);
    dk2::CPlayer *pl = cplayerOf(cp);
    if (pl == nullptr) return;
    AiState &st = stateOf(cp, pl);
    st.areaClamped = false;
    // the wage reserve is not for rooms: hide it from the "can I afford this room" check
    {
        uint32_t &money = at<uint32_t>(pl, 0x7E);
        uint32_t reserve = wageReserve(cp);
        st.moneyHidden = reserve < money ? reserve : money;
        money -= st.moneyHidden;
    }
    int minFighters = *o_ai_far_portal_min_fighters;
    if (minFighters <= 0) return;
    int f = fighters(cp);
    bool weak = f < minFighters;
    if (weak != st.lastWeak) {
        st.lastWeak = weak;
        patch::ai_debug_log::event(weak ? "p%d weak (%d fighters): only near neutral portals/rooms"
                                        : "p%d strong (%d fighters): may capture far neutral portals/rooms",
                                   pidOf(pl), f);
    }
    if (!weak) return;
    dk2::Pos2us *heart = pl->getDungeonHeartPosition();
    if (heart == nullptr) return;
    // build area AABB: +0x12 minX, +0x16 minY, +0x1A maxX, +0x1E maxY (only used here for neutral rooms)
    int32_t *area = &at<int32_t>(cp, 0x12);
    for (int i = 0; i < 4; ++i) st.origArea[i] = area[i];
    int hx = heart->x, hy = heart->y;
    if (hx - NEAR_HEART_TILES > area[0]) area[0] = hx - NEAR_HEART_TILES;
    if (hy - NEAR_HEART_TILES > area[1]) area[1] = hy - NEAR_HEART_TILES;
    if (hx + NEAR_HEART_TILES < area[2]) area[2] = hx + NEAR_HEART_TILES;
    if (hy + NEAR_HEART_TILES < area[3]) area[3] = hy + NEAR_HEART_TILES;
    st.areaClamped = true;
}

namespace {
    bool isBuyableRoom(uint8_t room) {
        return room != 0 && room != ROOM_PORTAL && room != ROOM_HEART && room != 0x19 && room != 0x65;
    }

    // The planning call may have switched to another room while defaultRoomSize was still shrunk for
    // the previous one: the "can I afford it" check then used the small size, but the build (next
    // ticks) would use the restored full size and buy tiles until the money runs out, leaving holes.
    // Size the newly chosen room right away.
    void fixSizeForChosenRoom(dk2::MyComputerPlayer *cp, dk2::CPlayer *pl, AiState &st) {
        if (!*o_ai_smaller_room_when_poor) return;
        uint8_t room = at<uint8_t>(cp, 0x98) & 0x7F;
        if (!isBuyableRoom(room)) return;
        if (st.shrunkRoom == 0 || st.shrunkRoom == room) return;
        uint8_t &size = at<uint8_t>(cp, 0x4BF);
        size = st.origRoomSize;
        st.shrunkRoom = 0;
        uint32_t perTile = roomCost(room, 1);
        if (perTile == 0) return;
        uint32_t money = at<uint32_t>(pl, 0x7E);
        uint32_t reserve = patch::ai_fixes::wageReserve(cp);
        money = money > reserve ? money - reserve : 0;
        uint32_t can = money / perTile;
        if (can >= size) return;
        if (can < MIN_ROOM_TILES) can = MIN_ROOM_TILES;  // can't afford even 3x3: vanilla will go mining
        size = (uint8_t) can;
        st.shrunkRoom = room;
        st.shrunkTypes |= 1u << (room & 0x1F);
        st.poorSinceTick = gameTick();
        patch::ai_debug_log::event("p%d switched to room %d: sized %u tiles for its gold", pidOf(pl), room, can);
    }

    // Every wanted room exists (vanilla then just keeps retrying portals): queue an enlargement.
    void queueEnlargement(dk2::MyComputerPlayer *cp, dk2::CPlayer *pl, AiState &st) {
        if (!*o_ai_enlarge_when_idle) return;
        uint32_t &flags = at<uint32_t>(cp, 0);
        uint8_t cur = at<uint8_t>(cp, 0x98) & 0x7F;
        // vanilla alternates "next room" and "portal"; with nothing left to build it's portal every time
        if (isBuyableRoom(cur)) { st.idlePlans = 0; return; }
        if (cur != ROOM_PORTAL) return;
        if (++st.idlePlans < 4) return;
        if ((flags & 0x10) != 0) return;  // a next room is already queued
        uint32_t money = at<uint32_t>(pl, 0x7E);
        uint32_t reserve = patch::ai_fixes::wageReserve(cp);
        uint8_t size = st.origRoomSize ? st.origRoomSize : at<uint8_t>(cp, 0x4BF);
        static const uint8_t general[] = {2, 4, 7, 6, 10};  // Lair, Hatchery, Training, Library, Workshop
        uint8_t pick = 0;
        for (uint8_t t = 1; t < 32 && !pick; ++t) {  // rooms that had to be built smaller first
            if ((st.shrunkTypes & (1u << t)) == 0 || st.enlarged[t] >= 1) continue;
            uint32_t perTile = roomCost(t, 1);
            if (perTile && money >= perTile * size + reserve) pick = t;
        }
        for (uint8_t t: general) {
            if (pick) break;
            if (st.enlarged[t] >= 2) continue;
            uint32_t perTile = roomCost(t, 1);
            if (perTile && money >= perTile * size + reserve) pick = t;
        }
        if (!pick) return;
        st.enlarged[pick]++;
        st.idlePlans = 0;
        at<uint8_t>(cp, 0x99) = pick | 0x80;  // vanilla "enlarge existing room of this type"
        flags |= 0x10;
        patch::ai_debug_log::event("p%d idle with %u gold: enlarging room %d", pidOf(pl), money, pick);
    }
}

void patch::ai_fixes::endRoomPlanning(dk2::MyComputerPlayer *cp) {
    dk2::CPlayer *pl = cplayerOf(cp);
    if (pl != nullptr) {
        AiState &st = stateOf(cp, pl);
        at<uint32_t>(pl, 0x7E) += st.moneyHidden;  // add back (relative, in case money changed meanwhile)
        st.moneyHidden = 0;
        if (st.areaClamped) {
            int32_t *area = &at<int32_t>(cp, 0x12);
            for (int i = 0; i < 4; ++i) area[i] = st.origArea[i];
            st.areaClamped = false;
        }
        fixSizeForChosenRoom(cp, pl, st);
        queueEnlargement(cp, pl, st);
    }
    endGoldSearch(cp);
}
