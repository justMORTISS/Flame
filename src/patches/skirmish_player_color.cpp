#include <dk2/components/CFrontEndComponent.h>
#include <dk2/MyPlayerConfig.h>
#include <dk2_functions.h>
#include <dk2_globals.h>
#include <patches/skirmish_player_color.h>
#include <patches/logging.h>
#include <tools/flame_config.h>

#include <cstring>

flame_config::define_flame_option<int> o_skirmish_player_slot(
        "flame:skirmish-player-slot", flame_config::OG_Config,
        "Keeper slot (colour) the human plays in skirmish.\n"
        "1 - first keeper (red, original behaviour), 2 - second keeper, 3 - third keeper, 4 - fourth keeper\n"
        "The player in the selected slot (AI or empty) is moved to the first slot.\n"
        "Ignored when the map has fewer keepers than the selected slot.\n",
        1
);

namespace {

    constexpr int FIRST_KEEPER_PLAYER_ID = 3;  // player ids: 1 - good, 2 - neutral, 3.. - keepers
    constexpr int MAX_SLOTS = 8;

    void swapSlots(int a, int b) {
        dk2::MyPlayerConfig tmp;
        memcpy(&tmp, &dk2::g_MyPlayerConfig_instance_arr[a], sizeof(tmp));
        memcpy(&dk2::g_MyPlayerConfig_instance_arr[a], &dk2::g_MyPlayerConfig_instance_arr[b], sizeof(tmp));
        memcpy(&dk2::g_MyPlayerConfig_instance_arr[b], &tmp, sizeof(tmp));
        // relations are indexed by slot too: swap columns
        for (int i = 0; i < MAX_SLOTS; ++i) {
            dk2::MyPlayerConfig &cfg = dk2::g_MyPlayerConfig_instance_arr[i];
            char r1 = cfg._relations1[a];
            cfg._relations1[a] = cfg._relations1[b];
            cfg._relations1[b] = r1;
            char r2 = cfg._relations2[a];
            cfg._relations2[a] = cfg._relations2[b];
            cfg._relations2[b] = r2;
        }
    }

}

int patch::skirmish_player_color::applyBeforeSkirmishStart(dk2::CFrontEndComponent *comp) {
    int wanted = *o_skirmish_player_slot;
    if (wanted <= 1) return FIRST_KEEPER_PLAYER_ID;

    int targetSlot = wanted - 1;
    int mapKeepers = (comp->b4_mapPlayersCount_goldDencity_loseHeartType >> 4) & 0xF;
    if (targetSlot >= mapKeepers || targetSlot >= 7) {
        patch::log::dbg("(skirmish player slot) map has %d keepers, slot %d ignored", mapKeepers, wanted);
        return FIRST_KEEPER_PLAYER_ID;
    }

    // human is always placed in slot 0 by the original skirmish lobby
    char humanType = dk2::g_MyPlayerConfig_instance_arr[0].flags & 7;
    if (humanType != 2 && humanType != 3) {
        patch::log::dbg("(skirmish player slot) slot 0 is not human (type %d), slot %d ignored", humanType, wanted);
        return FIRST_KEEPER_PLAYER_ID;
    }

    swapSlots(0, targetSlot);
    patch::log::dbg("(skirmish player slot) human moved to slot %d", wanted);
    return FIRST_KEEPER_PLAYER_ID + targetSlot;
}
