#include "stdafx.h"
#include "Game.h"
#include "GlfwInput.h"
#include "StoryText.h"
#include "WindowMetrics.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <queue>
#include <cmath>
#include <stdexcept>
#include <algorithm>

void VerifyLowPolyModels(Renderer& renderer);

namespace
{
    void Require(bool ok, const char* message)
    {
        if (!ok)
        {
            throw std::runtime_error(message);
        }
    }

    // The 네메아 core island is sealed until the comparison; validate navigation with it open.
    GameWorld OpenedNemea(const GameWorld& source)
    {
        GameWorld opened = source;
        if (auto* barrier = opened.scene.Find(opened.nemea.coreBarrier))
        {
            barrier->Destroy();
        }
        opened.scene.CollectDestroyed();
        return opened;
    }

    // The suite saves 네메아 progress as a side effect; keep the player's real save file intact.
    struct SaveFileGuard
    {
        const std::filesystem::path path = "Saves/nemea_progress.txt";
        bool existed = false;
        std::string bytes;

        SaveFileGuard()
        {
            std::ifstream in(path, std::ios::binary);
            existed = bool(in);
            if (existed)
            {
                bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
        }

        ~SaveFileGuard()
        {
            std::error_code error;
            if (existed)
            {
                std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
            }
            else
            {
                std::filesystem::remove(path, error);
            }
        }
    };

    void VerifyWindowInput()
    {
        Require(GlfwInput::Character(GLFW_KEY_W) == 'w' &&
                    GlfwInput::Character(GLFW_KEY_1) == '1' &&
                    GlfwInput::Character(GLFW_KEY_KP_2) == '2' &&
                    GlfwInput::Character(GLFW_KEY_ENTER) == 13 &&
                    GlfwInput::Character(GLFW_KEY_ESCAPE) == 27 &&
                    GlfwInput::Character(GLFW_KEY_TAB) == 9 &&
                    GlfwInput::Character(GLFW_KEY_UNKNOWN) == 0,
                "GLFW character/control-key mapping changed gameplay input");
        Require(GlfwInput::Special(GLFW_KEY_UP) == SpecialKey::Up &&
                    GlfwInput::Special(GLFW_KEY_F7) == SpecialKey::ReloadModels &&
                    GlfwInput::Special(GLFW_KEY_F8) == SpecialKey::ToggleModels &&
                    GlfwInput::Special(GLFW_KEY_F11) == SpecialKey::None,
                "GLFW special keys leaked backend numeric constants into Game");
        for (const auto size : {std::pair<int, int>{1280, 800},
                                {1920, 1080},
                                {2560, 1440},
                                {3440, 1440},
                                {1001, 741},
                                {800, 1200}})
        {
            for (int dpi : {1, 2})
            {
                WindowMetrics metrics{size.first, size.second, size.first * dpi, size.second * dpi};
                const auto view =
                    CanvasView::Fit(metrics.framebufferWidth, metrics.framebufferHeight);
                for (Vec2 point : {Vec2{0, 0}, {720, 450}, {1440, 900}, {1300, 110}})
                {
                    const double x = (point.x - view.origin.x) * size.first / view.width;
                    const double y = (point.y - view.origin.y) * size.second / view.height;
                    const Vec2 mapped = metrics.ToCanvas(x, y);
                    Require(GameWorld::Distance(mapped, point) < .001f,
                            "High-DPI/adaptive-aspect pointer coordinates diverged from the world");
                }
                const auto corner = metrics.ToCanvas(0, 0);
                Require(GameWorld::Distance(corner, view.origin) < .001f,
                        "World corners do not fill the framebuffer");
            }
        }
        Require(!WindowMetrics{}.Drawable() && WindowMetrics{}.ToCanvas(1, 1).x < 0,
                "Minimized/zero-size window accepted pointer input");
        WindowMetrics wide{1920, 1080, 3840, 2160};
        Require(std::abs(wide.ToCanvas(0, 540).x + 80) < .001f,
                "16:9 monitor did not expose the world beside the HUD safe area");
    }

    class RecordingActorRenderer : public ActorRenderer
    {
    public:

        std::vector<ActorId> order;

        void Draw(const Prop& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const Character& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const Terrain& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const SceneEffect& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const Enemy& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const Projectile& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const Loot& actor) override
        {
            order.push_back(actor.Id());
        }

        void Draw(const CombatText& actor) override
        {
            order.push_back(actor.Id());
        }
    };

    void VerifySceneGraph()
    {
        SceneGraph scene;
        auto& parent = scene.Add(Actor("Parent", {10, 20}));
        auto& child = scene.Add(Prop(PropKind::Crate, {1, 2}, 1, 1, 20), parent.Id());
        ActorId childId = child.Id(), parentId = parent.Id();
        auto same = [](Vec2 a, Vec2 b)
        {
            return GameWorld::Distance(a, b) < .001f;
        };
        Require(same(child.Position(), {11, 22}), "Parent translation was not inherited");
        uint64_t revision = scene.NavigationRevision();
        parent.SetPosition({12, 23});
        Require(same(child.Position(), {13, 25}) && scene.NavigationRevision() > revision,
                "Moving a collider group did not update position/navigation");
        child.SetPosition({20, 30});
        Require(same(child.LocalPosition(), {8, 7}), "World position was stored as local position");
        auto& other = scene.Add(Actor("Other", {-2, 1}));
        Require(scene.Reparent(childId, other.Id()) && same(child.Position(), {20, 30}),
                "Reparenting failed to preserve world position");
        Require(!scene.Reparent(other.Id(), childId), "Scene graph accepted a cycle");
        Require(!scene.Reparent(childId, childId) && !scene.Reparent(childId, 999999),
                "Scene graph accepted a self or missing parent");
        Vec2 local = child.LocalPosition();
        Require(scene.Reparent(childId, parentId, false) && same(child.LocalPosition(), local),
                "Local-preserving reparent changed the local transform");

        auto& text = scene.Add(CombatText({}, L"lifetime", 0xffffff, 1), childId);
        ActorId textId = text.Id();
        parent.SetVisible(false);
        Require(!child.IsVisible() && child.IsActive(), "Visibility incorrectly disabled logic");
        parent.SetVisible(true);
        parent.SetActive(false);
        scene.Update(.25f);
        Require(!child.IsActive() && !child.IsVisible() && text.life == 1 &&
                    scene.Actors<Prop>().empty() && scene.Actors<Prop>(true).size() == 1,
                "Inactive ancestors did not suppress traversal/update");
        parent.SetActive(true);
        scene.Update(.25f);
        Require(text.life == .75f, "Actor virtual Update was not dispatched");

        SceneGraph copy = scene;
        copy.Find(parentId)->SetPosition({0, 0});
        Require(!same(copy.Find(childId)->Position(), child.Position()) &&
                    copy.Find<CombatText>(textId)->life == .75f,
                "Scene graph copy shares nodes or loses derived state");
        SceneGraph moved = std::move(copy);
        Require(moved.Find(childId)->ParentId() == parentId, "Scene move broke parent links");
        auto retained = scene.Actors<Prop>();
        scene.Destroy(parentId);
        Require(!scene.Find(childId) && !scene.Find(textId), "Destroy did not mark descendants");
        scene.CollectDestroyed();
        Require(scene.Actors<Prop>(true).empty() && retained[0].IsPendingDestroy(),
                "Deferred destruction invalidated a live snapshot");
        scene.Update(.1f);

        SceneGraph renderScene;
        ActorId front = renderScene.Add(Prop(PropKind::Crate, {3, 3}, 1, 1, 10)).Id();
        ActorId back = renderScene.Add(Prop(PropKind::Crate, {1, 1}, 1, 1, 10)).Id();
        ActorId shot = renderScene.Add(Projectile({-20, -20})).Id();
        ActorId overlay = renderScene.Add(CombatText({}, L"text")).Id();
        RecordingActorRenderer renderer;
        renderScene.Draw(renderer);
        Require(renderer.order == std::vector<ActorId>{back, front, shot, overlay},
                "Scene renderer did not respect layer/depth order");
        renderScene.Find(back)->SetVisible(false);
        renderer.order.clear();
        renderScene.Draw(renderer);
        Require(renderer.order == std::vector<ActorId>{front, shot, overlay},
                "Hidden actor was drawn");
        renderScene.Update(2);
        Require(!renderScene.Find(overlay), "Expired actor was not collected");
    }

    void VerifyActorWorld()
    {
        GameWorld world(42);
        world.Start();
        world.campReinforcements = false;
        world.scene.Clear<Enemy>();
        Vec2 player = world.PlayerPosition();
        Require(world.Walkable(player), "Actor collision test starts on blocked floor");
        auto& prop = world.Spawn(Prop(PropKind::Crate, player, .5f, .5f, 10));
        ActorId propId = prop.Id();
        Require(!world.Walkable(player), "Spawned collider did not invalidate the collision cache");
        prop.SetSolid(false);
        Require(world.Walkable(player), "Disabling solidity retained a cached collider");
        prop.SetSolid(true);
        Require(!world.Walkable(player), "Enabling solidity failed to restore the collider");
        world.scene.Find(world.roots.environment)->SetPosition({50, 50});
        Require(world.Walkable(player), "Parent movement did not move descendant colliders");
        world.scene.Find(world.roots.environment)->SetPosition({});
        world.scene.Destroy(propId);
        Require(world.Walkable(player), "Destroyed actor still blocked movement");
        world.scene.Find(world.roots.terrain)->SetActive(false);
        Require(!world.Walkable(player), "Inactive terrain still supplied a walkable floor");
        world.scene.Find(world.roots.terrain)->SetActive(true);

        world.scene.Find(world.roots.projectiles)->SetPosition({4, 5});
        auto& bullet = world.Spawn(Projectile(player, {1, 0}));
        ActorId bulletId = bullet.Id();
        Require(GameWorld::Distance(bullet.Position(), player) < .001f,
                "World Spawn double-applied the parent transform");
        world.scene.Find(world.roots.projectiles)->SetActive(false);
        world.scene.Find(world.roots.characters)->SetActive(false);
        world.firing = true;
        world.Move({1, 0}, .1f, false);
        world.DamagePlayer(20);
        world.Update(.1f);
        Require(GameWorld::Distance(world.PlayerPosition(), player) < .001f &&
                    GameWorld::Distance(world.scene.Find(bulletId)->Position(), player) < .001f &&
                    world.shotsFired == 0 && world.stats.health == 100,
                "Inactive graph branches still moved, fired, or took damage");
        world.scene.Find(world.roots.characters)->SetActive(true);
        GameWorld clone = world;
        clone.SetPlayerPosition(player + Vec2{1, 0});
        Require(GameWorld::Distance(world.PlayerPosition(), player) < .001f,
                "GameWorld copy still shares character nodes");
    }

