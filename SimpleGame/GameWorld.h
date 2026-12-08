#pragma once
#include "WorldActors.h"
#include "SceneGraph.h"
#include "NavigationGrid.h"
#include "Monitoring.h"
#include "Planet.h"
#include "Nemea.h"
#include <array>
#include <deque>
#include <cstdint>
#include <random>

struct District
{
    int x0, y0, x1, y1, kind;
};

struct DialogueLine
{
    std::wstring speaker, text;
};
enum class View
{
    Title,
    Explore,
    Dialogue,
    Map,
    Journal,
    Pause,
    Ending,
    Defeat,
    Perks,
    Shop
};

// Menus where the world clock stops and 1/2/3 pick an option.
inline bool IsUpgradeMenu(View view)
{
    return view == View::Perks || view == View::Shop;
}

// Views during which GameWorld::Update leaves the simulation untouched.
inline bool FreezesWorld(View view)
{
    return view == View::Pause || view == View::Map || view == View::Journal ||
           view == View::Ending || view == View::Defeat || IsUpgradeMenu(view);
}

class GameWorld
{
public:

    explicit GameWorld(uint32_t seed = 0, int planetIndex = 0);
    int planetIndex = 0;
    ChapterPhase phase = ChapterPhase::Restoring;
    float survivalRemaining = 180, warningRemaining = 3;
    float dashRemaining = 0, dashCooldown = 0, dashShotTime = 0;
    float pursuitSpawnRadius = 1600;
    Vec2 dashDirection = {1, 0};
    View view = View::Title;
    SceneGraph scene;
    MonitoringState monitoring;
    PlanetState planet;
    // Second planet 네메아 (planetIndex 1). Empty on Elysium.
    NemeaState nemea;
    Vec2 facing = {1, 0};
    std::vector<District> districts;
    std::array<ActorId, 3> relays = {};
    std::array<bool, 3> restored = {false, false, false};
    std::array<ActorId, 3> memories = {};
    std::array<bool, 3> found = {false, false, false};
    std::deque<DialogueLine> dialogue;
    // Radio: 카엘's (and others') messages that play in the HUD without pausing the game.
    std::deque<DialogueLine> radio;
    float radioTime = 0;
    int radioLinesPlayed = 0, kaelConversations = 0;
    std::deque<Vec2> trail;
    ActorId nearby = InvalidActor;
    bool walking = false, captainWalking = false;
    // Liv stands still beside 카엘 with nothing else to use: E starts a conversation with her.
    bool captainNearby = false;
    float time = 0, scanCooldown = 0, scanWave = -1, toastTime = 0;
    std::wstring toast;
    PlayerStats stats;
    std::array<Vec2, 5> rooms;
    Vec2 aim = {1, 0};
    uint32_t mapSeed = 0;
    int kills = 0, itemsCollected = 0, shotsFired = 0;
    bool firing = false;
    // Camp reinforcements respawn guards in uncleared villages. Verification turns them off
    // to isolate other systems from enemy pressure.
    bool campReinforcements = true;
    // Kael's covering fire. Verification turns it off where exact shot results are checked.
    bool captainSupport = true;
    // Feedback events for the presentation layer: GameWorld records, Game consumes and clears.
    std::vector<Vec2> defeatEvents;
    float damageEvent = 0;
    float shotCooldown = 0, invulnerability = 0, magnetTime = 0, muzzleFlash = 0;
    // Kael's covering fire: cooldown, and how long his model keeps facing the last target.
    float captainShotCooldown = 0, captainAimTime = 0;
    Vec2 captainAim = {0, 1}; // grid direction of the last companion shot

    struct SceneRoots
    {
        ActorId terrain = 0, environment = 0, characters = 0, enemies = 0;
        ActorId projectiles = 0, loot = 0, effects = 0;
    } roots;

    Vec2 PlayerPosition() const;
    bool PlayerActive() const;
    Vec2 CaptainPosition() const;
    void SetPlayerPosition(Vec2 position);
    void SetCaptainPosition(Vec2 position);
    Vec2 RelayPosition(int index) const;
    Vec2 MemoryPosition(int index) const;
    Vec2 ShipPosition() const;
    Vec2 ShipBoardingPosition() const;
    Vec2 CorePosition() const;
    Vec2 ResidentPosition() const;

    template <typename T> T& Spawn(const T& prototype)
    {
        ActorId parent = roots.effects;
        if constexpr (std::is_same_v<T, Prop>)
        {
            parent = roots.environment;
        }
        else if constexpr (std::is_same_v<T, Terrain>)
        {
            parent = roots.terrain;
        }
        else if constexpr (std::is_same_v<T, Enemy>)
        {
            parent = roots.enemies;
        }
        else if constexpr (std::is_same_v<T, Projectile>)
        {
            parent = roots.projectiles;
        }
        else if constexpr (std::is_same_v<T, Loot>)
        {
            parent = roots.loot;
        }
        else if constexpr (std::is_same_v<T, Character>)
        {
            parent = roots.characters;
        }
        T& actor = scene.Add(prototype, parent);
        actor.SetPosition(prototype.Position());
        if constexpr (std::is_same_v<T, Prop>)
        {
            if (actor.kind != PropKind::GroundCover)
            {
                scene.Add(SceneEffect(EffectKind::PropGround), actor.Id());
            }
        }
        if constexpr (std::is_same_v<T, Enemy>)
        {
            scene.Add(SceneEffect(EffectKind::EnemyWarning), actor.Id());
        }
        return actor;
    }

