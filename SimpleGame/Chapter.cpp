#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>

bool GameWorld::ChapterCleared() const
{
    return phase == ChapterPhase::DepartureReady || phase == ChapterPhase::Departing ||
           phase == ChapterPhase::Ruins;
}

int GameWorld::GuidedProject() const
{
    const int selected = planet.selectedProject;
    for (int step = 0; step < Projects::Count; ++step)
    {
        const int project = (selected + step) % Projects::Count;
        if (!restored[project])
        {
            return project;
        }
    }
    return selected;
}

void GameWorld::SelectNextProject()
{
    for (int step = 1; step <= Projects::Count; ++step)
    {
        const int project = (planet.selectedProject + step) % Projects::Count;
        if (!restored[project])
        {
            planet.selectedProject = project;
            return;
        }
    }
}

int GameWorld::PendingPerks() const
{
    const int unlocked = (stats.level >= 2) + (stats.level >= 4) + (stats.level >= 6);
    return (std::max)(0, unlocked - int(std::count(stats.perks.begin(), stats.perks.end(), true)));
}

void GameWorld::ChoosePerk(int index)
{
    if (view != View::Perks || index < 0 || index >= 3 || stats.perks[index] || PendingPerks() == 0)
    {
        return;
    }
    stats.perks[index] = true;
    monitoring.Record(time, "perk_selected", L"리브가 성장 특성을 선택했습니다.", -1, InvalidActor);
    view = PendingPerks() > 0 ? View::Perks : View::Explore;
}

bool GameWorld::Dash(Vec2 direction)
{
    if (view != View::Explore || !PlayerActive() || dashCooldown > 0)
    {
        return false;
    }
    const float length = Length(direction);
    dashDirection = length > .01f ? direction * (1 / length) : facing;
    dashRemaining = .18f;
    dashCooldown = 2;
    if (stats.perks[1])
    {
        dashShotTime = 2;
    }
    return true;
}

bool GameWorld::BuyUpgrade(int index)
{
    if (view != View::Shop || phase != ChapterPhase::Restoring || !planet.harbor.complete ||
        index < 0 || index > 2)
    {
        return false;
    }
    const int costs[] = {5, 12, 8};
    if (stats.scrap < costs[index] || (index == 0 && stats.health >= stats.MaxHealth()) ||
        (index == 1 && stats.weaponTier >= PlayerStats::MaxWeaponTier) ||
        (index == 2 && stats.supplies >= 3))
    {
        Notify(L"고철 수량 또는 회복·강화·보급 상한을 확인하세요.");
        return false;
    }
    stats.scrap -= costs[index];
    if (index == 0)
    {
        stats.health = stats.MaxHealth();
    }
    else if (index == 1)
    {
        ++stats.weaponTier;
    }
    else
    {
        ++stats.supplies;
    }
    Notify(L"정비 완료 · 고철 " + std::to_wstring(stats.scrap));
    return true;
}

void GameWorld::UseSupply()
{
    if (view == View::Explore && stats.supplies > 0 && stats.health < stats.MaxHealth())
    {
        --stats.supplies;
        const float bonus = planet.garden.stage == GardenStage::Complete ? 1.2f : 1.f;
        stats.health =
            (std::min)(stats.MaxHealth(), stats.health + stats.MaxHealth() * .45f * bonus);
        Notify(L"비상 보급 사용 · 남은 보급 " + std::to_wstring(stats.supplies));
    }
}

void GameWorld::BeginSurvival()
{
    if (planetIndex != 0 || phase != ChapterPhase::Restoring || RestoredCount() != 3)
    {
        return;
    }
    stats.health = stats.MaxHealth();
    survivalCheckpoint = std::make_shared<GameWorld>(*this);
    phase = ChapterPhase::Warning;
    warningRemaining = 3;
    survivalRemaining = 180;
    waveTimer = 0;
    firing = false;
    scene.Clear<Enemy>();
    scene.Clear<Projectile>();
    survivalCallout = 0;
    // 카엘 returns to the Nomad to charge the jump drive; she no longer follows Liv.
    const Vec2 berth = ShipBoardingPosition() + Vec2{0, .85f};
    if (Walkable(berth, .15f))
    {
        SetCaptainPosition(berth);
    }
    trail.clear();
    Radio(Story::SignalRadio);
    Notify(L"추적 신호 감지 · 3초 후 추격 시작. 충전 완료까지 살아남으세요.");
    monitoring.Record(time, "survival_warning", L"세 마을 복구 완료 · 도약 충전 시작", -1);
}

bool GameWorld::RetrySurvival()
{
    if (view != View::Defeat || !survivalCheckpoint)
    {
        return false;
    }
    auto checkpoint = survivalCheckpoint;
    *this = *checkpoint;
    view = View::Explore;
    stats.health = stats.MaxHealth();
    BeginSurvival();
    return true;
}