    void VerifySpriteAnimation()
    {
        SpriteAnimation animation;
        Require(animation.Frame() == 0 && !animation.Moving(), "Sprite must start idle");
        bool visited[SpriteAnimation::WalkFrames + 1] = {};
        for (int i = 0; i < SpriteAnimation::WalkFrames; ++i)
        {
            animation.Advance({SpriteAnimation::StrideLength / SpriteAnimation::WalkFrames, 0});
            Require(animation.Frame() >= 1 && animation.Frame() <= SpriteAnimation::WalkFrames,
                    "Walking selected an invalid sprite frame");
            visited[animation.Frame()] = true;
        }
        for (int frame = 1; frame <= SpriteAnimation::WalkFrames; ++frame)
        {
            Require(visited[frame], "Movement did not advance through every walk frame");
        }
        Require(animation.Frame() == 1, "Walk cycle did not wrap to its first pose");
        animation.Advance({-1, 0});
        Require(animation.Flipped(), "Leftward movement did not flip the sprite");
        animation.Advance({});
        Require(animation.Frame() == 0 && !animation.Moving() && animation.Flipped(),
                "Stopped sprite did not idle while preserving direction");
    }

    void VerifyMonitoring()
    {
        GameWorld world(42);
        std::string json = BuildMonitoringSnapshot(world, 1);
        Require(json.find("\"type\":\"world_snapshot\"") != std::string::npos &&
                    json.find("\"sequence\":\"1\"") != std::string::npos &&
                    json.find("\"npcs\":151") != std::string::npos,
                "Monitoring snapshot is missing its schema or resident/companion count");
        world.monitoring.Record(world.time, "murder_rumor", L"quote \" slash \\ newline\n", 1,
                                InvalidActor, "warning", false);
        json = BuildMonitoringSnapshot(world, 2);
        Require(json.find("quote \\\" slash \\\\ newline\\u000a") != std::string::npos &&
                    json.find("\"confirmed\":false") != std::string::npos,
                "Monitoring JSON did not escape strings or preserve unconfirmed evidence");
        for (int i = 0; i < 300; ++i)
        {
            world.monitoring.Record(world.time, "observation", L"test");
        }
        Require(world.monitoring.events.size() == MonitoringState::EventCapacity,
                "Monitoring event history is unbounded");
        GameWorld restarted(42);
        Require(world.monitoring.sessionId != restarted.monitoring.sessionId,
                "Restart reused monitoring session identity");
        Require(json.find("\"nemea\":") == std::string::npos &&
                    json.find("\"captainSupport\":true") != std::string::npos,
                "Elysium snapshot sent 네메아 data or missed Kael's support state");
        // 네메아: five zones, the three crew NPCs and the planet-2 progress block.
        GameWorld nemea(42, 1);
        json = BuildMonitoringSnapshot(nemea, 1);
        size_t crew = 0;
        for (size_t at = json.find("\"role\":\"crew\""); at != std::string::npos;
             at = json.find("\"role\":\"crew\"", at + 1))
        {
            ++crew;
        }
        Require(crew == 3 &&
                    json.find("\"nemea\":{\"stage\":\"investigating\"") != std::string::npos &&
                    json.find("\"mood\":\"sealed\"") != std::string::npos &&
                    json.find("\"camps\":[") != std::string::npos,
                "네메아 monitoring snapshot is missing crew, stage, core seal or camps");
    }

    void VerifyPlanetSimulation()
    {
        GameWorld world(42);
        Require(world.ValidatePlanet(), "Planet ownership or scale validation failed");
        for (const auto& village : world.planet.villages)
        {
            int population = 0;
            for (const auto& entry : world.planet.residents)
            {
                population += entry.second.village == village.id;
                const auto& resident = entry.second;
                for (const auto& report : resident.knowledge)
                {
                    Require(!report.revision || report.village == resident.village,
                            "Resident knows remote news before a carrier arrives");
                }
            }
            Require(population == 30, "A village did not start with 30 residents");
        }
        world.Start();
        world.scene.Clear<Enemy>();
        world.campReinforcements = false;
        world.Update(.05f);
        for (auto& entry : world.planet.residents)
        {
            if (entry.second.courier)
            {
                entry.second.actionTimer = 0;
            }
        }
        world.Update(.05f);
        Require(world.planet.lettersDelivered == 0, "Letter arrived without physical travel");
        for (int frame = 0; frame < 1600; ++frame)
        {
            world.Update(.1f);
            if (frame % 100 == 0)
            {
                Require(world.ValidatePlanet(), "Migration broke exclusive house ownership");
                for (const auto& entry : world.planet.homes)
                {
                    const auto& home = entry.second;
                    Require(!home.reservedBy || !home.occupant,
                            "Occupied home was reserved by a second resident");
                }
            }
        }
        Require(world.planet.lettersDelivered > 0, "Couriers did not deliver real letters");
        Require(world.planet.migrationsCompleted > 0, "Delivered news did not cause migration");
        for (const auto& village : world.planet.villages)
        {
            int count = 0;
            for (const auto& entry : world.planet.residents)
            {
                count += entry.second.village == village.id;
                const Actor* actor = world.scene.Find(entry.first);
                Require(actor && world.Walkable(actor->Position()), "Resident crossed a collider");
            }
            Require(count >= PlanetRules::MinimumResidents && count <= PlanetRules::HomesPerVillage,
                    "Migration drained a village or overfilled its homes");
        }
    }

    void VerifySettlementRecovery()
    {
        GameWorld world(42);
        world.Start();
        const auto courier = world.planet.recovery.courier;
        const Vec2 waiting = world.scene.Find(courier)->Position();
        for (int i = 0; i < 50; ++i)
        {
            world.Update(.1f);
        }
        Require(world.planet.recovery.stage == RecoveryStage::WaitingForRoad &&
                    GameWorld::Distance(waiting, world.scene.Find(courier)->Position()) < .001f,
                "Recovery courier departed through a guarded road");
        world.scene.Clear<Enemy>();
        world.Update(.1f);
        Require(world.planet.recovery.stage == RecoveryStage::Delivering &&
                    world.planet.lettersDelivered == 0,
                "Opening the road skipped physical delivery");
        world.view = View::Map;
        world.Update(10);
        Require(GameWorld::Distance(waiting, world.scene.Find(courier)->Position()) < .001f,
                "Recovery advanced while the map was paused");
        world.view = View::Explore;
        world.SetPlayerPosition(world.rooms[4] + Vec2{0, 6});
        bool sawHandover = false, sawBriefing = false;
        for (int i = 0; i < 1800 && world.planet.recovery.stage != RecoveryStage::Repairing; ++i)
        {
            world.Update(.1f);
            const auto& recovery = world.planet.recovery;
            if (recovery.stage == RecoveryStage::HandingOver)
            {
                sawHandover = true;
                Require(GameWorld::Distance(world.scene.Find(recovery.courier)->Position(),
                                            world.scene.Find(recovery.recipient)->Position()) < 1,
                        "Letter handover happened without an NPC meeting");
            }
            if (recovery.stage == RecoveryStage::BriefingEngineer)
            {
                sawBriefing = true;
                Require(GameWorld::Distance(world.scene.Find(recovery.engineer)->Position(),
                                            world.scene.Find(recovery.recipient)->Position()) < 1,
                        "Repair request happened without the engineer meeting the resident");
            }
        }
        Require(sawHandover && sawBriefing &&
                    world.planet.recovery.stage == RecoveryStage::Repairing,
                "Offscreen NPC cooperation failed to reach the repair site");
        GameWorld assisted = world;
        assisted.SetPlayerPosition(assisted.scene.Find(assisted.planet.recovery.pump)->Position() +
                                   Vec2{-2, PlanetRules::FacilityFrontOffset});
        assisted.Update(0);
        Require(assisted.nearby == assisted.planet.recovery.pump,
                "Repair assistance selected the wrong interaction target");
        assisted.Interact();
        const float helpedTime = assisted.planet.recovery.interactionTime;
        assisted.Interact();
        Require(assisted.planet.recovery.playerHelped &&
                    assisted.planet.recovery.interactionTime == helpedTime,
                "Repeated repair input applied duplicate assistance");
        for (int i = 0; i < 110; ++i)
        {
            world.Update(.1f);
            assisted.Update(.1f);
        }
        Require(world.planet.recovery.stage == RecoveryStage::Complete &&
                    assisted.planet.recovery.stage == RecoveryStage::Complete &&
                    !world.planet.recovery.playerHelped &&
                    world.planet.villages[1].prosperity == 74,
                "Autonomous or assisted recovery failed to permanently improve the village");
        const auto historySize = world.planet.recovery.history.size();
        const int experience = world.stats.experience, level = world.stats.level;
        for (int i = 0; i < 300; ++i)
        {
            world.Update(.1f);
        }
        Require(world.ValidatePlanet() && world.planet.recovery.history.size() == historySize &&
                    world.stats.experience == experience && world.stats.level == level,
                "Completed recovery repeated rewards or damaged house ownership");
    }

