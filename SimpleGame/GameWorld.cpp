#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <string>
#include <algorithm>
#include <cmath>

float GameWorld::Distance(Vec2 a, Vec2 b)
{
    Vec2 d = a - b;
    return std::sqrt(d.x * d.x + d.y * d.y);
}

GameWorld::GameWorld(uint32_t seed, int destination) : planetIndex(destination)
{
    mapSeed = seed ? seed : std::random_device{}();
    if (mapSeed == 0)
    {
        mapSeed = 1;
    }
    random.seed(mapSeed);
    roots.terrain = scene.Add(Actor("Terrain")).Id();
    roots.environment = scene.Add(Actor("Environment")).Id();
    roots.characters = scene.Add(Actor("Characters")).Id();
    roots.enemies = scene.Add(Actor("Enemies")).Id();
    roots.projectiles = scene.Add(Actor("Projectiles")).Id();
    roots.loot = scene.Add(Actor("Loot")).Id();
    roots.effects = scene.Add(Actor("Effects")).Id();
    playerId = Spawn(Character({-5, 1})).Id();
    captainId = Spawn(Character({-5.5f, 2}, true)).Id();
    scene.Add(SceneEffect(EffectKind::Weapon), playerId);
    scene.Add(SceneEffect(EffectKind::Magnet), playerId);
    scene.Add(SceneEffect(EffectKind::PlayerRing), playerId);
    Spawn(SceneEffect(EffectKind::AmbientDust));
    scanEffectId = Spawn(SceneEffect(EffectKind::Scan)).Id();
    if (planetIndex == 0)
    {
        GenerateLevel();
    }
    else
    {
        GenerateNemea();
    }
    std::wstring summary = L"네메아 생성 완료 · 탐사 거점 / 외곽 유적 / 기록 보관소 / 신호 중심부";
    if (planetIndex == 0)
    {
        using namespace PlanetRules;
        summary = L"행성 생성 완료 · 마을 " + std::to_wstring(VillageCount) + L"곳 / 주민 " +
                  std::to_wstring(VillageCount * ResidentsPerVillage) + L"명 / 주택 " +
                  std::to_wstring(VillageCount * HomesPerVillage) + L"채";
    }
    monitoring.Record(time, "world_created", summary);
}

void GameWorld::Move(Vec2 direction, float dt, bool running)
{
    walking = false;
    playerMoveSpeed = 0;
    auto* player = scene.Find<Character>(playerId);
    if (!player)
    {
        return;
    }
    player->animation.Advance({});
    if (view != View::Explore || !PlayerActive())
    {
        return;
    }
    float speed = stats.MoveSpeed() * (running ? 1.5f : 1.f);
    if (dashRemaining > 0 && dt > 0)
    {
        direction = dashDirection;
        speed += (800 - speed) * (std::min)(dashRemaining, dt) / dt;
        dashRemaining = (std::max)(0.f, dashRemaining - dt);
        invulnerability = (std::max)(invulnerability, dt + .001f);
    }
    float len = Length(direction);
    if (len < .01f)
    {
        return;
    }
    direction = direction * (1 / len);
    const Vec2 previous = PlayerPosition();
    facing = direction;
    Vec2 delta = Unproject(direction) * (speed * dt);
    // Small substeps prevent tunnelling, even after a slow frame or while sprinting.
    int steps = (std::max)(1, (int)std::ceil(Length(delta) / .07f));
    delta = delta * (1.f / steps);
    for (int i = 0; i < steps; ++i)
    {
        Vec2 next = PlayerPosition() + Vec2{delta.x, 0};
        if (Walkable(next))
        {
            SetPlayerPosition(next);
            walking = true;
        }
        next = PlayerPosition() + Vec2{0, delta.y};
        if (Walkable(next))
        {
            SetPlayerPosition(next);
            walking = true;
        }
    }
    const Vec2 traveled = Project(PlayerPosition()) - Project(previous);
    playerMoveSpeed = dt > 0 ? Length(traveled) / dt : 0;
    player->animation.Advance(traveled);
}

