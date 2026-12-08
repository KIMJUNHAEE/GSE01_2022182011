#pragma once
#include "Actor.h"
#include <array>

struct PlayerStats
{
    static constexpr int MaxLevel = 80;
    static constexpr int MaxWeaponTier = 20;

    int level = 1;
    int experience = 0;
    int weaponTier = 0;
    float health = 100;
    int scrap = 0, supplies = 0;
    std::array<bool, 3> perks = {};
    // Rook's permanent stat shop on 네메아: max health, attack, move speed levels.
    std::array<int, 3> upgrades = {};

    int NextLevelExperience() const;
    float MaxHealth() const;
    float Damage() const;
    float ShotInterval() const;
    float Range() const;
    float MoveSpeed() const;
    float PickupRange() const;
    float CriticalChance() const;
};

enum class EnemyKind
{
    Drone,
    Sentry,
    // 네메아 general enemies and the story boss.
    ShardCrawler,
    EchoGunner,
    BreachRam,
    SealEmitter,
    SealGuardian
};

inline bool IsNemeaEnemy(EnemyKind kind)
{
    return kind >= EnemyKind::ShardCrawler;
}

// Projected-pixel radius that player shots must reach. Larger bodies are easier to hit.
inline float EnemyHitRadius(EnemyKind kind)
{
    switch (kind)
    {
        case EnemyKind::SealGuardian:
            return 52;
        case EnemyKind::BreachRam:
            return 28;
        case EnemyKind::SealEmitter:
        case EnemyKind::EchoGunner:
            return 22;
        default:
            return 18;
    }
}

// Attack phases of the 네메아 enemies. Each attack telegraphs, commits, then recovers.
enum class EnemyState
{
    Roam,
    Windup,
    Attack,
    Recover,
    Reposition
};

// Boss pattern being telegraphed or executed (Enemy::pattern).
enum class BossPattern
{
    None,
    Charge,
    Barrage,
    Shockwave
};

class Enemy : public Actor
{
public:

    std::unique_ptr<Actor> Clone() const override;
    void Draw(ActorRenderer& renderer) const override;
    Enemy();
    EnemyKind kind = EnemyKind::Drone;
    Vec2 home;
    Vec2 target;
    float health = 32;
    float maxHealth = 32;
    float cooldown = 1;
    float windup = 0;
    float flash = 0;
    int attack = 0;
    int camp = 0;
    bool pursuit = false;
    float pursuitSpeed = 100;
    // Cached path-finding waypoint, refreshed a few times a second (GameWorld::ChaseTarget).
    Vec2 waypoint;
    float repathTimer = 0;
    // 네메아 attack state. Direction and target are locked when the telegraph starts.
    EnemyState state = EnemyState::Roam;
    BossPattern pattern = BossPattern::None;
    float stateTime = 0;
    Vec2 lockDirection = {1, 0}; // projected screen direction
    Vec2 lockTarget;             // grid position of a ground attack
    float travelled = 0;
    bool struck = false; // one hit per attack
    bool elite = false;
    int combo = 0;
};

class Projectile : public Actor
{
public:

    std::unique_ptr<Actor> Clone() const override;
    void Draw(ActorRenderer& renderer) const override;
    Projectile(Vec2 position = {}, Vec2 direction = {}, float speed = 660, float range = 350,
               float damage = 12, bool hostile = false, bool critical = false);
    Vec2 direction;
    float speed = 660;
    float remaining = 350;
    float damage = 12;
    bool hostile = false;
    bool critical = false;
    bool companion = false; // Kael's covering fire, drawn in its own color
    int pierces = 0;
    std::vector<ActorId> hitTargets;
};

enum class LootKind
{
    Weapon,
    Health,
    Soul,
    Magnet
};

class Loot : public Actor
{
public:

    std::unique_ptr<Actor> Clone() const override;
    void Draw(ActorRenderer& renderer) const override;
    Loot(LootKind kind = LootKind::Soul, Vec2 position = {}, int amount = 1,
         bool attracted = false);
    LootKind kind = LootKind::Soul;
    int amount = 1;
    bool attracted = false;
};

class CombatText : public Actor
{
public:

    std::unique_ptr<Actor> Clone() const override;
    void Draw(ActorRenderer& renderer) const override;
    CombatText(Vec2 position = {}, std::wstring text = L"", unsigned color = 0xffffff,
               float life = 1);
    void Update(float dt) override;
    std::wstring text;
    unsigned color = 0xffffff;
    float life = 1;
};
