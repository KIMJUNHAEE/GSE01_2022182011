#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>

// Project 1 · 정원 마을 재배 설비: 교체 부품을 회수해 재배 담당 미라에게 전달한다.

void GameWorld::GenerateGarden()
{
    auto& garden = planet.garden;
    for (auto& entry : planet.residents)
    {
        auto& resident = entry.second;
        if (resident.village != 2)
        {
            continue;
        }
        if (resident.courier)
        {
            garden.courier = resident.actor;
            resident.name = L"정원 배달부 이안";
        }
        else if (garden.gardener == InvalidActor)
        {
            garden.gardener = resident.actor;
            resident.name = L"재배 담당 미라";
        }
    }
    Prop parts(PropKind::Crate,
               {rooms[Projects::GardenVillage].x + 6,
                (rooms[Projects::WaterVillage].y + rooms[Projects::GardenVillage].y) * .5f},
               .7f, .7f, 30, 0, false);
    // Not solid: picking it up must not rebuild the whole navigation grid mid-game.
    parts.modelBinding = "Prop.Crate";
    garden.parts = Spawn(parts).Id();
    Prop bed(PropKind::Habitat,
             rooms[Projects::GardenVillage] + Vec2{0, PlanetRules::FacilityCenterY},
             PlanetRules::FacilityWidth, PlanetRules::FacilityDepth, 147);
    bed.modelBinding = "Facility.IrrigationBed";
    garden.bed = Spawn(bed).Id();
    garden.history.push_back(L"정원의 재배 설비가 멈췄다. 도로 옆 물자함에 교체 부품이 남아 있다.");
}

bool GameWorld::IsGardenParticipant(ActorId actor) const
{
    return actor != InvalidActor && planet.garden.stage != GardenStage::Complete &&
           (actor == planet.garden.courier || actor == planet.garden.gardener);
}

void GameWorld::SetGardenStage(GardenStage stage, const std::wstring& message)
{
    auto& garden = planet.garden;
    if (garden.stage == stage || garden.stage == GardenStage::Complete)
    {
        return;
    }
    garden.stage = stage;
    garden.workTime = 0;
    garden.history.push_back(message);
    monitoring.Record(time, "garden_recovery", message, Projects::GardenVillage, garden.bed);
    Notify(message);
    if (stage == GardenStage::Complete)
    {
        Radio(Story::GardenRestoredRadio);
        GainExperience(100);
        RefreshVillageNews();
        const auto news = planet.villages[2].bulletin;
        SpreadNews(2, news, InvalidActor, false);
        for (ActorId id : {garden.courier, garden.gardener})
        {
            auto& resident = planet.residents.at(id);
            BeginResidentRoute(resident, planet.homes.at(resident.home).entrance,
                               ResidentActivity::Returning, resident.village);
        }
    }
}

void GameWorld::UpdateGarden(float dt)
{
    auto& garden = planet.garden;
    if (garden.stage == GardenStage::Complete)
    {
        return;
    }
    const auto* parts = scene.Find(garden.parts);
    const auto* bed = scene.Find(garden.bed);
    const auto* gardener = scene.Find(garden.gardener);
    const auto* courier = scene.Find(garden.courier);
    if (!parts || !bed || !gardener || !courier || !bed->IsActive() || !gardener->IsActive() ||
        !courier->IsActive())
    {
        garden.workTime = 0;
        return;
    }
    const Vec2 worksite = bed->Position() + Vec2{0, PlanetRules::FacilityFrontOffset};
    const bool gardenerReady = ApproachResident(garden.gardener, worksite, Projects::GardenVillage);
    switch (garden.stage)
    {
        case GardenStage::WaitingForParts:
            if (CampClear(1))
            {
                SetGardenStage(GardenStage::Fetching,
                               L"정원 경비가 사라졌다. 이안이 도로 옆 물자함에서 부품을 회수한다.");
            }
            break;
        case GardenStage::Fetching:
            if (parts->IsActive() &&
                ApproachResident(garden.courier, parts->Position() + Vec2{0, 1},
                                 Projects::GardenVillage))
            {
                scene.Find(garden.parts)->SetActive(false);
                SetGardenStage(GardenStage::Returning,
                               L"이안이 부품을 확보했다. 정원으로 돌아가 미라에게 전달한다.");
            }
            break;
        case GardenStage::Returning:
            if (ApproachResident(garden.courier, worksite + Vec2{.85f, 0},
                                 Projects::GardenVillage) &&
                gardenerReady && Distance(courier->Position(), gardener->Position()) < 1.2f)
            {
                garden.workTime += dt;
                if (garden.workTime >= 3)
                {
                    SetGardenStage(GardenStage::Installing,
                                   L"이안이 미라에게 부품을 건넸다. 미라가 재배 설비를 복구한다.");
                }
            }
            else
            {
                garden.workTime = 0;
            }
            break;
        case GardenStage::Installing:
            if (gardenerReady)
            {
                garden.workTime += dt;
            }
            if (garden.workTime >= 8)
            {
                SetGardenStage(
                    GardenStage::Complete,
                    L"정원 재배 재개! 주민들이 작업장으로 돌아온다. 번영 +15 · 경험치 +100");
            }
            break;
        default:
            break;
    }
}