void GameWorld::Start()
{
    view = View::Explore;
    if (!runStarted)
    {
        runStarted = true;
        TrackVillageVisit();
        monitoring.Record(time, "exploration_started", L"리브가 탐사를 시작했습니다.", 0);
        Notify(planetIndex == 0
                   ? L"세 마을을 복구하자. TAB 의뢰 전환 · Space 회피 · H 비상 보급"
                   : L"네메아 도착 · 탐사 거점의 아린과 대화하세요. J 일지 · E 상호작용");
        Radio(planetIndex == 0 ? Story::ArrivalRadio : Story::RuinsArrivalRadio);
        trail.clear();
        trail.push_back(CaptainPosition());
        trail.push_back(PlayerPosition());
    }
}

void GameWorld::Update(float dt)
{
    if (view != View::Explore)
    {
        for (auto& entry : planet.residents)
        {
            entry.second.moving = false;
        }
    }
    if (FreezesWorld(view))
    {
        firing = false;
        return;
    }
    time += dt;
    toastTime = (std::max)(0.f, toastTime - dt);
    if (view != View::Explore)
    {
        firing = false;
        walking = captainWalking = false;
        return;
    }
    TrackVillageVisit();
    UpdateChapter(dt);
    if (!radio.empty())
    {
        radioTime += dt;
        if (radioTime >= RadioDuration())
        {
            radio.pop_front();
            radioTime = 0;
        }
    }
    scanCooldown = (std::max)(0.f, scanCooldown - dt);
    if (scanWave >= 0)
    {
        scanWave += dt;
        if (scanWave > 2.3f)
        {
            scanWave = -1;
        }
    }
    UpdateCompanion(dt);
    UpdateCombat(dt);
    if (view == View::Explore && planetIndex == 0)
    {
        UpdatePlanet(dt);
    }
    else if (view == View::Explore)
    {
        UpdateNemea(dt);
    }
    // Visual child actors sample the final NPC/enemy positions of this frame, not the previous one.
    scene.Update(dt);
    scene.CollectDestroyed();
    UpdateNearby();
}

void GameWorld::UpdateCompanion(float dt)
{
    captainWalking = false;
    const auto* captain = scene.Find(captainId);
    if (dt <= 0 || !PlayerActive() || !captain || !captain->IsActive() || CaptainAtShip())
    {
        captainFollowSpeed = 0;
        captainFollowing = false;
        return;
    }
    captainRepathCooldown = (std::max)(0.f, captainRepathCooldown - dt);
    if (trail.empty() ||
        (trail.size() < 512 && Length(Project(trail.back() - PlayerPosition())) > .01f))
    {
        // Keep the collision-tested player path, including its final partial step.
        trail.push_back(PlayerPosition());
    }
    if ((trail.size() >= 512 || captainBlockedTime > .35f) && captainRepathCooldown <= 0)
    {
        const auto route = FindRoute(CaptainPosition(), PlayerPosition());
        if (!route.empty())
        {
            trail.assign(route.begin(), route.end());
        }
        captainRepathCooldown = 1;
        captainBlockedTime = 0;
    }
    float remaining = 0;
    Vec2 previous = CaptainPosition();
    for (Vec2 point : trail)
    {
        remaining += Length(Project(point - previous));
        previous = point;
    }
    // Screen-space units match player movement in every isometric direction.
    // Separate start/stop distances prevent repeated catch-up/stop oscillation.
    if (remaining > 64)
    {
        captainFollowing = true;
    }
    else if (remaining <= 44.1f)
    {
        captainFollowing = false;
    }
    if (!captainFollowing)
    {
        captainFollowSpeed = 0;
        captainBlockedTime = 0;
        return;
    }
    const float leaderSpeed = walking ? playerMoveSpeed : 0;
    const float gap = walking ? 56.f : 44.f;
    float targetSpeed =
        std::clamp(leaderSpeed + (remaining - gap) * 4, 0.f, stats.MoveSpeed() * 1.8f);
    if (!walking)
    {
        targetSpeed = (std::max)(12.f, targetSpeed);
    }
    captainFollowSpeed += (targetSpeed - captainFollowSpeed) * (1 - std::exp(-dt * 10));
    float budget = (std::min)(captainFollowSpeed * dt, (std::max)(0.f, remaining - 44));
    bool blocked = false;
    // Consume reached waypoints AND continue moving with the remaining budget in this frame.
    while (budget > .0001f && !trail.empty())
    {
        const Vec2 position = CaptainPosition(), delta = trail.front() - position;
        const float distance = Length(delta), pixels = Length(Project(delta));
        if (pixels < .001f)
        {
            trail.pop_front();
            continue;
        }
        // Small, collision-tested substeps cannot jump through a building at low frame rates.
        const float fraction = (std::min)(1.f, (std::min)(budget / pixels, .06f / distance));
        const Vec2 next = position + delta * fraction;
        if (!ClearPath(position, next, .15f))
        {
            blocked = true;
            captainFollowSpeed = 0;
            break;
        }
        SetCaptainPosition(next);
        captainWalking = true;
        budget -= pixels * fraction;
        if (fraction >= 1)
        {
            trail.pop_front();
        }
    }
    captainBlockedTime = blocked ? captainBlockedTime + dt : 0;
}

