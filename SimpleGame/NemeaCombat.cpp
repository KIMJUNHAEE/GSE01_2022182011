#include "stdafx.h"
#include "GameWorld.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>

// 네메아 enemies, the 봉쇄 수호자 boss, camp respawns and the optional relay wave.
// Numbers follow 네메아_신규몬스터_제작설정.txt 7장 (health as multiples of an expected shot
// damage D = 25 on arrival). They are first drafts for play testing.
using namespace NemeaRules;

namespace
{
    struct Profile
    {
        float health, speed, damage, windup, recover, cooldown, reward;
    };

    Profile ProfileOf(EnemyKind kind)
    {
        switch (kind)
        {
            case EnemyKind::EchoGunner:
                return {125, 60, 8, .9f, 1.f, 1.3f, 1.5f};
            case EnemyKind::BreachRam:
                return {225, 48, 18, 1.1f, 1.5f, 1.2f, 2.5f};
            case EnemyKind::SealEmitter:
                return {175, 42, 15, 1.15f, 1.2f, 1.6f, 2.f};
            case EnemyKind::SealGuardian:
                return {2400, 60, 0, 0, 0, 0, 0};
            default:
                return {75, 95, 9, .42f, .7f, .5f, 1.f};
        }
    }

    struct CampMember
    {
        EnemyKind kind;
        Vec2 position;
    };

    // Small first groups with room to read each telegraph (제작설정 7장 첫 조우 순서).
    const std::vector<CampMember>& CampMembers(int camp)
    {
        using K = EnemyKind;
        static const std::vector<CampMember> camps[CampCount] = {
            // RuinsCamp: around the stopped Pico
            {{K::ShardCrawler, {47.f, -7.f}},
             {K::ShardCrawler, {52.f, -6.5f}},
             {K::ShardCrawler, {47.5f, -12.f}}},
            // ArchiveCamp: the archive yard in front of the reading terminal
            {{K::ShardCrawler, {12.f, -50.f}},
             {K::ShardCrawler, {15.5f, -49.5f}},
             {K::EchoGunner, {16.f, -58.f}}},
            // CoreYardCamp: the wide ground before the core bridge
            {{K::BreachRam, {-37.f, -57.f}}, {K::SealEmitter, {-43.f, -59.f}}},
            // OuterCamp: wilderness between the camp and the field
            {{K::BreachRam, {20.f, 12.f}},
             {K::ShardCrawler, {26.f, 18.f}},
             {K::ShardCrawler, {28.f, 19.f}},
             {K::SealEmitter, {23.f, 19.f}},
             {K::EchoGunner, {19.f, 17.f}}},
            // FieldCamp: the south-east field
            {{K::ShardCrawler, {34.f, 39.f}},
             {K::ShardCrawler, {36.f, 41.f}},
             {K::ShardCrawler, {43.f, 45.f}},
             {K::EchoGunner, {47.f, 40.f}},
             {K::EchoGunner, {32.f, 44.f}},
             {K::BreachRam, {40.f, 42.f}},
             {K::SealEmitter, {45.f, 43.f}}},
            // WestCamp: western wilderness
            {{K::ShardCrawler, {-26.f, -12.f}},
             {K::ShardCrawler, {-24.f, -15.f}},
             {K::EchoGunner, {-29.f, -17.f}}},
            // NorthCamp: between the ruins and the archive
            {{K::BreachRam, {32.f, -32.f}},
             {K::EchoGunner, {36.f, -36.f}},
             {K::ShardCrawler, {35.f, -31.f}},
             {K::ShardCrawler, {31.f, -35.f}}},
            // SouthCamp: southern wilderness
            {{K::ShardCrawler, {-14.f, 28.f}},
             {K::ShardCrawler, {-11.f, 31.f}},
             {K::SealEmitter, {-16.f, 33.f}},
             {K::EchoGunner, {-12.f, 35.f}}},
        };
        return camps[camp];
    }

    Vec2 Direction(Vec2 from, Vec2 to)
    {
        const Vec2 delta = to - from;
        const float length = Length(delta);
        return length > .001f ? delta * (1 / length) : Vec2{1, 0};
    }

    Vec2 Rotate(Vec2 v, float radians)
    {
        const float c = std::cos(radians), s = std::sin(radians);
        return {v.x * c - v.y * s, v.x * s + v.y * c};
    }

