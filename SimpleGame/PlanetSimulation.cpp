#include "stdafx.h"
#include "GameWorld.h"
#include <algorithm>
#include <cmath>

namespace
{
    void MergeNews(NewsBundle& destination, const NewsBundle& source)
    {
        for (size_t i = 0; i < source.size(); ++i)
        {
            if (source[i].village == (int)i && source[i].revision > destination[i].revision)
            {
                destination[i] = source[i];
            }
        }
    }

    float Preference(const VillageNews& news, NpcDisposition disposition)
    {
        switch (disposition)
        {
            case NpcDisposition::Peaceful:
                return news.safety * .75f + news.prosperity * .15f + news.freedom * .1f;
            case NpcDisposition::Ambitious:
                return news.safety * .1f + news.prosperity * .8f + news.freedom * .1f;
            default:
                return news.safety * .1f + news.prosperity * .1f + news.freedom * .8f;
        }
    }
} // namespace

void GameWorld::RefreshVillageNews()
{
    const float safety[] = {80, 82, 90, 42, 58};
    const float prosperity[] = {65, 62, 45, 92, 58};
    const float freedom[] = {70, 52, 70, 90, 25};
    std::array<int, PlanetRules::VillageCount> threats{};
    for (const auto& enemy : scene.Actors<Enemy>())
    {
        int village = MonitoringVillageAt(*this, enemy.Position());
        if (village >= 0 && enemy.health > 0)
        {
            ++threats[village];
        }
    }
    for (int i = 0; i < PlanetRules::VillageCount; ++i)
    {
        auto& village = planet.villages[i];
        village.safety = std::clamp(safety[i] - threats[i] * 7.f, 0.f, 100.f);
        village.prosperity =
            prosperity[i] +
            (Projects::IsProjectVillage(i) && restored[Projects::OfVillage(i)] ? 5.f : 0.f) +
            (i == 1 && planet.recovery.stage == RecoveryStage::Complete ? 12.f : 0.f);
        if (i == 2 && planet.garden.stage == GardenStage::Complete)
        {
            village.prosperity += 15;
        }
        if (i == 3 && planet.harbor.complete)
        {
            village.prosperity = (std::min)(100.f, village.prosperity + 8);
        }
        village.freedom = std::clamp(freedom[i] + (ChapterCleared() ? 20.f : 0.f), 0.f, 100.f);
        VillageNews report;
        report.revision = ++planet.newsRevision;
        report.village = i;
        report.observedAt = time;
        report.safety = village.safety;
        report.prosperity = village.prosperity;
        report.freedom = village.freedom;
        report.alignment = monitoring.villages[i].alignment;
        // A rumour is an explicitly unconfirmed report, never a fabricated confirmed crime.
        report.rumor = i == 3 && ((int)(time / PlanetRules::ReportInterval) % 3 == 1);
        report.confirmed = !report.rumor;
        if (report.rumor)
        {
            report.safety = (std::max)(0.f, report.safety - 12.f);
            monitoring.Record(time, "security_rumor",
                              L"흑항의 야간 치안이 불안하다는 소문이 돌고 있습니다.", i,
                              InvalidActor, "warning", false);
        }
        village.bulletin[i] = report;
    }
}

void GameWorld::SpreadNews(int village, const NewsBundle& news, ActorId carrier, bool letter)
{
    if (village < 0 || village >= PlanetRules::VillageCount)
    {
        return;
    }
    if (carrier != InvalidActor)
    {
        const Actor* actor = scene.Find(carrier);
        if (!actor || !actor->IsActive() ||
            MonitoringVillageAt(*this, actor->Position()) != village)
        {
            return;
        }
    }
    auto& bulletin = planet.villages[village].bulletin;
    MergeNews(bulletin, news);
    for (auto& entry : planet.residents)
    {
        auto& resident = entry.second;
        const Actor* actor = scene.Find(resident.actor);
        if (actor && actor->IsActive() && MonitoringVillageAt(*this, actor->Position()) == village)
        {
            MergeNews(resident.knowledge, bulletin);
        }
    }
    if (carrier != InvalidActor)
    {
        monitoring.Record(time, letter ? "letter_delivered" : "traveller_news",
                          letter ? L"배달부가 편지와 다른 마을의 소식을 전달했습니다."
                                 : L"여행자가 다른 마을에서 들은 소식을 전했습니다.",
                          village, carrier);
    }
}