    void VerifyGardenRecovery()
    {
        GameWorld manual(42);
        manual.Start();
        auto& garden = manual.planet.garden;
        manual.SetPlayerPosition(manual.scene.Find(garden.parts)->Position() + Vec2{.9f, 0});
        manual.Update(0);
        Require(manual.nearby == garden.parts, "Garden cache cannot be reached for manual pickup");
        manual.Interact();
        Require(garden.stage == GardenStage::PlayerCarrying && garden.deliveredByPlayer &&
                    !manual.scene.Find(garden.parts)->IsActive() &&
                    (manual.planet.selectedProject == 1),
                "Manual pickup did not reserve the unique garden part");
        manual.scene.Clear<Enemy>();
        for (int i = 0; i < 250; ++i)
        {
            manual.Update(.1f);
        }
        Require(garden.stage == GardenStage::PlayerCarrying,
                "Garden installation happened before the player delivered the part");
        manual.SetPlayerPosition(manual.scene.Find(garden.gardener)->Position() + Vec2{.9f, 0});
        manual.Update(0);
        Require(manual.nearby == garden.gardener,
                "Garden delivery did not prioritize its recipient");
        manual.Interact();
        Require(garden.stage == GardenStage::Installing,
                "Player could not deliver the garden part");
        manual.view = View::Map;
        manual.Update(20);
        Require(garden.workTime == 0, "Garden installation continued while the map was paused");
        manual.view = View::Explore;
        for (int i = 0; i < 100; ++i)
        {
            manual.Update(.1f);
        }
        Require(garden.stage == GardenStage::Complete && manual.planet.villages[2].prosperity == 60,
                "Manual garden delivery did not produce a lasting village benefit");
        const auto historySize = garden.history.size();
        const auto experience = manual.stats.experience;
        manual.SetPlayerPosition(manual.scene.Find(garden.bed)->Position() +
                                 Vec2{0, PlanetRules::FacilityFrontOffset});
        manual.Update(0);
        Require(manual.nearby == garden.bed, "Garden facility cannot be reached from outside");
        manual.Interact();
        Require(garden.history.size() == historySize && manual.stats.experience == experience,
                "Repeated garden interaction granted a second completion reward");

        GameWorld autonomous(42);
        autonomous.Start();
        autonomous.scene.Clear<Enemy>();
        autonomous.Update(.1f);
        Require(autonomous.planet.garden.stage == GardenStage::Fetching &&
                    autonomous.scene.Find(autonomous.planet.garden.parts)->IsActive(),
                "Garden courier skipped the physical collection route");
        GameWorld takeover = autonomous;
        takeover.SetPlayerPosition(takeover.scene.Find(takeover.planet.garden.parts)->Position() +
                                   Vec2{.9f, 0});
        takeover.Update(0);
        takeover.Interact();
        Require(takeover.planet.garden.stage == GardenStage::PlayerCarrying &&
                    takeover.planet.residents.at(takeover.planet.garden.courier).route.empty(),
                "Player pickup raced with the courier and duplicated the part");
        bool sawMeeting = false;
        for (int i = 0; i < 1800 && autonomous.planet.garden.stage != GardenStage::Complete; ++i)
        {
            autonomous.Update(.1f);
            const auto& project = autonomous.planet.garden;
            if (project.stage == GardenStage::Returning && project.workTime > 0)
            {
                sawMeeting = true;
                Require(GameWorld::Distance(autonomous.scene.Find(project.courier)->Position(),
                                            autonomous.scene.Find(project.gardener)->Position()) <
                            1.2f,
                        "Garden part transfer occurred without a real NPC meeting");
            }
        }
        Require(sawMeeting && autonomous.planet.garden.stage == GardenStage::Complete &&
                    !autonomous.planet.garden.deliveredByPlayer && autonomous.ValidatePlanet(),
                "Autonomous garden transport did not complete with valid home ownership");
    }

    void VerifyChapterMechanics()
    {
        GameWorld ruins(42, 1);
        Require(ruins.ValidatePlanet() && OpenedNemea(ruins).ValidateNavigation(),
                ("Ruins layout invalid: player=" +
                 std::to_string(ruins.Walkable(ruins.PlayerPosition())) +
                 " captain=" + std::to_string(ruins.Walkable(ruins.CaptainPosition())) +
                 " navigation=" + std::to_string(OpenedNemea(ruins).ValidateNavigation()))
                    .c_str());
        GameWorld shooting(42);
        shooting.Start();
        shooting.scene.Clear<Enemy>();
        shooting.SetPlayerPosition({0, -50});
        shooting.stats.perks[0] = true;
        shooting.captainSupport = false; // count only Liv's piercing shot
        shooting.aim = {1, 0};
        for (int i = 0; i < 3; ++i)
        {
            Enemy target;
            target.kind = EnemyKind::Sentry;
            target.cooldown = 1000;
            target.health = target.maxHealth = 100;
            target.SetPosition(target.home = shooting.PlayerPosition() +
                                             GameWorld::Unproject({90.f + i * 95, 0}));
            shooting.Spawn(target);
        }
        shooting.firing = true;
        shooting.Update(.05f);
        shooting.firing = false;
        for (int i = 0; i < 10; ++i)
        {
            shooting.Update(.05f);
        }
        const auto targets = shooting.scene.Actors<Enemy>();
        Require(targets[0].health < 100 && targets[1].health < 100 && targets[2].health == 100 &&
                    targets[0].health > 70 && targets[1].health > 70,
                "Piercing shot failed to hit exactly two enemies once each");
        shooting.Spawn(Prop(PropKind::Crate, {1, -50.8f}, .3f, 4, 20));
        Require(shooting.Dash({1, 0}), "Collision dash could not start");
        shooting.Move({}, .18f, false);
        Require(shooting.PlayerPosition().x < .7f && shooting.Walkable(shooting.PlayerPosition()),
                "Dash passed through a solid obstacle");
        GameWorld world(42);
        world.Start();
        world.scene.Clear<Enemy>();
        world.SetPlayerPosition(world.RelayPosition(0) + Vec2{.9f, 0});
        world.Interact();
        Require(world.RestoredCount() == 0, "Relay bypassed actual facility repair");
        for (int step = 0; step < 2000 && !(world.FacilityReady(0) && world.FacilityReady(1) &&
                                            world.FacilityReady(2));
             ++step)
        {
            world.Update(.1f);
        }
        Require(world.FacilityReady(0) && world.FacilityReady(1) && world.FacilityReady(2),
                "An actual village facility failed to become ready");
        world.view = View::Shop;
        world.stats.scrap = 30;
        Require(world.BuyUpgrade(1) && world.stats.scrap == 18 && world.stats.weaponTier == 1,
                "Workshop weapon purchase failed");
        Require(world.BuyUpgrade(2) && world.stats.supplies == 1 && world.stats.scrap == 10,
                "Workshop supply purchase failed");
        world.stats.health = 1;
        world.view = View::Explore;
        world.UseSupply();
        Require(world.stats.supplies == 0 && world.stats.health > 1,
                "Emergency supply did not heal the player");
        world.stats.level = 6;
        world.view = View::Perks;
        Require(world.PendingPerks() == 3, "Crossed level milestones lost perk choices");
        world.ChoosePerk(0);
        world.ChoosePerk(0);
        Require(world.PendingPerks() == 2, "Duplicate perk was selected twice");
        world.ChoosePerk(1);
        world.ChoosePerk(2);
        Require(world.view == View::Explore && world.PendingPerks() == 0,
                "Perk selections did not complete");
        world.SetPlayerPosition({0, -50});
        Require(world.Dash({1, 0}) && !world.Dash({1, 0}), "Dash ignored cooldown");
        const auto start = world.PlayerPosition();
        world.Move({}, .18f, false);
        Require(world.Walkable(world.PlayerPosition()) &&
                    Length(GameWorld::Project(world.PlayerPosition() - start)) > 100,
                "Dash did not move the player on walkable terrain");
        for (int index : {2, 0, 1})
        {
            world.SetPlayerPosition(world.RelayPosition(index) + Vec2{.9f, 0});
            world.Interact();
        }
        Require(world.phase == ChapterPhase::Warning,
                "Alternate repair order did not start warning");
        world.view = View::Map;
        world.Update(20);
        Require(world.warningRemaining == 3 && !world.CanFastTravel(),
                "Warning advanced in map view or allowed teleport");
        world.view = View::Explore;
        world.Update(3);
        world.Update(.1f);
        Require(world.phase == ChapterPhase::Survival && world.survivalRemaining > 179 &&
                    !world.scene.Actors<Enemy>().empty(),
                "Survival failed to generate pursuers");
        for (const auto& enemy : world.scene.Actors<Enemy>())
        {
            Require(enemy.pursuit && world.Walkable(enemy.Position()) &&
                        Length(GameWorld::Project(enemy.Position() - world.PlayerPosition())) >
                            1400,
                    "Pursuer spawned beside the player or inside a collider");
        }
        world.view = View::Perks;
        const float remaining = world.survivalRemaining;
        world.Update(20);
        Require(world.survivalRemaining == remaining, "Perk menu did not pause survival");
        world.view = View::Explore;
        world.stats.scrap += 99;
        world.invulnerability = 0;
        world.dashRemaining = 0;
        world.DamagePlayer(99999);
        Require(world.RetrySurvival() && world.RestoredCount() == 3 && world.stats.scrap == 10 &&
                    world.phase == ChapterPhase::Warning && world.ValidatePlanet(),
                "Survival retry did not restore its preparation checkpoint");
    }

