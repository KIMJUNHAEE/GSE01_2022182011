#pragma once
#include "GameWorld.h"
#include <vector>

// Fixed story dialogue in one place, so writing can be revised without reading game logic.
// Lines built from live data (resident names, village news) stay next to the code that builds them.
using Script = std::vector<DialogueLine>;

namespace Story
{
    // Elysium plaza: 세라
    extern const Script SeraFirstMeeting;
    extern const Script SeraAfterWater;
    extern const Script SeraReminder;
    extern const Script SeraAfterChapter;

    // Elysium residents
    extern const Script MechanicBefore;
    extern const Script ArchivistAfter;

    // Landmarks
    extern const Script CorePower;
    extern const Script NomadIdle;

    // Ruins planet
    extern const Script RuinsCore;
    extern const Script RuinsShip;

    // Memory echoes: the full record read in the world and the short form kept in the journal.
    struct MemoryRecord
    {
        const wchar_t* full;
        const wchar_t* summary;
    };

    extern const MemoryRecord Memories[3];
    extern const DialogueLine MemoryReply;
} // namespace Story