bool GameWorld::BeginResidentRoute(ResidentProfile& resident, Vec2 target,
                                   ResidentActivity activity, int destination)
{
    Actor* actor = scene.Find(resident.actor);
    if (!actor || !actor->IsActive())
    {
        return false;
    }
    auto route = FindRoute(actor->Position(), target);
    if (route.empty())
    {
        return false;
    }
    resident.route = std::move(route);
    resident.waypoint = 0;
    resident.stalledTime = 0;
    resident.activity = activity;
    resident.destinationVillage = destination;
    resident.carriedNews = resident.knowledge;
    return true;
}

bool GameWorld::ConsiderMigration(ActorId id)
{
    auto found = planet.residents.find(id);
    if (found == planet.residents.end())
    {
        return false;
    }
    auto& resident = found->second;
    if (resident.courier || resident.storyResident || IsRecoveryParticipant(id) ||
        IsGardenParticipant(id) || IsHarborParticipant(id) || resident.migrationCooldown > 0 ||
        resident.activity != ResidentActivity::AtHome)
    {
        return false;
    }
    int staying = 0;
    for (const auto& entry : planet.residents)
    {
        staying += entry.second.village == resident.village &&
                   entry.second.activity != ResidentActivity::Migrating;
    }
    if (staying <= PlanetRules::MinimumResidents)
    {
        return false;
    }
    const auto& current = resident.knowledge[resident.village];
    if (!current.revision)
    {
        return false;
    }
    float best = Preference(current, resident.disposition) + 12.f;
    ActorId target = InvalidActor;
    for (const auto& entry : planet.homes)
    {
        const auto& home = entry.second;
        const auto& heard = resident.knowledge[home.village];
        if (home.village == resident.village || home.occupant || home.reservedBy ||
            !heard.revision || time - heard.observedAt > PlanetRules::NewsLifetime)
        {
            continue;
        }
        // Unconfirmed stories influence preferences, but carry less weight than direct news.
        float score = Preference(heard, resident.disposition) - (heard.confirmed ? 0.f : 5.f);
        if (score > best)
        {
            best = score;
            target = home.actor;
        }
    }
    if (!target)
    {
        return false;
    }
    auto& home = planet.homes.at(target);
    if (!BeginResidentRoute(resident, home.entrance, ResidentActivity::Migrating, home.village))
    {
        return false;
    }
    home.reservedBy = resident.actor;
    resident.reservedHome = home.actor;
    monitoring.Record(time, "migration_started",
                      resident.name + L"의 이주 출발: " + monitoring.villages[home.village].name +
                          L" (전달받은 소식과 성향에 따른 결정)",
                      resident.village, resident.actor);
    return true;
}

void GameWorld::CancelResidentRoute(ResidentProfile& resident)
{
    if (resident.reservedHome)
    {
        auto home = planet.homes.find(resident.reservedHome);
        if (home != planet.homes.end() && home->second.reservedBy == resident.actor)
        {
            home->second.reservedBy = InvalidActor;
        }
        resident.reservedHome = InvalidActor;
    }
    resident.route.clear();
    resident.waypoint = 0;
    resident.moving = false;
    resident.activity = ResidentActivity::AtHome;
    resident.destinationVillage = -1;
    resident.actionTimer = 10;
    resident.migrationCooldown = 30;
}