void GameWorld::UpdateNearby()
{
    nearby = InvalidActor;
    captainNearby = false;
    if (!PlayerActive())
    {
        return;
    }
    float best = 1.8f;
    int bestPriority = -1;
    ActorId ship = InvalidActor;
    if (planetIndex != 0)
    {
        for (const auto& p : scene.Actors<Prop>())
        {
            if (p.kind == PropKind::Ship)
            {
                if (Distance(PlayerPosition(), ShipBoardingPosition()) <
                    PlanetRules::NomadBoardingReach)
                {
                    ship = p.Id();
                }
                continue;
            }
            if (!IsNemeaInteractable(p.Id()))
            {
                continue;
            }
            Vec2 delta = PlayerPosition() - p.Position();
            if (p.BlocksNavigation())
            {
                // Measure from the edge so a terminal can be used from any side.
                delta = {(std::max)(0.f, std::abs(delta.x) - p.Width() * .5f),
                         (std::max)(0.f, std::abs(delta.y) - p.Depth() * .5f)};
            }
            const float d = Length(delta);
            const int priority = p.Id() == nemea.recordCase    ? 2
                                 : p.kind == PropKind::Citizen ? 1
                                                               : 0;
            if (d < 1.5f && (priority > bestPriority || (priority == bestPriority && d < best)))
            {
                best = d;
                bestPriority = priority;
                nearby = p.Id();
            }
        }
        if (nearby == InvalidActor)
        {
            nearby = ship;
        }
        if (nearby == InvalidActor && !walking)
        {
            const auto* captain = scene.Find(captainId);
            captainNearby = captain && captain->IsActive() &&
                            Distance(PlayerPosition(), captain->Position()) < 1.5f;
        }
        return;
    }
    for (const auto& p : scene.Actors<Prop>())
    {
        const bool facility = p.Id() == planet.recovery.pump || p.Id() == planet.garden.bed ||
                              p.Id() == planet.harbor.terminal;
        if (p.kind != PropKind::Citizen && p.kind != PropKind::Relay &&
            p.kind != PropKind::Memory && p.kind != PropKind::Core && p.kind != PropKind::Ship &&
            !facility && p.Id() != planet.garden.parts &&
            planet.homes.find(p.Id()) == planet.homes.end())
        {
            continue;
        }
        if (p.kind == PropKind::Memory && found[p.variant])
        {
            continue;
        }
        if (p.kind == PropKind::Ship)
        {
            if (Distance(PlayerPosition(), ShipBoardingPosition()) <
                PlanetRules::NomadBoardingReach)
            {
                ship = p.Id();
            }
            continue;
        }
        Vec2 delta = PlayerPosition() - p.Position();
        if (facility)
        {
            // Measure from the wall so the facility can be used from outside.
            delta = {(std::max)(0.f, std::abs(delta.x) - p.Width() * .5f),
                     (std::max)(0.f, std::abs(delta.y) - p.Depth() * .5f)};
        }
        const float d = Length(delta);
        int priority = p.kind == PropKind::Citizen                       ? 1
                       : planet.homes.find(p.Id()) != planet.homes.end() ? 0
                                                                         : 2;
        if (facility || IsRecoveryParticipant(p.Id()) || IsGardenParticipant(p.Id()) ||
            IsHarborParticipant(p.Id()))
        {
            priority = 3;
        }
        if (p.Id() == planet.recovery.pump && planet.recovery.stage == RecoveryStage::Repairing &&
            !planet.recovery.playerHelped)
        {
            priority = 4;
        }
        if (p.Id() == planet.garden.parts || (p.Id() == planet.garden.gardener &&
                                              planet.garden.stage == GardenStage::PlayerCarrying))
        {
            priority = 4;
        }
        const float reach = facility ? 1.25f : 1.8f;
        if (d < reach && (priority > bestPriority || (priority == bestPriority && d < best)))
        {
            best = d;
            bestPriority = priority;
            nearby = p.Id();
        }
    }
    if (nearby == InvalidActor || (phase == ChapterPhase::DepartureReady && ship != InvalidActor))
    {
        nearby = ship;
    }
    // 카엘 follows Liv everywhere, so offer the conversation only while Liv stands still.
    if (nearby == InvalidActor && !walking)
    {
        const auto* captain = scene.Find(captainId);
        captainNearby = captain && captain->IsActive() &&
                        Distance(PlayerPosition(), captain->Position()) < 1.5f;
    }
}

