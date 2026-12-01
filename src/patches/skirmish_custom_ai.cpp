// Custom skirmish AI type ("Arcymistrz"): a 10th AI type in the skirmish lobby.
// It starts from the original "Mistrz" (Master Keeper, type 0) preset and overrides
// selected MyComputerPlayer parameters right after the preset is applied.
#include <dk2/MyComputerPlayer.h>
#include <dk2/MyPlayerConfig.h>
#include <dk2/components/CFrontEndComponent.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/CWorld.h>
#include <dk2/world/CMap.h>
#include <dk2/gui/CWindow.h>
#include <dk2/button/CButton.h>
#include <dk2/text/textmap/MyMbStringList.h>
#include <dk2_functions.h>
#include <dk2_globals.h>
#include <patches/logging.h>
#include <patches/skirmish_custom_ai.h>
#include <patches/ai_debug_log.h>
#include <tools/flame_config.h>

#include <cstring>

flame_config::define_flame_option<bool> o_custom_ai(
        "flame:skirmish-custom-ai", flame_config::OG_Config,
        "Adds an extra AI type (Arcymistrz) to the skirmish lobby AI type button.\n"
        "Based on Mistrz (Master Keeper) with more imps, earlier and more frequent attacks.\n",
        true
);

flame_config::define_flame_option<bool> o_ai_whole_map_area(
        "flame:skirmish-ai-whole-map-build-area", flame_config::OG_Config,
        "Skirmish/multiplayer AI keepers without a build area from the map\n"
        "(the usual case on skirmish maps) get the whole map as build area.\n",
        true
);

namespace {

    constexpr uint32_t BASE_AI_TYPE = 0;  // Mistrz / Master Keeper
    constexpr int AI_TYPE_BUTTON_ID = 681;
    constexpr int ORIGINAL_AI_TYPES = 9;
    constexpr int SKIRMISH_TABLE_TY = 7;
    const wchar_t *CUSTOM_AI_NAME = L"Arcymistrz";

    // values written to MyComputerPlayer after the base preset (Mistrz values in comments)
    struct CustomAiValues {
        uint8_t maximumImps = 30;            // 20
        uint8_t tilesPerImpRatio = 12;       // 15
        uint16_t bAThreatSuperiority = 120;  // 125
        uint8_t waitBeforeAttackingAgain = 75;  // 90
        uint8_t bARetreatHealth = 20;        // 10
        uint8_t imprisonPercentage = 15;     // 5
    } g_custom;

    // button f34 values written by the original handlers for the new AI type
    const int LEFT_CLICK_BTN_VAL[ORIGINAL_AI_TYPES] = {8, 6, 7, 5, 4, 3, 2, 1, 0};
    const int RIGHT_CLICK_BTN_VAL[ORIGINAL_AI_TYPES] = {7, 6, 5, 4, 3, 2, 1, 0, 8};

    // g_Obj66F168_arr has 9 entries (ai type name string ids). The lobby reads entry [9]
    // for the custom type, so the string id found there is answered with the custom name.
    uint32_t customNameStrId() {
        // 8-byte entries, string id first
        return *(uint32_t *) ((uint8_t *) &dk2::g_Obj66F168_arr[0] + patch::skirmish_custom_ai::MENU_ID * 8);
    }

    template<typename T>
    T &at(void *obj, uint32_t offs) { return *(T *) ((uint8_t *) obj + offs); }

    uint8_t *customNameMb() {
        static uint8_t buf[64] = {0};
        static bool ready = false;
        if (!ready) {
            if (!dk2::UniToMb_convert((wchar_t *) CUSTOM_AI_NAME, buf, sizeof(buf))) {
                strcpy((char *) buf, "?");
            }
            ready = true;
        }
        return buf;
    }