    float Dot(Vec2 a, Vec2 b)
    {
        return a.x * b.x + a.y * b.y;
    }
} // namespace

Enemy& GameWorld::SpawnNemeaEnemy(EnemyKind kind, Vec2 position, int camp, bool elite)
{
    const Profile profile = ProfileOf(kind);
    Enemy enemy;
    enemy.kind = kind;
    enemy.SetPosition(enemy.home = position);
    enemy.camp = camp;
    enemy.elite = elite;
    enemy.health = enemy.maxHealth = profile.health * (elite ? 1.6f : 1.f);
    enemy.cooldown = .6f + (random() % 100) * .01f;
    enemy.pursuit = camp == WaveCamp || camp == BossCamp;
    enemy.pursuitSpeed = profile.speed * (elite ? 1.1f : 1.f);
    return Spawn(enemy);
}

void GameWorld::SpawnNemeaCamp(int camp)
{
    if (camp < 0 || camp >= CampCount)
    {
        return;
    }
    const bool eliteChance = nemea.storyCompleted;
    for (const auto& member : CampMembers(camp))
    {
        const bool elite = eliteChance && random() % 100 < 12;
        SpawnNemeaEnemy(member.kind, member.position, camp, elite);
    }
}

void GameWorld::UpdateNemeaEnemy(Enemy& enemy, float dt)
{
    const Vec2 self = Project(enemy.Position());
    const Vec2 player = Project(PlayerPosition());
    const float distance = Distance(self, player);
    enemy.stateTime += dt;
    if (enemy.kind == EnemyKind::SealGuardian)
    {
        UpdateSealGuardian(enemy, dt, distance);
        enemy.windup = enemy.state == EnemyState::Windup ? 1.f : 0.f;
        return;
    }
    const Profile profile = ProfileOf(enemy.kind);
    const float damage = profile.damage * (enemy.elite ? 1.25f : 1.f);
    const float speed = enemy.pursuitSpeed;
    const bool playerSafe =
        Tile((int)std::round(PlayerPosition().x), (int)std::round(PlayerPosition().y)) == 0;
    auto enter = [&](EnemyState state)
    {
        enemy.state = state;
        enemy.stateTime = 0;
        enemy.struck = false;
        enemy.travelled = 0;
    };
    switch (enemy.state)
    {
        case EnemyState::Roam:
        {
            if (playerSafe || (!enemy.pursuit && distance > 430))
            {
                MoveActor(enemy, enemy.home, 60, dt);
                break;
            }
            const bool sight = ClearPath(enemy.Position(), PlayerPosition(), .05f);
            if (enemy.kind == EnemyKind::ShardCrawler)
            {
                if (distance < 40 && enemy.cooldown <= 0 && sight)
                {
                    enter(EnemyState::Windup);
                    enemy.lockDirection = Direction(self, player);
                }
                else if (distance >= 30)
                {
                    MoveActor(enemy, ChaseTarget(enemy, dt), speed, dt);
                }
            }
            else if (enemy.kind == EnemyKind::EchoGunner)
            {
                if (distance < 110 && enemy.combo == 0)
                {
                    // Back off once per attack cycle, never endlessly.
                    enter(EnemyState::Reposition);
                    enemy.lockDirection = Direction(player, self);
                    enemy.combo = 1;
                }
                else if (distance < 320 && enemy.cooldown <= 0 && sight)
                {
                    enter(EnemyState::Windup);
                    enemy.lockDirection = Direction(self, player);
                }
                else if (distance >= 250 || !sight)
                {
                    MoveActor(enemy, ChaseTarget(enemy, dt), speed, dt);
                }
            }
            else if (enemy.kind == EnemyKind::BreachRam)
            {
                if (distance < 300 && enemy.cooldown <= 0 &&
                    ClearPath(enemy.Position(), PlayerPosition(), .3f))
                {
                    enter(EnemyState::Windup);
                    enemy.lockDirection = Direction(self, player);
                }
                else if (distance >= 110)
                {
                    MoveActor(enemy, ChaseTarget(enemy, dt), speed, dt);
                }
            }
            else
            {
                int circles = 0;
                for (const auto& other : scene.Actors<Enemy>())
                {
                    circles +=
                        other.kind == EnemyKind::SealEmitter && other.state == EnemyState::Windup;
                }
                if (distance < 330 && enemy.cooldown <= 0 && sight && circles < GroundCircleLimit)
                {
                    enter(EnemyState::Windup);
                    enemy.lockTarget = PlayerPosition();
                    enemy.lockDirection = Direction(self, player);
                }
                else if (distance >= 200 || !sight)
                {
                    MoveActor(enemy, ChaseTarget(enemy, dt), speed, dt);
                }
            }
            break;
        }
        case EnemyState::Windup:
            if (enemy.kind == EnemyKind::EchoGunner && enemy.stateTime < profile.windup * .6f)
            {
                // The aim follows Liv early, then locks; it never snaps at the last moment.
                enemy.lockDirection = Direction(self, player);
            }
            if (enemy.stateTime < profile.windup)
            {
                break;
            }
            if (enemy.kind == EnemyKind::SealEmitter)
            {
                if (Distance(PlayerPosition(), enemy.lockTarget) < 1.35f)
                {
                    DamagePlayer(damage);
                }
                nemea.blasts.push_back({enemy.lockTarget, 1.35f, .45f});
                enter(EnemyState::Recover);
            }
            else
            {
                enter(EnemyState::Attack);
            }
            break;
        case EnemyState::Attack:
            if (enemy.kind == EnemyKind::ShardCrawler)
            {
                if (enemy.stateTime >= .1f)
                {
                    if (distance < 48 && Dot(Direction(self, player), enemy.lockDirection) > .3f)
                    {
                        DamagePlayer(damage);
                    }
                    enter(EnemyState::Recover);
                }
            }
            else if (enemy.kind == EnemyKind::EchoGunner)
            {
                const float offsets[] = {-.26f, 0.f, .26f};
                while (enemy.travelled < 3 && enemy.stateTime >= enemy.travelled * .16f)
                {
                    const int shot = (int)enemy.travelled;
                    Fire(enemy.Position(), Rotate(enemy.lockDirection, offsets[shot]), true, damage,
                         420, 230);
                    enemy.travelled += 1;
                }
                if (enemy.travelled >= 3)
                {
                    enter(EnemyState::Recover);
                }
            }
            else
            {
                // Charge along the locked line; walls stop it, one hit per charge.
                const float step = 430 * dt;
                const int substeps = (std::max)(1, (int)std::ceil(step / 6));
                bool blocked = false;
                for (int i = 0; i < substeps && !blocked; ++i)
                {
                    const Vec2 next =
                        enemy.Position() + Unproject(enemy.lockDirection * (step / substeps));
                    if (!Walkable(next, .3f))
                    {
                        blocked = true;
                        break;
                    }
                    enemy.SetPosition(next);
                    enemy.travelled += step / substeps;
                    if (!enemy.struck &&
                        Distance(Project(enemy.Position()), Project(PlayerPosition())) < 36)
                    {
                        DamagePlayer(damage);
                        enemy.struck = true;
                    }
                }
                if (blocked || enemy.travelled >= 380)
                {
                    enter(EnemyState::Recover);
                }
            }
            break;
        case EnemyState::Recover:
            if (enemy.stateTime >= profile.recover)
            {
                enter(EnemyState::Roam);
                enemy.cooldown = profile.cooldown;
                enemy.combo = 0;
            }
            break;
        case EnemyState::Reposition:
            MoveActor(enemy, enemy.Position() + Unproject(enemy.lockDirection * 60.f), speed * 1.3f,
                      dt);
            if (enemy.stateTime >= .7f)
            {
                enter(EnemyState::Roam);
            }
            break;
    }
    enemy.windup = enemy.state == EnemyState::Windup ? 1.f : 0.f;
}

