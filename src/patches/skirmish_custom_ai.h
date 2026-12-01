#ifndef SKIRMISH_CUSTOM_AI_H
#define SKIRMISH_CUSTOM_AI_H

#include <cstdint>

namespace patch::skirmish_custom_ai {

    // AI type id used in the skirmish lobby (g_MyPlayerConfig.name_or_aiId) for the custom AI.
    // Original types are 0..8.
    constexpr uint32_t MENU_ID = 9;
    // AI type id passed to the game (gameCfg.aiType). 9 already means "no player" there.
    constexpr uint32_t GAME_ID = 10;

    // Translate lobby AI type to gameCfg.aiType value.
    uint32_t toGameAiType(uint32_t lobbyAiType);

}

#endif //SKIRMISH_CUSTOM_AI_H
