#pragma once
#include "Monitoring.h"
#include <array>
#include <map>

namespace PlanetRules
{
    constexpr int VillageCount = 5;
    constexpr int ResidentsPerVillage = 30;
    constexpr int MinimumResidents = 24;
    constexpr int HomesPerVillage = 36;
    constexpr int VillageRadius = 17;
    constexpr float FacilityCenterY = 5.5f;
    constexpr float FacilityWidth = 4.9f;
    constexpr float FacilityDepth = 4.2f;
    constexpr float FacilityFrontOffset = FacilityDepth * .5f + .65f;
    constexpr float NomadWidth = 3.6f;
    constexpr float NomadDepth = 3.2f;
    constexpr float NomadHeight = 77.f;
    constexpr float NomadBoardingReach = 1.25f;
    constexpr float TravelSeconds = 30.f;
    constexpr float ReportInterval = 20.f;
    constexpr float NewsLifetime = 240.f;
    constexpr float MigrationCooldown = 120.f;
} // namespace PlanetRules

// The three restoration projects. Each one belongs to a single village, and the per-project
// arrays (restored, relays, guard camps, selectedProject) use the project index:
//   project 0 Water  -> village 1 (제7 주거구역)
//   project 1 Garden -> village 2 (정원 마을)
//   project 2 Harbor -> village 3 (흑항 교역 마을)
namespace Projects
{
    constexpr int Water = 0;
    constexpr int Garden = 1;
    constexpr int Harbor = 2;
    constexpr int Count = 3;

    constexpr int WaterVillage = 1;
    constexpr int GardenVillage = 2;
    constexpr int HarborVillage = 3;

    constexpr int Village(int project)
    {
        return project + 1;
    }

    constexpr bool IsProjectVillage(int village)
    {
        return village >= Village(0) && village < Village(Count);
    }

    // Only valid when IsProjectVillage(village).
    constexpr int OfVillage(int village)
    {
        return village - 1;
    }

    static_assert(Village(Water) == WaterVillage && Village(Garden) == GardenVillage &&
                      Village(Harbor) == HarborVillage,
                  "Project and village numbering drifted apart");
} // namespace Projects

enum class NpcDisposition
{
    Peaceful,
    Ambitious,
    FreeSpirit
};

enum class ResidentActivity
{
    AtHome,
    Strolling,
    Returning,
    Delivering,
    Migrating
};

enum class RecoveryStage
{
    WaitingForRoad,
    Delivering,
    HandingOver,
    CallingEngineer,
    BriefingEngineer,
    GoingToPump,
    Repairing,
    Complete
};

struct SettlementRecovery
{
    RecoveryStage stage = RecoveryStage::WaitingForRoad;
    ActorId courier = InvalidActor, recipient = InvalidActor, engineer = InvalidActor;
    ActorId pump = InvalidActor;
    float interactionTime = 0;
    bool playerHelped = false;
    std::vector<std::wstring> history;
};

enum class GardenStage
{
    WaitingForParts,
    Fetching,
    PlayerCarrying,
    Returning,
    Installing,
    Complete
};

struct GardenRecovery
{
    GardenStage stage = GardenStage::WaitingForParts;
    ActorId courier = InvalidActor, gardener = InvalidActor;
    ActorId parts = InvalidActor, bed = InvalidActor;
    float workTime = 0;
    bool deliveredByPlayer = false;
    std::vector<std::wstring> history;
};

struct HarborRecovery
{
    ActorId carrier = InvalidActor, cargo = InvalidActor, terminal = InvalidActor;
    bool collected = false, complete = false;
    float workTime = 0;
    std::vector<std::wstring> history;
};

enum class ChapterPhase
{
    Restoring,
    Warning,
    Survival,
    DepartureReady,
    Departing,
    Ruins
};

// Only observations carried by letters or travellers enter another village's knowledge.
struct VillageNews
{
    uint64_t revision = 0;
    int village = -1;
    float observedAt = 0;
    float safety = 0, prosperity = 0, freedom = 0;
    VillageAlignment alignment = VillageAlignment::Unknown;
    bool rumor = false;
    bool confirmed = true;
};

using NewsBundle = std::array<VillageNews, PlanetRules::VillageCount>;

struct VillageState
{
    int id = -1;
    Vec2 center;
    float safety = 0, prosperity = 0, freedom = 0;
    NewsBundle bulletin;
};

struct NpcHome
{
    ActorId actor = InvalidActor;
    int village = -1;
    Vec2 entrance;
    ActorId occupant = InvalidActor;
    ActorId reservedBy = InvalidActor;
};

struct ResidentProfile
{
    ActorId actor = InvalidActor;
    std::wstring name;
    int village = -1;
    ActorId home = InvalidActor;
    NpcDisposition disposition = NpcDisposition::Peaceful;
    ResidentActivity activity = ResidentActivity::AtHome;
    bool courier = false, storyResident = false, moving = false;
    int destinationVillage = -1, deliveries = 0, migrations = 0;
    ActorId reservedHome = InvalidActor;
    float actionTimer = 0, decisionTimer = 0, migrationCooldown = 0, stalledTime = 0;
    std::vector<Vec2> route;
    size_t waypoint = 0;
    NewsBundle knowledge;
    NewsBundle carriedNews;
};

struct VillageRoad
{
    int from, to;
    float walkingSeconds;
};

struct PlanetState
{
    SettlementRecovery recovery;
    GardenRecovery garden;
    HarborRecovery harbor;
    int selectedProject = 0;
    std::array<VillageState, PlanetRules::VillageCount> villages;
    std::map<ActorId, ResidentProfile> residents;
    std::map<ActorId, NpcHome> homes;
    std::vector<VillageRoad> roads;
    float reportTimer = 0, gossipTimer = 0;
    uint64_t newsRevision = 0, lettersDelivered = 0, migrationsCompleted = 0;
};
