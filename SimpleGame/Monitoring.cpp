#include "stdafx.h"
#include "Monitoring.h"
#include "GameWorld.h"
#include "RenderStats.h"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <utility>
#include <algorithm>
#include <array>

namespace
{
    std::string Utf8(const std::wstring& value)
    {
        if (value.empty())
        {
            return {};
        }
        int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), (int)value.size(), nullptr, 0,
                                       nullptr, nullptr);
        std::string result(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.data(), (int)value.size(), result.data(), size,
                            nullptr, nullptr);
        return result;
    }

    std::string Quote(const std::string& value)
    {
        static const char* hex = "0123456789abcdef";
        std::string result = "\"";
        for (unsigned char c : value)
        {
            if (c == '"' || c == '\\')
            {
                result += '\\';
                result += (char)c;
            }
            else if (c < 32)
            {
                result += "\\u00";
                result += hex[c >> 4];
                result += hex[c & 15];
            }
            else
            {
                result += (char)c;
            }
        }
        return result + "\"";
    }

    std::string Number(double value)
    {
        if (!std::isfinite(value))
        {
            return "null";
        }
        std::ostringstream result;
        result.imbue(std::locale::classic());
        result << std::setprecision(10) << value;
        return result.str();
    }

    class Object
    {
    public:

        std::string fields;

        void Raw(const std::string& key, const std::string& value)
        {
            if (!fields.empty())
            {
                fields += ',';
            }
            fields += Quote(key) + ":" + value;
        }

        void Text(const std::string& key, const std::string& value)
        {
            Raw(key, Quote(value));
        }

        void Text(const std::string& key, const std::wstring& value)
        {
            Text(key, Utf8(value));
        }

        void Num(const std::string& key, double value)
        {
            Raw(key, Number(value));
        }

        void Bool(const std::string& key, bool value)
        {
            Raw(key, value ? "true" : "false");
        }

        std::string Json() const
        {
            return "{" + fields + "}";
        }
    };

    class Array
    {
    public:

        std::string items;

        void Add(const Object& value)
        {
            if (!items.empty())
            {
                items += ',';
            }
            items += value.Json();
        }

        std::string Json() const
        {
            return "[" + items + "]";
        }
    };

    const char* Alignment(VillageAlignment value)
    {
        switch (value)
        {
            case VillageAlignment::Civilian:
                return "civilian";
            case VillageAlignment::Pirate:
                return "pirate";
            case VillageAlignment::Neutral:
                return "neutral";
            default:
                return "unknown";
        }
    }

    const char* ViewName(View value)
    {
        switch (value)
        {
            case View::Perks:
                return "perks";
            case View::Shop:
                return "shop";
            case View::Title:
                return "title";
            case View::Explore:
                return "explore";
            case View::Dialogue:
                return "dialogue";
            case View::Map:
                return "map";
            case View::Journal:
                return "journal";
            case View::Pause:
                return "pause";
            case View::Ending:
                return "ending";
            case View::Defeat:
                return "defeat";
            default:
                return "unknown";
        }
    }

    Object Entity(const GameWorld& world, const Actor& actor, const std::wstring& name,
                  const std::string& role, const std::string& state)
    {
        Object result, position;
        result.Text("id", std::to_string(actor.Id()));
        result.Text("name", name);
        result.Text("role", role);
        result.Text("state", !actor.IsActive() ? "inactive" : state);
        result.Bool("active", actor.IsActive());
        result.Bool("visible", actor.IsVisible());
        result.Num("villageId", MonitoringVillageAt(world, actor.Position()));
        position.Num("x", actor.Position().x);
        position.Num("y", actor.Position().y);
        result.Raw("position", position.Json());
        return result;
    }

    // 네메아 story, shop, boss, wave and camps (sent only while planetIndex != 0).
    std::string NemeaJson(const GameWorld& world)
    {
        using namespace NemeaRules;
        const auto& n = world.nemea;
        static const char* stages[] = {"investigating", "analyzing", "analysisReady",
                                       "bossReady",     "bossFight", "complete"};
        static const char* picoStates[] = {"blocked", "departing", "playerCarrying", "delivered"};
        Object result, story, shop, boss, wave;
        result.Text("stage", stages[std::clamp((int)n.stage, 0, 5)]);
        result.Text("progressText", world.NemeaProgressText());
        result.Text("hint", world.NemeaHint());
        result.Bool("coreSealed", world.scene.Find(n.coreBarrier) != nullptr);
        result.Bool("canFastTravel", world.CanFastTravel());

        story.Bool("metArin", n.metArin);
        story.Text("pico", picoStates[std::clamp((int)n.pico, 0, 3)]);
        story.Bool("picoPowered", n.picoPowered);
        story.Bool("originalDelivered", n.originalDelivered);
        story.Bool("executionDelivered", n.executionDelivered);
        story.Bool("executionByPlayer", n.executionByPlayer);
        story.Num("modulesDelivered", world.NemeaModulesDelivered());
        story.Num("analysisTime", n.analysisTime);
        story.Num("analysisSeconds", AnalysisSeconds);
        story.Bool("comparisonSeen", n.comparisonSeen);
        story.Bool("returnTalked", n.returnTalked);
        story.Bool("endingSeen", n.endingSeen);
        story.Num("historyLines", n.history.size());
        result.Raw("story", story.Json());

        shop.Bool("open", n.shopOpen);
        shop.Bool("available", world.NemeaShopAvailable());
        Array items;
        for (int i = 0; i < ShopItems; ++i)
        {
            const int level = world.stats.upgrades[i];
            Object item;
            item.Num("level", level);
            item.Num("maxLevel", ShopMaxLevel[i]);
            item.Raw("nextCost",
                     level >= ShopMaxLevel[i] ? "null" : std::to_string(ShopCost(i, level)));
            items.Add(item);
        }
        shop.Raw("items", items.Json());
        result.Raw("shop", shop.Json());

        boss.Bool("alive", world.scene.Find<Enemy>(n.boss) != nullptr);
        boss.Num("health", n.bossHealth);
        boss.Num("maxHealth", n.bossMaxHealth);
        boss.Num("phase", n.bossPhase);
        boss.Bool("defeated", n.bossDefeated);
        boss.Bool("storyCompleted", n.storyCompleted);
        result.Raw("boss", boss.Json());

        int waveEnemies = 0;
        std::array<int, CampCount> alive = {};
        for (const auto& enemy : world.scene.Actors<Enemy>())
        {
            if (enemy.health <= 0)
            {
                continue;
            }
            waveEnemies += enemy.camp == WaveCamp;
            if (enemy.camp >= 0 && enemy.camp < CampCount)
            {
                ++alive[enemy.camp];
            }
        }
        wave.Bool("briefed", n.waveBriefed);
        wave.Bool("active", n.wave.active);
        wave.Num("warning", n.wave.warning);
        wave.Num("remaining", n.wave.remaining);
        wave.Num("duration", WaveSeconds);
        wave.Num("round", n.wave.round);
        wave.Num("cleared", n.wave.cleared);
        wave.Num("kills", n.wave.kills);
        wave.Num("enemies", waveEnemies);
        wave.Num("enemyLimit", WaveEnemyLimit);
        wave.Bool("lastSucceeded", n.wave.lastSucceeded);
        wave.Num("lastScrap", n.wave.lastScrap);
        wave.Num("lastExperience", n.wave.lastExperience);
        result.Raw("wave", wave.Json());

        static const wchar_t* campNames[CampCount] = {L"외곽 유적", L"기록 보관소", L"다리 앞",
                                                      L"거점 동남", L"동남쪽 들판", L"서쪽 황야",
                                                      L"북쪽 황야", L"남쪽 황야"};
        Array camps;
        for (int camp = 0; camp < CampCount; ++camp)
        {
            Object value;
            value.Num("id", camp);
            value.Text("name", campNames[camp]);
            value.Bool("story", camp == RuinsCamp || camp == ArchiveCamp);
            value.Num("alive", alive[camp]);
            value.Num("respawn", n.respawn[camp]);
            camps.Add(value);
        }
        result.Raw("camps", camps.Json());
        return result.Json();
    }
} // namespace

