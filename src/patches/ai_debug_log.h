#ifndef AI_DEBUG_LOG_H
#define AI_DEBUG_LOG_H

namespace dk2 {
    struct MyComputerPlayer;
}

namespace patch::ai_debug_log {
    // dump AI settings once (after the AI level is applied)
    void onAiLevelSet(dk2::MyComputerPlayer *cp, int aiType);
    // periodic AI state line
    void onTick(dk2::MyComputerPlayer *cp);
    // one-off event line (e.g. an AI fix kicking in)
    void event(const char *fmt, ...);
}

#endif //AI_DEBUG_LOG_H