void GameWorld::UpdateSealGuardian(Enemy& boss, float dt, float distance)
{
    const bool enraged = boss.health <= boss.maxHealth * .5f;
    const float tempo = enraged ? .78f : 1.f;
    const Vec2 self = Project(boss.Position());
    const Vec2 player = Project(PlayerPosition());
    auto enter = [&](EnemyState state)
    {
        boss.state = state;
        boss.stateTime = 0;
        boss.struck = false;
        boss.travelled = 0;
    };
    switch (boss.state)
    {
        case EnemyState::Roam:
            if (boss.cooldown > 0 || distance > 560)
            {
                if (distance > 150)
                {
                    MoveActor(boss, ChaseTarget(boss, dt), enraged ? 72.f : 60.f, dt);
                }
                break;
            }
            if (distance < 165)
            {
                boss.pattern = BossPattern::Shockwave;
            }
            else
            {
                boss.pattern = boss.combo % 2 == 0 ? BossPattern::Charge : BossPattern::Barrage;
                ++boss.combo;
            }
            enter(EnemyState::Windup);
            boss.lockDirection = Direction(self, player);
            boss.lockTarget = boss.Position();
            break;
        case EnemyState::Windup:
        {
            const float windup = (boss.pattern == BossPattern::Charge    ? 1.2f
                                  : boss.pattern == BossPattern::Barrage ? 1.f
                                                                         : 1.1f) *
                                 tempo;
            if (boss.pattern == BossPattern::Barrage && boss.stateTime < windup * .5f)
            {
                boss.lockDirection = Direction(self, player);
            }
            if (boss.stateTime >= windup)
            {
                enter(EnemyState::Attack);
            }
            break;
        }
        case EnemyState::Attack:
            if (boss.pattern == BossPattern::Charge)
            {
                const float step = 540 * dt;
                const int substeps = (std::max)(1, (int)std::ceil(step / 6));
                bool blocked = false;
                for (int i = 0; i < substeps && !blocked; ++i)
                {
                    const Vec2 next =
                        boss.Position() + Unproject(boss.lockDirection * (step / substeps));
                    if (!Walkable(next, .6f))
                    {
                        blocked = true;
                        break;
                    }
                    boss.SetPosition(next);
                    boss.travelled += step / substeps;
                    if (!boss.struck &&
                        Distance(Project(boss.Position()), Project(PlayerPosition())) < 52)
                    {
                        DamagePlayer(24);
                        boss.struck = true;
                    }
                }
                if (blocked || boss.travelled >= 460)
                {
                    if (enraged)
                    {
                        // Below half health a charge chains into a shorter-telegraphed barrage.
                        boss.pattern = BossPattern::Barrage;
                        enter(EnemyState::Windup);
                        boss.stateTime = .35f;
                        boss.lockDirection =
                            Direction(Project(boss.Position()), Project(PlayerPosition()));
                    }
                    else
                    {
                        enter(EnemyState::Recover);
                        boss.pattern = BossPattern::Charge;
                    }
                }
            }
            else if (boss.pattern == BossPattern::Barrage)
            {
                const int volleys = enraged ? 2 : 1;
                while (boss.travelled < volleys && boss.stateTime >= boss.travelled * .35f)
                {
                    const int shots = enraged ? 8 : 7;
                    const float spread = .7f; // half angle in radians
                    const float shift = boss.travelled > 0 ? spread / (shots - 1) : 0;
                    for (int i = 0; i < shots; ++i)
                    {
                        const float angle = -spread + 2 * spread * i / (shots - 1) + shift * .5f;
                        Fire(boss.Position(), Rotate(boss.lockDirection, angle), true, 10, 560,
                             250);
                    }
                    boss.travelled += 1;
                }
                if (boss.travelled >= volleys)
                {
                    enter(EnemyState::Recover);
                }
            }
            else
            {
                const float radius = 2.4f;
                if (Distance(PlayerPosition(), boss.lockTarget) < radius)
                {
                    DamagePlayer(22);
                }
                nemea.blasts.push_back({boss.lockTarget, radius, .55f});
                enter(EnemyState::Recover);
            }
            break;
        case EnemyState::Recover:
        {
            const float recover = (boss.pattern == BossPattern::Charge    ? 1.3f
                                   : boss.pattern == BossPattern::Barrage ? 1.f
                                                                          : 1.2f) *
                                  tempo;
            if (boss.stateTime >= recover)
            {
                enter(EnemyState::Roam);
                boss.pattern = BossPattern::None;
                boss.cooldown = enraged ? .9f : 1.5f;
            }
            break;
        }
        default:
            enter(EnemyState::Roam);
            break;
    }
}

