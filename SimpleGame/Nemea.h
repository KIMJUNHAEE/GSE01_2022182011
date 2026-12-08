#pragma once
#include "Actor.h"
#include <array>
#include <string>
#include <vector>

// Second planet 네메아 (planetIndex 1). Story, boss, stat shop and the optional relay wave.
// Design: 두번째행성_스토리_제작설정.txt, 네메아_신규몬스터_제작설정.txt, 게임기획서.txt 10장.
namespace NemeaRules
{
    // District kinds double as zone ids (GameWorld::VillageAt). 6 = open wilderness.
    constexpr int Camp = 0;
    constexpr int Ruins = 1;
    constexpr int Archive = 2;
    constexpr int Core = 3;  // island behind a chasm, reached over one sealed bridge
    constexpr int Field = 4; // south-east field, open from the start
    constexpr int ZoneCount = 5;

    // Enemy::camp values. Story camps stop respawning once cleared until the boss falls;
    // every other camp in the open wilderness respawns from the start.
    constexpr int RuinsCamp = 0;
    constexpr int ArchiveCamp = 1;
    constexpr int CoreYardCamp = 2; // in front of the core bridge
    constexpr int OuterCamp = 3;    // wilderness between the camp and the field
    constexpr int FieldCamp = 4;
    constexpr int WestCamp = 5;
    constexpr int NorthCamp = 6; // between the ruins and the archive
    constexpr int SouthCamp = 7;
    constexpr int CampCount = 8;
    constexpr int WaveCamp = -3;
    constexpr int BossCamp = -4;

    constexpr float AnalysisSeconds = 12;
    constexpr float WaveSeconds = 180;
    constexpr float WaveWarningSeconds = 3;
    constexpr float RespawnSeconds = 30;
    constexpr int WaveEnemyLimit = 48;
    constexpr int WaveGunnerLimit = 8;
    constexpr int WaveRamLimit = 3;
    constexpr int WaveEmitterLimit = 2;
    constexpr int GroundCircleLimit = 2;

    // Rook's stat shop: max health, attack, move speed. Costs rise per level.
    constexpr int ShopItems = 3;
    constexpr std::array<int, ShopItems> ShopMaxLevel = {10, 10, 5};
    constexpr std::array<int, ShopItems> ShopBaseCost = {8, 10, 12};
    constexpr std::array<int, ShopItems> ShopCostStep = {4, 5, 6};

    inline int ShopCost(int item, int level)
    {
        return ShopBaseCost[item] + ShopCostStep[item] * level;
    }

    // Wave rewards: every success, plus a one-time bonus for the first.
    constexpr int WaveScrapReward = 30;
    constexpr int WaveFirstScrapBonus = 40;
    constexpr int WaveExperienceReward = 220;
    constexpr int BossScrapReward = 40;
    constexpr int BossExperienceReward = 320;
} // namespace NemeaRules

enum class NemeaStage
{
    Investigating, // collecting the two record modules
    Analyzing,     // Arin, Rook and Pico work at the archive analysis desk
    AnalysisReady, // result waits for Liv at Arin
    BossReady,     // core gate open, Warden terminal starts the fight
    BossFight,
    Complete // boss defeated: story complete, free exploration, relay wave
};

enum class PicoState
{
    Blocked,        // stopped in the outer ruins with the execution record
    Departing,      // carrying the record case to Arin
    PlayerCarrying, // Liv took the case; Pico returns empty
    Delivered       // Arin has the execution record
};

// Actions that wait for the current dialogue to close.
enum class NemeaPending
{
    None,
    BossFight,
    OpenEnding,
    EndingCard,
    Wave,
    Shop // talking to Rook opens his stat shop when the line ends
};

struct NemeaWalker
{
    std::vector<Vec2> route;
    size_t next = 0;
    Vec2 goal;
    bool arrived = true;
    float retry = 0;
};

struct NemeaWave
{
    bool active = false;
    float warning = 0, remaining = 0, spawnTimer = 0;
    int round = 0;   // attempts started
    int cleared = 0; // successful runs
    int kills = 0;   // kills in the current run
    int lastScrap = 0, lastExperience = 0;
    bool lastSucceeded = false;
};

// Short-lived ground flash after an area attack, for drawing only.
struct NemeaBlast
{
    Vec2 position;
    float radius = 1, life = .45f;
};

// One-shot animation request for an NPC model (Game consumes the queue each frame).
struct NemeaGesture
{
    ActorId actor = InvalidActor;
    std::string clip;
};

struct NemeaState
{
    NemeaStage stage = NemeaStage::Investigating;
    PicoState pico = PicoState::Blocked;
    NemeaPending pending = NemeaPending::None;

    ActorId arin = InvalidActor, rook = InvalidActor, picoBot = InvalidActor;
    ActorId recordCase = InvalidActor, powerNode = InvalidActor;
    ActorId archiveTerminal = InvalidActor, campConsole = InvalidActor;
    ActorId analysisDesk = InvalidActor, workbench = InvalidActor, beacon = InvalidActor;
    ActorId waveRelay = InvalidActor, wardenTerminal = InvalidActor;
    ActorId coreBarrier = InvalidActor, boss = InvalidActor, wreck = InvalidActor;
    ActorId recordModule = InvalidActor;

    // Fixed work spots, set by the world generator.
    Vec2 arinCampSpot, rookCampSpot, picoCampSpot, picoRuinsSpot;
    Vec2 arinDeskSpot, rookDeskSpot, picoDeskSpot, bossSpawn, campCenter, rookBeaconSpot;
    // Fast-travel arrival point per zone (map click on a visited zone).
    std::array<Vec2, NemeaRules::ZoneCount> travelPoints = {};

    NemeaWalker arinWalk, rookWalk, picoWalk;

    bool metArin = false;
    bool picoPowered = false;
    bool executionDelivered = false, executionByPlayer = false;
    bool originalHeld = false, originalDelivered = false;
    bool shopOpen = false;
    bool comparisonSeen = false;
    bool bossDefeated = false, storyCompleted = false, bossRewarded = false;
    bool returnTalked = false, endingSeen = false;
    bool waveBriefed = false;
    float analysisTime = 0;
    float bossHealth = 0, bossMaxHealth = 0; // mirrored for the HUD
    int bossPhase = 1;

    NemeaWave wave;
    std::array<float, NemeaRules::CampCount> respawn = {};
    std::vector<NemeaBlast> blasts;
    std::vector<NemeaGesture> gestures;
    std::vector<std::wstring> history;
    float shuttleTimer = 0; // Pico's post-boss delivery loop
    bool shuttleToRook = false;
};
