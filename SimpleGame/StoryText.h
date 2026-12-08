#pragma once
#include "GameWorld.h"
#include <vector>

// Fixed story dialogue in one place, so writing can be revised without reading game logic.
// The design source is 스토리_대사.md (same names, same order); change both together.
// Lines built from live data (resident names, village news) stay next to the code that builds them.
using Script = std::vector<DialogueLine>;

namespace Story
{
    // 4.1 / 4.16 Landing radio
    extern const Script ArrivalRadio;
    extern const Script RuinsArrivalRadio;

    // 4.2 First arrival in each village (index = village id; 0 is the landing site, empty)
    extern const Script VillageArrival[PlanetRules::VillageCount];

    // 4.3 세라
    extern const Script SeraFirstMeeting;
    extern const Script SeraReminder;
    extern const Script SeraAfterWater;
    extern const Script SeraHarborNews;
    extern const Script SeraAfterChapter;

    // 4.4 - 4.6 Named villagers, by stage of their village project
    extern const Script LunaBlocked, LunaDelivering, LunaAfter;
    extern const Script TeoIdle, TeoCalled, TeoRepairing, TeoAfter;
    extern const Script IanWaiting, IanFetching, IanPlayerCarrying, IanAfter;
    extern const Script MiraWaiting, MiraInstalling, MiraAfter;
    extern const Script LeonBlocked, LeonCarrying, LeonAfter;

    // 4.7 Talking to 카엘
    extern const wchar_t* const KaelBeforeSera;
    extern const wchar_t* const KaelRestoring[4]; // the last entry is the workshop tip
    extern const wchar_t* const KaelLastOne;
    extern const wchar_t* const KaelBusy;
    extern const wchar_t* const KaelRuins;

    // 4.8 - 4.12 Radio
    extern const Script WaterRestoredRadio, GardenRestoredRadio, HarborRestoredRadio;
    extern const Script RelayRadio[2];
    extern const Script SignalRadio;

    struct Callout
    {
        float remaining; // seconds left on the survival timer
        DialogueLine line;
    };

    extern const Callout SurvivalCallouts[4];
    extern const Script ChargeCompleteRadio;

    // 4.13 Places and things
    extern const Script NomadIdle;
    extern const Script CorePower;
    extern const Script RuinsCore;
    extern const Script RuinsShip;

    // 4.14 Memory echoes: the record, Liv's and 카엘's reactions, and the journal summary.
    struct MemoryRecord
    {
        const wchar_t* full;
        const wchar_t* reaction;
        const wchar_t* reply;
        const wchar_t* summary;
    };

    extern const MemoryRecord Memories[3];

    // 5. Ordinary residents: [village][0 before, 1 after its recovery][disposition]
    extern const wchar_t* const ResidentLines[PlanetRules::VillageCount][2][3];
    extern const wchar_t* const NewsNone;
    extern const wchar_t* const NewsGood;  // appended to a village name
    extern const wchar_t* const NewsRumor; // appended to a village name
    extern const wchar_t* const ResidentNames[30];

    // 7. 네메아 · 남겨진 문장 (스토리_대사.md 7장, 두번째행성_스토리_제작설정.txt 5~6장)
    extern const Script NemeaFirstMeeting;
    extern const Script ArinWaiting, ArinOneMore, ArinAnalyzing, ArinBossReady, ArinAfter;
    extern const Script ArinReceiveOriginal, ArinReceiveExecution;
    extern const Script RookIdle, RookShopReady, RookAnalyzing, RookAfter;
    extern const Script PicoBlocked, PicoBlockedThreat, PicoDeparting, PicoCarrying;
    extern const Script PicoDeliveredRadio, PicoHandedOver, PicoAfter;
    extern const Script NemeaOriginalRecord;
    extern const Script NemeaStatShopReady;
    extern const Script NemeaAnalysisDoneRadio;
    extern const Script NemeaComparison;
    extern const Script WardenLocked, WardenAfter;
    extern const Script NemeaBossIntro;
    extern const Script NemeaBossDefeated;
    extern const Script NemeaReturn;
    extern const Script NemeaOpenEnding;
    extern const Script NemeaWaveUnlocked, NemeaWaveBrief;
    extern const Script NemeaWaveStart, NemeaWaveComplete, NemeaWaveFailed;
    extern const Script NemeaNomad;
    extern const wchar_t* const KaelNemea[3]; // before analysis, before boss, after boss
} // namespace Story