void GameWorld::DefeatNemeaEnemy(const Enemy& enemy)
{
    if (enemy.kind == EnemyKind::SealGuardian)
    {
        DefeatNemeaBoss(enemy);
        return;
    }
    const float weight = ProfileOf(enemy.kind).reward * (enemy.elite ? 2.f : 1.f);
    int scrap = (int)std::round(2 * weight);
    if (enemy.camp == WaveCamp)
    {
        scrap = (std::max)(1, scrap / 2);
        ++nemea.wave.kills;
    }
    stats.scrap += scrap;
    AddLoot(LootKind::Soul, enemy.Position(), (int)std::round(10 * weight));
    const unsigned roll = random() % 100;
    if (roll < 10)
    {
        AddLoot(LootKind::Health, enemy.Position() + Vec2{.3f, .3f});
    }
    else if (roll < 14)
    {
        AddLoot(LootKind::Weapon, enemy.Position() + Vec2{.3f, .3f});
    }
    else if (roll < 18)
    {
        AddLoot(LootKind::Magnet, enemy.Position() + Vec2{.3f, .3f});
    }
}

void GameWorld::BeginBossFight()
{
    auto& n = nemea;
    if (n.stage != NemeaStage::BossReady)
    {
        return;
    }
    n.pending = NemeaPending::None;
    stats.health = stats.MaxHealth();
    firing = false;
    // Retrying restores this exact state: purchases and collaboration stay, the attempt resets.
    bossCheckpoint = std::make_shared<GameWorld>(*this);
    n.stage = NemeaStage::BossFight;
    ClearHostileProjectiles();
    Enemy& boss = SpawnNemeaEnemy(EnemyKind::SealGuardian, n.bossSpawn, BossCamp);
    boss.cooldown = 2;
    n.boss = boss.Id();
    n.bossHealth = n.bossMaxHealth = boss.maxHealth;
    n.bossPhase = 1;
    Notify(L"보스전 · 봉쇄 수호자 · 지면 예고를 보고 옆으로 피하세요.");
    monitoring.Record(time, "nemea_boss_started", L"봉쇄 수호자 전투 시작", Core, n.boss, "danger");
}