    void VerifyVillageArchitecture(const GameWorld& world)
    {
        const char* themes[] = {"Nomad", "Residential", "Garden", "Harbor", "Spire"};
        for (int village = 0; village < PlanetRules::VillageCount; ++village)
        {
            const std::string prefix = "Village." + std::string(themes[village]) + ".";
            std::map<std::string, int> types;
            for (const auto& entry : world.planet.homes)
            {
                const auto& home = entry.second;
                if (home.village != village)
                {
                    continue;
                }
                const auto* prop = world.scene.Find<Prop>(home.actor);
                Require(prop && prop->modelBinding.find(prefix + "Home") == 0,
                        "A village home lost its regional architectural profile");
                Require(world.Walkable(home.entrance), "Architecture obstructed a home door");
                ++types[prop->modelBinding];
            }
            Require(types.size() == 3, "Village architecture collapsed to one repeated home");
            for (const auto& type : types)
            {
                Require(type.second == 12, "Village home variants are unevenly distributed");
            }
            int landmarks = 0;
            for (const auto& prop : world.scene.Actors<Prop>())
            {
                if (prop.modelBinding.find(prefix) == 0 && !world.planet.homes.count(prop.Id()))
                {
                    ++landmarks;
                }
            }
            Require(landmarks == 3, "Village-specific landmark placement is incomplete");
        }
        for (const auto& facility :
             {std::make_pair(world.planet.recovery.pump, "Facility.WaterPump"),
              std::make_pair(world.planet.garden.bed, "Facility.IrrigationBed"),
              std::make_pair(world.planet.harbor.terminal, "Facility.CargoTerminal")})
        {
            const auto* prop = world.scene.Find<Prop>(facility.first);
            Require(prop && prop->modelBinding == facility.second,
                    "A recovery facility is using a generic decoration mesh");
            for (const auto& entry : world.planet.homes)
            {
                if (entry.second.village != world.VillageAt(prop->Position()))
                {
                    continue;
                }
                const auto* home = world.scene.Find<Prop>(entry.first);
                Require(prop->Width() >= 2 * home->Width() && prop->Depth() >= 2 * home->Depth(),
                        "Quest facility must be at least twice as wide and deep as a home");
            }
            const auto entrance = prop->Position() + Vec2{0, PlanetRules::FacilityFrontOffset};
            Require(world.Walkable(entrance) && !world.Walkable(prop->Position()),
                    "Quest facility collision obstructed the service yard");
        }
    }

