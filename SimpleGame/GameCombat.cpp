#include "stdafx.h"
#include "Game.h"
#include "UiKit.h"
#include "WorldPalette.h"
#include <algorithm>
#include <cmath>

using namespace WorldPalette;

namespace
{

    Color LootColor(LootKind kind)
    {
        switch (kind)
        {
            case LootKind::Weapon:
                return Gold;
            case LootKind::Health:
                return Green;
            case LootKind::Magnet:
                return Teal;
            default:
                return Purple;
        }
    }
} // namespace

// The weapon itself is not drawn; aim is shown by DrawAimGuide. Only the hit ring remains.
void Game::DrawPlayerHitRing(const SceneEffect& effect)
{
    if (world.invulnerability > 0)
    {
        canvas.Ellipse(P(effect.Position(), 25), 23 * zoom, 34 * zoom,
                       Red.Fade(.35f + .3f * std::sin(world.time * 35)), false, 2 * zoom);
    }
}

void Game::DrawEnemy(const Enemy& enemy)
{
    const float size = 1;
    Vec2 foot = P(enemy.Position());
    float hover = std::sin(world.time * 3 + enemy.home.x) * 3;
    Vec2 body = P(enemy.Position(), 27.f + hover);
    Color shell = enemy.flash > 0 ? White : Color(0x425362);
    const Color energy = Red;
    SoftShadow(foot, 23 * size * zoom, 10 * size * zoom, 1.2f);
    canvas.QueueGlow(body, 27 * size * zoom, 23 * size * zoom, energy.Fade(.16f));
    if (enemy.kind == EnemyKind::Sentry)
    {
        for (int side : {-1, 1})
        {
            Vec2 joint = body + Vec2{side * 16.f * zoom, 10 * zoom};
            canvas.Line(body, joint, shell, 7 * zoom);
            canvas.Line(joint, foot + Vec2{side * 24.f * zoom, 0}, Color(0x64727c), 4 * zoom);
        }
    }
    else
    {
        for (int side : {-1, 1})
        {
            Vec2 wing = body + Vec2{side * 22.f * size * zoom, 3 * zoom};
            canvas.Line(body, wing, Color(0x243642), 9 * size * zoom);
            canvas.Line(wing + Vec2{0, -8 * zoom}, wing + Vec2{0, 8 * zoom}, shell,
                        6 * size * zoom);
            canvas.QueueGlow(wing + Vec2{0, 8 * zoom}, 6 * size * zoom, 13 * size * zoom,
                             energy.Fade(.45f));
        }
    }
    canvas.Quad(body + Vec2{0, -17 * size * zoom}, body + Vec2{19 * size * zoom, 0},
                body + Vec2{0, 19 * size * zoom}, body + Vec2{-19 * size * zoom, 0}, Ink);
    canvas.Quad(body + Vec2{0, -14 * size * zoom}, body + Vec2{16 * size * zoom, 0},
                body + Vec2{0, 15 * size * zoom}, body + Vec2{-16 * size * zoom, 0}, shell);
    canvas.Line(body + Vec2{-10 * size * zoom, 0}, body + Vec2{10 * size * zoom, 0}, energy,
                3 * zoom);
    canvas.Ellipse(body, 5 * size * zoom, 5 * size * zoom, energy);
    canvas.Ellipse(body, 2 * size * zoom, 2 * size * zoom, White);
    Vec2 hp = P(enemy.Position(), 62);
    canvas.Rect(hp.x - 22 * zoom, hp.y, 44 * zoom, 4 * zoom, Ink);
    canvas.Rect(hp.x - 22 * zoom, hp.y, 44 * zoom * (std::max)(0.f, enemy.health / enemy.maxHealth),
                4 * zoom, energy);
}

void Game::DrawEnemyWarning(const Enemy& enemy)
{
    if (IsNemeaEnemy(enemy.kind))
    {
        DrawNemeaWarning(enemy);
        return;
    }
    if (enemy.windup <= 0)
    {
        return;
    }
    const Color warning = Red.Fade(.55f + .2f * std::sin(world.time * 17));
    Vec2 source = P(enemy.Position(), 24);
    Vec2 direction = P(enemy.target, 24) - source;
    float length = Length(direction);
    direction = length > 1 ? direction * (1 / length) : Vec2{1, 0};
    canvas.Line(source, source + direction * 290.f * zoom, warning, 1.5f);
}