bool GameWorld::RetryBoss()
{
    if (view != View::Defeat || !bossCheckpoint)
    {
        return false;
    }
    auto checkpoint = bossCheckpoint;
    *this = *checkpoint;
    view = View::Explore;
    BeginBossFight();
    return true;
}

// Defeat outside a boss attempt (or giving up on one): wake up at the camp with full health.
// Returns true when the world was restored from the boss checkpoint.
bool GameWorld::ResumeAtCamp()
{
    if (view != View::Defeat)
    {
        return false;
    }
    bool restored = false;
    if (nemea.stage == NemeaStage::BossFight && bossCheckpoint)
    {
        auto checkpoint = bossCheckpoint;
        *this = *checkpoint;
        restored = true;
    }
    if (nemea.wave.active)
    {
        EndWave(false, L"리브가 쓰러져 웨이브 도전이 중단됐습니다.");
    }
    view = View::Explore;
    stats.health = stats.MaxHealth();
    invulnerability = 2;
    firing = walking = captainWalking = false;
    ClearHostileProjectiles();
    SetPlayerPosition(ShipBoardingPosition() + Vec2{.6f, 1.2f});
    SetCaptainPosition(ShipBoardingPosition() + Vec2{-.1f, 1.8f});
    trail.clear();
    trail.push_back(CaptainPosition());
    trail.push_back(PlayerPosition());
    BuildFlow();
    Notify(L"거점에서 정비를 마치고 다시 출발합니다.");
    return restored;
}

void GameWorld::DefeatNemeaBoss(const Enemy& boss)
{
    auto& n = nemea;
    if (n.bossDefeated)
    {
        return;
    }
    n.bossDefeated = n.storyCompleted = true;
    n.stage = NemeaStage::Complete;
    n.boss = InvalidActor;
    n.bossHealth = 0;
    if (!n.bossRewarded)
    {
        n.bossRewarded = true;
        stats.scrap += BossScrapReward;
        AddLoot(LootKind::Soul, boss.Position(), BossExperienceReward);
        AddLoot(LootKind::Health, boss.Position() + Vec2{.6f, .6f});
    }
    ClearHostileProjectiles();
    n.blasts.clear();
    Prop wreck(PropKind::Rock, boss.Position(), 2.4f, 2.4f, 90, 0, false);
    wreck.modelBinding = "Enemy.SealGuardian";
    n.wreck = Spawn(wreck).Id();
    SendWalker(n.arin, n.arinWalk, n.arinCampSpot);
    SendWalker(n.rook, n.rookWalk, n.rookBeaconSpot);
    SendWalker(n.picoBot, n.picoWalk, n.picoCampSpot);
    Radio(Story::NemeaBossDefeated);
    Notify(L"스토리 완료 · 자유 탐험과 중계기 웨이브가 열렸습니다. 로크에게서 스탯을 강화하세요.");
    NemeaHistory(L"봉쇄 수호자를 쓰러뜨렸다. 아린이 원본 조항을 적용해 현지 봉쇄가 풀렸다.");
    monitoring.Record(time, "nemea_story_completed", L"봉쇄 수호자 처치 · 스토리 완료", Core,
                      InvalidActor, "success");
    bossCheckpoint.reset();
    n.respawn.fill(0);
    SaveProgress();
}

