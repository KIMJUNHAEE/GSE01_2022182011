#include "stdafx.h"
#include "GameWorld.h"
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
        GenerateRuins();
    }
    monitoring.Record(time, "world_created",
                      L"행성 생성 완료 · 마을 5곳 / 주민 150명 / 주택 180채");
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
    float len = Distance(direction, {});
    if (len < .01f)
    {
        return;
    }
    direction = direction * (1 / len);
    const Vec2 previous = PlayerPosition();
    facing = direction;
    Vec2 delta = {(direction.x / 84 + direction.y / 42) * speed * dt,
                  (direction.y / 42 - direction.x / 84) * speed * dt};
    // Small substeps prevent tunnelling, even after a slow frame or while sprinting.
    int steps = (std::max)(1, (int)std::ceil(Distance(delta, {}) / .07f));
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
    playerMoveSpeed = dt > 0 ? Distance(traveled, {}) / dt : 0;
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
        quest = planetIndex == 0 ? 1 : 5;
        Notify(planetIndex == 0
                   ? L"세 마을을 복구하자. TAB 의뢰 전환 · Space 회피 · H 비상 보급"
                   : L"유적 행성 도착 · 문양에 반응하는 유적 신호를 찾아 E로 조사하세요.");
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
    if (view == View::Pause || view == View::Map || view == View::Journal || view == View::Ending ||
        view == View::Defeat || view == View::Perks || view == View::Shop)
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
    // Visual child actors sample the final NPC/enemy positions of this frame, not the previous one.
    scene.Update(dt);
    scene.CollectDestroyed();
    UpdateNearby();
}

void GameWorld::UpdateCompanion(float dt)
{
    captainWalking = false;
    const auto* captain = scene.Find(captainId);
    if (dt <= 0 || !PlayerActive() || !captain || !captain->IsActive())
    {
        captainFollowSpeed = 0;
        captainFollowing = false;
        return;
    }
    captainRepathCooldown = (std::max)(0.f, captainRepathCooldown - dt);
    if (trail.empty() ||
        (trail.size() < 512 && Distance(Project(trail.back() - PlayerPosition()), {}) > .01f))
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
        remaining += Distance(Project(point - previous), {});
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
        const float distance = Distance(delta, {}), pixels = Distance(Project(delta), {});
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
    if (!PlayerActive())
    {
        return;
    }
    float best = 1.8f;
    int bestPriority = -1;
    ActorId ship = InvalidActor;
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
        Vec2 delta = PlayerPosition() - p.Position();
        if (facility)
        {
            // Measure from the wall so the facility can be used from outside.
            delta = {(std::max)(0.f, std::abs(delta.x) - p.Width() * .5f),
                     (std::max)(0.f, std::abs(delta.y) - p.Depth() * .5f)};
        }
        const float d = Distance(delta, {});
        if (p.kind == PropKind::Ship)
        {
            if (d < 2.7f)
            {
                ship = p.Id();
            }
            continue;
        }
        int priority = p.kind == PropKind::Citizen                       ? 1
                       : planet.homes.find(p.Id()) != planet.homes.end() ? 0
                                                                         : 2;
        if (facility || IsRecoveryParticipant(p.Id()) || IsGardenParticipant(p.Id()) ||
            IsHarborParticipant(p.Id()))
        {
            priority = 3;
        }
        if (p.Id() == planet.recovery.pump &&
            planet.recovery.stage == RecoveryStage::Repairing && !planet.recovery.playerHelped)
        {
            priority = 4;
        }
        if (p.Id() == planet.garden.parts ||
            (p.Id() == planet.garden.gardener && planet.garden.stage == GardenStage::PlayerCarrying))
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
    if (nearby == InvalidActor || (quest == 3 && ship != InvalidActor))
    {
        nearby = ship;
    }
}

void GameWorld::Say(std::initializer_list<DialogueLine> lines)
{
    dialogue = lines;
    view = View::Dialogue;
    firing = false;
    walking = captainWalking = false;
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
    return planetIndex == 0 && phase == ChapterPhase::Restoring && RestoredCount() > 0 &&
           PlayerActive();
}

