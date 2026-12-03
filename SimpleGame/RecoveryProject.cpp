#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>

// Project 0 · 제7 주거구역 급수 복구: 배달부 루나가 부품을 전하고 정비공 테오가 펌프를 고친다.

void GameWorld::GenerateRecovery()
{
    auto& recovery = planet.recovery;
    recovery.recipient = residentId;
    for (auto& entry : planet.residents)
    {
        auto& resident = entry.second;
        if (resident.village == 0 && resident.courier)
        {
            recovery.courier = resident.actor;
            resident.name = L"배달부 루나";
            scene.Find(resident.actor)->SetPosition(rooms[0] + Vec2{1, 0});
        }
        if (resident.village == 1 && !resident.courier && !resident.storyResident &&
            recovery.engineer == InvalidActor)
        {
            recovery.engineer = resident.actor;
            resident.name = L"정비공 테오";
        }
    }
    Prop pump(PropKind::Habitat,
              rooms[Projects::WaterVillage] + Vec2{0, PlanetRules::FacilityCenterY},
              PlanetRules::FacilityWidth, PlanetRules::FacilityDepth, 158);
    pump.modelBinding = "Facility.WaterPump";
    recovery.pump = Spawn(pump).Id();
    recovery.history.push_back(
        L"급수 장치가 멈췄다. 부품을 든 배달부가 경비 때문에 출발하지 못한다.");
}

bool GameWorld::IsRecoveryParticipant(ActorId actor) const
{
    const auto& recovery = planet.recovery;
    return actor != InvalidActor && recovery.stage != RecoveryStage::Complete &&
           (actor == recovery.courier || actor == recovery.recipient || actor == recovery.engineer);
}

void GameWorld::SetRecoveryStage(RecoveryStage stage, const std::wstring& message)
{
    auto& recovery = planet.recovery;
    if (recovery.stage == stage || recovery.stage == RecoveryStage::Complete)
    {
        return;
    }
    recovery.stage = stage;
    recovery.interactionTime = 0;
    recovery.history.push_back(message);
    monitoring.Record(time, "settlement_recovery", message, Projects::WaterVillage, recovery.pump);
    Notify(message);
    if (stage == RecoveryStage::Complete)
    {
        Radio(Story::WaterRestoredRadio);
        GainExperience(80);
        RefreshVillageNews();
        const auto local = planet.villages[1].bulletin;
        SpreadNews(1, local, InvalidActor, false);
        for (ActorId id : {recovery.courier, recovery.engineer})
        {
            auto& resident = planet.residents.at(id);
            BeginResidentRoute(resident, planet.homes.at(resident.home).entrance,
                               ResidentActivity::Returning, resident.village);
        }
    }
}

void GameWorld::UpdateRecovery(float dt)
{
    auto& recovery = planet.recovery;
    if (recovery.stage == RecoveryStage::Complete)
    {
        return;
    }
    const auto* courier = scene.Find(recovery.courier);
    const auto* recipient = scene.Find(recovery.recipient);
    const auto* engineer = scene.Find(recovery.engineer);
    const auto* pump = scene.Find(recovery.pump);
    if (!courier || !recipient || !engineer || !pump || !courier->IsActive() ||
        !recipient->IsActive() || !engineer->IsActive() || !pump->IsActive())
    {
        recovery.interactionTime = 0;
        return;
    }
    const Vec2 handover = recipient->Position() + Vec2{.85f, 0};
    const Vec2 briefing = recipient->Position() + Vec2{0, .85f};
    const Vec2 worksite = pump->Position() + Vec2{0, PlanetRules::FacilityFrontOffset};
    switch (recovery.stage)
    {
        case RecoveryStage::WaitingForRoad:
            if (CampClear(0))
            {
                SetRecoveryStage(RecoveryStage::Delivering,
                                 L"주거구역의 길이 열렸다. 루나가 수리 부품과 편지를 배달한다.");
            }
            break;
        case RecoveryStage::Delivering:
            if (ApproachResident(recovery.courier, handover, Projects::WaterVillage))
            {
                SetRecoveryStage(RecoveryStage::HandingOver,
                                 L"루나가 세라에게 도착했다. 편지와 수리 부품을 건넨다.");
            }
            break;
        case RecoveryStage::HandingOver:
            if (Distance(courier->Position(), handover) > .2f)
            {
                SetRecoveryStage(RecoveryStage::Delivering,
                                 L"배달부가 수신 주민을 다시 찾고 있다.");
                break;
            }
            recovery.interactionTime += dt;
            if (recovery.interactionTime >= 3)
            {
                auto& resident = planet.residents.at(recovery.courier);
                SpreadNews(1, resident.carriedNews, resident.actor, true);
                ++resident.deliveries;
                ++planet.lettersDelivered;
                SetRecoveryStage(RecoveryStage::CallingEngineer,
                                 L"편지와 부품을 받은 세라가 정비공 테오에게 수리를 요청했다.");
            }
            break;
        case RecoveryStage::CallingEngineer:
            if (ApproachResident(recovery.engineer, briefing, Projects::WaterVillage))
            {
                SetRecoveryStage(RecoveryStage::BriefingEngineer,
                                 L"세라가 테오에게 부품을 넘기며 급수 장치의 고장을 설명한다.");
            }
            break;
        case RecoveryStage::BriefingEngineer:
            recovery.interactionTime += dt;
            if (recovery.interactionTime >= 3)
            {
                SetRecoveryStage(
                    RecoveryStage::GoingToPump,
                    L"부품을 받은 테오가 급수 장치로 향한다. 따라가 수리를 도울 수 있다.");
            }
            break;
        case RecoveryStage::GoingToPump:
            if (ApproachResident(recovery.engineer, worksite, Projects::WaterVillage))
            {
                SetRecoveryStage(
                    RecoveryStage::Repairing,
                    L"테오가 급수 장치를 수리한다. 장치 앞에서 E로 작업을 도울 수 있다.");
            }
            break;
        case RecoveryStage::Repairing:
            if (!ApproachResident(recovery.engineer, worksite, Projects::WaterVillage))
            {
                recovery.interactionTime = 0;
                break;
            }
            recovery.interactionTime += dt;
            if (recovery.interactionTime >= 10)
            {
                SetRecoveryStage(
                    RecoveryStage::Complete,
                    L"급수 재개! 주민들이 공동 급수대로 돌아온다. 번영 +12 · 경험치 +80");
            }
            break;
        default:
            break;
    }
}