void GameWorld::Say(const std::vector<DialogueLine>& lines)
{
    dialogue.assign(lines.begin(), lines.end());
    view = View::Dialogue;
    firing = false;
    walking = captainWalking = false;
}

void GameWorld::Radio(const std::vector<DialogueLine>& lines)
{
    for (const auto& line : lines)
    {
        radio.push_back(line);
        ++radioLinesPlayed;
    }
    // Keep the queue short: stale chatter is worse than a skipped line.
    while (radio.size() > 8)
    {
        radio.pop_front();
        radioTime = 0;
    }
}

float GameWorld::RadioDuration() const
{
    return radio.empty() ? 0.f : 2.4f + .075f * radio.front().text.size();
}

bool GameWorld::CaptainAtShip() const
{
    return planetIndex == 0 &&
           (phase == ChapterPhase::Warning || phase == ChapterPhase::Survival ||
            phase == ChapterPhase::DepartureReady || phase == ChapterPhase::Departing);
}

void GameWorld::TalkToKael()
{
    ++kaelConversations;
    std::wstring line;
    if (planetIndex != 0)
    {
        TalkToKaelNemea();
        return;
    }
    if (CaptainAtShip())
    {
        line = Story::KaelBusy;
    }
    else if (!metResident)
    {
        line = Story::KaelBeforeSera;
    }
    else if (RestoredCount() == Projects::Count - 1)
    {
        line = Story::KaelLastOne;
    }
    else
    {
        // Rotate through her lines; skip the workshop tip once the workshop is open.
        const int count = planet.harbor.complete ? 3 : 4;
        line = Story::KaelRestoring[kaelTalk++ % count];
    }
    Say({{L"카엘", line}});
}

void GameWorld::TalkToResident(const Prop& p)
{
    const auto& profile = planet.residents.at(p.Id());
    const int village = (std::max)(0, (std::min)(PlanetRules::VillageCount - 1, profile.village));
    const bool recovered =
        village == Projects::WaterVillage    ? planet.recovery.stage == RecoveryStage::Complete
        : village == Projects::GardenVillage ? planet.garden.stage == GardenStage::Complete
        : village == Projects::HarborVillage ? planet.harbor.complete
                                             : ChapterCleared();
    const int disposition = (std::max)(0, (std::min)(2, (int)profile.disposition));
    std::wstring news = Story::NewsNone;
    for (const auto& heard : profile.knowledge)
    {
        if (heard.revision && heard.village != profile.village &&
            time - heard.observedAt <= PlanetRules::NewsLifetime)
        {
            news = monitoring.villages[heard.village].name +
                   (heard.rumor ? Story::NewsRumor : Story::NewsGood);
            break;
        }
    }
    Say({{profile.name, Story::ResidentLines[village][recovered ? 1 : 0][disposition]},
         {profile.name, news}});
}

void GameWorld::Notify(const std::wstring& text)
{
    toast = text;
    toastTime = 4.5f;
}