MonitoringState::MonitoringState()
{
    static std::atomic<uint64_t> generation{0};
    const auto ticks = std::chrono::system_clock::now().time_since_epoch();
    sessionId =
        std::to_string(GetCurrentProcessId()) + "-" +
        std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(ticks).count()) + "-" +
        std::to_string(++generation);
    // Designer metadata, not an inferred morality/reputation simulation.
    villages = {{0, L"노마드 착륙장", VillageAlignment::Neutral},
                {1, L"제7 주거구역", VillageAlignment::Civilian},
                {2, L"정원 마을", VillageAlignment::Civilian},
                {3, L"흑항 교역 마을", VillageAlignment::Pirate},
                {4, L"첨탑 정착지", VillageAlignment::Neutral}};
}

void MonitoringState::Record(float gameTime, const std::string& kind, const std::wstring& message,
                             int villageId, ActorId subject, const std::string& severity,
                             bool confirmed)
{
    events.push_back(
        {++totalEvents, gameTime, kind, severity, message, villageId, subject, confirmed});
    while (events.size() > EventCapacity)
    {
        events.pop_front();
    }
}

int MonitoringVillageAt(const GameWorld& world, Vec2 position)
{
    return world.VillageAt(position);
}

std::string BuildMonitoringSnapshot(const GameWorld& world, uint64_t sequence)
{
    Object root, counts, player, progress, performance;
    Array npcs, mobs, villages, events;
    Array homes, roads, letters;
    std::map<int, int> npcCounts, mobCounts;
    int activeNpcs = 0, totalNpcs = 0, activeMobs = 0, totalMobs = 0;

    for (const auto& character : world.scene.Actors<Character>(true))
    {
        if (!character.captain)
        {
            player.Num("spriteFrame", character.animation.Frame());
            player.Num("spriteWalkFrames", SpriteAnimation::WalkFrames);
            player.Bool("spriteMoving", character.animation.Moving());
            player.Bool("spriteFlipped", character.animation.Flipped());
            continue;
        }
        ++totalNpcs;
        if (character.IsActive())
        {
            ++activeNpcs;
            ++npcCounts[MonitoringVillageAt(world, character.Position())];
        }
        const char* captainState = world.CaptainAtShip()      ? "at_ship"
                                   : world.captainAimTime > 0 ? "covering"
                                   : world.captainWalking     ? "following"
                                                              : "idle";
        Object npc = Entity(world, character, L"카엘", "companion", captainState);
        npc.Raw("health", "null");
        npc.Text("healthTracking", "not_implemented");
        npcs.Add(npc);
    }
    for (const auto& prop : world.scene.Actors<Prop>(true))
    {
        if (prop.kind != PropKind::Citizen)
        {
            continue;
        }
        ++totalNpcs;
        if (prop.IsActive())
        {
            ++activeNpcs;
            ++npcCounts[MonitoringVillageAt(world, prop.Position())];
        }
        auto resident = world.planet.residents.find(prop.Id());
        const ResidentProfile* profile =
            resident == world.planet.residents.end() ? nullptr : &resident->second;
        std::string state = "idle";
        // 네메아 crew are story NPCs without resident profiles.
        const auto& n = world.nemea;
        const NemeaWalker* walk = nullptr;
        const wchar_t* crewName = nullptr;
        if (world.planetIndex != 0)
        {
            const ActorId id = prop.Id();
            if (id == n.arin)
            {
                crewName = L"아린";
                walk = &n.arinWalk;
            }
            else if (id == n.rook)
            {
                crewName = L"로크";
                walk = &n.rookWalk;
            }
            else if (id == n.picoBot)
            {
                crewName = L"피코";
                walk = &n.picoWalk;
            }
        }
        if (crewName)
        {
            state = world.NemeaNpcWorking(prop.Id()) ? "working"
                    : !walk->arrived                 ? "walking"
                                                     : "idle";
            Object npc = Entity(
                world, prop, crewName, "crew",
                world.view == View::Dialogue && world.nearby == prop.Id() ? "talking" : state);
            npc.Raw("health", "null");
            npc.Text("healthTracking", "not_implemented");
            npcs.Add(npc);
            continue;
        }
        if (profile)
        {
            switch (profile->activity)
            {
                case ResidentActivity::Delivering:
                    state = "delivering";
                    break;
                case ResidentActivity::Migrating:
                    state = "migrating";
                    break;
                case ResidentActivity::Strolling:
                    state = "strolling";
                    break;
                case ResidentActivity::Returning:
                    state = "returning";
                    break;
                default:
                    break;
            }
        }
        Object npc =
            Entity(world, prop, profile ? profile->name : L"주민 #" + std::to_wstring(prop.Id()),
                   profile && profile->courier ? "courier" : "resident",
                   world.view == View::Dialogue && world.nearby == prop.Id() ? "talking" : state);
        if (profile)
        {
            npc.Num("residentVillageId", profile->village);
            npc.Num("destinationVillageId", profile->destinationVillage);
            npc.Text("homeId", std::to_string(profile->home));
            npc.Text("reservedHomeId", std::to_string(profile->reservedHome));
            npc.Text("disposition", profile->disposition == NpcDisposition::Peaceful ? "peaceful"
                                    : profile->disposition == NpcDisposition::Ambitious
                                        ? "ambitious"
                                        : "free_spirit");
            npc.Num("migrations", profile->migrations);
            npc.Num("deliveries", profile->deliveries);
            npc.Bool("moving", profile->moving);
            Array knowledge;
            for (const auto& report : profile->knowledge)
            {
                if (!report.revision)
                {
                    continue;
                }
                Object value;
                value.Num("villageId", report.village);
                value.Num("observedAt", report.observedAt);
                value.Bool("rumor", report.rumor);
                value.Bool("confirmed", report.confirmed);
                knowledge.Add(value);
            }
            npc.Raw("knownNews", knowledge.Json());
            if (profile->courier && !profile->route.empty())
            {
                Object letter;
                letter.Text("carrierId", std::to_string(prop.Id()));
                letter.Num("homeVillageId", profile->village);
                letter.Num("destinationVillageId", profile->destinationVillage);
                letter.Num("waypointsRemaining", profile->route.size() - profile->waypoint);
                letters.Add(letter);
            }
        }
        npc.Raw("health", "null");
        npc.Text("healthTracking", "not_implemented");
        npcs.Add(npc);
    }
    for (const auto& enemy : world.scene.Actors<Enemy>(true))
    {
        if (enemy.health <= 0)
        {
            continue;
        }
        ++totalMobs;
        if (enemy.IsActive())
        {
            ++activeMobs;
            ++mobCounts[MonitoringVillageAt(world, enemy.Position())];
        }
        static const wchar_t* names[] = {L"경비 드론",  L"경비 포탑",   L"파편 추적자",
                                         L"잔향 사수",  L"쇄도 파쇄기", L"봉인 방출기",
                                         L"봉쇄 수호자"};
        std::wstring name = names[(int)enemy.kind];
        const char* state = enemy.windup > 0 ? "telegraphing"
                            : GameWorld::Distance(enemy.Position(), enemy.home) > .3f ? "moving"
                                                                                      : "idle";
        Object mob = Entity(world, enemy, name, "mob", state);
        mob.Num("health", enemy.health);
        mob.Num("maxHealth", enemy.maxHealth);
        mob.Num("camp", enemy.camp);
        mob.Bool("elite", enemy.elite);
        mobs.Add(mob);
    }
    for (const auto& profile : world.monitoring.villages)
    {
        const bool nemeaZone = world.planetIndex != 0;
        if (nemeaZone && profile.id >= NemeaRules::ZoneCount)
        {
            continue;
        }
        Object village, bounds;
        village.Num("id", profile.id);
        village.Text("name", profile.name);
        // Elysium alignments are designer data for planet 1 only; 네메아 has no settlements.
        village.Text("alignment", !nemeaZone        ? Alignment(profile.alignment)
                                  : profile.id == 0 ? "neutral"
                                                    : "unknown");
        village.Text("alignmentSource", "designer_metadata");
        const int threats = mobCounts[profile.id];
        const bool projectVillage = !nemeaZone && Projects::IsProjectVillage(profile.id);
        const bool relay = projectVillage && world.restored[Projects::OfVillage(profile.id)];
        const bool sealed = nemeaZone && profile.id == NemeaRules::Core &&
                            world.nemea.stage < NemeaStage::BossReady;
        const char* mood = sealed        ? "sealed"
                           : threats > 0 ? "threatened"
                           : relay       ? "recovering"
                                         : "quiet";
        village.Text("mood", mood);
        village.Text("moodSource", nemeaZone ? "derived_from_active_mobs_and_core_seal"
                                             : "derived_from_active_mobs_and_relay");
        village.Num("npcCount", npcCounts[profile.id]);
        village.Num("mobCount", threats);
        int population = 0, homeCount = 0, vacant = 0, reserved = 0;
        for (const auto& entry : world.planet.residents)
        {
            population += entry.second.village == profile.id && world.scene.Find(entry.first);
        }
        for (const auto& entry : world.planet.homes)
        {
            const auto& home = entry.second;
            if (home.village == profile.id)
            {
                ++homeCount;
                vacant += !home.occupant && !home.reservedBy;
                reserved += home.reservedBy != InvalidActor;
            }
        }
        const auto& settlement = world.planet.villages[profile.id];
        village.Num("residentCount", population);
        village.Num("homeCount", homeCount);
        village.Num("vacantHomes", vacant);
        village.Num("reservedHomes", reserved);
        village.Num("safety", settlement.safety);
        village.Num("prosperity", settlement.prosperity);
        village.Num("freedom", settlement.freedom);
        int knownReports = 0;
        for (const auto& report : settlement.bulletin)
        {
            knownReports += report.revision != 0;
        }
        village.Num("knownVillages", knownReports);
        village.Raw("relayRestored", projectVillage ? (relay ? "true" : "false") : "null");
        bool located = false;
        for (const auto& district : world.districts)
        {
            if (district.kind != profile.id)
            {
                continue;
            }
            bounds.Num("x0", district.x0 - .5f);
            bounds.Num("y0", district.y0 - .5f);
            bounds.Num("x1", district.x1 + .5f);
            bounds.Num("y1", district.y1 + .5f);
            located = true;
            break;
        }
        village.Raw("bounds", located ? bounds.Json() : "null");
        villages.Add(village);
    }
    for (const auto& entry : world.planet.homes)
    {
        const auto& home = entry.second;
        Object value, position, entrance;
        value.Text("id", std::to_string(home.actor));
        value.Num("villageId", home.village);
        value.Text("occupantId", std::to_string(home.occupant));
        value.Text("reservedBy", std::to_string(home.reservedBy));
        const Actor* actor = world.scene.Find(home.actor);
        if (!actor)
        {
            continue;
        }
        position.Num("x", actor->Position().x);
        position.Num("y", actor->Position().y);
        entrance.Num("x", home.entrance.x);
        entrance.Num("y", home.entrance.y);
        value.Raw("position", position.Json());
        value.Raw("entrance", entrance.Json());
        homes.Add(value);
    }
    for (const auto& road : world.planet.roads)
    {
        Object value;
        value.Num("from", road.from);
        value.Num("to", road.to);
        value.Num("walkingSeconds", road.walkingSeconds);
        roads.Add(value);
    }
    for (const auto& event : world.monitoring.events)
    {
        Object value;
        value.Text("id", std::to_string(event.id));
        value.Num("gameTime", event.gameTime);
        value.Text("kind", event.kind);
        value.Text("severity", event.severity);
        value.Text("message", event.message);
        value.Num("villageId", event.villageId);
        value.Text("subjectId", std::to_string(event.subject));
        value.Bool("confirmed", event.confirmed);
        value.Text("source", "game");
        events.Add(value);
    }
    const auto stats = RenderStats::Latest();
    performance.Bool("ready", stats.ready);
    performance.Raw("fps", stats.ready ? Number(stats.fps) : "null");
    performance.Raw("averageDrawCalls", stats.ready ? Number(stats.averageDrawCalls) : "null");
    performance.Num("lastDrawCalls", stats.lastDrawCalls);
    performance.Raw("averageInstancesPerDraw",
                    stats.ready ? Number(stats.averageInstancesPerDraw) : "null");
    // Where a frame's time goes: game update, draw submission, and the wait in buffer swap
    // (which grows when the GPU is the bottleneck).
    performance.Raw("frameMs", stats.ready ? Number(stats.averageFrameMs) : "null");
    performance.Raw("updateMs", stats.ready ? Number(stats.averageUpdateMs) : "null");
    performance.Raw("renderMs", stats.ready ? Number(stats.averageRenderMs) : "null");
    performance.Raw("swapMs", stats.ready ? Number(stats.averageSwapMs) : "null");
    counts.Num("npcs", activeNpcs);
    counts.Num("npcsIncludingInactive", totalNpcs);
    counts.Num("mobs", activeMobs);
    counts.Num("mobsIncludingInactive", totalMobs);
    counts.Num("projectiles", world.scene.Actors<Projectile>().size());
    counts.Num("loot", world.scene.Actors<Loot>().size());
    counts.Num("actors", world.scene.Size());
    counts.Num("unassignedNpcs", npcCounts[-1]);
    counts.Num("unassignedMobs", mobCounts[-1]);
    player.Num("level", world.stats.level);
    player.Num("health", world.stats.health);
    player.Num("maxHealth", world.stats.MaxHealth());
    player.Num("experience", world.stats.experience);
    player.Num("weaponTier", world.stats.weaponTier);
    player.Num("kills", world.kills);
    player.Num("itemsCollected", world.itemsCollected);
    player.Num("shotsFired", world.shotsFired);
    player.Bool("active", world.PlayerActive());
    Object position;
    // Required level actors are guaranteed by GameWorld's existing contract.
    position.Num("x", world.PlayerPosition().x);
    position.Num("y", world.PlayerPosition().y);
    player.Raw("position", position.Json());
    progress.Num("restoredRelays", world.RestoredCount());
    progress.Num("memoriesFound", world.MemoryCount());
    progress.Text("objective", world.ObjectiveText());
    progress.Text("region", world.Region());
    progress.Num("recoveryStage", (int)world.planet.recovery.stage);
    progress.Text("recoveryObjective", world.RecoveryText());
    progress.Bool("waterSupplyRestored", world.planet.recovery.stage == RecoveryStage::Complete);
    progress.Bool("repairAssisted", world.planet.recovery.playerHelped);
    progress.Num("gardenStage", (int)world.planet.garden.stage);
    progress.Bool("gardenRestored", world.planet.garden.stage == GardenStage::Complete);
    progress.Bool("gardenDeliveredByPlayer", world.planet.garden.deliveredByPlayer);
    progress.Num("selectedProject", world.planet.selectedProject);
    progress.Num("chapterPhase", (int)world.phase);
    progress.Num("planetIndex", world.planetIndex);
    progress.Num("survivalRemaining", world.survivalRemaining);
    progress.Bool("harborRestored", world.planet.harbor.complete);
    player.Num("scrap", world.stats.scrap);
    player.Raw("upgrades", "[" + std::to_string(world.stats.upgrades[0]) + "," +
                               std::to_string(world.stats.upgrades[1]) + "," +
                               std::to_string(world.stats.upgrades[2]) + "]");
    player.Num("supplies", world.stats.supplies);
    // Chapter progress, story systems and presentation settings (see Monitoring/README.md).
    const auto flags = [](auto count, auto value)
    {
        std::string json = "[";
        for (int i = 0; i < (int)count; ++i)
        {
            json += (i ? "," : "") + std::string(value(i) ? "true" : "false");
        }
        return json + "]";
    };
    const auto dialogueLine = [](const DialogueLine& line)
    {
        Object result;
        result.Text("speaker", line.speaker);
        result.Text("text", line.text);
        return result.Json();
    };
    const char* phases[] = {"restoring",      "warning",   "survival",
                            "departureReady", "departing", "ruins"};
    Object chapter;
    chapter.Text("phase", phases[std::clamp((int)world.phase, 0, 5)]);
    chapter.Num("survivalRemaining", world.survivalRemaining);
    chapter.Num("warningRemaining", world.warningRemaining);
    chapter.Num("selectedProject", world.planet.selectedProject);
    chapter.Num("guidedProject", world.GuidedProject());
    chapter.Num("pendingPerks", world.PendingPerks());
    chapter.Num("dashCooldown", world.dashCooldown);
    chapter.Raw("perks", flags(world.stats.perks.size(),
                               [&](int i)
                               {
                                   return world.stats.perks[i];
                               }));
    chapter.Raw("visitedVillages", flags(PlanetRules::VillageCount,
                                         [&](int i)
                                         {
                                             return world.HasVisitedVillage(i);
                                         }));
    const std::wstring stageTexts[] = {world.RecoveryText(), world.GardenText(),
                                       world.HarborText()};
    const bool facilityDone[] = {world.planet.recovery.stage == RecoveryStage::Complete,
                                 world.planet.garden.stage == GardenStage::Complete,
                                 world.planet.harbor.complete};
    Array projects;
    for (int i = 0; i < Projects::Count; ++i)
    {
        Object project;
        project.Num("id", i);
        project.Text("village", world.monitoring.villages[Projects::Village(i)].name);
        project.Text("stage", stageTexts[i]);
        project.Bool("facilityComplete", facilityDone[i]);
        project.Bool("ready", world.FacilityReady(i));
        project.Bool("restored", world.restored[i]);
        projects.Add(project);
    }
    chapter.Raw("projects", projects.Json());

    Object story;
    story.Raw("radio", world.radio.empty() ? "null" : dialogueLine(world.radio.front()));
    story.Num("radioQueued", world.radio.size());
    story.Num("radioLinesPlayed", world.radioLinesPlayed);
    story.Raw("dialogue", world.view == View::Dialogue && !world.dialogue.empty()
                              ? dialogueLine(world.dialogue.front())
                              : "null");
    story.Bool("metSera", world.MetSera());
    story.Num("kaelConversations", world.kaelConversations);
    story.Bool("captainNearby", world.captainNearby);
    story.Bool("captainAtShip", world.CaptainAtShip());
    story.Num("captainToShip", GameWorld::Distance(world.CaptainPosition(), world.ShipPosition()));
    // Kael's covering fire (Combat.cpp UpdateCaptainSupport).
    int companionShots = 0;
    for (const auto& shot : world.scene.Actors<Projectile>())
    {
        companionShots += shot.companion;
    }
    story.Bool("captainSupport", world.captainSupport);
    story.Bool("captainShooting", world.captainAimTime > 0);
    story.Num("captainShotCooldown", world.captainShotCooldown);
    story.Num("companionProjectiles", companionShots);
    story.Num("survivalCallouts", world.SurvivalCalloutsPlayed());
    story.Raw("memories", flags(world.found.size(),
                                [&](int i)
                                {
                                    return world.found[i];
                                }));
    int numberedNames = 0;
    for (const auto& entry : world.planet.residents)
    {
        const auto& name = entry.second.name;
        numberedNames += name.find(L'-') != std::wstring::npos &&
                         name.find_first_of(L"0123456789") != std::wstring::npos;
    }
    story.Num("numberedResidentNames", numberedNames);

    const auto& screen = RenderStats::DisplayInfo();
    Object display;
    display.Num("outputWidth", screen.outputWidth);
    display.Num("outputHeight", screen.outputHeight);
    display.Num("sceneWidth", screen.sceneWidth);
    display.Num("sceneHeight", screen.sceneHeight);
    display.Num("samples", screen.samples);
    display.Num("blurWidth", screen.blurWidth);
    display.Num("blurHeight", screen.blurHeight);
    display.Bool("gameFont", screen.gameFont);
    display.Num("haze", screen.haze);
    display.Num("exposure", screen.exposure);
    display.Num("saturation", screen.saturation);
    display.Raw("tint", "[" + Number(screen.tintR) + "," + Number(screen.tintG) + "," +
                            Number(screen.tintB) + "]");

    root.Num("schemaVersion", 1);
    root.Text("type", "world_snapshot");
    root.Text("sessionId", world.monitoring.sessionId);
    root.Text("sequence", std::to_string(sequence));
    root.Num("mapSeed", world.mapSeed);
    root.Num("gameTime", world.time);
    root.Text("view", ViewName(world.view));
    root.Raw("counts", counts.Json());
    root.Raw("player", player.Json());
    root.Raw("progress", progress.Json());
    root.Raw("performance", performance.Json());
    root.Raw("villages", villages.Json());
    root.Raw("npcs", npcs.Json());
    root.Raw("mobs", mobs.Json());
    root.Raw("events", events.Json());
    root.Raw("chapter", chapter.Json());
    root.Raw("story", story.Json());
    root.Raw("display", display.Json());
    if (world.planetIndex != 0)
    {
        root.Raw("nemea", NemeaJson(world));
    }
    Object planet;
    planet.Num("targetWalkingSeconds", PlanetRules::TravelSeconds);
    planet.Num("lettersDelivered", world.planet.lettersDelivered);
    planet.Num("migrationsCompleted", world.planet.migrationsCompleted);
    planet.Num("residents", world.planet.residents.size());
    planet.Num("homes", world.planet.homes.size());
    root.Raw("planet", planet.Json());
    root.Raw("homes", homes.Json());
    root.Raw("roads", roads.Json());
    root.Raw("letters", letters.Json());
    root.Text("eventsTotal", std::to_string(world.monitoring.totalEvents));
    return root.Json();
}
