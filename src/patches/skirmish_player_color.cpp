#include <dk2/components/CFrontEndComponent.h>
#include <dk2/MyPlayerConfig.h>
#include <dk2_functions.h>
#include <dk2_globals.h>
#include <patches/skirmish_player_color.h>
#include <patches/logging.h>
#include <tools/flame_config.h>

#include <cstdint>
#include <cstring>
#include <Windows.h>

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

    // sub_50C800 (world players init for skirmish/multiplayer) skips AI init for player id <= 3:
    //   0050CB97 cmp al, 3 ; 0050CB99 jb ; 0050CB9B jbe
    // so the red keeper can never be an AI. Removing the "jbe" lets player 3 read its own
    // aiType entry (255 = human, 9 = no player), the same as every other keeper.
    constexpr uintptr_t RED_AI_SKIP_JBE_VA = 0x0050CB9B;
    const uint8_t RED_AI_ORIGINAL[] = {0x3C, 0x03, 0x72, 0x4A, 0x76, 0x48};

    void setRedAiAllowed(bool allowed) {
        uintptr_t base = (uintptr_t) GetModuleHandleA(NULL);
        uint8_t *cmp = (uint8_t *) (base + (RED_AI_SKIP_JBE_VA - 4 - 0x00400000));
        uint8_t *jbe = cmp + 4;
        if (memcmp(cmp, RED_AI_ORIGINAL, 4) != 0) {
            patch::log::err("(skirmish player slot) unexpected code at red AI check, red AI patch skipped");
            return;
        }
        uint8_t wanted[2] = {0x76, 0x48};
        if (allowed) wanted[0] = wanted[1] = 0x90;  // nop nop
        if (jbe[0] == wanted[0] && jbe[1] == wanted[1]) return;
        bool known = (jbe[0] == 0x76 && jbe[1] == 0x48) || (jbe[0] == 0x90 && jbe[1] == 0x90);
        if (!known) {
            patch::log::err("(skirmish player slot) unexpected code at red AI check, red AI patch skipped");
            return;
        }
        DWORD oldProtect;
        if (!VirtualProtect(jbe, 2, PAGE_EXECUTE_READWRITE, &oldProtect)) return;
        jbe[0] = wanted[0];
        jbe[1] = wanted[1];
        VirtualProtect(jbe, 2, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), jbe, 2);
        patch::log::dbg("(skirmish player slot) red AI %s", allowed ? "allowed" : "original");
    }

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
    setRedAiAllowed(false);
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
    setRedAiAllowed(true);
    patch::log::dbg("(skirmish player slot) human moved to slot %d", wanted);
    return FIRST_KEEPER_PLAYER_ID + targetSlot;
}