void GameWorld::SpawnPursuers()
{
    auto enemies = scene.Actors<Enemy>();
    const int difficulty = survivalRemaining > 120 ? 0 : survivalRemaining > 60 ? 1 : 2;
    const int slots = (std::min)(3 + difficulty * 2, 56 - int(enemies.size()));
    for (int spawned = 0; spawned < slots; ++spawned)
    {
        for (int attempt = 0; attempt < 32; ++attempt)
        {
            const float angle = (random() % 10000) * .00062831853f;
            const float radius = pursuitSpawnRadius + float(random() % 180);
            const Vec2 position =
                PlayerPosition() + Unproject({std::cos(angle) * radius, std::sin(angle) * radius});
            if (!Walkable(position, .4f) || NearestNode(position) < 0)
            {
                continue;
            }
            Enemy enemy;
            enemy.SetPosition(enemy.home = position);
            enemy.pursuit = true;
            enemy.camp = -2;
            enemy.kind = difficulty > 0 && spawned % 3 == 2 ? EnemyKind::Sentry : EnemyKind::Drone;
            enemy.health = enemy.maxHealth = 18.f + difficulty * 12;
            enemy.pursuitSpeed = 100.f + difficulty * 25 + (spawned % 3 == 1 ? 25.f : 0.f);
            enemy.cooldown = 1.2f;
            Spawn(enemy);
            break;
        }
    }
}

void GameWorld::UpdateChapter(float dt)
{
    dashCooldown = (std::max)(0.f, dashCooldown - dt);
    dashShotTime = (std::max)(0.f, dashShotTime - dt);
    if (phase == ChapterPhase::Warning)
    {
        warningRemaining = (std::max)(0.f, warningRemaining - dt);
        if (warningRemaining == 0)
        {
            phase = ChapterPhase::Survival;
            monitoring.Record(time, "survival_started", L"180초 추적 생존전 시작", -1);
        }
        return;
    }
    if (phase != ChapterPhase::Survival)
    {
        return;
    }
    survivalRemaining = (std::max)(0.f, survivalRemaining - dt);
    // 카엘 reports the charge at fixed points of the countdown.
    while (survivalCallout < (int)std::size(Story::SurvivalCallouts) &&
           survivalRemaining <= Story::SurvivalCallouts[survivalCallout].remaining)
    {
        Radio({Story::SurvivalCallouts[survivalCallout].line});
        ++survivalCallout;
    }
    if (survivalRemaining == 0)
    {
        phase = ChapterPhase::DepartureReady;
        scene.Clear<Enemy>();
        scene.Clear<Projectile>();
        Radio(Story::ChargeCompleteRadio);
        Notify(L"충전 완료 · 노마드로 돌아가 E로 탑승하세요.");
        monitoring.Record(time, "survival_completed", L"180초 생존 성공 · 출항 가능", -1);
        return;
    }
    waveTimer -= dt;
    if (waveTimer <= 0)
    {
        SpawnPursuers();
        waveTimer = survivalRemaining > 120 ? 2.8f : survivalRemaining > 60 ? 2.f : 1.3f;
    }
}

void GameWorld::GenerateRuins()
{
    phase = ChapterPhase::Ruins;
    rooms.fill({0, 0});
    districts = {{-20, -20, 20, 20, 6}, {-9, -4, 0, 5, 0}};
    for (int y = -20; y <= 20; ++y)
    {
        Spawn(Terrain({-20.f, float(y)}, 6, 41, 1));
    }
    shipId = Spawn(Prop(PropKind::Ship, {-6, -2}, PlanetRules::NomadWidth, PlanetRules::NomadDepth,
                        PlanetRules::NomadHeight))
                 .Id();
    scene.Add(SceneEffect(EffectKind::LandingPad), shipId);
    Prop ruin(PropKind::Core, {6, -6}, 1.2f, 1.2f, 100);
    coreId = Spawn(ruin).Id();
    for (int i = 0; i < 22; ++i)
    {
        Prop rock(PropKind::Rock, {float((i * 7) % 35 - 17), float((i * 11) % 35 - 17)}, .8f, .8f,
                  45, i, false);
        Spawn(rock);
    }
    SetPlayerPosition({-3, 1});
    SetCaptainPosition({-4, 2});
    relays.fill(coreId);
    memories.fill(coreId);
    residentId = coreId;
    monitoring.villages[0].name = L"유적 행성 착륙지";
    planet.villages[0].id = 0;
    planet.villages[0].center = {-3, 0};
    planet.recovery.history.push_back(
        L"엘리시움의 세 마을을 되살리고 180초의 추적을 버텨 유적 행성에 도착했다.");
    BuildNavigation();
    BuildFlow();
}