void Game::Draw(const Loot& item)
{
    Vec2 p = P(item.Position(), 9 + std::sin(world.time * 4 + item.Position().x) * 3);
    Color color = LootColor(item.kind);
    canvas.Ellipse(P(item.Position()), 10 * zoom, 5 * zoom, color.Fade(.2f));
    canvas.QueueGlow(p, 18 * zoom, 21 * zoom, color.Fade(.24f));
    canvas.Ellipse(p, 10 * zoom, 10 * zoom, Ink.Fade(.9f));
    if (item.kind == LootKind::Soul)
    {
        Marker(p, color, 7 * zoom);
    }
    else if (item.kind == LootKind::Health)
    {
        canvas.Line(p + Vec2{-6 * zoom, 0}, p + Vec2{6 * zoom, 0}, color, 4 * zoom);
        canvas.Line(p + Vec2{0, -6 * zoom}, p + Vec2{0, 6 * zoom}, color, 4 * zoom);
    }
    else if (item.kind == LootKind::Weapon)
    {
        canvas.Line(p + Vec2{-6 * zoom, 4 * zoom}, p + Vec2{6 * zoom, -4 * zoom}, color, 4 * zoom);
        canvas.Line(p + Vec2{0, -6 * zoom}, p + Vec2{0, 6 * zoom}, White, 1.5f * zoom);
    }
    else
    {
        canvas.Line(p + Vec2{-5 * zoom, -5 * zoom}, p + Vec2{-5 * zoom, 5 * zoom}, color, 3 * zoom);
        canvas.Line(p + Vec2{5 * zoom, -5 * zoom}, p + Vec2{5 * zoom, 5 * zoom}, color, 3 * zoom);
        canvas.Line(p + Vec2{-5 * zoom, 5 * zoom}, p + Vec2{5 * zoom, 5 * zoom}, color, 3 * zoom);
    }
}

void Game::Draw(const Projectile& bullet)
{
    Vec2 p = P(bullet.Position(), 24);
    Color color = bullet.hostile     ? Red
                  : bullet.companion ? Color(0xf3a96a) // Kael's covering fire
                  : bullet.critical  ? Gold
                                     : Teal;
    canvas.QueueGlow(p, 10 * zoom, 10 * zoom, color.Fade(.45f));
    canvas.Line(p - bullet.direction * (bullet.hostile ? 10.f : 18.f) * zoom, p, color,
                (bullet.hostile ? 4.f : 3.f) * zoom);
    canvas.Ellipse(p, 2 * zoom, 2 * zoom, White);
}

void Game::Draw(const CombatText& text)
{
    Vec2 p = P(text.Position(), 65 + (1.5f - text.life) * 24);
    WorldText(p.x, p.y, text.text, 16, Color(text.color, (std::min)(1.f, text.life * 2)), true);
}

void Game::DrawAimGuide()
{
    if (world.PlayerActive() && mouseInside && world.view == View::Explore &&
        !UiLayout::OverMinimap(mouse))
    {
        // Direction: a chevron just outside the player. Range: a dotted line that stops at walls,
        // ending in a tick at maximum range (or where a wall blocks the shot).
        const Vec2 origin = P(world.PlayerPosition(), 24);
        const Vec2 aim = world.aim, side = {-aim.y, aim.x};
        const float range = world.stats.Range();
        const float flash = world.muzzleFlash > 0 ? 1.f : 0.f;
        const Vec2 tip = origin + aim * (34 * zoom);
        canvas.Triangle(tip, tip - aim * (10 * zoom) + side * (6 * zoom),
                        tip - aim * (10 * zoom) - side * (6 * zoom),
                        Teal.Fade(.85f + .15f * flash));
        float reach = range;
        for (float distance = 46; distance < range; distance += 18)
        {
            const Vec2 grid = world.PlayerPosition() + GameWorld::Unproject(aim * distance);
            if (!world.Walkable(grid, .035f))
            {
                reach = distance;
                break;
            }
            canvas.Ellipse(origin + aim * (distance * zoom), 1.6f * zoom, 1.6f * zoom,
                           Teal.Fade(.45f));
        }
        const Vec2 end = origin + aim * (reach * zoom);
        const Color endColor = reach < range ? Muted.Fade(.8f) : Teal.Fade(.8f);
        canvas.Line(end - side * (8 * zoom), end + side * (8 * zoom), endColor, 2 * zoom);
    }
}