    void Capture(Game& game, int width, int height, const std::filesystem::path& file)
    {
        game.Render();
        glFinish();
        Require(glGetError() == GL_NO_ERROR, "OpenGL error while rendering verification frame");
        std::vector<unsigned char> pixels(width * height * 4);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());
        Require(glGetError() == GL_NO_ERROR, "OpenGL framebuffer readback failed");
        int lit = 0;
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            if (pixels[i] + pixels[i + 1] + pixels[i + 2] > 70)
            {
                ++lit;
            }
        }
        Require(lit > width * height / 20, "Rendered framebuffer is blank or nearly black");
        BITMAPFILEHEADER header = {};
        header.bfType = 0x4d42;
        header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        header.bfSize = header.bfOffBits + (DWORD)pixels.size();
        BITMAPINFOHEADER info = {};
        info.biSize = sizeof(info);
        info.biWidth = width;
        info.biHeight = height;
        info.biPlanes = 1;
        info.biBitCount = 32;
        info.biCompression = BI_RGB;
        std::ofstream out(file, std::ios::binary);
        out.write((char*)&header, sizeof(header));
        out.write((char*)&info, sizeof(info));
        out.write((char*)pixels.data(), pixels.size());
        Require(out.good(), "Could not write verification screenshot");
    }

    void VerifyMeshCache(Renderer& renderer)
    {
        Canvas canvas;
        Require(canvas.CachedMeshCount() == 0, "Canvas meshes should be created lazily");
        renderer.BeginSceneCapture();
        canvas.SetView(renderer.View());
        glDisable(GL_DEPTH_TEST);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        const int before = RenderStats::DrawCallCount();
        canvas.Rect(20, 20, 40, 40, Color(0xff0000, .5f));
        canvas.Ellipse({40, 40}, 12, 12, Color(0x0000ff, .5f));
        canvas.Flush();
        Require(RenderStats::DrawCallCount() == before + 1,
                "Alternating rectangles and discs still split the instance batch");
        unsigned char pixel[4] = {};
        const auto view = renderer.View();
        const int px = int((40 - view.origin.x) * renderer.SceneWidth() / view.width);
        const int py = int((40 - view.origin.y) * renderer.SceneHeight() / view.height);
        glReadPixels(px, renderer.SceneHeight() - py - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        Require(std::abs((int)pixel[0] - 64) <= 3 && pixel[1] <= 3 &&
                    std::abs((int)pixel[2] - 128) <= 3,
                "Mesh batching changed transparent draw order");

        for (int pass = 0; pass < 3; ++pass)
        {
            float scale = 1 + pass * .3f;
            canvas.Triangle({200, 20}, {220, 20}, {210, 40}, Color(0xffffff));
            canvas.Rect(200, 60, 20 * scale, 20, Color(0xffcc88));
            canvas.Line({200, 100}, {230, 110}, Color(0xffffff), 3);
            canvas.Ellipse({280, 40}, 20 * scale, 7 * scale, Color(0x88ccff));
            canvas.Ellipse({280, 90}, 20 * scale, 7 * scale, Color(0x88ccff), false, 2);
            canvas.Glow({340, 50}, 22 * scale, 30, Color(0x88ffaa, .5f));
            canvas.Flush();
            Require(canvas.CachedMeshCount() == 1,
                    "Repeated shapes created size/color-dependent mesh cache entries");
        }
        // More than one instance-buffer batch must not create any new topology.
        for (int i = 0; i < 5000; ++i)
        {
            canvas.Rect(400 + (i % 100) * 2.f, 20 + (i / 100) * 2.f, 1, 1, Color(0xffffff));
        }
        canvas.Flush();
        Require(canvas.CachedMeshCount() == 1, "Instance batch overflow recreated mesh data");
        Require(glGetError() == GL_NO_ERROR,
                "Cached mesh / instance rendering produced a GL error");
        renderer.EndSceneCaptureAndComposite();
        Require(glGetError() == GL_NO_ERROR,
                "Canvas instance attributes leaked into post-processing");
    }

    void VerifyCompanionFollowing()
    {
        GameWorld world(42);
        world.scene.Clear<Enemy>();
        // An empty extension isolates follow movement from combat and existing town buildings.
        world.Spawn(Terrain({0, 30}, 6, 100, 40));
        world.SetPlayerPosition({3, 60});
        world.SetCaptainPosition({1.6f, 60});
        world.Start();
        int stationaryFrames = 0;
        for (int frame = 0; frame < 280; ++frame)
        {
            const float dt = frame < 120 ? 1 / 60.f : frame < 200 ? 1 / 30.f : .05f;
            const Vec2 previous = world.CaptainPosition();
            world.Move({1, 0}, dt, frame >= 200);
            world.Update(dt);
            const float traveled = Length(GameWorld::Project(world.CaptainPosition() - previous));
            if (frame > 30 && traveled < .001f)
            {
                ++stationaryFrames;
            }
            Require(traveled <= world.stats.MoveSpeed() * 1.8f * dt + .01f,
                    "Companion exceeded its follow speed budget");
            Require(world.Walkable(world.CaptainPosition(), .15f),
                    "Companion left the collision-tested floor");
        }
        Require(stationaryFrames == 0, "Companion stopped for a frame between path waypoints");
        for (int i = 0; i < 180; ++i)
        {
            world.Move({}, 1 / 60.f, false);
            world.Update(1 / 60.f);
        }
        const float gap =
            Length(GameWorld::Project(world.PlayerPosition() - world.CaptainPosition()));
        Require(gap >= 43.9f && gap < 65, "Companion did not settle at its following distance");
        const Vec2 stopped = world.CaptainPosition();
        for (int i = 0; i < 30; ++i)
        {
            world.Update(1 / 60.f);
        }
        Require(GameWorld::Distance(world.CaptainPosition(), stopped) < .001f,
                "Companion oscillated after the player stopped");
        world.Spawn(Prop(PropKind::Crate, {6, 60}, 1.2f, 2, 40));
        world.SetCaptainPosition({3, 60});
        world.SetPlayerPosition({10, 60});
        const auto route = world.FindRoute(world.CaptainPosition(), world.PlayerPosition());
        Require(!route.empty(), "Companion collision fixture is unreachable");
        world.trail.assign(route.begin(), route.end());
        for (int i = 0; i < 300; ++i)
        {
            world.Move({}, .05f, false);
            world.Update(.05f);
            // A frame may contain several legs around a corner, rather than one straight chord.
            Require(world.Walkable(world.CaptainPosition(), .15f),
                    "Companion cut through a solid prop while consuming waypoints");
        }
        Require(GameWorld::Distance(world.CaptainPosition(), world.PlayerPosition()) < 2,
                "Companion failed to follow a route around an obstacle");
    }

    void FinishDialogue(GameWorld& w)
    {
        for (int n = 0; n < 20 && !w.dialogue.empty(); ++n)
        {
            w.Advance();
        }
    }

    // Routes use the same collision-tested movement function as keyboard input.
    void WalkTo(GameWorld& w, Vec2 target, float reach = 1.3f)
    {
        std::vector<Vec2> path;
        float best = 1e9f;
        for (int i = 0; i < 16; ++i)
        {
            float angle = i * 6.283185f / 16;
            Vec2 approach = target + Vec2{std::cos(angle), std::sin(angle)} * (reach * .9f);
            auto candidate = w.FindRoute(w.PlayerPosition(), approach);
            if (candidate.empty())
            {
                continue;
            }
            float length = 0;
            Vec2 previous = w.PlayerPosition();
            for (Vec2 point : candidate)
            {
                length += Length(GameWorld::Project(point - previous));
                previous = point;
            }
            if (length < best)
            {
                best = length;
                path = std::move(candidate);
            }
        }
        Require(!path.empty(), "A quest or memory target is unreachable");
        for (Vec2 goal : path)
        {
            int guard = 0;
            while (GameWorld::Distance(w.PlayerPosition(), goal) > .025f && guard++ < 30000)
            {
                Vec2 d = GameWorld::Project(goal) - GameWorld::Project(w.PlayerPosition());
                float remaining = Length(d);
                float dt = (std::min)(1 / 120.f, remaining / w.stats.MoveSpeed());
                w.Move(d, dt, false);
                w.Update(dt);
                Require(w.Walkable(w.PlayerPosition()), "Player penetrated a collider");
            }
            if (guard >= 30000)
            {
                throw std::runtime_error("Movement stalled near target " +
                                         std::to_string(target.x) + "," + std::to_string(target.y) +
                                         " at " + std::to_string(w.PlayerPosition().x) + "," +
                                         std::to_string(w.PlayerPosition().y));
            }
        }
        w.Move({}, 0, false);
        w.Update(.016f);
        for (int i = 0;
             i < 180 && GameWorld::Distance(w.PlayerPosition(), w.CaptainPosition()) > 1.4f; ++i)
        {
            w.Update(1 / 60.f);
        }
        Require(GameWorld::Distance(w.PlayerPosition(), w.CaptainPosition()) < 2.f,
                "Companion failed to follow the collision-tested route");
    }

    void SkipDialogue(GameWorld& w)
    {
        for (int guard = 0; w.view == View::Dialogue && guard < 64; ++guard)
        {
            w.Interact();
        }
        w.Update(.016f);
        for (int guard = 0; w.view == View::Dialogue && guard < 64; ++guard)
        {
            w.Interact();
        }
    }

    // NPCs are approached closely so a neighbour never takes the conversation.
    void TalkTo(GameWorld& w, ActorId actor, float reach = 1.1f)
    {
        WalkTo(w, w.scene.Find(actor)->Position(), reach);
        w.Interact();
        SkipDialogue(w);
    }

    void ClearCamp(GameWorld& w, int camp)
    {
        for (auto& enemy : w.scene.Actors<Enemy>())
        {
            if (enemy.camp == camp)
            {
                enemy.health = 0;
            }
        }
        w.Update(.016f);
    }

    template <typename Done> void RunUntil(GameWorld& w, Done done, float seconds)
    {
        for (float t = 0; t < seconds && !done(); t += .05f)
        {
            w.stats.health = 1e6f;
            w.Update(.05f);
        }
    }

    // 네메아: free-order records, NPC handover, analysis, shop, boss retry and defeat, open
    // ending, relay wave success and abort, and the save file.
    void VerifyNemea()
    {
        using namespace NemeaRules;
        GameWorld w(42, 1);
        w.Start();
        auto& n = w.nemea;
        Require(w.ValidatePlanet() && OpenedNemea(w).ValidateNavigation(), "네메아 layout invalid");
        Require(n.stage == NemeaStage::Investigating && !w.NemeaShopAvailable() &&
                    !w.WaveAvailable() && w.FindRoute(w.PlayerPosition(), n.bossSpawn).empty(),
                "네메아 did not start sealed in the investigation stage");
        {
            // Kael covers Liv: with Liv holding fire, an enemy in reach still takes damage.
            GameWorld support = w;
            support.scene.Clear<Enemy>();
            Enemy target;
            target.kind = EnemyKind::ShardCrawler;
            target.SetPosition(support.PlayerPosition() + Vec2{3, 0});
            target.home = target.Position();
            target.health = target.maxHealth = 1e4f;
            const ActorId id = support.Spawn(target).Id();
            bool companionShot = false;
            for (int i = 0; i < 120; ++i)
            {
                support.stats.health = 1e6f;
                support.Update(1 / 60.f);
                for (const auto& shot : support.scene.Actors<Projectile>())
                {
                    companionShot = companionShot || shot.companion;
                }
            }
            const auto* hit = support.scene.Find<Enemy>(id);
            Require(companionShot && hit && hit->health < 1e4f,
                    "Kael did not support Liv with covering fire");
        }
        w.stats.health = 1e6f;
        TalkTo(w, n.arin, .5f);
        Require(n.metArin, "Arin's first meeting did not play");

        ClearCamp(w, ArchiveCamp);
        TalkTo(w, n.archiveTerminal);
        Require(n.originalHeld, "The original record module was not taken");

        ClearCamp(w, RuinsCamp);
        TalkTo(w, n.powerNode);
        Require(n.picoPowered && n.pico == PicoState::Departing && n.shopOpen,
                "Powering the node did not send Pico or open the shop");
        RunUntil(
            w,
            [&]
            {
                return n.executionDelivered;
            },
            120);
        Require(n.pico == PicoState::Delivered && !n.executionByPlayer,
                "Pico did not deliver the execution record");

        TalkTo(w, n.arin, .5f);
        Require(n.originalDelivered && n.stage == NemeaStage::Analyzing,
                "Delivering both records did not start the analysis");
        RunUntil(
            w,
            [&]
            {
                return n.stage == NemeaStage::AnalysisReady;
            },
            120);
        Require(n.stage == NemeaStage::AnalysisReady, "The analysis did not finish");
        TalkTo(w, n.arin, .5f);
        Require(n.stage == NemeaStage::BossReady &&
                    !w.FindRoute(w.PlayerPosition(), n.bossSpawn).empty(),
                "The comparison did not open the signal core");

        // Rook walks home from the archive; talking to him leads straight into his shop.
        RunUntil(
            w,
            [&]
            {
                return n.rookWalk.arrived;
            },
            120);
        w.stats.scrap = 100;
        TalkTo(w, n.rook, .5f);
        Require(w.view == View::Shop, "Talking to Rook did not open the stat shop");
        const int cost = ShopCost(0, 0);
        const float before = w.stats.MaxHealth();
        Require(w.BuyStat(0) && w.stats.upgrades[0] == 1 && w.stats.scrap == 100 - cost &&
                    w.stats.MaxHealth() > before,
                "Stat purchase did not charge scrap and raise max health");
        w.stats.upgrades[2] = ShopMaxLevel[2];
        Require(!w.BuyStat(2) && w.stats.scrap == 100 - cost, "A capped stat could be bought");
        w.view = View::Explore;
        w.stats.health = 1e6f;

        TalkTo(w, n.wardenTerminal);
        w.Update(.016f);
        Require(w.BossFightActive() && w.scene.Find<Enemy>(n.boss) && !w.NemeaShopAvailable() &&
                    !w.SaveProgress(),
                "The Warden terminal did not start a locked boss fight");
        w.invulnerability = 0;
        w.DamagePlayer(1e7f);
        Require(w.view == View::Defeat && w.RetryBoss() && w.BossFightActive() &&
                    w.view == View::Explore &&
                    w.scene.Find<Enemy>(n.boss)->health == w.scene.Find<Enemy>(n.boss)->maxHealth,
                "Boss retry did not restore the checkpoint");
        const int scrapBeforeBoss = w.stats.scrap;
        w.scene.Find<Enemy>(n.boss)->health = 0;
        w.Update(.016f);
        Require(n.storyCompleted && n.bossDefeated && n.stage == NemeaStage::Complete &&
                    w.stats.scrap == scrapBeforeBoss + BossScrapReward && w.WaveAvailable(),
                "Boss defeat did not complete the story once");
        w.stats.health = 1e9f;
        for (const auto& enemy : w.scene.Actors<Enemy>())
        {
            Require(enemy.kind != EnemyKind::SealGuardian, "The story boss came back");
        }

        RunUntil(
            w,
            [&]
            {
                return n.arinWalk.arrived;
            },
            120);
        TalkTo(w, n.arin, .5f);
        SkipDialogue(w);
        w.Update(.016f);
        Require(n.returnTalked && n.endingSeen && w.view == View::Ending,
                "The return conversation did not lead to the open ending");
        w.view = View::Explore;

        TalkTo(w, n.waveRelay);
        w.Update(.016f);
        Require(w.WaveRunning() && !w.NemeaShopAvailable(), "The relay did not start a wave");
        const int scrapBeforeWave = w.stats.scrap;
        int peak = 0;
        for (int i = 0; i < 2000 && w.WaveRunning(); ++i)
        {
            w.stats.health = 1e9f;
            w.Update(.1f);
            int gunners = 0, rams = 0, emitters = 0, total = 0;
            for (const auto& enemy : w.scene.Actors<Enemy>())
            {
                if (enemy.camp != WaveCamp)
                {
                    continue;
                }
                ++total;
                gunners += enemy.kind == EnemyKind::EchoGunner;
                rams += enemy.kind == EnemyKind::BreachRam;
                emitters += enemy.kind == EnemyKind::SealEmitter;
            }
            peak = (std::max)(peak, total);
            Require(total <= WaveEnemyLimit && gunners <= WaveGunnerLimit && rams <= WaveRamLimit &&
                        emitters <= WaveEmitterLimit,
                    "Wave exceeded its enemy caps");
        }
        Require(!w.WaveRunning() && n.wave.cleared == 1 && peak > 0 &&
                    w.stats.scrap >= scrapBeforeWave + WaveScrapReward + WaveFirstScrapBonus,
                "The 180-second wave did not succeed with its first reward");
        for (const auto& enemy : w.scene.Actors<Enemy>())
        {
            Require(enemy.camp != WaveCamp, "Wave enemies were left after the wave");
        }
        for (const auto& bullet : w.scene.Actors<Projectile>())
        {
            Require(!bullet.hostile, "Hostile shots were left after the wave");
        }

        TalkTo(w, n.waveRelay);
        w.Update(.016f);
        RunUntil(
            w,
            [&]
            {
                return n.wave.warning <= 0;
            },
            5);
        w.SetPlayerPosition(n.campCenter);
        w.Update(.05f);
        Require(!w.WaveRunning() && n.wave.cleared == 1 && n.wave.round == 2,
                "Returning to the camp did not abort the wave without reward");

        w.invulnerability = 0;
        w.stats.health = 1;
        w.DamagePlayer(1e7f);
        Require(w.view == View::Defeat && !w.ResumeAtCamp() && w.view == View::Explore &&
                    w.Tile((int)std::round(w.PlayerPosition().x),
                           (int)std::round(w.PlayerPosition().y)) == 0,
                "Defeat on 네메아 did not resume at the camp");

        w.view = View::Map;
        Require(w.CanFastTravelTo(Ruins) && w.TravelToVillage(Ruins) && w.view == View::Explore &&
                    w.VillageAt(w.PlayerPosition()) == Ruins,
                "Fast travel to a visited 네메아 zone failed");

        Require(w.SaveProgress() && GameWorld::HasSaveFile(), "네메아 progress was not saved");
        GameWorld loaded(1, 0);
        Require(GameWorld::LoadProgress(loaded) && loaded.planetIndex == 1 &&
                    loaded.nemea.storyCompleted && loaded.nemea.wave.cleared == 1 &&
                    loaded.stats.upgrades == w.stats.upgrades &&
                    loaded.stats.scrap == w.stats.scrap && loaded.ValidatePlanet() &&
                    !loaded.scene.Find(loaded.nemea.coreBarrier),
                "The save file did not restore story, purchases and wave records");
    }
} // namespace