bool GameWorld::InteractGarden(ActorId actor)
{
    auto& garden = planet.garden;
    if (actor == garden.parts &&
        (garden.stage == GardenStage::WaitingForParts || garden.stage == GardenStage::Fetching))
    {
        garden.deliveredByPlayer = true;
        scene.Find(garden.parts)->SetActive(false);
        auto& courier = planet.residents.at(garden.courier);
        courier.route.clear();
        courier.waypoint = 0;
        SetGardenStage(GardenStage::PlayerCarrying,
                       L"교체 부품을 확보했다. 정원의 미라에게 E로 전달하자.");
        planet.selectedProject = Projects::Garden;
        return true;
    }
    if (actor != garden.bed && actor != garden.gardener && actor != garden.courier)
    {
        return false;
    }
    if (!restored[Projects::Garden])
    {
        planet.selectedProject = Projects::Garden;
    }
    if (garden.stage == GardenStage::PlayerCarrying)
    {
        const auto* gardener = scene.Find(garden.gardener);
        if (gardener && gardener->IsActive() &&
            Distance(PlayerPosition(), gardener->Position()) < 1.8f)
        {
            SetGardenStage(GardenStage::Installing,
                           L"미라에게 교체 부품을 전달했다. 미라가 설비를 복구한다.");
            return true;
        }
    }
    const bool complete = garden.stage == GardenStage::Complete;
    if (actor == garden.bed)
    {
        Notify(GardenHint());
    }
    else if (actor == garden.courier)
    {
        Say(complete                                       ? Story::IanAfter
            : garden.stage == GardenStage::PlayerCarrying  ? Story::IanPlayerCarrying
            : garden.stage == GardenStage::WaitingForParts ? Story::IanWaiting
                                                           : Story::IanFetching);
    }
    else
    {
        Say(complete                                  ? Story::MiraAfter
            : garden.stage == GardenStage::Installing ? Story::MiraInstalling
                                                      : Story::MiraWaiting);
    }
    return true;
}

std::wstring GameWorld::GardenText() const
{
    const wchar_t* stages[] = {
        L"멈춘 정원 · 교체 부품 회수",     L"멈춘 정원 · 배달부의 부품 회수",
        L"멈춘 정원 · 미라에게 부품 전달", L"멈춘 정원 · 부품 운반 중",
        L"멈춘 정원 · 재배 설비 복구 중",  L"정원 복구 완료 · 재배 작업 재개"};
    return stages[(int)planet.garden.stage];
}

std::wstring GameWorld::GardenHint() const
{
    switch (planet.garden.stage)
    {
        case GardenStage::WaitingForParts:
            return L"도로 옆 물자함에서 E로 부품을 찾거나, 정원 경비를 정리해 배달부를 보내자.";
        case GardenStage::Fetching:
            return L"이안이 부품을 회수하러 간다. 직접 먼저 찾아와도 된다.";
        case GardenStage::PlayerCarrying:
            return L"부품 운반 중. 정원 재배대의 담당 미라에게 E로 전달하자.";
        case GardenStage::Returning:
            return L"부품을 든 이안이 미라에게 돌아온다. 다른 마을을 도와도 운반은 계속된다.";
        case GardenStage::Installing:
            return L"부품이 도착했다. 미라가 정원의 재배 설비를 복구한다.";
        default:
            return L"정원 번영 +15. 다시 자라는 식생과 작업하러 모이는 주민들을 확인하자.";
    }
}

Vec2 GameWorld::GardenObjective() const
{
    const auto& garden = planet.garden;
    ActorId target = garden.bed;
    if (garden.stage == GardenStage::WaitingForParts || garden.stage == GardenStage::Fetching)
    {
        target = garden.parts;
    }
    else if (garden.stage == GardenStage::PlayerCarrying)
    {
        target = garden.gardener;
    }
    else if (garden.stage == GardenStage::Returning)
    {
        target = garden.courier;
    }
    const auto* actor = scene.Find(target);
    return actor ? actor->Position() : rooms[Projects::GardenVillage];
}
