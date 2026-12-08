#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>
#include <random>

// 네메아 world layout, NPC collaboration and the story flow up to the boss fight.
// Combat, spawns and the relay wave live in NemeaCombat.cpp; the save file in NemeaSave.cpp.
using namespace NemeaRules;

namespace
{
    constexpr int CampTile = 0; // enemies never follow Liv onto the camp floor
    constexpr int RoadTile = 5; // the single bridge to the signal core
    constexpr int FieldTile = 6;
    constexpr int RuinsTile = 7;
    constexpr int ArchiveTile = 8;
    constexpr int CoreTile = 9;
    constexpr int WildTile = 10; // open 네메아 wilderness between the story areas

    // One continuous landmass with a rounded coastline. Story areas are soft regions on it,
    // not rooms joined by corridors: Liv can walk anywhere except into the chasm.
    constexpr int MapX0 = -70, MapY0 = -116, MapX1 = 76, MapY1 = 70;
    const Vec2 RuinsCenter = {46, -6};
    const Vec2 ArchiveCenter = {8, -50};
    const Vec2 CoreCenter = {-40, -84};
    const Vec2 FieldCenter = {40, 42};
    constexpr float ChasmInner = 16, ChasmOuter = 20;

    int NemeaTileAt(int x, int y)
    {
        const float cx = (MapX0 + MapX1) * .5f, cy = (MapY0 + MapY1) * .5f;
        const float sx = (x - cx) / ((MapX1 - MapX0) * .5f);
        const float sy = (y - cy) / ((MapY1 - MapY0) * .5f);
        const float wobble =
            .06f * std::sin(x * .21f + 2 * std::cos(y * .17f)) + .04f * std::sin(y * .13f);
        if (sx * sx * sx * sx + sy * sy * sy * sy > .92f + wobble)
        {
            return -1;
        }
        const Vec2 p = {float(x), float(y)};
        // The signal core is an island; one three-tile bridge crosses the chasm southwards.
        const float core = Length(p - CoreCenter);
        if (core <= ChasmInner)
        {
            return CoreTile;
        }
        if (core <= ChasmOuter)
        {
            return std::abs(x - CoreCenter.x) <= 1 && y > CoreCenter.y ? RoadTile : -1;
        }
        if (x >= -8 && x <= 8 && y >= -6 && y <= 6)
        {
            return CampTile;
        }
        auto inside = [&](Vec2 center, float radius)
        {
            const Vec2 d = p - center;
            return Length(d) <= radius + 1.6f * std::sin(d.x * .45f + 1) * std::cos(d.y * .38f);
        };
        if (inside(ArchiveCenter, 14))
        {
            return ArchiveTile;
        }
        if (inside(RuinsCenter, 14))
        {
            return RuinsTile;
        }
        if (inside(FieldCenter, 13))
        {
            return FieldTile;
        }
        return WildTile;
    }

    struct Scenery
    {
        PropKind kind;
        const char* binding;
        Vec2 position;
        float width, depth, height;
        bool solid;
    };