int GameWorld::RestoredCount() const
{
    return (int)std::count(restored.begin(), restored.end(), true);
}

int GameWorld::VillageAt(Vec2 position) const
{
    for (auto district = districts.rbegin(); district != districts.rend(); ++district)
    {
        if (district->kind >= 0 && district->kind < PlanetRules::VillageCount &&
            position.x >= district->x0 - .5f && position.x <= district->x1 + .5f &&
            position.y >= district->y0 - .5f && position.y <= district->y1 + .5f)
        {
            return district->kind;
        }
    }
    return -1;
}

void GameWorld::TrackVillageVisit()
{
    if (PlayerActive())
    {
        const int village = VillageAt(PlayerPosition());
        if (village >= 0)
        {
            if (!visitedVillages[village] && planetIndex == 0)
            {
                Radio(Story::VillageArrival[village]);
            }
            visitedVillages[village] = true;
        }
    }
}

bool GameWorld::HasVisitedVillage(int village) const
{
    return village >= 0 && village < PlanetRules::VillageCount && visitedVillages[village];
}

bool GameWorld::CanFastTravel() const
{
    if (planetIndex != 0)
    {
        // 네메아 is open: visited zones are always reachable except mid-boss or mid-wave.
        return PlayerActive() && !nemea.wave.active && nemea.stage != NemeaStage::BossFight;
    }
    return planetIndex == 0 && phase == ChapterPhase::Restoring && RestoredCount() > 0 &&
           PlayerActive();
}

bool GameWorld::CanFastTravelTo(int village) const
{
    if (planetIndex != 0 && village == NemeaRules::Core && nemea.stage < NemeaStage::BossReady)
    {
        return false; // the core island stays behind its bridge seal until the comparison
    }
    return HasVisitedVillage(village) && CanFastTravel();
}

bool GameWorld::TravelToVillage(int village)
{
    if (view != View::Map || !CanFastTravelTo(village))
    {
        return false;
    }
    const auto* captain = scene.Find(captainId);
    const bool bringCaptain = captain && captain->IsActive();
    const auto enemies = scene.Actors<Enemy>();
    auto safe = [&](Vec2 position, float radius)
    {
        if (!Walkable(position, radius))
        {
            return false;
        }
        for (const auto& enemy : enemies)
        {
            if (Distance(position, enemy.Position()) < 3.f)
            {
                return false;
            }
        }
        return true;
    };
    const Vec2 center =
        planetIndex != 0 ? nemea.travelPoints[village] : planet.villages[village].center;
    const Vec2 companionOffsets[] = {{-.65f, .65f}, {.65f, .65f}, {-.65f, -.65f}, {.65f, -.65f}};
    for (const Vec2 offset :
         {Vec2{}, Vec2{-4, 0}, Vec2{0, 4}, Vec2{4, 0}, Vec2{0, -4}, Vec2{-6, 0}, Vec2{0, 6},
          Vec2{6, 0}, Vec2{0, -6}, Vec2{-5, -5}, Vec2{-5, 5}, Vec2{5, -5}, Vec2{5, 5}})
    {
        const Vec2 arrival = center + offset;
        if (!safe(arrival, .22f))
        {
            continue;
        }
        if (bringCaptain)
        {
            const auto companion = std::find_if(
                std::begin(companionOffsets), std::end(companionOffsets),
                [&](Vec2 step)
                {
                    return safe(arrival + step, .15f) && ClearPath(arrival, arrival + step, .15f);
                });
            if (companion == std::end(companionOffsets))
            {
                continue;
            }
            SetCaptainPosition(arrival + *companion);
        }
        SetPlayerPosition(arrival);
        trail.clear();
        walking = captainWalking = captainFollowing = firing = false;
        playerMoveSpeed = captainFollowSpeed = captainBlockedTime = captainRepathCooldown = 0;
        view = View::Explore;
        BuildFlow();
        UpdateNearby();
        const auto message = monitoring.villages[village].name + L"(으)로 빠르게 이동했습니다.";
        Notify(message);
        monitoring.Record(time, "village_fast_travel", message, village, playerId);
        return true;
    }
    return false;
}

int GameWorld::MemoryCount() const
{
    return (int)std::count(found.begin(), found.end(), true);
}