bool GameWorld::CanFastTravelTo(int village) const
{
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
    const Vec2 center = planet.villages[village].center;
    const Vec2 companionOffsets[] = {{-.65f, .65f}, {.65f, .65f}, {-.65f, -.65f}, {.65f, -.65f}};
    for (const Vec2 offset : {Vec2{}, Vec2{-4, 0}, Vec2{0, 4}, Vec2{4, 0}, Vec2{0, -4},
                              Vec2{-6, 0}, Vec2{0, 6}, Vec2{6, 0}, Vec2{0, -6},
                              Vec2{-5, -5}, Vec2{-5, 5}, Vec2{5, -5}, Vec2{5, 5}})
    {
        const Vec2 arrival = center + offset;
        if (!safe(arrival, .22f))
        {
            continue;
        }
        if (bringCaptain)
        {
            const auto companion = std::find_if(
                std::begin(companionOffsets), std::end(companionOffsets), [&](Vec2 step)
                {
                    return safe(arrival + step, .15f) &&
                           ClearPath(arrival, arrival + step, .15f);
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
        Say({{L"카엘",
              p.kind == PropKind::Core
                  ? L"유적이 네 문양에 반응하고 있어. 리브, 이곳에서 네 과거를 찾을 수 있을 거야."
                  : L"노마드는 무사해. 이제 이 행성의 신호를 조사하자."}});
        return;
    }
    if (p.Id() == planet.harbor.terminal || p.Id() == planet.harbor.carrier)
    {
        planet.selectedProject = 2;
        if (planet.harbor.complete && phase == ChapterPhase::Restoring)
        {
            view = View::Shop;
        }
        else
        {
            Notify(phase == ChapterPhase::Restoring ? HarborHint()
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
                              1, p.Id());
        }
        else
        {
            Notify(RecoveryHint());
        }
        return;
    }
    if (p.Id() == recovery.courier || p.Id() == recovery.engineer)
    {
        const auto& resident = planet.residents.at(p.Id());
        Say({{resident.name, RecoveryHint()}, {resident.name, RecoveryText()}});
        return;
    }
    auto house = planet.homes.find(p.Id());
    if (house != planet.homes.end())
    {
        const auto& home = house->second;
        auto owner = planet.residents.find(home.occupant);
        Say({{L"주거 등록부",
              monitoring.villages[home.village].name + L" / " +
                  (owner == planet.residents.end() ? L"빈집 · 이주민 입주 가능"
                                                   : owner->second.name + L"의 집")},
             {L"안내", home.reservedBy ? L"새 입주자가 이곳으로 이동하고 있습니다."
                                       : L"집 앞에서 거주 정보를 확인할 수 있습니다. 실내 입장은 "
                                         L"아직 지원하지 않습니다."}});
    }
    else if (p.kind == PropKind::Citizen)
    {
        monitoring.Record(time, "npc_dialogue", L"주민과 대화를 시작했습니다.",
                          MonitoringVillageAt(*this, p.Position()), p.Id());
        auto resident = planet.residents.find(p.Id());
        if (resident != planet.residents.end() && !resident->second.storyResident)
        {
            const auto& profile = resident->second;
            std::wstring news = L"다른 마을 소식은 배달부의 편지나 다녀온 사람에게서 들어요.";
            for (const auto& heard : profile.knowledge)
            {
                if (heard.revision && heard.village != profile.village &&
                    time - heard.observedAt <= PlanetRules::NewsLifetime)
                {
                    news = monitoring.villages[heard.village].name +
                           (heard.rumor
                                ? L"에서 치안이 불안하다는 소문이 왔어요. 확인된 일인지는 몰라요."
                                : L"의 소식을 전달받았어요. 살 곳을 고를 때 참고하려고요.");
                    break;
                }
            }
            Say({{profile.name,
                  L"제 집은 " + monitoring.villages[profile.village].name + L"에 있어요."},
                 {profile.name, news}});
            return;
        }
        if (p.variant != 0)
        {
            if (quest >= 3)
            {
                Say({{L"주민 · 기록관리인", L"검열된 기록들을 복원하고 있어요. 누군가의 삶이 더는 "
                                            L"빈 페이지로 남지 않게요."}});
            }
            else
            {
                Say({{L"주민 · 정비공",
                      L"고장 난 건 중계기만이 아니에요. 서로 말을 걸지 않는 습관이 더 오래됐죠."},
                     {L"주민 · 정비공",
                      L"광장의 세라가 당신을 기다릴 거예요. 그 사람은 아직 포기하지 않았거든요."}});
            }
            return;
        }
        if (recovery.stage == RecoveryStage::Complete && quest < 3)
        {
            metResident = true;
            quest = (std::max)(quest, 1);
            Say({{L"세라", L"루나가 가져온 부품으로 테오가 급수 장치를 고쳤어요. 주민들이 다시 "
                              L"광장에 모이기 시작했어요."},
                 {L"카엘", L"우리가 길을 열자 사람들이 다음 일을 이어 갔군. 다른 마을의 중계기도 "
                              L"연결해 보자."}});
        }
        else if (!metResident && quest < 3)
        {
            metResident = true;
            quest = (std::max)(quest, 1);
            Say({{L"세라 · 엘리시움 주민",
                  L"밖에서 온 사람이군요. 몬스터가 길을 점거하고 세 마을의 시설이 멈췄어요."},
                 {L"세라", L"관리자는 안전을 위해서래요. 하지만 돌아오지 않는 가족에게 안부조차 "
                           L"보낼 수 없죠."},
                 {L"선장 · 카엘",
                  L"길을 열고 시설을 복구하자. 주민들도 수리를 도울 거야. 마지막 가동 전에 보급을 준비해."},
                 {L"리브",
                  L"제 과거는 기억나지 않아요. 그래도… 지금 누구를 돕고 싶은지는 알겠어요."}});
        }
        else if (quest >= 3)
        {
            Say({{L"세라", choice == 0 ? L"처음으로 제 목소리가 도시 전체에 닿았어요. 내일은 "
                                         L"우리가 함께 정해 볼게요."
                                       : L"오늘은 한 구역, 내일은 그다음 구역. 기다리는 동안에도 "
                                         L"서로의 목소리를 들을 수 있어요."},
                 {L"세라", L"떠나도 괜찮아요. 이곳에 남은 일은, 이제 우리 몫이니까."}});
        }
        else
        {
            Say({{L"세라",
                  L"주거구역 급수, 정원 재배, 흑항 보급 설비를 복구해 주세요. TAB으로 의뢰를 고를 수 있어요."},
                 {L"카엘", L"길을 잃으면 Q로 신호를 탐지해. 서두르지 않아도 돼. 같이 가자."}});
        }
    }
    else if (p.kind == PropKind::Relay)
    {
        if (quest == 0)
        {
            Notify(L"먼저 광장의 주민에게 이 행성의 사정을 물어보세요.");
            return;
        }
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
        Notify(L"마을 최종 가동  " + std::to_wstring(RestoredCount()) +
               L" / 3  ·  마지막 가동 전에 정비소에서 보급을 준비하세요.");
        if (RestoredCount() == 3)
        {
            BeginSurvival();
        }
    }
    else if (p.kind == PropKind::Memory)
    {
        found[p.variant] = true;
        monitoring.Record(time, "memory_found", L"기억의 흔적을 발견했습니다.",
                          MonitoringVillageAt(*this, p.Position()), p.Id());
        static const wchar_t* notes[] = {
            L"[항해 기록 01] 이름은 잊어도 괜찮아. 네가 내민 손은 누군가 기억할 테니까.",
            L"[정원의 편지] 엄마가 돌아오면 보여 주려고 심었어. 기다리는 것도 내가 고른 일이야.",
            L"[삭제된 명령] 보호 프로토콜: 주민의 생존을 보장하라. 주민의 선택권을 대체하지 말라."};
        Say({{L"기억의 잔향", notes[p.variant]},
             {L"카엘", L"기록은 항해 일지에 남겨 둘게. 네가 기억하고 싶은 만큼만 기억하자."}});
    }
    else if (p.kind == PropKind::Core)
    {
        Say({{L"행성 동력망", L"세 마을의 핵심 시설을 가동하면 도약 장치에 동력이 공급됩니다."},
             {L"카엘", L"충전 신호가 적을 끌어들일 수 있어. 마지막 가동 전에 준비하자."}});
    }
    else if (p.kind == PropKind::Ship)
    {
        if (phase == ChapterPhase::DepartureReady)
        {
            quest = 4;
            phase = ChapterPhase::Departing;
            view = View::Ending;
        }
        else
        {
            Say({{L"카엘", L"이 낡은 배의 이름은 노마드야. 쉴 곳이 필요하면 언제든 돌아와."},
                 {L"카엘", L"아직 이곳에서 들을 이야기가 남아 있는 것 같지 않아?"}});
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
    if (dialogue.empty() && !choicePending)
    {
        view = View::Explore;
    }
}

void GameWorld::Choose(int option)
{
    if (!choicePending || !dialogue.empty() || (option != 0 && option != 1))
    {
        return;
    }
    choicePending = false;
    choice = option;
    monitoring.Record(time, "story_choice",
                      option == 0 ? L"주민 자치 개방을 선택했습니다."
                                  : L"주민 주도의 단계적 개방을 선택했습니다.",
                      4);
    quest = 3;
    Say({{L"리브",
          option == 0
              ? L"문을 열어 주세요. 위험을 함께 논의할 의회도, 주민들 스스로 만들 수 있도록."
              : L"생명 유지 장치는 지켜 주세요. 문을 여는 순서와 속도는 각 구역의 주민이 "
                L"정하도록."},
         {L"카엘", L"모든 문제가 오늘 끝나지는 않겠지. 그래도 이제, 이 사람들의 내일이야."},
         {L"세라 · 통신", L"우리 집 창문을 열었어요. 별이… 이렇게 많았네요."}});
    Notify(L"챕터 목표 완료 · 노마드로 돌아가 다음 여정을 준비하세요.");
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
        return CorePosition();
    }
    if (phase == ChapterPhase::Warning || phase == ChapterPhase::Survival)
    {
        return PlayerPosition();
    }
    if (phase == ChapterPhase::DepartureReady)
    {
        return ShipPosition();
    }
    const int project = planet.selectedProject;
    if (FacilityReady(project) && !restored[project])
    {
        return RelayPosition(project);
    }
    return project == 2   ? HarborObjective()
           : project == 1 ? GardenObjective()
                          : RecoveryObjective();
}

std::wstring GameWorld::ObjectiveText() const
{
    if (planetIndex != 0)
    {
        return L"유적 신호를 찾아 E로 조사하기";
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
    const int project = planet.selectedProject;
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
        return project == 0   ? L"주거구역의 몬스터를 처치하고 급수 시설 복구"
               : project == 1 ? L"정원의 몬스터를 처치하고 재배 설비 복구"
                              : L"흑항의 몬스터를 처치하고 보급 설비 복구";
    }
    return ProjectText();
}

std::wstring GameWorld::NearbyText() const
{
    if (nearby == InvalidActor)
    {
        return L"";
    }
    const Prop* target = scene.Find<Prop>(nearby);
    if (!target || !target->IsActive())
    {
        return L"";
    }
    const Prop& p = *target;
    if (planetIndex != 0)
    {
        return L"유적 신호 조사";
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
            return quest >= 3 ? L"다음 여정으로" : L"노마드 살펴보기";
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
    return planetIndex != 0 ? L"유적 행성 착륙지" : t >= 0 && t < 7 ? names[t] : L"엘리시움 변경";
}