    // Hand-placed set pieces. The 네메아 ruin pack (RUI) stands in for unbuilt Nemea props.
    const Scenery Decor[] = {
        // Camp
        {PropKind::Crate, "Prop.Crate", {-1.5f, 4.6f}, .9f, .9f, 30, true},
        {PropKind::Crate, "Prop.Crate", {-.3f, 5.0f}, .8f, .8f, 28, true},
        {PropKind::Crate, "Environment.Barrel", {1.4f, -5.1f}, .6f, .6f, 25, true},
        {PropKind::Crate, "Environment.Barrel", {5.6f, 5.1f}, .6f, .6f, 25, true},
        {PropKind::Lamp, "Prop.Lamp", {-7.2f, 5.2f}, .4f, .4f, 60, true},
        {PropKind::Lamp, "Prop.Lamp", {7.2f, -5.2f}, .4f, .4f, 60, true},
        {PropKind::Lamp, "Prop.Lamp", {-7.2f, -5.2f}, .4f, .4f, 60, true},
        {PropKind::GroundCover, "Nemea.Grass", {-6.f, 3.f}, .4f, .4f, 10, false},
        {PropKind::GroundCover, "Nemea.Grass", {6.f, 1.f}, .4f, .4f, 10, false},
        // Outer ruins
        {PropKind::Rock, "Nemea.Pillar", {38.5f, -13.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {42.5f, -14.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {47.5f, -14.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {55.5f, -8.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {55.5f, -4.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {37.5f, 1.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {43.5f, 2.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {51.5f, 2.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Boulder", {40.5f, -8.f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Boulder", {45.5f, -3.f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Boulder", {52.5f, -3.5f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Boulder", {54.5f, 1.f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Monolith", {43.5f, -10.f}, .8f, .7f, 90, true},
        {PropKind::GroundCover, "Nemea.Fern", {37.5f, -7.f}, .5f, .5f, 10, false},
        {PropKind::GroundCover, "Nemea.Fern", {39.5f, -1.f}, .5f, .5f, 10, false},
        {PropKind::GroundCover, "Nemea.Fern", {48.5f, -1.f}, .5f, .5f, 10, false},
        {PropKind::GroundCover, "Nemea.Fern", {54.5f, -6.f}, .5f, .5f, 10, false},
        {PropKind::GroundCover, "Nemea.Crystal", {53.5f, 2.f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {36.5f, 2.5f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Rubble", {49.5f, -4.f}, .8f, .6f, 10, false},
        // Archive yard and analysis plaza
        {PropKind::Archive, "Nemea.Sanctum", {9.5f, -55.f}, 4.6f, 3.6f, 120, true},
        {PropKind::Rock, "Nemea.Pillar", {-1.5f, -44.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {-1.5f, -56.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {8.5f, -43.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {13.5f, -43.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {18.f, -49.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Monolith", {17.f, -56.5f}, .8f, .7f, 90, true},
        {PropKind::Rock, "Nemea.Boulder", {11.5f, -48.f}, 1.1f, .9f, 40, true},
        {PropKind::GroundCover, "Nemea.Rubble", {.5f, -51.f}, .8f, .6f, 10, false},
        {PropKind::GroundCover, "Nemea.Grass", {6.5f, -50.f}, .4f, .4f, 10, false},
        {PropKind::GroundCover, "Nemea.Fern", {-.5f, -48.f}, .5f, .5f, 10, false},
        // Signal core island and its bridge
        {PropKind::Rock, "Nemea.Gate", {-40.f, -63.2f}, 2.8f, .8f, 100, false},
        {PropKind::GroundCover, "Nemea.Crystal", {-48.f, -92.f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {-32.f, -92.f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {-48.f, -76.f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {-32.f, -76.f}, .6f, .6f, 20, false},
        // South-east field
        {PropKind::Tree, "Nemea.Tree", {32.f, 37.f}, 1.f, 1.f, 100, true},
        {PropKind::Tree, "Nemea.Tree", {48.f, 37.f}, 1.f, 1.f, 100, true},
        {PropKind::Tree, "Nemea.Tree", {33.f, 47.f}, 1.f, 1.f, 100, true},
        {PropKind::Tree, "Nemea.Tree", {48.f, 47.f}, 1.f, 1.f, 100, true},
        {PropKind::Tree, "Nemea.Tree", {41.f, 48.f}, 1.f, 1.f, 100, true},
        {PropKind::Rock, "Nemea.Boulder", {36.f, 45.f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Boulder", {44.f, 39.f}, 1.1f, .9f, 40, true},
        {PropKind::GroundCover, "Nemea.Grass", {38.f, 38.f}, .4f, .4f, 10, false},
        {PropKind::GroundCover, "Nemea.Grass", {42.f, 44.f}, .4f, .4f, 10, false},
        {PropKind::GroundCover, "Nemea.Fern", {35.f, 42.f}, .5f, .5f, 10, false},
        // Wilderness landmarks worth a detour
        {PropKind::Rock, "Nemea.Pillar", {-26.f, -42.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {-22.f, -42.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {-18.f, -42.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {-26.f, -37.f}, .8f, .8f, 80, true},
        {PropKind::Rock, "Nemea.Pillar", {-18.f, -37.f}, .8f, .8f, 80, true},
        {PropKind::GroundCover, "Nemea.Rubble", {-22.f, -37.f}, .8f, .6f, 10, false},
        {PropKind::Rock, "Nemea.Boulder", {21.f, -23.f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Boulder", {24.f, -25.5f}, 1.1f, .9f, 40, true},
        {PropKind::Rock, "Nemea.Pillar", {19.5f, -26.f}, .8f, .8f, 80, true},
        {PropKind::GroundCover, "Nemea.Rubble", {22.5f, -21.f}, .8f, .6f, 10, false},
        {PropKind::GroundCover, "Nemea.Rubble", {25.f, -23.f}, .8f, .6f, 10, false},
        {PropKind::Rock, "Nemea.Monolith", {58.f, -40.f}, .8f, .7f, 90, true},
        {PropKind::GroundCover, "Nemea.Crystal", {56.f, -38.5f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {60.f, -41.5f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {57.f, -42.f}, .6f, .6f, 20, false},
        {PropKind::GroundCover, "Nemea.Crystal", {60.5f, -38.f}, .6f, .6f, 20, false},
    };

    void Append(Script& target, const Script& lines)
    {
        target.insert(target.end(), lines.begin(), lines.end());
    }
} // namespace

void GameWorld::GenerateNemea()
{
    phase = ChapterPhase::Ruins;
    rooms.fill({0, 0});
    districts.clear();
    // The whole landmass is one wilderness district; story areas are drawn over it.
    districts.push_back({MapX0, MapY0, MapX1, MapY1, 6});
    districts.push_back({-8, -6, 8, 6, Camp});
    auto zoneBox = [&](Vec2 center, int radius, int zone)
    {
        districts.push_back({int(center.x) - radius, int(center.y) - radius, int(center.x) + radius,
                             int(center.y) + radius, zone});
    };
    zoneBox(RuinsCenter, 14, Ruins);
    zoneBox(ArchiveCenter, 14, Archive);
    zoneBox(CoreCenter, 16, Core);
    zoneBox(FieldCenter, 13, Field);
    // Uniform 8x8 patches stay single actors; mixed patches split into one-row runs.
    for (int y = MapY0; y <= MapY1; y += 8)
    {
        for (int x = MapX0; x <= MapX1; x += 8)
        {
            const int width = (std::min)(8, MapX1 - x + 1), depth = (std::min)(8, MapY1 - y + 1);
            const int first = NemeaTileAt(x, y);
            bool uniform = true;
            for (int dy = 0; dy < depth && uniform; ++dy)
            {
                for (int dx = 0; dx < width && uniform; ++dx)
                {
                    uniform = NemeaTileAt(x + dx, y + dy) == first;
                }
            }
            if (uniform)
            {
                if (first >= 0)
                {
                    Spawn(Terrain({float(x), float(y)}, first, width, depth));
                }
                continue;
            }
            for (int dy = 0; dy < depth; ++dy)
            {
                for (int dx = 0; dx < width;)
                {
                    const int tile = NemeaTileAt(x + dx, y + dy);
                    int run = 1;
                    while (dx + run < width && NemeaTileAt(x + dx + run, y + dy) == tile)
                    {
                        ++run;
                    }
                    if (tile >= 0)
                    {
                        Spawn(Terrain({float(x + dx), float(y + dy)}, tile, run, 1));
                    }
                    dx += run;
                }
            }
        }
    }
    auto place = [&](PropKind kind, Vec2 position, float width, float depth, float height,
                     const char* binding, bool solid = true, int variant = 0)
    {
        Prop prop(kind, position, width, depth, height, variant, solid);
        prop.modelBinding = binding;
        return Spawn(prop).Id();
    };
    for (const auto& item : Decor)
    {
        place(item.kind, item.position, item.width, item.depth, item.height, item.binding,
              item.solid);
    }
    // Ring of pillars around the Warden terminal; the side facing the bridge stays open.
    for (int i = 0; i < 8; ++i)
    {
        if (i == 2)
        {
            continue;
        }
        const float angle = i * .7853982f;
        place(PropKind::Rock, CoreCenter + Vec2{7 * std::cos(angle), 7 * std::sin(angle)}, .8f, .8f,
              80, "Nemea.Pillar");
    }
    // Monolith circle in the western wilderness.
    for (int i = 0; i < 6; ++i)
    {
        const float angle = i * 1.0471976f;
        place(PropKind::Rock, Vec2{-30, 22} + Vec2{4 * std::cos(angle), 4 * std::sin(angle)}, .8f,
              .7f, 90, "Nemea.Monolith");
    }
    place(PropKind::GroundCover, {-30, 22}, .6f, .6f, 20, "Nemea.Crystal", false);

    shipId = Spawn(Prop(PropKind::Ship, {-4, -1}, PlanetRules::NomadWidth, PlanetRules::NomadDepth,
                        PlanetRules::NomadHeight))
                 .Id();
    scene.Add(SceneEffect(EffectKind::LandingPad), shipId);

    auto& n = nemea;
    n.campCenter = {0, 0};
    n.arinCampSpot = {2.3f, 2.6f};
    n.rookCampSpot = {3.f, -2.3f};
    n.picoCampSpot = {.5f, 2.6f};
    n.rookBeaconSpot = {5.1f, -3.6f};
    n.picoRuinsSpot = RuinsCenter + Vec2{3.5f, -3.f};
    n.arinDeskSpot = ArchiveCenter + Vec2{-4.5f, 4.4f};
    n.rookDeskSpot = ArchiveCenter + Vec2{-6.1f, 3.f};
    n.picoDeskSpot = ArchiveCenter + Vec2{-2.9f, 4.f};
    n.bossSpawn = CoreCenter + Vec2{0, 2};

    n.workbench = place(PropKind::Crate, {3.f, -3.4f}, 1.4f, 1.f, 40, "Facility.CargoTerminal");
    place(PropKind::Crate, {3.4f, 2.6f}, .9f, .8f, 40, "Nemea.Console");
    n.beacon = place(PropKind::Lamp, {6.f, -4.f}, .7f, .7f, 70, "Environment.Antenna");
    // The relay stands in the wilderness just outside the camp floor, where a wave can run.
    n.waveRelay = place(PropKind::Relay, {10.5f, 1.1f}, .8f, .7f, 70, "Prop.Relay");
    n.powerNode = place(PropKind::Core, RuinsCenter + Vec2{6.5f, -6.f}, 1.f, 1.f, 60, "Prop.Core");
    n.archiveTerminal =
        place(PropKind::Core, ArchiveCenter + Vec2{6.5f, -4.f}, .9f, .8f, 50, "Nemea.Console");
    n.recordModule = place(PropKind::Crate, ArchiveCenter + Vec2{7.3f, -3.2f}, .3f, .3f, 8,
                           "Nemea.RecordModule", false);
    n.analysisDesk =
        place(PropKind::Crate, ArchiveCenter + Vec2{-4.5f, 3.f}, 1.4f, 1.4f, 40, "Nemea.Plinth");
    n.recordCase = place(PropKind::Crate, n.picoRuinsSpot + Vec2{.7f, .4f}, .4f, .4f, 12,
                         "Nemea.RecordCase", false);
    n.wardenTerminal =
        place(PropKind::Archive, CoreCenter + Vec2{0, -4}, 1.f, .8f, 80, "Nemea.Warden");
    // The only way onto the core island: a seal across the middle of the bridge.
    n.coreBarrier = place(PropKind::Crate, CoreCenter + Vec2{0, (ChasmInner + ChasmOuter) * .5f},
                          3.4f, .6f, 60, "Nemea.Seal");

    // Scattered growth and rubble so the open ground reads as a place, not an empty floor.
    // A separate seed keeps decoration changes from shifting the gameplay random stream.
    std::mt19937 nature(mapSeed ^ 0x51ed270bu);
    const Vec2 keepClear[] = {n.campCenter,
                              {10.5f, 1.1f},
                              n.picoRuinsSpot,
                              n.arinDeskSpot,
                              ArchiveCenter + Vec2{6.5f, -4.f}};
    for (int y = MapY0 + 3; y < MapY1 - 3; y += 5)
    {
        for (int x = MapX0 + 3; x < MapX1 - 3; x += 5)
        {
            const int gx = x + int(nature() % 3) - 1;
            const int gy = y + int(nature() % 3) - 1;
            const unsigned pick = nature() % 10;
            const int variant = int(nature() % 48);
            const int tile = NemeaTileAt(gx, gy);
            if (pick == 0 || (tile != WildTile && tile != FieldTile && tile != RuinsTile))
            {
                continue;
            }
            const Vec2 p = {float(gx), float(gy)};
            bool crowded = Length(p) < 12;
            for (const Vec2 spot : keepClear)
            {
                crowded = crowded || Length(p - spot) < 3.5f;
            }
            if (crowded)
            {
                continue;
            }
            if (pick <= 3 || (tile == FieldTile && pick <= 6))
            {
                place(PropKind::GroundCover, p, .4f, .4f, 10, "Nemea.Grass", false, variant);
            }
            else if (pick <= 5)
            {
                place(PropKind::GroundCover, p, .5f, .5f, 10, "Nemea.Fern", false, variant);
            }
            else if (pick == 6)
            {
                place(PropKind::GroundCover, p, .8f, .6f, 10, "Nemea.Rubble", false, variant);
            }
            else if (pick == 7)
            {
                place(PropKind::GroundCover, p, .6f, .6f, 20, "Nemea.Crystal", false, variant);
            }
            else if (pick == 8)
            {
                place(PropKind::Rock, p, .9f, .8f, 30, "Nemea.Boulder", false, variant);
            }
            else
            {
                place(PropKind::Tree, p, .8f, .8f, 90, "Nemea.Tree", false, variant);
            }
        }
    }

    auto npc = [&](Vec2 position, int variant, const char* binding)
    {
        Prop prop(PropKind::Citizen, position, .3f, .3f, 58, variant, false);
        prop.modelBinding = binding;
        return Spawn(prop).Id();
    };
    n.arin = npc(n.arinCampSpot, 1, "Nemea.Arin");
    n.rook = npc(n.rookCampSpot, 2, "Nemea.Rook");
    n.picoBot = npc(n.picoRuinsSpot, 3, "Nemea.Pico");

    coreId = n.archiveTerminal;
    relays.fill(coreId);
    memories.fill(coreId);
    residentId = coreId;
    SetPlayerPosition({-1.f, 1.4f});
    SetCaptainPosition({-1.8f, 2.f});
    n.travelPoints = {Vec2{.5f, .5f}, RuinsCenter + Vec2{-3, 2}, ArchiveCenter + Vec2{-1, 2},
                      CoreCenter + Vec2{0, 8}, FieldCenter + Vec2{-6, -6}};
    static const wchar_t* zoneNames[ZoneCount] = {L"네메아 탐사 거점", L"외곽 유적", L"기록 보관소",
                                                  L"신호 중심부", L"동남쪽 들판"};
    for (int zone = 0; zone < ZoneCount && zone < (int)monitoring.villages.size(); ++zone)
    {
        monitoring.villages[zone].name = zoneNames[zone];
    }
    planet.villages[0].id = 0;
    planet.villages[0].center = n.campCenter;
    n.history.push_back(L"엘리시움의 세 마을을 되살리고 신호의 출처인 네메아에 도착했다.");
    BuildNavigation();
    PlaceNemeaActors();
    BuildFlow();
}

// Positions NPCs, barriers and record items for the current story state and spawns the camps
// that belong to it. Used after generation and after loading a save file.
void GameWorld::PlaceNemeaActors()
{
    auto& n = nemea;
    auto destroy = [&](ActorId& id)
    {
        if (auto* actor = scene.Find(id))
        {
            actor->Destroy();
        }
        id = InvalidActor;
    };
    auto put = [&](ActorId id, Vec2 position)
    {
        if (auto* actor = scene.Find(id))
        {
            actor->SetPosition(position);
        }
    };
    auto show = [&](ActorId id, bool value)
    {
        if (auto* actor = scene.Find(id))
        {
            actor->SetActive(value);
        }
    };
    if (n.stage >= NemeaStage::BossReady)
    {
        destroy(n.coreBarrier);
    }
    scene.Clear<Enemy>();
    scene.Clear<Projectile>();
    n.boss = InvalidActor;
    n.arinWalk = n.rookWalk = n.picoWalk = NemeaWalker{};
    const Vec2 deskCase = n.arinDeskSpot + Vec2{1.1f, -.5f};
    const Vec2 deskModule = n.arinDeskSpot + Vec2{-1.1f, -.5f};
    switch (n.stage)
    {
        case NemeaStage::Investigating:
            put(n.arin, n.arinCampSpot);
            put(n.rook, n.rookCampSpot);
            break;
        case NemeaStage::Analyzing:
        case NemeaStage::AnalysisReady:
            put(n.arin, n.arinDeskSpot);
            put(n.rook, n.rookDeskSpot);
            break;
        case NemeaStage::BossReady:
        case NemeaStage::BossFight:
            put(n.arin, n.arinDeskSpot);
            put(n.rook, n.rookCampSpot);
            break;
        case NemeaStage::Complete:
            put(n.arin, n.arinCampSpot);
            put(n.rook, n.rookBeaconSpot);
            break;
    }
    switch (n.pico)
    {
        case PicoState::Blocked:
            put(n.picoBot, n.picoRuinsSpot);
            put(n.recordCase, n.picoRuinsSpot + Vec2{.7f, .4f});
            show(n.recordCase, true);
            break;
        case PicoState::Departing:
            put(n.picoBot, n.picoRuinsSpot);
            BeginPicoDeparture();
            break;
        default:
            put(n.picoBot, n.stage == NemeaStage::Analyzing || n.stage == NemeaStage::AnalysisReady
                               ? n.picoDeskSpot
                               : n.picoCampSpot);
            show(n.recordCase, n.executionDelivered);
            put(n.recordCase, n.stage == NemeaStage::Complete || n.stage < NemeaStage::Analyzing
                                  ? n.arinCampSpot + Vec2{.4f, -1.f}
                                  : deskCase);
            break;
    }
    show(n.recordModule, !n.originalHeld);
    if (n.originalDelivered)
    {
        put(n.recordModule, n.stage >= NemeaStage::Analyzing && n.stage != NemeaStage::Complete
                                ? deskModule
                                : n.arinCampSpot + Vec2{-.4f, -1.f});
    }
    if (n.storyCompleted && !n.wreck)
    {
        Prop wreck(PropKind::Rock, n.bossSpawn, 2.4f, 2.4f, 90, 0, false);
        wreck.modelBinding = "Enemy.SealGuardian";
        n.wreck = Spawn(wreck).Id();
    }
    const bool ruinsCleared = n.picoPowered || n.pico != PicoState::Blocked;
    for (int camp = 0; camp < CampCount; ++camp)
    {
        const bool story = !n.storyCompleted;
        if ((camp == RuinsCamp && story && ruinsCleared) ||
            (camp == ArchiveCamp && story && (n.originalHeld || n.originalDelivered)))
        {
            continue;
        }
        SpawnNemeaCamp(camp);
    }
    n.respawn.fill(0);
    if (n.stage == NemeaStage::Analyzing)
    {
        n.analysisTime = 0;
    }
}

void GameWorld::NemeaHistory(const std::wstring& line)
{
    if (std::find(nemea.history.begin(), nemea.history.end(), line) == nemea.history.end())
    {
        nemea.history.push_back(line);
        monitoring.Record(time, "nemea_story", line, VillageAt(PlayerPosition()));
    }
}

bool GameWorld::NemeaCampAlive(int camp) const
{
    for (const auto& enemy : scene.Actors<Enemy>())
    {
        if (enemy.camp == camp && enemy.health > 0)
        {
            return true;
        }
    }
    return false;
}

bool GameWorld::NemeaAreaSafe(Vec2 center, float radius) const
{
    for (const auto& enemy : scene.Actors<Enemy>())
    {
        if (enemy.health > 0 && Distance(enemy.Position(), center) < radius)
        {
            return false;
        }
    }
    return true;
}

void GameWorld::SendWalker(ActorId actor, NemeaWalker& walker, Vec2 goal)
{
    (void)actor;
    walker.goal = goal;
    walker.route.clear();
    walker.next = 0;
    walker.arrived = false;
    walker.retry = 0;
}

bool GameWorld::StepWalker(ActorId actor, NemeaWalker& walker, float speed, float dt)
{
    auto* body = scene.Find(actor);
    if (!body || walker.arrived)
    {
        return walker.arrived;
    }
    Vec2 position = body->Position();
    if (walker.route.empty())
    {
        walker.retry -= dt;
        if (walker.retry > 0)
        {
            return false;
        }
        walker.route = FindRoute(position, walker.goal);
        walker.next = 0;
        if (walker.route.empty() && !ClearPath(position, walker.goal, .15f))
        {
            // Blocked (closed barrier or a crowd): try again shortly.
            walker.retry = 1;
            return false;
        }
        walker.route.push_back(walker.goal);
    }
    float budget = speed * dt;
    while (budget > 0 && walker.next < walker.route.size())
    {
        const Vec2 target = walker.route[walker.next];
        const Vec2 delta = target - position;
        const float distance = Length(delta);
        if (distance <= budget)
        {
            position = target;
            budget -= distance;
            ++walker.next;
        }
        else
        {
            position = position + delta * (budget / distance);
            budget = 0;
        }
    }
    body->SetPosition(position);
    if (walker.next >= walker.route.size())
    {
        walker.arrived = true;
        walker.route.clear();
    }
    return walker.arrived;
}

void GameWorld::UpdateNemeaWalkers(float dt)
{
    auto& n = nemea;
    // Distances are long on the open map; NPCs walk a little slower than Liv (about 3.3).
    StepWalker(n.arin, n.arinWalk, 2.4f, dt);
    StepWalker(n.rook, n.rookWalk, 2.4f, dt);
    StepWalker(n.picoBot, n.picoWalk, 2.6f, dt);
}

void GameWorld::UpdateNemea(float dt)
{
    auto& n = nemea;
    if (view != View::Explore)
    {
        return;
    }
    if (n.pending != NemeaPending::None)
    {
        const NemeaPending pending = n.pending;
        n.pending = NemeaPending::None;
        switch (pending)
        {
            case NemeaPending::BossFight:
                BeginBossFight();
                break;
            case NemeaPending::OpenEnding:
                n.endingSeen = true;
                Say(Story::NemeaOpenEnding);
                n.pending = NemeaPending::EndingCard;
                return;
            case NemeaPending::EndingCard:
                NemeaHistory(L"네메아의 봉쇄를 해제했다. L과 마지막 신호의 정체는 아직 알 수 없다. "
                             L"리브와 카엘은 현지 사람들을 도우며 머물기로 했다.");
                SaveProgress();
                view = View::Ending;
                return;
            case NemeaPending::Wave:
                StartWave();
                break;
            case NemeaPending::Shop:
                if (NemeaShopAvailable())
                {
                    view = View::Shop;
                    firing = false;
                    return;
                }
                break;
            default:
                break;
        }
    }
    for (auto& blast : n.blasts)
    {
        blast.life -= dt;
    }
    n.blasts.erase(std::remove_if(n.blasts.begin(), n.blasts.end(),
                                  [](const NemeaBlast& blast)
                                  {
                                      return blast.life <= 0;
                                  }),
                   n.blasts.end());
    UpdateNemeaWalkers(dt);
    auto* pico = scene.Find(n.picoBot);
    auto* recordCase = scene.Find(n.recordCase);
    const bool carryCase =
        n.pico == PicoState::Departing ||
        (n.stage == NemeaStage::Analyzing && !n.executionByPlayer && !n.picoWalk.arrived);
    if (pico && recordCase && carryCase)
    {
        recordCase->SetPosition(pico->Position() + Vec2{-.35f, -.35f});
    }
    if (n.pico == PicoState::Departing && n.picoWalk.arrived)
    {
        n.pico = PicoState::Delivered;
        n.executionDelivered = true;
        n.gestures.push_back({n.picoBot, "Deliver"});
        n.gestures.push_back({n.arin, "ReceiveRecord"});
        if (recordCase)
        {
            recordCase->SetPosition(n.arinCampSpot + Vec2{.4f, -1.f});
        }
        Radio(Story::PicoDeliveredRadio);
        ExecutionDelivered();
        if (n.originalDelivered)
        {
            StartAnalysis();
        }
    }
    if (n.stage == NemeaStage::Analyzing)
    {
        if (!n.executionByPlayer && n.picoWalk.arrived && recordCase)
        {
            recordCase->SetPosition(n.arinDeskSpot + Vec2{1.1f, -.5f});
        }
        const bool gathered = n.arinWalk.arrived && n.rookWalk.arrived && n.picoWalk.arrived;
        if (gathered && NemeaAreaSafe(n.arinDeskSpot, 8))
        {
            n.analysisTime += dt;
            if (n.analysisTime >= AnalysisSeconds)
            {
                n.stage = NemeaStage::AnalysisReady;
                Radio(Story::NemeaAnalysisDoneRadio);
                Notify(L"분석 완료 · 분석 광장의 아린에게 결과를 들으세요.");
                NemeaHistory(L"아린·로크·피코가 두 기록을 비교했다. 결과는 아린에게 직접 듣는다.");
                SaveProgress();
            }
        }
    }
    if (n.stage == NemeaStage::Complete && n.picoWalk.arrived)
    {
        // After the story Pico shuttles between Arin and Rook.
        n.shuttleTimer += dt;
        if (n.shuttleTimer > 6)
        {
            n.shuttleTimer = 0;
            n.shuttleToRook = !n.shuttleToRook;
            n.gestures.push_back({n.picoBot, "Deliver"});
            SendWalker(n.picoBot, n.picoWalk,
                       n.shuttleToRook ? n.rookBeaconSpot + Vec2{-1.f, .2f}
                                       : n.arinCampSpot + Vec2{-1.4f, .6f});
        }
    }
    if (const auto* boss = scene.Find<Enemy>(n.boss))
    {
        n.bossHealth = boss->health;
        n.bossMaxHealth = boss->maxHealth;
        n.bossPhase = boss->health <= boss->maxHealth * .5f ? 2 : 1;
    }
    UpdateWave(dt);
}

void GameWorld::ExecutionDelivered()
{
    auto& n = nemea;
    if (!n.shopOpen)
    {
        n.shopOpen = true;
        Radio(Story::NemeaStatShopReady);
        Notify(L"로크의 정비대 개방 · 로크와 대화하거나 거점 정비대에서 스탯을 강화하세요.");
    }
    NemeaHistory(n.executionByPlayer ? L"피코의 실행 기록 상자를 직접 옮겨 아린에게 전달했다."
                                     : L"피코가 실행 기록 상자를 아린에게 무사히 전달했다.");
    SaveProgress();
}

void GameWorld::BeginPicoDeparture()
{
    auto& n = nemea;
    n.pico = PicoState::Departing;
    n.gestures.push_back({n.picoBot, "LiftClamps"});
    SendWalker(n.picoBot, n.picoWalk, n.arinCampSpot + Vec2{-1.4f, .6f});
}

void GameWorld::StartAnalysis()
{
    auto& n = nemea;
    if (n.stage != NemeaStage::Investigating)
    {
        return;
    }
    n.stage = NemeaStage::Analyzing;
    n.analysisTime = 0;
    SendWalker(n.arin, n.arinWalk, n.arinDeskSpot);
    SendWalker(n.rook, n.rookWalk, n.rookDeskSpot);
    SendWalker(n.picoBot, n.picoWalk, n.picoDeskSpot);
    if (auto* module = scene.Find(n.recordModule))
    {
        module->SetPosition(n.arinDeskSpot + Vec2{-1.1f, -.5f});
        module->SetActive(true);
    }
    if (n.executionByPlayer)
    {
        if (auto* recordCase = scene.Find(n.recordCase))
        {
            recordCase->SetPosition(n.arinDeskSpot + Vec2{1.1f, -.5f});
            recordCase->SetActive(true);
        }
    }
    Notify(L"두 기록 확보 · 아린·로크·피코가 보관소 분석 광장으로 이동합니다.");
    NemeaHistory(L"두 기록을 모두 아린에게 넘겼다. 분석 광장에서 비교 작업이 시작된다.");
    SaveProgress();
}

void GameWorld::OpenCoreGate()
{
    auto& n = nemea;
    n.stage = NemeaStage::BossReady;
    n.comparisonSeen = true;
    if (auto* barrier = scene.Find(n.coreBarrier))
    {
        barrier->Destroy();
        n.coreBarrier = InvalidActor;
    }
    n.gestures.push_back({n.arin, "PresentPad"});
    SendWalker(n.rook, n.rookWalk, n.rookCampSpot);
    SendWalker(n.picoBot, n.picoWalk, n.picoCampSpot);
    NemeaHistory(L"현재 명령에는 '선택권을 대체하지 말라'는 한 줄이 지워져 있었다. "
                 L"신호 중심부로 가는 문이 열렸다.");
    SaveProgress();
}

void GameWorld::TalkToArin()
{
    auto& n = nemea;
    switch (n.stage)
    {
        case NemeaStage::Complete:
            if (!TryReturnScene())
            {
                Say(Story::ArinAfter);
            }
            return;
        case NemeaStage::AnalysisReady:
            Say(Story::NemeaComparison);
            OpenCoreGate();
            return;
        case NemeaStage::Analyzing:
            Say(Story::ArinAnalyzing);
            return;
        case NemeaStage::BossReady:
        case NemeaStage::BossFight:
            Say(Story::ArinBossReady);
            return;
        default:
            break;
    }
    Script script;
    if (!n.metArin)
    {
        n.metArin = true;
        Append(script, Story::NemeaFirstMeeting);
        NemeaHistory(L"아린을 만났다. 원본 기록과 피코의 실행 기록을 확보해 전달해야 한다.");
    }
    bool gave = false;
    if (n.originalHeld && !n.originalDelivered)
    {
        n.originalHeld = false;
        n.originalDelivered = true;
        Append(script, Story::ArinReceiveOriginal);
        NemeaHistory(L"보관소의 원본 기록 모듈을 아린에게 전달했다.");
        gave = true;
    }
    if (n.pico == PicoState::PlayerCarrying && !n.executionDelivered)
    {
        n.executionDelivered = true;
        n.executionByPlayer = true;
        Append(script, Story::ArinReceiveExecution);
        gave = true;
    }
    if (gave)
    {
        n.gestures.push_back({n.arin, "ReceiveRecord"});
    }
    const bool both = n.originalDelivered && n.executionDelivered;
    if (gave && !both)
    {
        Append(script, Story::ArinOneMore);
    }
    else if (script.empty())
    {
        Append(script, Story::ArinWaiting);
    }
    Say(script);
    if (n.executionByPlayer && gave && n.pico == PicoState::PlayerCarrying)
    {
        n.pico = PicoState::Delivered;
        ExecutionDelivered();
    }
    else if (gave)
    {
        SaveProgress();
    }
    if (both)
    {
        StartAnalysis();
    }
}

// The return conversation plays once, at the camp, after the boss. It leads into the ending.
bool GameWorld::TryReturnScene()
{
    auto& n = nemea;
    if (n.stage != NemeaStage::Complete || n.returnTalked || VillageAt(PlayerPosition()) != Camp)
    {
        return false;
    }
    n.returnTalked = true;
    Say(Story::NemeaReturn);
    n.pending = NemeaPending::OpenEnding;
    NemeaHistory(L"거점 사람들이 다음 작업을 시작했다. 리브는 조금 더 머물기로 했다.");
    return true;
}

void GameWorld::InteractNemea(const Prop& prop)
{
    auto& n = nemea;
    const ActorId id = prop.Id();
    if (prop.kind == PropKind::Ship)
    {
        Say(Story::NemeaNomad);
        return;
    }
    if (id == n.arin)
    {
        TalkToArin();
        return;
    }
    if (id == n.rook)
    {
        if (TryReturnScene())
        {
            return;
        }
        switch (n.stage)
        {
            case NemeaStage::Investigating:
                Say(n.shopOpen ? Story::RookShopReady : Story::RookIdle);
                break;
            case NemeaStage::Analyzing:
            case NemeaStage::AnalysisReady:
                Say(Story::RookAnalyzing);
                break;
            case NemeaStage::Complete:
                Say(Story::RookAfter);
                break;
            default:
                Say(Story::RookShopReady);
                break;
        }
        // Rook runs the workbench: once it has power, his line leads straight into the shop.
        if (NemeaShopAvailable())
        {
            n.pending = NemeaPending::Shop;
        }
        return;
    }
    if (id == n.picoBot)
    {
        if (TryReturnScene())
        {
            return;
        }
        switch (n.pico)
        {
            case PicoState::Blocked:
                Say(NemeaCampAlive(RuinsCamp) ? Story::PicoBlockedThreat : Story::PicoBlocked);
                break;
            case PicoState::Departing:
                Say(Story::PicoCarrying);
                break;
            case PicoState::PlayerCarrying:
                Say(Story::PicoHandedOver);
                break;
            default:
                Say(Story::PicoAfter);
                break;
        }
        return;
    }
    if (id == n.recordCase && n.pico == PicoState::Blocked)
    {
        n.pico = PicoState::PlayerCarrying;
        if (auto* recordCase = scene.Find(n.recordCase))
        {
            recordCase->SetActive(false);
        }
        Say(Story::PicoHandedOver);
        SendWalker(n.picoBot, n.picoWalk, n.picoCampSpot);
        Notify(L"기록 상자 확보 · 거점의 아린에게 전달하세요.");
        NemeaHistory(L"피코의 실행 기록 상자를 직접 옮기기로 했다.");
        SaveProgress();
        return;
    }
    if (id == n.powerNode)
    {
        if (n.picoPowered)
        {
            Notify(L"전원 장치 가동 중 · 피코의 운반 경로에 전력이 들어와 있습니다.");
            return;
        }
        if (NemeaCampAlive(RuinsCamp))
        {
            Notify(L"주변 경비 기계를 먼저 정리하세요. 피코가 안전한 경로를 찾지 못합니다.");
            return;
        }
        n.picoPowered = true;
        if (!n.shopOpen)
        {
            n.shopOpen = true;
            Radio(Story::NemeaStatShopReady);
        }
        if (n.pico == PicoState::Blocked)
        {
            Radio(Story::PicoDeparting);
            BeginPicoDeparture();
            NemeaHistory(L"외곽 유적의 전원 장치를 연결했다. 피코가 기록 상자를 싣고 출발했다.");
        }
        else
        {
            Notify(L"전원 연결 완료 · 로크의 정비대가 열렸습니다. 로크에게 말을 걸어 스탯을 "
                   L"강화하세요.");
        }
        SaveProgress();
        return;
    }
    if (id == n.archiveTerminal)
    {
        if (n.originalHeld || n.originalDelivered)
        {
            Notify(L"원본 기록 모듈은 이미 확보했습니다.");
            return;
        }
        if (NemeaCampAlive(ArchiveCamp))
        {
            Notify(L"앞마당의 경비 기계를 먼저 정리하세요.");
            return;
        }
        n.originalHeld = true;
        if (auto* module = scene.Find(n.recordModule))
        {
            module->SetActive(false);
        }
        Say(Story::NemeaOriginalRecord);
        Notify(L"원본 기록 모듈 확보 · 아린에게 전달하세요.");
        NemeaHistory(L"원본 명령에는 선택권 보장 조항이 있다. 현재 실행 기록과 비교해야 한다.");
        SaveProgress();
        return;
    }
    if (id == n.workbench)
    {
        if (NemeaShopAvailable())
        {
            view = View::Shop;
            firing = false;
        }
        else if (!n.shopOpen)
        {
            Notify(L"거점 전력이 불안정합니다 · 외곽 유적의 전원을 연결하거나 실행 기록을 "
                   L"전달하세요.");
        }
        else
        {
            Notify(WaveRunning() ? L"웨이브 중에는 정비대를 쓸 수 없습니다."
                                 : L"보스전 중에는 정비대를 쓸 수 없습니다.");
        }
        return;
    }
    if (id == n.waveRelay)
    {
        if (!n.storyCompleted)
        {
            Notify(L"봉쇄 수호자를 처치하면 중계기를 가동할 수 있습니다.");
        }
        else if (n.wave.active)
        {
            Notify(L"중계기가 이미 가동 중입니다.");
        }
        else
        {
            Say(n.waveBriefed ? Story::NemeaWaveBrief : Story::NemeaWaveUnlocked);
            n.waveBriefed = true;
            n.pending = NemeaPending::Wave;
        }
        return;
    }
    if (id == n.wardenTerminal)
    {
        switch (n.stage)
        {
            case NemeaStage::BossReady:
                Say(Story::NemeaBossIntro);
                n.pending = NemeaPending::BossFight;
                break;
            case NemeaStage::BossFight:
                Notify(L"봉쇄 수호자가 단말을 붙잡고 있습니다.");
                break;
            case NemeaStage::Complete:
                Say(Story::WardenAfter);
                break;
            default:
                Say(Story::WardenLocked);
                break;
        }
    }
}

void GameWorld::TalkToKaelNemea()
{
    const auto& n = nemea;
    const int index = n.storyCompleted ? 2 : n.stage >= NemeaStage::BossReady ? 1 : 0;
    Say({{L"카엘", Story::KaelNemea[index]}});
}

bool GameWorld::IsNemeaInteractable(ActorId actor) const
{
    const auto& n = nemea;
    if (actor == InvalidActor)
    {
        return false;
    }
    if (actor == n.recordCase)
    {
        return n.pico == PicoState::Blocked;
    }
    return actor == n.arin || actor == n.rook || actor == n.picoBot || actor == n.powerNode ||
           actor == n.archiveTerminal || actor == n.workbench || actor == n.waveRelay ||
           actor == n.wardenTerminal;
}

bool GameWorld::NemeaNpcWorking(ActorId actor) const
{
    const auto& n = nemea;
    if (n.stage != NemeaStage::Analyzing)
    {
        return false;
    }
    return (actor == n.arin && n.arinWalk.arrived) || (actor == n.rook && n.rookWalk.arrived) ||
           (actor == n.picoBot && n.picoWalk.arrived);
}

int GameWorld::NemeaModulesDelivered() const
{
    return int(nemea.originalDelivered) + int(nemea.executionDelivered);
}

std::wstring GameWorld::NemeaNearbyText(const Prop& prop) const
{
    const auto& n = nemea;
    const ActorId id = prop.Id();
    if (prop.kind == PropKind::Ship)
    {
        return L"노마드 살펴보기";
    }
    if (id == n.arin)
    {
        if (n.stage == NemeaStage::AnalysisReady)
        {
            return L"아린에게 분석 결과 듣기";
        }
        const bool holding = (n.originalHeld && !n.originalDelivered) ||
                             (n.pico == PicoState::PlayerCarrying && !n.executionDelivered);
        return holding ? L"아린에게 기록 전달" : L"아린과 대화";
    }
    if (id == n.rook)
    {
        return L"로크와 대화";
    }
    if (id == n.picoBot)
    {
        return L"피코 상태 확인";
    }
    if (id == n.recordCase)
    {
        return L"기록 상자 직접 운반";
    }
    if (id == n.powerNode)
    {
        return n.picoPowered ? L"전원 장치 · 가동 중" : L"전원 장치 연결";
    }
    if (id == n.archiveTerminal)
    {
        return n.originalHeld || n.originalDelivered ? L"열람 단말 · 확보 완료"
                                                     : L"열람 단말에서 원본 기록 확보";
    }
    if (id == n.workbench)
    {
        return L"로크의 정비대 · 스탯 강화";
    }
    if (id == n.waveRelay)
    {
        return n.storyCompleted ? L"중계기 가동 · 3분 웨이브" : L"웨이브 중계기 · 잠김";
    }
    if (id == n.wardenTerminal)
    {
        return n.stage == NemeaStage::BossReady ? L"문지기 단말 · 원본 적용 요청"
                                                : L"문지기 단말 조사";
    }
    return L"";
}

Vec2 GameWorld::NemeaObjective() const
{
    const auto& n = nemea;
    auto at = [&](ActorId id, Vec2 fallback)
    {
        const auto* actor = scene.Find(id);
        return actor ? actor->Position() : fallback;
    };
    switch (n.stage)
    {
        case NemeaStage::Analyzing:
            return n.arinDeskSpot;
        case NemeaStage::AnalysisReady:
            return at(n.arin, n.arinDeskSpot);
        case NemeaStage::BossReady:
            return at(n.wardenTerminal, n.bossSpawn);
        case NemeaStage::BossFight:
            return at(n.boss, n.bossSpawn);
        case NemeaStage::Complete:
            if (n.wave.active)
            {
                return PlayerPosition();
            }
            return n.returnTalked ? at(n.waveRelay, n.campCenter) : at(n.arin, n.arinCampSpot);
        default:
            break;
    }
    const bool holding = (n.originalHeld && !n.originalDelivered) ||
                         (n.pico == PicoState::PlayerCarrying && !n.executionDelivered);
    if (!n.metArin || holding)
    {
        return at(n.arin, n.arinCampSpot);
    }
    if (n.pico == PicoState::Departing)
    {
        return at(n.picoBot, n.picoRuinsSpot);
    }
    const bool needOriginal = !n.originalDelivered;
    const bool needExecution = n.pico == PicoState::Blocked;
    const Vec2 terminal = at(n.archiveTerminal, {});
    const Vec2 pico =
        NemeaCampAlive(RuinsCamp) || n.picoPowered ? n.picoRuinsSpot : at(n.powerNode, {});
    if (needOriginal && needExecution)
    {
        return Distance(PlayerPosition(), terminal) < Distance(PlayerPosition(), pico) ? terminal
                                                                                       : pico;
    }
    return needOriginal ? terminal : pico;
}

std::wstring GameWorld::NemeaObjectiveText() const
{
    const auto& n = nemea;
    switch (n.stage)
    {
        case NemeaStage::Analyzing:
            if (!NemeaAreaSafe(n.arinDeskSpot, 8))
            {
                return L"분석 광장 주변의 경비 기계 정리";
            }
            return L"분석 진행 중 · " +
                   std::to_wstring(
                       (int)std::ceil((std::max)(0.f, AnalysisSeconds - n.analysisTime))) +
                   L"초 남음";
        case NemeaStage::AnalysisReady:
            return L"분석 광장의 아린에게 결과 듣기";
        case NemeaStage::BossReady:
            return L"신호 중심부의 문지기 단말 조사 · 보스전";
        case NemeaStage::BossFight:
            return L"봉쇄 수호자 처치";
        case NemeaStage::Complete:
            if (n.wave.active)
            {
                return n.wave.warning > 0
                           ? L"중계기 신호 송출 · 곧 기계가 몰려옵니다"
                           : L"중계기 웨이브 · " +
                                 std::to_wstring((int)std::ceil(n.wave.remaining)) + L"초 버티기";
            }
            return n.returnTalked ? L"자유 탐험 · 중계기 E로 3분 웨이브 도전"
                                  : L"거점으로 돌아가 아린과 대화";
        default:
            break;
    }
    if (!n.metArin)
    {
        return L"탐사 거점의 아린과 대화";
    }
    if ((n.originalHeld && !n.originalDelivered) ||
        (n.pico == PicoState::PlayerCarrying && !n.executionDelivered))
    {
        return L"거점의 아린에게 기록 전달 · " + std::to_wstring(NemeaModulesDelivered()) + L" / 2";
    }
    if (n.pico == PicoState::Departing)
    {
        return L"피코가 실행 기록을 운반 중 · 원본 기록도 확보하세요";
    }
    std::wstring text;
    if (!n.originalDelivered)
    {
        text = NemeaCampAlive(ArchiveCamp) ? L"보관소 앞마당의 경비 정리 후 원본 기록 확보"
                                           : L"보관소 열람 단말에서 원본 기록 확보";
    }
    if (n.pico == PicoState::Blocked)
    {
        const std::wstring pico = NemeaCampAlive(RuinsCamp)
                                      ? L"외곽 유적의 경비를 정리하고 피코 돕기"
                                      : L"전원 장치 연결 또는 기록 상자 직접 운반";
        text = text.empty() ? pico : text + L" · " + pico;
    }
    return text.empty() ? L"아린에게 기록 전달" : text;
}

std::wstring GameWorld::NemeaProgressText() const
{
    const auto& n = nemea;
    if (n.storyCompleted)
    {
        return L"남겨진 문장 · 봉쇄 해제 · 웨이브 성공 " + std::to_wstring(n.wave.cleared) + L"회";
    }
    if (n.stage >= NemeaStage::BossReady)
    {
        return L"남겨진 문장 · 봉쇄 수호자";
    }
    if (n.stage >= NemeaStage::Analyzing)
    {
        return L"남겨진 문장 · 기록 비교";
    }
    return L"남겨진 문장 · 기록 " + std::to_wstring(NemeaModulesDelivered()) + L" / 2";
}

std::wstring GameWorld::NemeaHint() const
{
    const auto& n = nemea;
    if (n.storyCompleted)
    {
        return L"황야의 기계는 다시 나타납니다. 고철을 모아 로크에게 말을 걸면 영구 강화할 수 "
               L"있습니다.";
    }
    if (n.stage >= NemeaStage::BossReady)
    {
        return L"지면 예고를 보고 옆으로 피하세요. 체력이 절반 이하면 공격이 빨라집니다.";
    }
    if (n.stage >= NemeaStage::Analyzing)
    {
        return L"세 사람이 분석대에 모이고 주변이 안전하면 분석이 진행됩니다.";
    }
    return L"두 기록은 어느 순서로 모아도 됩니다. 지도(M)에서 방문한 구역을 누르면 빠르게 "
           L"이동합니다.";
}

std::wstring GameWorld::NemeaTutorialText() const
{
    return L"WASD 이동 · 마우스 사격 · Space 회피 · E 상호작용 · J 일지";
}

bool GameWorld::NemeaShopAvailable() const
{
    return planetIndex != 0 && nemea.shopOpen && !nemea.wave.active &&
           nemea.stage != NemeaStage::BossFight;
}

bool GameWorld::BuyStat(int index)
{
    if (view != View::Shop || !NemeaShopAvailable() || index < 0 || index >= ShopItems)
    {
        return false;
    }
    int& level = stats.upgrades[index];
    if (level >= ShopMaxLevel[index])
    {
        Notify(L"이미 최대 단계입니다.");
        return false;
    }
    const int cost = ShopCost(index, level);
    if (stats.scrap < cost)
    {
        Notify(L"고철이 부족합니다 · 필요 " + std::to_wstring(cost) + L" / 보유 " +
               std::to_wstring(stats.scrap));
        return false;
    }
    const float before = stats.MaxHealth();
    stats.scrap -= cost;
    ++level;
    if (index == 0)
    {
        stats.health += stats.MaxHealth() - before;
    }
    static const wchar_t* names[] = {L"최대 체력", L"공격력", L"이동 속도"};
    Notify(std::wstring(names[index]) + L" 강화 " + std::to_wstring(level) + L"단계 · 고철 " +
           std::to_wstring(stats.scrap));
    monitoring.Record(time, "stat_purchased", std::wstring(names[index]) + L" 강화", Camp);
    SaveProgress();
    return true;
}

bool GameWorld::WaveAvailable() const
{
    return planetIndex != 0 && nemea.storyCompleted && !nemea.wave.active;
}

bool GameWorld::WaveRunning() const
{
    return planetIndex != 0 && nemea.wave.active;
}

bool GameWorld::BossFightActive() const
{
    return planetIndex != 0 && nemea.stage == NemeaStage::BossFight;
}
