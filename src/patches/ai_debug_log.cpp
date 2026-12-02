// Diagnostic log of skirmish AI state, written to flame\ai_debug.log in the game folder.
#include <dk2/MyComputerPlayer.h>
#include <dk2/entities/CPlayer.h>
#include <dk2/entities/player/MyTaskStack.h>
#include <dk2/CWorld.h>
#include <dk2_globals.h>
#include <patches/ai_debug_log.h>
#include <patches/ai_fixes.h>
#include <tools/flame_config.h>

#include <cstdio>
#include <cstdint>
#include <cstdarg>

flame_config::define_flame_option<bool> o_ai_debug_log(
        "flame:ai-debug-log", flame_config::OG_Config,
        "Write skirmish AI state to flame\\ai_debug.log (diagnostics).\n",
        true
);

namespace {
    template<typename T>
    T &at(void *obj, uint32_t offs) { return *(T *) ((uint8_t *) obj + offs); }

    FILE *logFile() {
        static FILE *f = nullptr;
        static bool tried = false;
        if (!tried) {
            tried = true;
            f = fopen("flame\\ai_debug.log", "w");
        }
        return f;
    }

    void hexdump(FILE *f, const char *label, uint8_t *p, int offs, int len) {
        fprintf(f, "  %s +%03X:", label, offs);
        for (int i = 0; i < len; ++i) {
            if (i && (i % 32) == 0) fprintf(f, "\n  %s +%03X:", label, offs + i);
            fprintf(f, " %02X", p[offs + i]);
        }
        fprintf(f, "\n");
    }

    uint8_t playerId(dk2::MyComputerPlayer *cp) {
        void *cplayer = at<void *>(cp, 0xE);
        return cplayer ? at<uint8_t>(cplayer, 0x10FC) : 0;  // CPlayer+0x10FC = player id (used by world init)
    }
}

void patch::ai_debug_log::onAiLevelSet(dk2::MyComputerPlayer *cp, int aiType) {
    if (!*o_ai_debug_log) return;
    FILE *f = logFile();
    if (!f) return;
    uint32_t tick = dk2::g_CWorld_ptr ? dk2::g_CWorld_ptr->getGameTick() : 0;
    fprintf(f, "[t=%u] AI init player=%d aiType=%d\n", tick, playerId(cp), aiType);
    hexdump(f, "cp", (uint8_t *) cp, 0x000, 0xA0);
    hexdump(f, "cp", (uint8_t *) cp, 0x4AF, 0x4F9 - 0x4AF);
    fflush(f);
}

void patch::ai_debug_log::event(const char *fmt, ...) {
    if (!*o_ai_debug_log) return;
    FILE *f = logFile();
    if (!f) return;
    uint32_t tick = dk2::g_CWorld_ptr ? dk2::g_CWorld_ptr->getGameTick() : 0;
    fprintf(f, "[t=%u] EVENT ", tick);
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fprintf(f, "\n");
    fflush(f);
}

void patch::ai_debug_log::onTick(dk2::MyComputerPlayer *cp) {
    if (!*o_ai_debug_log) return;
    if (dk2::g_CWorld_ptr == nullptr) return;
    uint32_t tick = dk2::g_CWorld_ptr->getGameTick();
    uint32_t period = 30 * (uint32_t) dk2::Obj6F2550_instance.gameTick;  // ~30 s
    if (period == 0) period = 600;
    uint8_t pid = playerId(cp);
    if (((tick + pid) % period) != 0) return;
    FILE *f = logFile();
    if (!f) return;
    void *cplayer = at<void *>(cp, 0xE);
    if (!cplayer) return;
    dk2::CPlayer *pl = (dk2::CPlayer *) cplayer;
    int imps = pl->GetNumberOfCreaturesOfType(1u);
    uint32_t flags = at<uint32_t>(cp, 0x0);
    fprintf(f, "[t=%u] p%d money=%d mana=%d area=%d imps=%d task=%u next=%u flags=%08X taskT=%d room=%u nextRoom=%u goldArea=%u gold=",
            tick, pid,
            at<int32_t>(cplayer, 0x7E), at<int32_t>(cplayer, 0x82), at<int32_t>(cplayer, 0xB3F), imps,
            (flags >> 22) & 0xF, (flags >> 26) & 0xF, flags, at<int32_t>(cp, 0x4),
            at<uint8_t>(cp, 0x98), at<uint8_t>(cp, 0x99), at<uint8_t>(cp, 0x9A));
    for (int i = 0; i < 4; ++i) {
        uint8_t *g = &at<uint8_t>(cp, 0x2E + i * 8);
        fprintf(f, "(%u,%u,%d)", *(uint16_t *) g, *(uint16_t *) (g + 2), *(int32_t *) (g + 4));
    }
    fprintf(f, " digTasks=%d mineUntil=%u effMine=%u maxImps=%u tilesPerImp=%u sup=%u wait=%u status=%d fighters=%d roomSize=%u\n",
            pl->taskStack ? (int) pl->taskStack->numberInTaskList[2] : -1,
            at<uint16_t>(cp, 0x4AF), patch::ai_fixes::mineGoldUntil(cp), at<uint8_t>(cp, 0x4C1), at<uint8_t>(cp, 0x4C2),
            at<uint16_t>(cp, 0x4DA), at<uint8_t>(cp, 0x4EE),
            at<int32_t>(cplayer, 0x19A), patch::ai_fixes::fighters(cp), at<uint8_t>(cp, 0x4BF));
    fflush(f);
}