std::wstring GameWorld::RecoveryText() const
{
    const wchar_t* stages[] = {L"끊긴 편지 · 주거구역 경비 정리",
                               L"끊긴 편지 · 배달부 이동 중",
                               L"끊긴 편지 · 편지와 부품 인계",
                               L"급수 복구 · 정비공 호출",
                               L"급수 복구 · 주민과 정비공의 만남",
                               L"급수 복구 · 현장으로 이동",
                               L"급수 복구 · 작업 중",
                               L"급수 복구 완료 · 주민들의 일상 재개"};
    return stages[(int)planet.recovery.stage];
}

std::wstring GameWorld::RecoveryHint() const
{
    switch (planet.recovery.stage)
    {
        case RecoveryStage::WaitingForRoad:
            return L"경비 때문에 부품 배달이 멈췄다. 금빛 표식을 따라 길을 열어 주자.";
        case RecoveryStage::Delivering:
        case RecoveryStage::HandingOver:
            return L"루나가 세라에게 부품을 전한다. 배달은 다른 곳을 탐험해도 계속된다.";
        case RecoveryStage::CallingEngineer:
        case RecoveryStage::BriefingEngineer:
            return L"소식을 받은 정비공이 움직인다. 두 주민의 만남을 확인해 보자.";
        case RecoveryStage::GoingToPump:
            return L"테오가 광장의 급수 장치로 간다. 부품을 받은 뒤 수리를 시작한다.";
        case RecoveryStage::Repairing:
            return planet.recovery.playerHelped ? L"부품 조립을 도왔다. 테오가 마무리하는 중이다."
                                                : L"E로 부품 조립을 도우면 수리가 빨라진다.";
        default:
            return L"주거구역 번영 +12. 가동 중인 급수대와 달라진 주민의 소식을 확인하자.";
    }
}

Vec2 GameWorld::RecoveryObjective() const
{
    const auto& recovery = planet.recovery;
    if (recovery.stage == RecoveryStage::WaitingForRoad)
    {
        return RelayPosition(0);
    }
    const ActorId target = recovery.stage <= RecoveryStage::HandingOver        ? recovery.courier
                           : recovery.stage <= RecoveryStage::BriefingEngineer ? recovery.engineer
                                                                               : recovery.pump;
    const auto* actor = scene.Find(target);
    return actor ? actor->Position() : rooms[Projects::WaterVillage];
}

std::wstring GameWorld::RecoveryBubble(ActorId actor) const
{
    const auto& recovery = planet.recovery;
    if (actor == recovery.courier)
    {
        if (recovery.stage == RecoveryStage::WaitingForRoad)
        {
            return L"경비 때문에 부품을 배달할 수 없어요.";
        }
        if (recovery.stage == RecoveryStage::HandingOver)
        {
            return L"세라 씨, 기다리던 편지와 부품이에요!";
        }
    }
    if (actor == recovery.recipient && recovery.stage == RecoveryStage::BriefingEngineer)
    {
        return L"테오, 이 부품으로 급수 장치를 고쳐 줘요.";
    }
    if (actor == recovery.engineer && recovery.stage == RecoveryStage::Repairing)
    {
        return L"배관 연결 중… 조금만 기다려 주세요.";
    }
    return L"";
}