void GameWorld::FinishResidentRoute(ResidentProfile& resident)
{
    const auto activity = resident.activity;
    resident.route.clear();
    resident.waypoint = 0;
    resident.moving = false;
    if (IsRecoveryParticipant(resident.actor) || IsGardenParticipant(resident.actor) ||
        IsHarborParticipant(resident.actor))
    {
        resident.activity = ResidentActivity::AtHome;
        resident.destinationVillage = -1;
        return;
    }
    if (activity == ResidentActivity::Migrating)
    {
        auto destination = planet.homes.find(resident.reservedHome);
        auto previous = planet.homes.find(resident.home);
        if (destination == planet.homes.end() || previous == planet.homes.end() ||
            destination->second.reservedBy != resident.actor || destination->second.occupant)
        {
            CancelResidentRoute(resident);
            return;
        }
        previous->second.occupant = InvalidActor;
        auto& home = destination->second;
        home.occupant = resident.actor;
        home.reservedBy = InvalidActor;
        resident.home = home.actor;
        resident.village = home.village;
        resident.reservedHome = InvalidActor;
        resident.migrationCooldown = PlanetRules::MigrationCooldown;
        ++resident.migrations;
        ++planet.migrationsCompleted;
        SpreadNews(resident.village, resident.carriedNews, resident.actor, false);
        monitoring.Record(time, "migration_completed",
                          resident.name + L"이(가) 새 집에 입주했습니다.", resident.village,
                          resident.actor);
    }
    if (activity == ResidentActivity::Delivering)
    {
        SpreadNews(resident.destinationVillage, resident.carriedNews, resident.actor, true);
        ++resident.deliveries;
        ++planet.lettersDelivered;
        MergeNews(resident.knowledge, planet.villages[resident.destinationVillage].bulletin);
        if (BeginResidentRoute(resident, planet.homes.at(resident.home).entrance,
                               ResidentActivity::Returning, resident.village))
        {
            return;
        }
    }
    else if (activity == ResidentActivity::Returning && resident.courier)
    {
        SpreadNews(resident.village, resident.carriedNews, resident.actor, true);
        ++planet.lettersDelivered;
    }
    else if (activity == ResidentActivity::Strolling)
    {
        MergeNews(resident.knowledge, planet.villages[resident.village].bulletin);
        if (BeginResidentRoute(resident, planet.homes.at(resident.home).entrance,
                               ResidentActivity::Returning, resident.village))
        {
            return;
        }
    }
    resident.activity = ResidentActivity::AtHome;
    resident.destinationVillage = -1;
    resident.actionTimer = 16.f + resident.actor % 20;
}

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