    void GainExperience(int amount);
    void AddLoot(LootKind kind, Vec2 position, int amount = 1);
    void DamagePlayer(float amount);
    bool ValidateNavigation() const;
    bool ClearPath(Vec2 from, Vec2 to, float radius = .22f) const;
    std::vector<Vec2> FindRoute(Vec2 from, Vec2 to) const;
    bool ValidatePlanet() const;
    void RefreshVillageNews();
    void SpreadNews(int village, const NewsBundle& news, ActorId carrier, bool letter);
    bool ConsiderMigration(ActorId resident);
    std::wstring TutorialText() const;
    std::wstring RecoveryText() const;
    std::wstring RecoveryHint() const;
    std::wstring RecoveryBubble(ActorId actor) const;
    Vec2 RecoveryObjective() const;
    bool IsRecoveryParticipant(ActorId actor) const;
    bool IsGardenParticipant(ActorId actor) const;
    std::wstring GardenText() const;
    std::wstring GardenHint() const;
    Vec2 GardenObjective() const;
    std::wstring ProjectText() const;
    std::wstring ProjectHint() const;
    const std::vector<std::wstring>& ProjectHistory() const;
    std::wstring HarborText() const;
    std::wstring HarborHint() const;
    Vec2 HarborObjective() const;
    bool IsHarborParticipant(ActorId actor) const;
    bool FacilityReady(int index) const;
    int PendingPerks() const;
    // True once the jump charge has survived: departure and the next planet follow.
    bool ChapterCleared() const;
    // Project the guidance follows: the selected one, or the next unfinished one once the
    // selected village is restored, so completed villages never stay marked.
    int GuidedProject() const;
    // TAB: move the selection to the next village that still needs help.
    void SelectNextProject();

    bool Started() const
    {
        return runStarted;
    }

    void ChoosePerk(int index);
    bool Dash(Vec2 direction);
    bool BuyUpgrade(int index);
    void UseSupply();
    void BeginSurvival();
    bool RetrySurvival();

    // 네메아 (NemeaWorld.cpp, NemeaCombat.cpp, NemeaSave.cpp)
    bool BuyStat(int index);
    bool NemeaShopAvailable() const;
    bool WaveAvailable() const;
    bool WaveRunning() const;
    bool BossFightActive() const;
    // Defeat on 네메아: retry the boss from its checkpoint, otherwise wake up at the camp.
    bool RetryBoss();
    bool ResumeAtCamp();
    std::wstring NemeaProgressText() const;
    std::wstring NemeaHint() const;
    int NemeaModulesDelivered() const;
    bool NemeaCampAlive(int camp) const;
    bool NemeaAreaSafe(Vec2 center, float radius) const;
    bool IsNemeaInteractable(ActorId actor) const;
    bool NemeaNpcWorking(ActorId actor) const;
    std::wstring NemeaTutorialText() const;
    // Save file for 네메아 progress. Never written during the boss fight or a relay wave.
    bool SaveProgress() const;
    static bool HasSaveFile();
    static bool LoadProgress(GameWorld& target);
    bool loadedFromSave = false;

    static Vec2 Unproject(Vec2 screen)
    {
        return {screen.x / 84 + screen.y / 42, screen.y / 42 - screen.x / 84};
    }

    int Tile(int x, int y) const;
    bool Walkable(Vec2 p, float radius = .22f) const;
    void Move(Vec2 screenDirection, float dt, bool running);
    void Update(float dt);
    void Start();
    void Interact();
    void Advance();
    void Scan();
    void Notify(const std::wstring& text);
    void Radio(const std::vector<DialogueLine>& lines);
    float RadioDuration() const;
    // During the chase 카엘 stays at the Nomad charging the jump drive.
    bool CaptainAtShip() const;

    bool MetSera() const
    {
        return metResident;
    }

    int SurvivalCalloutsPlayed() const
    {
        return survivalCallout;
    }

    int RestoredCount() const;
    int VillageAt(Vec2 position) const;
    bool HasVisitedVillage(int village) const;
    bool CanFastTravel() const;
    bool CanFastTravelTo(int village) const;
    bool TravelToVillage(int village);
    int MemoryCount() const;
    Vec2 Objective() const;
    std::wstring ObjectiveText() const;
    std::wstring NearbyText() const;
    std::wstring Region() const;
    static float Distance(Vec2 a, Vec2 b);