int RunPrototypeVerification(Game& game, Renderer& renderer, int width, int height,
                             const std::filesystem::path& output)
{
    std::filesystem::create_directories(output);
    std::ofstream report(output / "verification.txt");
    SaveFileGuard saveGuard;
    try
    {
        // Opt-in only: this suite is run by the user with --verify, never at normal startup.
        VerifySceneGraph();
        VerifyWindowInput();
        report << "PASS GLFW control mapping, high-DPI, adaptive aspect and zero-size input math\n";
        VerifySpriteAnimation();
        VerifyCompanionFollowing();
        report << "PASS continuous companion following, variable frame times, stop distance and "
                  "obstacle avoidance\n";
        report << "PASS sprite movement, all 32 walk frames, loop, idle, facing\n";
        VerifyLowPolyModels(renderer);
        report << "PASS GLB parsing, model caches, shared NPC skeleton, interpolation, clips and "
                  "GPU draws\n";
        VerifyMonitoring();
        report << "PASS monitoring schema, JSON escaping, bounded events, session identity\n";
        VerifyPlanetSimulation();
        VerifySettlementRecovery();
        VerifyGardenRecovery();
        VerifyChapterMechanics();
        VerifyNemea();
        report << "PASS 네메아 records, NPC handover, analysis, stat shop, boss retry and defeat, "
                  "open ending, relay wave caps/success/abort and save file\n";
        report << "PASS actual repair gates, workshop, supplies, perks, dash, survival and "
                  "checkpoint\n";
        report
            << "PASS garden manual/autonomous delivery, pickup arbitration, pause and completion\n";
        report << "PASS autonomous NPC handover, repair, pause, player assistance and lasting "
                  "results\n";
        report
            << "PASS five villages, 150 residents, home ownership, delayed letters and migration\n";
        VerifyActorWorld();
        report << "PASS actor hierarchy, reparenting, activity, lifetime, copy, render order, "
                  "collision\n";
        VerifyMeshCache(renderer);
        report
            << "PASS lazy GPU mesh cache, reuse across transforms, alpha order, instance batches\n";
        for (uint32_t seed = 1; seed <= 64; ++seed)
        {
            GameWorld generated(seed);
            Require(generated.ValidateNavigation(), "Generated navigation is disconnected");
            Require(generated.ValidatePlanet(), "Generated planet/home layout is invalid");
            Require(generated.scene.Actors<Enemy>().size() >= 12, "A farming camp failed to spawn");
            for (const auto& enemy : generated.scene.Actors<Enemy>())
            {
                Require(generated.Walkable(enemy.Position()), "Enemy spawned inside a collider");
                Require(GameWorld::Distance(GameWorld::Project(enemy.Position()),
                                            GameWorld::Project(generated.PlayerPosition())) > 240,
                        "Enemy spawned in the landing safety zone");
            }
        }
        GameWorld sameA(42), sameB(42), different(43);
        Require(sameA.districts.size() == sameB.districts.size(), "Seed is not reproducible");
        bool changed = false;
        for (size_t i = 0; i < sameA.districts.size(); ++i)
        {
            const auto& a = sameA.districts[i];
            const auto& b = sameB.districts[i];
            const auto& c = different.districts[i];
            Require(a.x0 == b.x0 && a.x1 == b.x1 && a.y0 == b.y0 && a.y1 == b.y1,
                    "Same seed generated different rooms");
            changed = changed || a.x0 != c.x0 || a.y0 != c.y0 || a.x1 != c.x1 || a.y1 != c.y1;
        }
        Require(changed, "Distinct seeds did not vary the layout");
        report << "PASS 64 seeds: connected navigation, safe spawn, farming camps; deterministic "
                  "seed\n";

        GameWorld growth(42);
        float damage = growth.stats.Damage(), interval = growth.stats.ShotInterval();
        float health = growth.stats.MaxHealth();
        growth.GainExperience(59);
        Require(growth.stats.level == 1 && growth.stats.experience == 59,
                "XP below threshold failed");
        growth.GainExperience(6);
        Require(growth.stats.level == 2 && growth.stats.experience == 5, "XP overflow was lost");
        Require(growth.stats.Damage() > damage && growth.stats.ShotInterval() < interval &&
                    growth.stats.MaxHealth() > health,
                "Level growth does not affect combat stats");
        growth.GainExperience(2000000000);
        growth.GainExperience(2000000000);
        Require(growth.stats.level == 80 && growth.stats.experience == 0 &&
                    growth.stats.NextLevelExperience() == 0 && growth.stats.ShotInterval() >= .11f,
                "Level 80 cap or minimum cooldown failed");
        report << "PASS XP thresholds, overflow, combat growth, level 80 cap\n";

        GameWorld combat(42);
        combat.Start();
        combat.scene.Clear<Enemy>();
        combat.campReinforcements = false; // Isolate projectile and pickup checks.
        combat.captainSupport = false;
        combat.Spawn(Projectile{combat.PlayerPosition(), {1, 0}, 400, 40, 12, false, false});
        combat.Update(.05f);
        Require(combat.scene.Actors<Projectile>().size() == 1 &&
                    combat.scene.Actors<Projectile>()[0].remaining <= 20.1f,
                "Projectile range is not consumed by distance");
        combat.Update(.05f);
        Require(combat.scene.Actors<Projectile>().empty(), "Projectile exceeded maximum range");
        combat.firing = true;
        combat.Update(.01f);
        int shots = combat.shotsFired;
        combat.Update(.01f);
        Require(shots == 1 && combat.shotsFired == shots, "Shot cooldown was bypassed");
        combat.firing = false;
        combat.scene.Clear<Projectile>();
        combat.DamagePlayer(20);
        float damaged = combat.stats.health;
        combat.DamagePlayer(20);
        Require(combat.stats.health == damaged, "Damage immunity was bypassed");
        combat.AddLoot(LootKind::Health, combat.PlayerPosition());
        combat.AddLoot(LootKind::Weapon, combat.PlayerPosition());
        combat.AddLoot(LootKind::Soul, combat.PlayerPosition(), 60);
        combat.AddLoot(LootKind::Magnet, combat.PlayerPosition());
        combat.Update(.016f);
        Require(combat.stats.health > damaged && combat.stats.weaponTier == 1 &&
                    combat.stats.level == 2 && combat.magnetTime > 0 && combat.itemsCollected == 4,
                "One or more pickup effects failed");
        combat.AddLoot(LootKind::Weapon, combat.PlayerPosition(), 30);
        combat.Update(.016f);
        Require(combat.stats.weaponTier == 20, "Weapon enhancement cap failed");
        Vec2 farLoot = combat.PlayerPosition() + Vec2{1, -1};
        combat.AddLoot(LootKind::Soul, farLoot, 5);
        float previousDistance = GameWorld::Distance(GameWorld::Project(farLoot),
                                                     GameWorld::Project(combat.PlayerPosition()));
        combat.Update(.05f);
        Require(
            !combat.scene.Actors<Loot>().empty() && combat.scene.Actors<Loot>()[0].attracted &&
                GameWorld::Distance(GameWorld::Project(combat.scene.Actors<Loot>()[0].Position()),
                                    GameWorld::Project(combat.PlayerPosition())) < previousDistance,
            "Magnet did not attract a distant item");
        combat.view = View::Map;
        float pausedTime = combat.time, pausedMagnet = combat.magnetTime;
        combat.Update(1);
        Require(combat.time == pausedTime && combat.magnetTime == pausedMagnet,
                "Map did not pause combat timers");
        report
            << "PASS finite range, firing cooldown, damage immunity, four drops, magnet, pause\n";

        // A direct collision regression: solid scenery stops shots before they reach an enemy.
        GameWorld wall(42);
        wall.Start();
        wall.scene.Clear<Enemy>();
        wall.SetPlayerPosition({-5, 1});
        wall.Spawn(Prop{PropKind::Crate, {-4.5f, .5f}, .2f, .2f, 20});
        wall.Spawn(Projectile{wall.PlayerPosition(), {1, 0}, 660, 350, 12, false, false});
        wall.Update(.05f);
        wall.Update(.05f);
        Require(wall.scene.Actors<Projectile>().empty(),
                "Projectile tunneled through solid scenery");

        game.world = GameWorld(42);
        auto& w = game.world;
        VerifyVillageArchitecture(w);
        report
            << "PASS 5 architectural themes, 15 balanced home types, 15 landmarks, 3 facilities\n";
        game.SnapCamera();
        game.ClearInput();
        game.Tick(0);
        for (const auto& prop : w.scene.Actors<Prop>())
        {
            if (prop.kind == PropKind::Memory)
            {
                continue;
            }
            bool bound = false;
            for (ActorId child : prop.Children())
            {
                const auto* model = w.scene.Find<ModelActor>(child);
                bound = bound || (model && model->IsVisible());
            }
            Require(bound, "Default model presentation missed a prop or resident after reset");
        }
        std::array<int, 3> scenery = {};
        for (const auto& prop : w.scene.Actors<Prop>())
        {
            if (prop.kind == PropKind::Rock || prop.kind == PropKind::GroundCover ||
                (prop.kind == PropKind::Tree && prop.modelBinding.empty()))
            {
                Require(!prop.BlocksNavigation(), "Decorative scenery blocks navigation");
                ++scenery[prop.kind == PropKind::Tree ? 0 : prop.kind == PropKind::Rock ? 1 : 2];
            }
        }
        Require(scenery[0] + scenery[1] + scenery[2] >= 1800 &&
                    std::all_of(scenery.begin(), scenery.end(),
                                [](int count)
                                {
                                    return count > 200;
                                }),
                "Map generation did not populate the denser mix of scenery");
        const size_t modelCount = w.scene.Actors<ModelActor>().size();
        Require(modelCount >= 331, "Completed world models are not enabled by default");
        game.Arrow(SpecialKey::ToggleModels, true);
        Require(w.scene.Actors<ModelActor>().empty(), "F8 did not disable model presentation");
        game.Arrow(SpecialKey::ToggleModels, true);
        Require(w.scene.Actors<ModelActor>().size() == modelCount,
                "F8 duplicated or failed to restore model actors");
        game.Arrow(SpecialKey::ReloadModels, true);
        Require(w.scene.Actors<ModelActor>().size() == modelCount && w.ValidatePlanet(),
                "Model reload lost attachments or changed home ownership");
        report << "PASS default LowPoly presentation, reset binding, F8 fallback and F7 reload\n";
        Capture(game, width, height, output / "01-title.bmp");

        // Render each atlas cell using a real speaker label and the in-game dialogue card.
        const std::pair<const char*, const Script*> portraitSamples[] = {
            {"sera", &Story::SeraFirstMeeting}, {"luna", &Story::LunaBlocked},
            {"theo", &Story::TeoIdle},          {"ian", &Story::IanWaiting},
            {"mira", &Story::MiraWaiting},      {"leon", &Story::LeonBlocked},
        };
        for (const auto& [name, lines] : portraitSamples)
        {
            game.Tick(0);
            w.dialogue.assign(lines->begin(), lines->end());
            w.view = View::Dialogue;
            game.Tick(0);
            game.Key('e', true);
            Capture(game, width, height, output / (std::string("30-portrait-") + name + ".bmp"));
            w.dialogue.clear();
            w.view = View::Title;
        }
        game.ClearInput();
        report << "PASS rendered 6 named Elysium dialogue portraits\n";

        game.MouseButton(200, 610, true);
        game.MouseButton(200, 610, false);
        game.Tick(.016f);
        Require(w.view == View::Explore && w.shotsFired == 0, "Title click fired into gameplay");
        const ModelActor* hero = nullptr;
        for (const auto& character : w.scene.Actors<Character>())
        {
            if (!character.captain)
            {
                for (ActorId child : character.Children())
                {
                    if (const auto* model = w.scene.Find<ModelActor>(child))
                    {
                        hero = model;
                    }
                }
            }
        }
        Require(hero && hero->IsVisible() && hero->parts.size() == 1 &&
                    !hero->parts.front().asset->textures.empty(),
                "Textured 3D protagonist is missing from the player");
        const auto& heroPose = *hero->parts.front().pose;
        auto plays = [&](const char* clip)
        {
            return heroPose.ClipIndex() >= 0 &&
                   heroPose.Asset().clips[heroPose.ClipIndex()].name == clip;
        };
        Require(plays("Idle"), "The 3D protagonist did not start idle");
        game.Key('d', true);
        game.Tick(.05f);
        Require(plays("Walk"), "Regular movement did not play the 3D walk clip");
        game.SetRunning(true);
        game.Tick(.05f);
        Require(plays("Run"), "Sprint input did not play the 3D run clip");
        game.ClearInput();
        report << "PASS mixed decorative scenery and textured 3D protagonist idle/walk/run\n";
        game.MouseButton(900, 450, true);
        game.MouseButton(900, 450, false);
        game.Tick(.016f);
        Require(w.shotsFired == 1, "A short click between ticks was lost");
        game.MouseButton(900, 450, true);
        game.Key('m', true);
        game.Tick(.016f);
        game.Key('m', true);
        for (int i = 0; i < 40; ++i)
        {
            game.Tick(.016f);
        }
        Require(w.shotsFired == 1, "Held fire leaked through map closing");
        game.MouseButton(-10, 450, true);
        game.Tick(.016f);
        Require(w.shotsFired == 1, "Letterbox input fired into gameplay");
        Capture(game, width, height, output / "02-farming-hud.bmp");
        game.Key('m', true);
        const Vec2 beforeTravel = w.PlayerPosition();
        // Settlement centers on seed 42's Elysium map, in logical canvas coordinates.
        const Vec2 unvisitedClick = {936, 462};
        const Vec2 landingClick = {475, 386};
        Require(w.HasVisitedVillage(0) && !w.HasVisitedVillage(4),
                "Only the starting village should count as visited at launch");
        game.MouseButton(landingClick.x, landingClick.y, true);
        game.MouseButton(landingClick.x, landingClick.y, false);
        Require(w.view == View::Map && !w.CanFastTravel() &&
                    GameWorld::Distance(w.PlayerPosition(), beforeTravel) < .001f,
                "Map click travelled before a relay was restored");
        Capture(game, width, height, output / "03-random-map.bmp");
        game.Key('m', true);

        GameWorld guarded(42);
        guarded.Start();
        guarded.SetPlayerPosition(guarded.RelayPosition(0) + Vec2{.9f, 0});
        guarded.Update(0);
        Require(guarded.nearby == guarded.relays[0], "Guarded relay test is out of range");
        guarded.Interact();
        Require(guarded.HasVisitedVillage(1), "Entering a village did not record the visit");
        Require(!guarded.CanFastTravel(), "A guarded relay incorrectly unlocked travel");
        report << "PASS UI click consumption, short click, release, map fire reset, letterbox "
                  "rejection\n";

        // Isolate navigation and story progression from enemy damage and perk selection.
        w.scene.Clear<Enemy>();
        w.scene.Clear<Projectile>();
        w.campReinforcements = false;
        w.stats.perks = {true, true, true};
        for (int step = 0;
             step < 2000 && !(w.FacilityReady(0) && w.FacilityReady(1) && w.FacilityReady(2));
             ++step)
        {
            w.Update(.1f);
        }
        for (int i = 0; i < 3; ++i)
        {
            WalkTo(w, w.MemoryPosition(i));
            w.Interact();
            FinishDialogue(w);
            Require(w.found[i], "Memory is not interactable on the random map");
            WalkTo(w, w.RelayPosition(i));
            w.Interact();
            FinishDialogue(w);
            Require(w.restored[i], "Relay is not interactable on the random map");
            if (i == 0)
            {
                Require(w.CanFastTravel(), "The first restored relay did not unlock travel");
                Require(w.CanFastTravelTo(0) && w.CanFastTravelTo(1) && !w.CanFastTravelTo(4),
                        "Travel eligibility did not match the player's visited villages");
                guarded.restored = w.restored;
                guarded.SetCaptainPosition(guarded.rooms[4]);
                guarded.Update(0);
                guarded.view = View::Map;
                const Vec2 guardedOrigin = guarded.PlayerPosition();
                Require(!guarded.TravelToVillage(4) && guarded.view == View::Map &&
                            GameWorld::Distance(guarded.PlayerPosition(), guardedOrigin) < .001f,
                        "Companion arrival unlocked travel for the player");
                guarded.SetCaptainPosition(guardedOrigin);
                for (int village = 0; village < PlanetRules::VillageCount; ++village)
                {
                    guarded.view = View::Explore;
                    guarded.SetPlayerPosition(guarded.rooms[village] + Vec2{9, 0});
                    guarded.Update(0);
                    guarded.view = View::Map;
                    Require(guarded.TravelToVillage(village),
                            "A village had no safe arrival with its original enemies");
                    for (const auto& enemy : guarded.scene.Actors<Enemy>())
                    {
                        Require(GameWorld::Distance(guarded.PlayerPosition(), enemy.Position()) >=
                                    3,
                                "Fast travel landed near an active enemy");
                    }
                }

                game.Key('m', true);
                const Vec2 beforeBlockedClick = w.PlayerPosition();
                game.MouseButton(unvisitedClick.x, unvisitedClick.y, true);
                game.MouseButton(unvisitedClick.x, unvisitedClick.y, false);
                Require(w.view == View::Map &&
                            GameWorld::Distance(w.PlayerPosition(), beforeBlockedClick) < .001f,
                        "Clicking an unvisited village allowed fast travel");
                game.MouseButton(720, 310, true);
                game.MouseButton(720, 310, false);
                Require(w.view == View::Map, "Clicking wilderness closed the map");
                game.MouseButton(320, 679, true);
                game.MouseButton(320, 679, false);
                Require(w.view == View::Map, "Clicking the district artwork triggered travel");
                game.Pointer(landingClick.x, landingClick.y);
                Capture(game, width, height, output / "03-fast-travel-unlocked.bmp");
                const int shots = w.shotsFired;
                game.MouseButton(landingClick.x, landingClick.y, true);
                game.Tick(.016f);
                game.MouseButton(landingClick.x, landingClick.y, false);
                Require(w.view == View::Explore && w.shotsFired == shots &&
                            GameWorld::Distance(w.PlayerPosition(), w.rooms[0]) < 8 &&
                            GameWorld::Distance(w.PlayerPosition(), w.CaptainPosition()) < 1.5f &&
                            w.Walkable(w.PlayerPosition()) && w.Walkable(w.CaptainPosition(), .15f),
                        "Map click failed to bring the player and companion to the chosen village");
                report
                    << "PASS guarded relay, visited-only travel, all villages and safe map click\n";
            }
        }
        Require(w.phase == ChapterPhase::Warning && w.RestoredCount() == 3,
                "Three actual facility activations did not start the survival warning");
        w.invulnerability = 1000;
        w.Update(3);
        Require(w.phase == ChapterPhase::Survival, "Warning did not lead to the survival phase");
        for (int i = 0; i < 250; ++i)
        {
            w.Update(.1f);
        }
        game.SnapCamera();
        game.Tick(0);
        Capture(game, width, height, output / "04-survival.bmp");
        w.invulnerability = 0;
        w.dashRemaining = 0;
        w.DamagePlayer(9999);
        Require(w.view == View::Defeat, "Survival damage did not defeat the player");
        game.Key('r', true);
        Require(w.phase == ChapterPhase::Warning && w.RestoredCount() == 3 &&
                    w.view == View::Explore && w.ValidatePlanet(),
                "Normal retry input lost restored settlements");
        w.invulnerability = 1000;
        w.Update(3);
        for (int i = 0; i < 1810 && w.phase == ChapterPhase::Survival; ++i)
        {
            w.Update(.1f);
        }
        Require(w.phase == ChapterPhase::DepartureReady && w.scene.Actors<Enemy>().empty(),
                "180-second survival did not unlock a safe departure");
        Require(Length(w.Objective() - w.ShipBoardingPosition()) < .01f &&
                    !w.Walkable(w.ShipPosition()) && w.Walkable(w.ShipBoardingPosition()),
                "Nomad boarding objective does not lead to an open point beside the hull");
        WalkTo(w, w.ShipBoardingPosition(), PlanetRules::NomadBoardingReach);
        game.SnapCamera();
        game.Tick(0);
        Capture(game, width, height, output / "21-nomad-landing.bmp");
        w.Interact();
        Require(w.view == View::Ending && w.phase == ChapterPhase::Departing,
                "Ship interaction did not complete the chapter");
        Capture(game, width, height, output / "06-departure.bmp");
        const int departingLevel = w.stats.level, departingScrap = w.stats.scrap;
        game.Key(13, true);
        game.Tick(0);
        Require(w.planetIndex == 1 && w.view == View::Explore && w.stats.level == departingLevel &&
                    w.stats.scrap == departingScrap && OpenedNemea(w).ValidateNavigation() &&
                    w.ValidatePlanet(),
                ("Ship departure failed: planet=" + std::to_string(w.planetIndex) +
                 " view=" + std::to_string((int)w.view) +
                 " level=" + std::to_string(w.stats.level) + "/" + std::to_string(departingLevel) +
                 " scrap=" + std::to_string(w.stats.scrap) + "/" + std::to_string(departingScrap) +
                 " navigation=" + std::to_string(OpenedNemea(w).ValidateNavigation()) +
                 " planetValid=" + std::to_string(w.ValidatePlanet()))
                    .c_str());
        Capture(game, width, height, output / "14-ruins-arrival.bmp");
        game.Key('m', true);
        Capture(game, width, height, output / "15-ruins-map.bmp");
        game.Key('m', true);
        report << "PASS real facility activation, 180-second survival, retry, ship and second "
                  "planet\n";

        game.world = GameWorld(42);
        w.Start();
        w.GainExperience(60);
        game.Tick(0);
        Require(w.view == View::Perks, "Normal level-up entry did not open the perk menu");
        Capture(game, width, height, output / "16-perk-choice.bmp");
        const int shotsBeforeChoice = w.shotsFired;
        game.MouseButton(700, 320, true);
        game.MouseButton(700, 320, false);
        game.Tick(0);
        Require(w.stats.perks[0] && w.view == View::Explore && w.shotsFired == shotsBeforeChoice,
                "Perk click did not choose the perk or leaked a shot");
        w.planet.harbor.complete = true;
        w.stats.scrap = 30;
        w.SetPlayerPosition(w.scene.Find(w.planet.harbor.terminal)->Position() +
                            Vec2{0, PlanetRules::FacilityFrontOffset});
        game.Key('e', true);
        Require(w.view == View::Shop, "Workshop interaction did not open the shop");
        Capture(game, width, height, output / "17-workshop.bmp");
        game.Key('2', true);
        Require(w.stats.weaponTier == 1 && w.stats.scrap == 18, "Workshop purchase input failed");
        game.Key(27, true);
        Require(w.view == View::Explore, "Closing the workshop did not restore exploration");

        game.world = GameWorld(42);
        w.Start();
        w.scene.Clear<Enemy>();
        w.stats.perks = {true, true, true};
        for (int i = 0; i < 1000 && w.planet.recovery.stage != RecoveryStage::HandingOver; ++i)
        {
            w.Update(.1f);
        }
        Require(w.planet.recovery.stage == RecoveryStage::HandingOver,
                "Recovery scene did not reach a visible handover");
        w.SetPlayerPosition(w.rooms[1] + Vec2{0, 3});
        w.SetCaptainPosition(w.PlayerPosition() + Vec2{-.5f, .7f});
        game.SnapCamera();
        game.Tick(0);
        Capture(game, width, height, output / "09-recovery-handover.bmp");
        for (int i = 0; i < 1000 && w.planet.recovery.stage != RecoveryStage::Complete; ++i)
        {
            w.Update(.1f);
        }
        Require(w.planet.recovery.stage == RecoveryStage::Complete,
                "Recovery scene did not reach the working water facility");
        game.Tick(0);
        Capture(game, width, height, output / "10-recovery-complete.bmp");
        game.Key('j', true);
        Capture(game, width, height, output / "11-recovery-journal.bmp");
        game.Key('j', true);
        game.Key(GlfwInput::Character(GLFW_KEY_TAB), true);
        Require((w.planet.selectedProject == 1),
                "Tab did not select the garden project through normal input");
        for (int i = 0; i < 1500 && w.planet.garden.stage != GardenStage::Complete; ++i)
        {
            w.Update(.1f);
        }
        Require(w.planet.garden.stage == GardenStage::Complete,
                "Garden preview failed to complete");
        w.SetPlayerPosition(w.rooms[2] + Vec2{0, 3});
        w.SetCaptainPosition(w.PlayerPosition() + Vec2{-.5f, .7f});
        game.SnapCamera();
        game.Tick(0);
        Capture(game, width, height, output / "12-garden-complete.bmp");
        game.Key('j', true);
        Capture(game, width, height, output / "13-garden-journal.bmp");
        game.Key(GlfwInput::Character(GLFW_KEY_TAB), true);
        Require(w.planet.selectedProject == 2 && w.view == View::Journal,
                "Journal project selection did not preserve the current UI");
        game.Key('j', true);

        game.world = GameWorld(42);
        w.Start();
        w.stats.perks = {true, true, true};
        for (int village = 0; village < PlanetRules::VillageCount; ++village)
        {
            w.SetPlayerPosition(w.rooms[village] +
                                Vec2{0, village >= 1 && village <= 3 ? 2.f : -4.f});
            w.SetCaptainPosition(w.PlayerPosition() + Vec2{-.5f, .7f});
            game.SnapCamera();
            game.Tick(0);
            Capture(game, width, height,
                    output / ("20-village-" + std::to_string(village) + ".bmp"));
        }
        report << "PASS rendered all 5 regional architecture layouts\n";
        game.world = GameWorld(42);
        w.Start();
        w.SetPlayerPosition(w.rooms[1]);
        w.Update(0);
        Require(w.HasVisitedVillage(1), "Retry setup did not register a visit");
        w.invulnerability = 0;
        w.DamagePlayer(9999);
        Require(w.view == View::Defeat && !w.firing, "Player death did not stop exploration");
        Capture(game, width, height, output / "07-defeat.bmp");
        uint32_t seed = w.mapSeed;
        game.Key('r', true);
        Require(w.view == View::Explore && w.mapSeed == seed && w.stats.level == 1 &&
                    w.stats.weaponTier == 0 && w.kills == 0 && w.campReinforcements &&
                    w.scene.Actors<Loot>().empty() && w.scene.Actors<Projectile>().empty() &&
                    w.HasVisitedVillage(0) && !w.HasVisitedVillage(1),
                "Retry leaked state or changed the requested seed");
        GLFWwindow* window = glfwGetCurrentContext();
        Require(window != nullptr, "Verification lost its GLFW OpenGL context");
        glfwSetWindowSize(window, 1000, 740);
        glfwPollEvents();
        int framebufferWidth = 0, framebufferHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        Require(framebufferWidth > 0 && framebufferHeight > 0, "Resized framebuffer is empty");
        renderer.SetOutputSize(framebufferWidth, framebufferHeight);
        Capture(game, framebufferWidth, framebufferHeight, output / "08-resize.bmp");
        report << "PASS defeat, same-seed clean retry, non-16:10 rendering\nALL CHECKS PASSED\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        report << "FAIL: " << e.what() << "\n";
        report.flush();
        throw;
    }
}