void GameWorld::Interact()
{
    if (view == View::Dialogue)
    {
        Advance();
        return;
    }
    if (view != View::Explore)
    {
        return;
    }
    UpdateNearby();
    if (nearby == InvalidActor)
    {
        if (captainNearby)
        {
            TalkToKael();
            return;
        }
        Notify(L"가까운 주민이나 장치 앞에서 E를 눌러 상호작용하세요.");
        return;
    }
    const Prop* target = scene.Find<Prop>(nearby);
    if (!target || !target->IsActive())
    {
        return;
    }
    const Prop& p = *target;
    if (planetIndex != 0)
    {
        InteractNemea(p);
        return;
    }
    if (p.Id() == planet.harbor.carrier)
    {
        if (!restored[Projects::Harbor])
        {
            planet.selectedProject = Projects::Harbor;
        }
        Say(planet.harbor.complete    ? Story::LeonAfter
            : planet.harbor.collected ? Story::LeonCarrying
                                      : Story::LeonBlocked);
        return;
    }
    if (p.Id() == planet.harbor.terminal)
    {
        if (!restored[Projects::Harbor])
        {
            planet.selectedProject = Projects::Harbor;
        }
        if (planet.harbor.complete && phase == ChapterPhase::Restoring)
        {
            view = View::Shop;
        }
        else
        {
            Notify(phase == ChapterPhase::Restoring
                       ? HarborHint()
                       : L"도약 충전이 시작되어 정비소 구매를 마감했습니다.");
        }
        return;
    }
    if (InteractGarden(p.Id()))
    {
        return;
    }
    auto& recovery = planet.recovery;
    if (p.Id() == recovery.pump)
    {
        if (recovery.stage == RecoveryStage::Repairing && !recovery.playerHelped)
        {
            recovery.playerHelped = true;
            recovery.interactionTime += 5;
            Notify(L"부품 조립을 도왔다. 수리 작업 5초 단축");
            monitoring.Record(time, "repair_assisted", L"리브가 테오의 수리를 도왔습니다.",
                              Projects::WaterVillage, p.Id());
        }
        else
        {
            Notify(RecoveryHint());
        }
        return;
    }
    if (p.Id() == recovery.courier)
    {
        Say(recovery.stage == RecoveryStage::WaitingForRoad ? Story::LunaBlocked
            : recovery.stage == RecoveryStage::Delivering ||
                    recovery.stage == RecoveryStage::HandingOver
                ? Story::LunaDelivering
                : Story::LunaAfter);
        return;
    }
    if (p.Id() == recovery.engineer)
    {
        Say(recovery.stage == RecoveryStage::Complete          ? Story::TeoAfter
            : recovery.stage == RecoveryStage::Repairing       ? Story::TeoRepairing
            : recovery.stage >= RecoveryStage::CallingEngineer ? Story::TeoCalled
                                                               : Story::TeoIdle);
        return;
    }
    auto house = planet.homes.find(p.Id());
    if (house != planet.homes.end())
    {
        const auto& home = house->second;
        auto owner = planet.residents.find(home.occupant);
        const bool empty = owner == planet.residents.end();
        Say({{L"문패", (empty ? std::wstring(L"빈집") : owner->second.name + L"의 집") + L" · " +
                           monitoring.villages[home.village].name},
             {L"리브", home.reservedBy ? L"문 앞에 짐 상자가 쌓여 있다. 누군가 이사 오는 중이다."
                       : empty         ? L"먼지가 쌓인 빈집이다. 새 주인을 기다리는 것 같다."
                                       : L"문이 잠겨 있다. 안에서 생활하는 소리가 들린다."}});
    }
    else if (p.kind == PropKind::Citizen)
    {
        monitoring.Record(time, "npc_dialogue", L"주민과 대화를 시작했습니다.",
                          MonitoringVillageAt(*this, p.Position()), p.Id());
        auto resident = planet.residents.find(p.Id());
        if (resident != planet.residents.end() && !resident->second.storyResident)
        {
            TalkToResident(p);
            return;
        }
        // 세라: first meeting always comes first, then the latest news of her village and brother.
        if (ChapterCleared())
        {
            Say(Story::SeraAfterChapter);
        }
        else if (!metResident)
        {
            metResident = true;
            Say(Story::SeraFirstMeeting);
        }
        else if (planet.harbor.complete)
        {
            Say(Story::SeraHarborNews);
        }
        else if (recovery.stage == RecoveryStage::Complete)
        {
            Say(Story::SeraAfterWater);
        }
        else
        {
            Say(Story::SeraReminder);
        }
    }
    else if (p.kind == PropKind::Relay)
    {
        if (restored[p.variant])
        {
            Notify(L"이 중계기는 이미 연결되어 있습니다.");
            return;
        }
        if (!FacilityReady(p.variant))
        {
            Notify(
                L"현지 몬스터 처치와 핵심 시설 수리를 완료하세요. 마지막 가동 후 3분 생존전 시작");
            return;
        }
        restored[p.variant] = true;
        monitoring.Record(time, "relay_restored", L"중계기가 복구되었습니다.",
                          MonitoringVillageAt(*this, p.Position()), p.Id());
        GainExperience(60);
        AddLoot(LootKind::Health, PlayerPosition());
        if (auto* scan = scene.Find(scanEffectId))
        {
            scan->SetPosition(p.Position());
        }
        scanWave = 0;
        if (RestoredCount() == Projects::Count)
        {
            BeginSurvival();
        }
        else
        {
            // Guidance moves on by itself; the restored village is no longer marked.
            if (restored[planet.selectedProject])
            {
                SelectNextProject();
            }
            const int next = planet.selectedProject;
            Notify(L"마을 최종 가동  " + std::to_wstring(RestoredCount()) +
                   L" / 3  ·  다음 목표: " + monitoring.villages[Projects::Village(next)].name +
                   (RestoredCount() == Projects::Count - 1
                        ? L"  ·  마지막 가동 전에 정비소에서 보급을 준비하세요."
                        : L""));
            Radio(Story::RelayRadio[RestoredCount() - 1]);
        }
    }
    else if (p.kind == PropKind::Memory)
    {
        found[p.variant] = true;
        monitoring.Record(time, "memory_found", L"기억의 흔적을 발견했습니다.",
                          MonitoringVillageAt(*this, p.Position()), p.Id());
        const auto& memory = Story::Memories[p.variant];
        Say({{L"기억의 잔향", memory.full}, {L"리브", memory.reaction}, {L"카엘", memory.reply}});
    }
    else if (p.kind == PropKind::Core)
    {
        Say(Story::CorePower);
    }
    else if (p.kind == PropKind::Ship)
    {
        if (phase == ChapterPhase::DepartureReady)
        {
            phase = ChapterPhase::Departing;
            view = View::Ending;
        }
        else
        {
            Say(Story::NomadIdle);
        }
    }
}