    static Vec2 Project(Vec2 grid)
    {
        return {(grid.x - grid.y) * 42, (grid.x + grid.y) * 21};
    }

private:

    void Say(const std::vector<DialogueLine>& lines);
    void UpdateNearby();
    void TrackVillageVisit();
    void UpdateCompanion(float dt);
    void GenerateLevel();
    void GeneratePlanet();
    void GenerateVillagers();
    void UpdatePlanet(float dt);
    void GenerateHarbor();
    void UpdateHarbor(float dt);
    void UpdateChapter(float dt);
    void SpawnPursuers();
    void GenerateNemea();
    void UpdateNemea(float dt);
    void UpdateNemeaWalkers(float dt);
    bool StepWalker(ActorId actor, NemeaWalker& walker, float speed, float dt);
    void SendWalker(ActorId actor, NemeaWalker& walker, Vec2 goal);
    void PlaceNemeaActors();
    void InteractNemea(const Prop& prop);
    void TalkToKaelNemea();
    Vec2 NemeaObjective() const;
    std::wstring NemeaObjectiveText() const;
    std::wstring NemeaNearbyText(const Prop& prop) const;
    void NemeaHistory(const std::wstring& line);
    void TalkToArin();
    bool TryReturnScene();
    void ExecutionDelivered();
    void BeginPicoDeparture();
    void StartAnalysis();
    void OpenCoreGate();
    void BeginBossFight();
    void DefeatNemeaBoss(const Enemy& boss);
    void UpdateNemeaEnemy(Enemy& enemy, float dt);
    void UpdateSealGuardian(Enemy& boss, float dt, float distance);
    void DefeatNemeaEnemy(const Enemy& enemy);
    Enemy& SpawnNemeaEnemy(EnemyKind kind, Vec2 position, int camp, bool elite = false);
    void SpawnNemeaCamp(int camp);
    void UpdateNemeaSpawns(float dt);
    void StartWave();
    void UpdateWave(float dt);
    void SpawnWaveGroup();
    void EndWave(bool success, const std::wstring& reason);
    void ClearHostileProjectiles();
    std::shared_ptr<const GameWorld> bossCheckpoint;
    void GenerateRecovery();
    void UpdateRecovery(float dt);
    void SetRecoveryStage(RecoveryStage stage, const std::wstring& message);
    void GenerateGarden();
    void UpdateGarden(float dt);
    void SetGardenStage(GardenStage stage, const std::wstring& message);
    bool InteractGarden(ActorId actor);
    bool ApproachResident(ActorId actor, Vec2 target, int village);
    bool BeginResidentRoute(ResidentProfile& resident, Vec2 target, ResidentActivity activity,
                            int destination);
    void FinishResidentRoute(ResidentProfile& resident);
    void CancelResidentRoute(ResidentProfile& resident);
    void BuildNavigation() const;
    void EnsureNavigation() const;
    void BuildFlow();
    void UpdateCombat(float dt);
    void UpdateCaptainSupport(float dt);
    void UpdateEnemies(float dt);
    void UpdateProjectiles(float dt);
    void UpdateLoot(float dt);
    void SpawnCamp(int camp);
    void Fire(Vec2 position, Vec2 direction, bool hostile, float damage, float range, float speed,
              bool critical = false);
    void DefeatEnemy(const Enemy& enemy);
    void Collect(const Loot& item);
    void MoveActor(Actor& actor, Vec2 target, float speed, float dt);
    Vec2 FlowTarget(Vec2 position) const;
    Vec2 ChaseTarget(Enemy& enemy, float dt);
    int NearestNode(Vec2 position) const;
    bool CampClear(int camp) const;

    mutable NavigationGrid navigation;
    mutable uint64_t navigationRevision = 0;
    mutable uint64_t collisionRevision = 0;
    mutable std::vector<int> floorTiles;
    mutable int floorX = 0, floorY = 0, floorWidth = 0, floorHeight = 0;

    struct Obstacle
    {
        Vec2 position;
        float width, depth;
    };

    mutable std::vector<Obstacle> obstacles;
    mutable std::map<std::pair<int, int>, std::vector<size_t>> obstacleBuckets;
    void EnsureCollision() const;
    ActorId playerId = 0, captainId = 0, shipId = 0, coreId = 0, residentId = 0;
    ActorId scanEffectId = 0;
    std::array<float, 3> respawn = {25, 25, 25};
    std::mt19937 random;
    float playerMoveSpeed = 0, captainFollowSpeed = 0, captainBlockedTime = 0;
    float captainRepathCooldown = 0;
    bool captainFollowing = false;
    bool runStarted = false, metResident = false;
    int survivalCallout = 0, kaelTalk = 0;
    int routeBudget = 0; // resident path searches allowed this frame (UpdatePlanet)
    void TalkToKael();
    void TalkToResident(const Prop& prop);
    float waveTimer = 0;
    std::shared_ptr<const GameWorld> survivalCheckpoint;
    std::array<bool, PlanetRules::VillageCount> visitedVillages = {};
};
