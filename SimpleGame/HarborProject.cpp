#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>

// Project 2 · 흑항 보급: 레온이 화물을 운반해 정비소를 연다.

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
        // Not solid: when 레온 collects it, the navigation grid must not be rebuilt mid-game.
        Spawn(Prop(PropKind::Crate, rooms[Projects::HarborVillage] + Vec2{0, -6}, .8f, .8f, 35, 0,
                   false))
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
        Radio(Story::HarborRestoredRadio);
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
