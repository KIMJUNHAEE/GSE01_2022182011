#include "stdafx.h"
#include "GameWorld.h"
#include <algorithm>
#include <cmath>

void GameWorld::GenerateHarbor()
{
    auto& harbor = planet.harbor;
    for (auto& entry : planet.residents)
    {
        if (entry.second.village == 3 && entry.second.courier)
        {
            harbor.carrier = entry.first;
            entry.second.name = L"보급관 레온";
        }
    }
    harbor.cargo =
        Spawn(Prop(PropKind::Crate, rooms[Projects::HarborVillage] + Vec2{0, -6}, .8f, .8f, 35))
            .Id();
    Prop terminal(PropKind::Habitat,
                  rooms[Projects::HarborVillage] + Vec2{0, PlanetRules::FacilityCenterY},
                  PlanetRules::FacilityWidth, PlanetRules::FacilityDepth, 151);
    terminal.modelBinding = "Facility.CargoTerminal";
    harbor.terminal = Spawn(terminal).Id();
    harbor.history.push_back(L"흑항 적재장을 몬스터가 점거했다. 레온이 보급 화물을 기다린다.");
}

bool GameWorld::IsHarborParticipant(ActorId id) const
{
    return id != InvalidActor && id == planet.harbor.carrier && !planet.harbor.complete;
}

void GameWorld::UpdateHarbor(float dt)
{
    auto& harbor = planet.harbor;
    const auto* cargo = scene.Find(harbor.cargo);
    const auto* terminal = scene.Find(harbor.terminal);
    const auto* carrier = scene.Find(harbor.carrier);
    if (harbor.complete || !CampClear(2) || !cargo || !terminal || !carrier ||
        !carrier->IsActive() || !terminal->IsActive())
    {
        return;
    }
    if (!harbor.collected)
    {
        if (ApproachResident(harbor.carrier, cargo->Position() + Vec2{0, 1},
                             Projects::HarborVillage))
        {
            harbor.collected = true;
            scene.Find(harbor.cargo)->SetActive(false);
            harbor.history.push_back(L"레온이 보급 화물을 확보하고 전송 설비로 향한다.");
            Notify(harbor.history.back());
        }
        return;
    }
    const Vec2 worksite = terminal->Position() + Vec2{0, PlanetRules::FacilityFrontOffset};
    if (!ApproachResident(harbor.carrier, worksite, Projects::HarborVillage))
    {
        return;
    }
    harbor.workTime += dt;
    if (harbor.workTime >= 8)
    {
        harbor.complete = true;
        harbor.history.push_back(
            L"흑항 정비소 가동! 설비 앞에서 E로 회복·강화·보급을 구매할 수 있다.");
        monitoring.Record(time, "harbor_restored", harbor.history.back(), Projects::HarborVillage,
                          harbor.terminal);
        Notify(harbor.history.back());
        GainExperience(100);
        stats.scrap += 12;
        RefreshVillageNews();
        auto& resident = planet.residents.at(harbor.carrier);
        BeginResidentRoute(resident, planet.homes.at(resident.home).entrance,
                           ResidentActivity::Returning, 3);
    }
}

std::wstring GameWorld::HarborText() const
{
    return planet.harbor.complete     ? L"흑항 복구 완료 · 정비소 이용 가능"
           : !planet.harbor.collected ? L"흑항 보급 · 적재장 몬스터 정리"
                                      : L"흑항 보급 · 레온의 화물 운반과 설비 수리";
}

std::wstring GameWorld::HarborHint() const
{
    return planet.harbor.complete ? L"정비소 E. 마지막 시설 가동 전에 무기와 보급을 준비하자."
                                  : L"현지 몬스터를 처치하면 레온이 화물을 운반해 설비를 복구한다.";
}

Vec2 GameWorld::HarborObjective() const
{
    const auto* actor = scene.Find(planet.harbor.collected ? planet.harbor.terminal : relays[2]);
    return actor ? actor->Position() : rooms[Projects::HarborVillage];
}

bool GameWorld::FacilityReady(int index) const
{
    if (index < 0 || index >= 3 || !CampClear(index))
    {
        return false;
    }
    return index == Projects::Water    ? planet.recovery.stage == RecoveryStage::Complete
           : index == Projects::Garden ? planet.garden.stage == GardenStage::Complete
                                       : planet.harbor.complete;
}

bool GameWorld::ChapterCleared() const
{
    return phase == ChapterPhase::DepartureReady || phase == ChapterPhase::Departing ||
           phase == ChapterPhase::Ruins;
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
    const float length = Distance(direction, {});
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
    Notify(L"카엘 · 문양이 추적 신호를 내보내! 충전까지 3분, 살아서 돌아와. 3초 후 추격 시작");
    toastTime = 8;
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
    if (survivalRemaining == 0)
    {
        phase = ChapterPhase::DepartureReady;
        scene.Clear<Enemy>();
        scene.Clear<Projectile>();
        Notify(L"카엘 · 충전 완료! 추적 신호가 끊겼어. 노마드로 돌아와 E로 탑승해.");
        toastTime = 10;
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
    shipId = Spawn(Prop(PropKind::Ship, {-6, -2}, 3, 2.5f, 78)).Id();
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