bool GameWorld::ApproachResident(ActorId id, Vec2 target, int village)
{
    const auto* actor = scene.Find(id);
    auto found = planet.residents.find(id);
    if (!actor || !actor->IsActive() || found == planet.residents.end() ||
        !found->second.route.empty())
    {
        return false;
    }
    if (Distance(actor->Position(), target) < .2f)
    {
        return true;
    }
    BeginResidentRoute(found->second, target, ResidentActivity::Strolling, village);
    return false;
}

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
               .7f, .7f, 30);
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
    planet.selectedProject = Projects::Garden;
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
    if (actor == garden.bed)
    {
        Notify(GardenHint());
    }
    else
    {
        Say({{planet.residents.at(actor).name, GardenHint()}});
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

std::wstring GameWorld::ProjectText() const
{
    if (planetIndex != 0)
    {
        return L"문양의 메아리 · 유적 신호 조사";
    }
    return planet.selectedProject == Projects::Harbor   ? HarborText()
           : planet.selectedProject == Projects::Garden ? GardenText()
                                                        : RecoveryText();
}

std::wstring GameWorld::ProjectHint() const
{
    if (planetIndex != 0)
    {
        return L"유적 단말에 다가가 E로 조사하세요. 리브의 문양이 반응합니다.";
    }
    return planet.selectedProject == Projects::Harbor   ? HarborHint()
           : planet.selectedProject == Projects::Garden ? GardenHint()
                                                        : RecoveryHint();
}

const std::vector<std::wstring>& GameWorld::ProjectHistory() const
{
    return planet.selectedProject == Projects::Harbor   ? planet.harbor.history
           : planet.selectedProject == Projects::Garden ? planet.garden.history
                                                        : planet.recovery.history;
}

void GameWorld::UpdatePlanet(float dt)
{
    planet.reportTimer -= dt;
    planet.gossipTimer -= dt;
    if (planet.reportTimer <= 0)
    {
        RefreshVillageNews();
        planet.reportTimer = PlanetRules::ReportInterval;
    }
    if (planet.gossipTimer <= 0)
    {
        for (int i = 0; i < PlanetRules::VillageCount; ++i)
        {
            const NewsBundle local = planet.villages[i].bulletin;
            SpreadNews(i, local, InvalidActor, false);
        }
        planet.gossipTimer = 3;
    }
    for (auto& entry : planet.residents)
    {
        auto& resident = entry.second;
        resident.moving = false;
        Actor* actor = scene.Find(resident.actor);
        if (!actor || !actor->IsActive())
        {
            if (!actor)
            {
                CancelResidentRoute(resident);
                auto home = planet.homes.find(resident.home);
                if (home != planet.homes.end())
                {
                    home->second.occupant = InvalidActor;
                }
            }
            continue;
        }
        resident.migrationCooldown = (std::max)(0.f, resident.migrationCooldown - dt);
        resident.decisionTimer -= dt;
        if (resident.storyResident)
        {
            continue;
        }
        if (!resident.route.empty())
        {
            Vec2 previous = actor->Position();
            // Consume remaining time across corners, so gait speed doesn't depend on waypoint count.
            const float speed = resident.courier ? 155.f : 115.f;
            float budget = dt * speed;
            while (resident.waypoint < resident.route.size() && budget > .001f)
            {
                Vec2 target = resident.route[resident.waypoint];
                float distance = Distance(Project(target) - Project(actor->Position()), {});
                float travel = (std::min)(budget, distance);
                if (distance > .01f)
                {
                    MoveActor(*actor, target, speed, travel / speed);
                }
                budget -= travel;
                if (Distance(Project(target) - Project(actor->Position()), {}) < .1f)
                {
                    ++resident.waypoint;
                }
                else
                {
                    break;
                }
            }
            resident.moving = Distance(previous, actor->Position()) > .0001f;
            resident.stalledTime = resident.moving ? 0.f : resident.stalledTime + dt;
            if (resident.stalledTime > 3)
            {
                Vec2 goal = resident.route.back();
                auto route = FindRoute(actor->Position(), goal);
                if (route.empty())
                {
                    monitoring.Record(time, "npc_route_blocked",
                                      L"주민의 이동 경로가 막혀 재시도합니다.", resident.village,
                                      resident.actor, "warning");
                    CancelResidentRoute(resident);
                }
                else
                {
                    resident.route = std::move(route);
                    resident.waypoint = 0;
                    resident.stalledTime = 0;
                }
            }
            else if (resident.waypoint >= resident.route.size())
            {
                FinishResidentRoute(resident);
            }
            continue;
        }
        if (resident.decisionTimer <= 0)
        {
            resident.decisionTimer = 15.f + resident.actor % 12;
            if (ConsiderMigration(resident.actor))
            {
                continue;
            }
        }
        if (IsRecoveryParticipant(resident.actor) || IsGardenParticipant(resident.actor) ||
            IsHarborParticipant(resident.actor))
        {
            continue;
        }
        resident.actionTimer -= dt;
        if (resident.actionTimer > 0)
        {
            continue;
        }
        resident.actionTimer = 15;
        if (resident.courier)
        {
            std::vector<int> neighbors;
            for (const auto& road : planet.roads)
            {
                if (road.from == resident.village)
                {
                    neighbors.push_back(road.to);
                }
                if (road.to == resident.village)
                {
                    neighbors.push_back(road.from);
                }
            }
            if (!neighbors.empty())
            {
                int destination = neighbors[resident.deliveries % neighbors.size()];
                if (BeginResidentRoute(resident, rooms[destination], ResidentActivity::Delivering,
                                       destination))
                {
                    monitoring.Record(time, "letter_dispatched",
                                      L"배달부가 이웃 마을로 편지를 운반합니다.", resident.village,
                                      resident.actor);
                }
            }
        }
        else
        {
            Vec2 destination = rooms[resident.village] + Vec2{0, 1};
            const bool visitingFacility =
                (resident.village == 1 && planet.recovery.stage == RecoveryStage::Complete) ||
                (resident.village == 2 && planet.garden.stage == GardenStage::Complete);
            if (visitingFacility)
            {
                destination = rooms[resident.village] +
                              Vec2{float(int(resident.actor % 3) - 1),
                                   PlanetRules::FacilityCenterY + PlanetRules::FacilityFrontOffset};
            }
            BeginResidentRoute(resident, destination, ResidentActivity::Strolling,
                               resident.village);
        }
    }
    UpdateRecovery(dt);
    UpdateGarden(dt);
    UpdateHarbor(dt);
}