void GameWorld::UpdateNemeaSpawns(float dt)
{
    auto& n = nemea;
    if (n.wave.active || n.stage == NemeaStage::BossFight)
    {
        // Regular respawns pause during a wave or the boss fight and resume afterwards.
        return;
    }
    const Vec2 npcs[] = {
        scene.Find(n.arin) ? scene.Find(n.arin)->Position() : Vec2{},
        scene.Find(n.rook) ? scene.Find(n.rook)->Position() : Vec2{},
        scene.Find(n.picoBot) ? scene.Find(n.picoBot)->Position() : Vec2{},
    };
    for (int camp = 0; camp < CampCount; ++camp)
    {
        // Cleared story camps stay quiet so NPC work is not undone; the wilderness refills.
        const bool allowed = n.storyCompleted || (camp != RuinsCamp && camp != ArchiveCamp);
        if (!allowed)
        {
            continue;
        }
        if (NemeaCampAlive(camp))
        {
            n.respawn[camp] = 0;
            continue;
        }
        n.respawn[camp] += dt;
        if (n.respawn[camp] < RespawnSeconds)
        {
            continue;
        }
        bool clear = true;
        for (const auto& member : CampMembers(camp))
        {
            clear = clear && Distance(member.position, PlayerPosition()) > 13;
            for (const Vec2 npc : npcs)
            {
                clear = clear && Distance(member.position, npc) > 4;
            }
        }
        if (clear)
        {
            SpawnNemeaCamp(camp);
            n.respawn[camp] = 0;
        }
    }
}

void GameWorld::StartWave()
{
    auto& w = nemea.wave;
    if (!WaveAvailable())
    {
        return;
    }
    w.active = true;
    w.warning = WaveWarningSeconds;
    w.remaining = WaveSeconds;
    w.spawnTimer = 0;
    w.kills = 0;
    w.lastSucceeded = false;
    w.lastScrap = w.lastExperience = 0;
    ++w.round;
    Radio(Story::NemeaWaveStart);
    Notify(L"중계기 가동 · 3초 뒤 기계가 몰려옵니다. 거점으로 돌아오면 중단됩니다.");
    monitoring.Record(time, "nemea_wave_started",
                      L"중계기 웨이브 " + std::to_wstring(w.round) + L"회차 시작", -1);
}

void GameWorld::UpdateWave(float dt)
{
    auto& w = nemea.wave;
    if (!w.active)
    {
        return;
    }
    if (w.warning > 0)
    {
        w.warning = (std::max)(0.f, w.warning - dt);
        return;
    }
    if (Tile((int)std::round(PlayerPosition().x), (int)std::round(PlayerPosition().y)) == 0)
    {
        EndWave(false, L"거점으로 돌아와 웨이브 도전을 중단했습니다.");
        return;
    }
    w.remaining -= dt;
    if (w.remaining <= 0)
    {
        w.remaining = 0;
        EndWave(true, L"");
        return;
    }
    w.spawnTimer -= dt;
    if (w.spawnTimer <= 0)
    {
        SpawnWaveGroup();
        const float elapsed = WaveSeconds - w.remaining;
        w.spawnTimer = elapsed < 60 ? 2.4f : elapsed < 120 ? 2.f : 1.7f;
    }
}