    int changeAiType(dk2::CFrontEndComponent *comp, bool forward) {
        // same as the original handlers: comp+0x477 = list item -> player slot, comp+0x5AAC = slots count
        int8_t *listItemToSlot = &at<int8_t>(comp, 0x477);
        memset(listItemToSlot, -1, 8);
        int listIdx = 0;
        uint8_t slotsCount = at<uint8_t>(comp, 0x5AAC);
        for (int slot = 0; slot < slotsCount; ++slot) {
            if ((dk2::g_MyPlayerConfig_instance_arr[slot].flags & 7) == 0) continue;
            listItemToSlot[listIdx++] = (int8_t) slot;
        }
        int item = dk2::g_listItemNum;
        if (item < 0 || item >= 8) return 0;
        int slot = listItemToSlot[item];
        if (slot < 0) return 0;

        dk2::CWindow *win = comp->getCurrentWindow();
        if (win == nullptr) return 0;
        dk2::CButton *btn = comp->findBtnBySomeId(AI_TYPE_BUTTON_ID, at<int>(win, 0x44));
        if (btn == nullptr) return 0;

        dk2::MyPlayerConfig &cfg = dk2::g_MyPlayerConfig_instance_arr[slot];
        if ((cfg.flags & 7) != 1) return 0;  // not an AI player
        uint32_t &aiType = *(uint32_t *) cfg.name_or_aiId;

        bool withCustom = *o_custom_ai && comp->_tableTy == SKIRMISH_TABLE_TY;
        int count = withCustom ? ORIGINAL_AI_TYPES + 1 : ORIGINAL_AI_TYPES;
        if (aiType >= (uint32_t) count) {
            if (aiType == patch::skirmish_custom_ai::MENU_ID) aiType = BASE_AI_TYPE;  // custom type in multiplayer lobby
            else return 0;
        }
        uint32_t next = forward ? (aiType + 1) % count : (aiType + count - 1) % count;
        aiType = next;
        const int *btnVals = forward ? LEFT_CLICK_BTN_VAL : RIGHT_CLICK_BTN_VAL;
        at<int>(btn, 0x34) = next < ORIGINAL_AI_TYPES ? btnVals[next] : btnVals[BASE_AI_TYPE];
        return 0;
    }

    // MyComputerPlayer+0x12 = build area (minX, minY, maxX, maxY), loaded only from the map's
    // computer player data (init_4F8750). Skirmish maps don't mark keepers as AI, so skirmish bots
    // start with an empty area. Option: give them the whole map instead.
    void ensureBuildArea(dk2::MyComputerPlayer *cp) {
        if (!*o_ai_whole_map_area) return;
        int32_t *area = &at<int32_t>(cp, 0x12);
        if (area[0] != 0 || area[1] != 0 || area[2] != 0 || area[3] != 0) return;
        if (dk2::g_CWorld_ptr == nullptr) return;
        int w = dk2::g_CWorld_ptr->cmap.width;
        int h = dk2::g_CWorld_ptr->cmap.height;
        if (w <= 0 || h <= 0) return;
        area[0] = 0;
        area[1] = 0;
        area[2] = w - 1;
        area[3] = h - 1;
    }

    void applyCustomValues(dk2::MyComputerPlayer *cp) {
        // offsets verified against MyComputerPlayer::setAiLevel (004F8C60)
        at<uint8_t>(cp, 0x4C1) = g_custom.maximumImps;
        at<uint8_t>(cp, 0x4C2) = g_custom.tilesPerImpRatio;
        at<uint16_t>(cp, 0x4DA) = g_custom.bAThreatSuperiority;
        at<uint8_t>(cp, 0x4EE) = g_custom.waitBeforeAttackingAgain;
        at<uint8_t>(cp, 0x4C4) = g_custom.bARetreatHealth;
        at<uint8_t>(cp, 0x4C3) = g_custom.imprisonPercentage;
    }

}

uint32_t patch::skirmish_custom_ai::toGameAiType(uint32_t lobbyAiType) {
    if (lobbyAiType == MENU_ID) return GAME_ID;
    return lobbyAiType;
}

// --- replaced original functions ---

uint8_t *__cdecl dk2::MyMbStringList_idx1091_getMbString(uint32_t strId) {
    if (strId == customNameStrId() && strId > 0xFFFF) {
        return customNameMb();
    }
    return (uint8_t *) g_pMyMbStringList_idx1091->getString(strId);
}

int __cdecl dk2::Button_changeAiType_leftClick(int, int, CFrontEndComponent *comp) {
    return changeAiType(comp, true);
}

int __cdecl dk2::Button_changeAiType_rightClick(int, int, CFrontEndComponent *comp) {
    return changeAiType(comp, false);
}

int dk2::CPlayer::setAiLevel(int aiType) {
    MyComputerPlayer *cp = at<MyComputerPlayer *>(this, 0x1101);
    if (cp == nullptr) return 0;
    bool custom = aiType == (int) patch::skirmish_custom_ai::GAME_ID;
    cp->setAiLevel(custom ? (int) BASE_AI_TYPE : aiType);
    ensureBuildArea(cp);
    patch::ai_debug_log::onAiLevelSet(cp, aiType);
    if (custom) {
        applyCustomValues(cp);
        patch::log::dbg("(custom ai) Arcymistrz applied");
    }
    return 1;
}