void GameWorld::Advance()
{
    if (view != View::Dialogue)
    {
        return;
    }
    if (!dialogue.empty())
    {
        dialogue.pop_front();
    }
    if (dialogue.empty())
    {
        view = View::Explore;
    }
}

void GameWorld::Scan()
{
    if (view != View::Explore || !PlayerActive() || scanCooldown > 0)
    {
        return;
    }
    scanCooldown = 5;
    scanWave = 0;
    if (auto* scan = scene.Find(scanEffectId))
    {
        scan->SetPosition(PlayerPosition());
    }
    Notify(L"공명 탐지 · 금빛 표식을 따라가세요. 지도에는 남은 신호가 표시됩니다.");
}

Vec2 GameWorld::Objective() const
{
    if (planetIndex != 0)
    {
        return NemeaObjective();
    }
    if (phase == ChapterPhase::Warning || phase == ChapterPhase::Survival)
    {
        return PlayerPosition();
    }
    if (phase == ChapterPhase::DepartureReady)
    {
        return ShipBoardingPosition();
    }
    const int project = GuidedProject();
    if (FacilityReady(project) && !restored[project])
    {
        return RelayPosition(project);
    }
    switch (project)
    {
        case Projects::Harbor:
            return HarborObjective();
        case Projects::Garden:
            return GardenObjective();
        default:
            return RecoveryObjective();
    }
}