void GameWorld::SpawnWaveGroup()
{
    auto& n = nemea;
    const float elapsed = WaveSeconds - n.wave.remaining;
    const int band = elapsed < 60 ? 0 : elapsed < 120 ? 1 : 2;
    // Selection weights per spawn: crawler, gunner, ram, emitter (제작설정 7장).
    static const int weights[3][4] = {{70, 25, 5, 0}, {50, 30, 15, 5}, {40, 30, 20, 10}};
    static const EnemyKind kinds[4] = {EnemyKind::ShardCrawler, EnemyKind::EchoGunner,
                                       EnemyKind::BreachRam, EnemyKind::SealEmitter};
    int counts[4] = {};
    int total = 0;
    // Caps apply to wave enemies; resident camps elsewhere on the open map do not count.
    for (const auto& enemy : scene.Actors<Enemy>())
    {
        if (enemy.camp != WaveCamp)
        {
            continue;
        }
        ++total;
        for (int k = 1; k < 4; ++k)
        {
            counts[k] += enemy.kind == kinds[k];
        }
    }
    const Vec2 npcs[] = {
        scene.Find(n.arin) ? scene.Find(n.arin)->Position() : Vec2{},
        scene.Find(n.rook) ? scene.Find(n.rook)->Position() : Vec2{},
        scene.Find(n.picoBot) ? scene.Find(n.picoBot)->Position() : Vec2{},
    };
    const int group = 3 + band;
    for (int i = 0; i < group && total < WaveEnemyLimit; ++i)
    {
        int roll = random() % 100;
        int pick = 0;
        for (; pick < 3; ++pick)
        {
            if (roll < weights[band][pick])
            {
                break;
            }
            roll -= weights[band][pick];
        }
        const int limits[4] = {WaveEnemyLimit, WaveGunnerLimit, WaveRamLimit, WaveEmitterLimit};
        if (counts[pick] >= limits[pick])
        {
            pick = 0;
        }
        for (int attempt = 0; attempt < 24; ++attempt)
        {
            const float angle = (random() % 10000) * .00062831853f;
            const float radius = 620.f + float(random() % 220);
            const Vec2 position =
                PlayerPosition() + Unproject({std::cos(angle) * radius, std::sin(angle) * radius});
            if (!Walkable(position, .4f) ||
                Tile((int)std::round(position.x), (int)std::round(position.y)) == 0)
            {
                continue;
            }
            bool nearNpc = false;
            for (const Vec2 npc : npcs)
            {
                nearNpc = nearNpc || Distance(position, npc) < 4;
            }
            if (nearNpc || NearestNode(position) < 0)
            {
                continue;
            }
            const bool elite = band == 2 && random() % 100 < 25;
            SpawnNemeaEnemy(kinds[pick], position, WaveCamp, elite);
            ++counts[pick];
            ++total;
            break;
        }
    }
}

void GameWorld::EndWave(bool success, const std::wstring& reason)
{
    auto& w = nemea.wave;
    if (!w.active)
    {
        return;
    }
    w.active = false;
    w.warning = 0;
    scene.RemoveIf<Enemy>(
        [](const Enemy& enemy)
        {
            return enemy.camp == WaveCamp;
        });
    ClearHostileProjectiles();
    nemea.blasts.clear();
    if (success)
    {
        const bool first = w.cleared == 0;
        const int scrap = WaveScrapReward + (first ? WaveFirstScrapBonus : 0);
        stats.scrap += scrap;
        w.lastSucceeded = true;
        w.lastScrap = scrap;
        w.lastExperience = WaveExperienceReward;
        ++w.cleared;
        Radio(Story::NemeaWaveComplete);
        Notify(L"웨이브 성공 · 고철 +" + std::to_wstring(scrap) + L" · 경험치 +" +
               std::to_wstring(WaveExperienceReward) + (first ? L" · 첫 성공 보너스" : L""));
        if (first)
        {
            NemeaHistory(L"중계기 웨이브를 처음으로 버텨 냈다. 로크가 보급을 챙겨 줬다.");
        }
        GainExperience(WaveExperienceReward);
    }
    else
    {
        Radio(Story::NemeaWaveFailed);
        Notify(reason);
    }
    monitoring.Record(time, success ? "nemea_wave_cleared" : "nemea_wave_failed",
                      success ? L"중계기 웨이브 성공" : reason, -1);
    SaveProgress();
}

void GameWorld::ClearHostileProjectiles()
{
    scene.RemoveIf<Projectile>(
        [](const Projectile& bullet)
        {
            return bullet.hostile;
        });
}