std::wstring GameWorld::ObjectiveText() const
{
    if (planetIndex != 0)
    {
        return NemeaObjectiveText();
    }
    if (phase == ChapterPhase::Warning)
    {
        return L"추적 신호 감지 · 3분 생존 준비";
    }
    if (phase == ChapterPhase::Survival)
    {
        return L"카엘의 도약 충전까지 살아남기";
    }
    if (phase == ChapterPhase::DepartureReady)
    {
        return L"노마드로 돌아가 E로 탑승 · 다음 행성으로";
    }
    const int project = GuidedProject();
    if (restored[project])
    {
        return L"복구 완료 · TAB으로 다음 마을 선택  " + std::to_wstring(RestoredCount()) + L" / 3";
    }
    if (FacilityReady(project))
    {
        return L"중계기 앞 E로 마을 최종 가동 · 마지막 가동 후 3분 생존전";
    }
    if (!CampClear(project))
    {
        return project == Projects::Water    ? L"주거구역의 몬스터를 처치하고 급수 시설 복구"
               : project == Projects::Garden ? L"정원의 몬스터를 처치하고 재배 설비 복구"
                                             : L"흑항의 몬스터를 처치하고 보급 설비 복구";
    }
    return ProjectText();
}

std::wstring GameWorld::NearbyText() const
{
    if (nearby == InvalidActor)
    {
        return captainNearby ? L"카엘과 대화" : L"";
    }
    const Prop* target = scene.Find<Prop>(nearby);
    if (!target || !target->IsActive())
    {
        return L"";
    }
    const Prop& p = *target;
    if (planetIndex != 0)
    {
        return NemeaNearbyText(p);
    }
    if (p.Id() == planet.harbor.carrier)
    {
        return L"레온과 대화";
    }
    if (p.Id() == planet.harbor.terminal)
    {
        return planet.harbor.complete ? L"정비소 이용" : L"흑항 설비 상태 확인";
    }
    if (p.Id() == planet.garden.parts)
    {
        return L"정원 교체 부품 회수";
    }
    if (p.Id() == planet.garden.bed || p.Id() == planet.garden.gardener)
    {
        return planet.garden.stage == GardenStage::PlayerCarrying ? L"미라에게 교체 부품 전달"
                                                                  : L"정원 재배 설비 상태 확인";
    }
    if (p.Id() == planet.recovery.pump)
    {
        return planet.recovery.stage == RecoveryStage::Repairing && !planet.recovery.playerHelped
                   ? L"부품 조립 돕기 · 수리 5초 단축"
                   : L"공동 급수 장치 상태 확인";
    }
    if (planet.homes.find(p.Id()) != planet.homes.end())
    {
        return L"집의 거주 정보 확인";
    }
    switch (p.kind)
    {
        case PropKind::Citizen:
            return L"주민과 대화";
        case PropKind::Memory:
            return L"기억의 잔향 읽기";
        case PropKind::Core:
            return L"행성 동력망 조사";
        case PropKind::Ship:
            return ChapterCleared() ? L"다음 여정으로" : L"노마드 살펴보기";
        default:
            return restored[p.variant]        ? L"가동 중인 마을"
                   : FacilityReady(p.variant) ? L"마을 최종 가동 · 마지막 가동 후 생존전"
                                              : L"마을 복구 조건 확인";
    }
}

std::wstring GameWorld::Region() const
{
    int t = Tile((int)std::round(PlayerPosition().x), (int)std::round(PlayerPosition().y));
    static const wchar_t* names[] = {L"노마드 착륙장",  L"제7 주거구역", L"정원 마을",
                                     L"흑항 교역 마을", L"첨탑 정착지",  L"마을 간 도로",
                                     L"엘리시움 황야"};
    if (planetIndex != 0)
    {
        static const wchar_t* zones[] = {L"탐사 거점", L"외곽 유적", L"기록 보관소", L"신호 중심부",
                                         L"동남쪽 들판"};
        const int zone = VillageAt(PlayerPosition());
        return zone >= 0 && zone < NemeaRules::ZoneCount ? zones[zone] : L"네메아 황야";
    }
    return t >= 0 && t < 7 ? names[t] : L"엘리시움 변경";
}
