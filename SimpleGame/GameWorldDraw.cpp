#include "stdafx.h"
#include "Game.h"
#include "WorldPalette.h"
#include <algorithm>
#include <cmath>

// Hand-drawn 2D world: ground tiles, buildings, people and props. The LowPoly models
// replace most of it by default; F8 switches back to this presentation.

using namespace WorldPalette;

namespace
{
    unsigned Hash(int x, int y)
    {
        unsigned v = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u;
        v ^= v >> 13;
        return v * 1274126177u;
    }
} // namespace

// Ground contact shadow: a dense core under the feet fading out radially, so characters and
// buildings sit on the floor instead of floating on a hard-edged disc.
// Liv's outline drawn above the building that hides her, so she is never lost behind walls.
void Game::DrawOccludedPlayer()
{
    if (!playerOccluded || !world.PlayerActive())
    {
        return;
    }
    const Vec2 position = world.PlayerPosition();
    const float pulse = .75f + .25f * std::sin(feedbackTime * 4);
    const Color line = Teal.Fade(.75f * pulse);
    canvas.Ellipse(P(position), 18 * zoom, 7 * zoom, Teal.Fade(.8f * pulse), false, 2 * zoom);
    canvas.Ellipse(P(position, 34), 12 * zoom, 27 * zoom, Teal.Fade(.16f));
    canvas.Ellipse(P(position, 34), 12 * zoom, 27 * zoom, line, false, 1.6f * zoom);
    canvas.Ellipse(P(position, 70), 7 * zoom, 7 * zoom, Teal.Fade(.16f));
    canvas.Ellipse(P(position, 70), 7 * zoom, 7 * zoom, line, false, 1.6f * zoom);
}

void Game::DrawFeedback()
{
    for (const auto& image : afterimages)
    {
        // A fading teal silhouette along the dash path.
        const float a = image.life / .3f;
        canvas.Ellipse(P(image.grid, 30), 11 * zoom, 24 * zoom, Teal.Fade(.22f * a));
        canvas.Ellipse(P(image.grid), 16 * zoom, 6 * zoom, Teal.Fade(.25f * a), false, 1.5f * zoom);
    }
    for (const auto& spark : sparks)
    {
        const float a = spark.life / spark.duration;
        const Vec2 p = P(spark.grid, spark.height);
        canvas.QueueGlow(p, 9 * zoom * a, 9 * zoom * a, spark.color.Fade(.35f * a));
        canvas.Ellipse(p, 2.2f * zoom, 2.2f * zoom, spark.color.Fade(a));
    }
}

void Game::SoftShadow(Vec2 foot, float rx, float ry, float strength)
{
    const Color shade(0x031419);
    canvas.Glow(foot, rx * 1.45f, ry * 1.45f, shade.Fade(.42f * strength));
    canvas.Ellipse(foot, rx * .55f, ry * .55f, shade.Fade(.22f * strength));
}

void Game::Poly(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color color)
{
    canvas.Quad(a, b, c, d, color.Fade(objectAlpha));
}

void Game::Box(Vec2 p, float w, float d, float z, float h, Color top, Color left, Color right)
{
    Vec2 a = P(p + Vec2{-w / 2, -d / 2}, z), b = P(p + Vec2{w / 2, -d / 2}, z),
         c = P(p + Vec2{w / 2, d / 2}, z), e = P(p + Vec2{-w / 2, d / 2}, z);
    Vec2 up = {0, -h * zoom};
    Poly(b, c, c + up, b + up, right);
    Poly(c, e, e + up, c + up, left);
    Poly(a + up, b + up, c + up, e + up, top);
    canvas.Line(a + up, b + up, Color(0x9db2b4, .18f * objectAlpha), .7f);
    canvas.Line(b + up, c + up, Color(0xb4cecb, .20f * objectAlpha), .7f);
    canvas.Line(c + up, e + up, Color(0xaec7c6, .12f * objectAlpha), .7f);
}

void Game::Draw(const Terrain& actor)
{
    for (int y = 0; y < actor.depth; ++y)
    {
        for (int x = 0; x < actor.width; ++x)
        {
            DrawTile(actor.Position() + Vec2{(float)x, (float)y}, actor.kind);
        }
    }
}

bool Game::InView(const Actor& actor) const
{
    const auto view = renderer.View();
    const float left = view.origin.x, top = view.origin.y;
    const float right = left + view.width, bottom = top + view.height;
    if (const auto* effect = dynamic_cast<const SceneEffect*>(&actor))
    {
        if (effect->kind == EffectKind::AmbientDust || effect->kind == EffectKind::Scan)
        {
            return true;
        }
    }
    if (const auto* terrain = dynamic_cast<const Terrain*>(&actor))
    {
        Vec2 center =
            P(actor.Position() + Vec2{(terrain->width - 1) * .5f, (terrain->depth - 1) * .5f});
        float rx = (terrain->width + terrain->depth) * 21.f * zoom + 12;
        float ry = (terrain->width + terrain->depth) * 10.5f * zoom + 70;
        return center.x + rx >= left && center.x - rx <= right && center.y + ry >= top &&
               center.y - ry <= bottom;
    }
    Vec2 p = P(actor.Position());
    if (const auto* model = dynamic_cast<const ModelActor*>(&actor))
    {
        const auto lo = model->minimum, hi = model->maximum;
        const float x = (std::max)(std::abs(lo.x), std::abs(hi.x));
        const float z = (std::max)(std::abs(lo.z), std::abs(hi.z));
        const float radius = std::sqrt(x * x + z * z);
        const float scale = model->scale * zoom;
        // Rotation-independent bounds, with space for limbs moving beyond the bind pose.
        const float rx = (radius * 59.4f + 35) * scale;
        const float above = (radius * 29.7f + hi.y * 42 + 35) * scale;
        const float below = (radius * 29.7f - lo.y * 42 + 35) * scale;
        return p.x + rx >= left && p.x - rx <= right && p.y + below >= top && p.y - above <= bottom;
    }
    return p.x >= left - 350 && p.x <= right + 350 && p.y >= top - 350 && p.y <= bottom + 350;
}

void Game::DrawTile(Vec2 p, int tile)
{
    int x = (int)std::round(p.x), y = (int)std::round(p.y);
    Vec2 s = P(p);
    const auto view = renderer.View();
    if (s.x < view.origin.x - 160 || s.x > view.origin.x + view.width + 160 ||
        s.y < view.origin.y - 180 || s.y > view.origin.y + view.height + 180)
    {
        return;
    }
    const unsigned hash = Hash(x, y);
    Color floor = tile == 2   ? Color((hash % 4 == 0) ? 0x344f49 : 0x2b423f)
                  : tile == 0 ? Color((hash % 5 == 0) ? 0x46535a : 0x3d4a51)
                  : tile == 4 ? Color((hash % 4 == 0) ? 0x394650 : 0x303e48)
                              : Color((hash % 5 == 0) ? 0x3e5055 : 0x34474b);
    if (tile == 5)
    {
        floor = Color(0x435056);
    }
    else if (tile == 6)
    {
        floor = Color(hash % 5 == 0 ? 0x303d39 : 0x27332f);
    }
    else if (tile == 7)
    {
        // 네메아 outer ruins: blue-gray stone with moss.
        floor = Color(hash % 5 == 0 ? 0x34433f : hash % 3 == 0 ? 0x3a4652 : 0x323e4a);
    }
    else if (tile == 8)
    {
        // Archive paving: pale slabs.
        floor = Color(hash % 4 == 0 ? 0x4a5462 : 0x434d5a);
    }
    else if (tile == 9)
    {
        // Signal core: dark plum stone.
        floor = Color(hash % 5 == 0 ? 0x3e3646 : 0x352f3e);
    }
    else if (tile == 10)
    {
        // 네메아 wilderness: dusty slate ground between the story areas.
        floor = Color(hash % 6 == 0 ? 0x36403c : hash % 4 == 0 ? 0x2f3a37 : 0x2b3532);
    }
    Vec2 a = P(p + Vec2{-.5f, -.5f}), b = P(p + Vec2{.5f, -.5f}), c = P(p + Vec2{.5f, .5f}),
         d = P(p + Vec2{-.5f, .5f});
    Vec2 drop = {0, 42 * zoom};
    if (world.Tile(x + 1, y) < 0)
    {
        canvas.Quad(b, c, c + drop, b + drop, Color(0x162a32));
        canvas.Line(b + drop, c + drop, Color(0x06171f), 3 * zoom);
    }
    if (world.Tile(x, y + 1) < 0)
    {
        canvas.Quad(c, d, d + drop, c + drop, Color(0x20353e));
        canvas.Line(c + drop, d + drop, Color(0x06171f), 3 * zoom);
    }
    if ((world.Tile(x + 1, y) < 0 || world.Tile(x, y + 1) < 0) && hash % 3 == 0)
    {
        Vec2 low = s + Vec2{0, 48 * zoom};
        canvas.Quad(low + Vec2{-9 * zoom, 0}, low + Vec2{9 * zoom, 0},
                    low + Vec2{5 * zoom, 48 * zoom}, low + Vec2{-5 * zoom, 48 * zoom},
                    Color(0x1a3039));
        canvas.Line(low + Vec2{0, 10 * zoom}, low + Vec2{0, 35 * zoom}, Teal.Fade(.24f), 2 * zoom);
    }
    canvas.Quad(a, b, c, d, floor);
    canvas.Line(a, b, Color(0xa8b4b0, .09f), .65f * zoom);
    canvas.Line(a, d, Color(0x111f26, .55f), .8f * zoom);
    if (tile != 2 && tile != 6 && tile != 10 && hash % 3 == 0)
    {
        canvas.Line(P(p + Vec2{-.32f, -.32f}), P(p + Vec2{.30f, -.32f}), Color(0x71858a, .25f),
                    .6f * zoom);
        canvas.Line(P(p + Vec2{.30f, -.32f}), P(p + Vec2{.30f, .3f}), Color(0x172c33, .6f),
                    .7f * zoom);
    }
    if (tile != 2 && tile != 6 && tile != 10 && hash % 7 == 0)
    {
        for (int i = 0; i < 5; ++i)
        {
            canvas.Line(P(p + Vec2{-.23f + i * .08f, -.2f}), P(p + Vec2{-.23f + i * .08f, .2f}),
                        Color(0x0b2630, .6f), 2 * zoom);
        }
        canvas.Ellipse(P(p + Vec2{.32f, .3f}), 1.1f * zoom, .7f * zoom, Color(0xa4b9b3, .5f));
    }
    if (tile == 5 && ((x + y) % 2 == 0))
    {
        canvas.Line(P(p + Vec2{-.28f, -.1f}), P(p + Vec2{.26f, -.1f}), Gold.Fade(.55f), 2 * zoom);
        canvas.Line(P(p + Vec2{-.28f, .08f}), P(p + Vec2{.26f, .08f}), Gold.Fade(.3f), 1.5f * zoom);
    }
    if (tile == 2 || tile == 6)
    {
        for (int i = 0; i < 5; ++i)
        {
            float dx = ((hash >> (i * 3)) & 15) / 20.f - .35f,
                  dy = ((hash >> (i * 3 + 2)) & 15) / 20.f - .35f;
            Vec2 v = P(p + Vec2{dx, dy});
            canvas.Line(v, v + Vec2{2 * zoom, -(3 + i % 3) * zoom},
                        Color(i % 2 ? 0x789477 : 0x456e5e, .7f), zoom);
        }
        if (hash % 5 == 0)
        {
            canvas.Ellipse(s + Vec2{12, -7}, 1.5f * zoom, 1.5f * zoom, Gold.Fade(.7f));
        }
    }
    Color edge = world.ChapterCleared() ? Gold.Fade(.65f) : Teal.Fade(.40f);
    if (world.Tile(x + 1, y) < 0)
    {
        canvas.Line(b, c, edge, 1.7f * zoom);
    }
    if (world.Tile(x, y + 1) < 0)
    {
        canvas.Line(c, d, edge, 1.7f * zoom);
    }
    if (world.Tile(x - 1, y) < 0)
    {
        canvas.Line(a, d, Color(0x90adaf, .22f), 1.2f * zoom);
    }
    if (world.Tile(x, y - 1) < 0)
    {
        canvas.Line(a, b, Color(0x90adaf, .22f), 1.2f * zoom);
    }
    // Low perimeter rails and their posts make the elevated colony read as architecture.
    if (tile != 5)
    {
        Vec2 up = {0, -17 * zoom};
        Color rail(0x8aa3a4, .46f);
        if (world.Tile(x + 1, y) < 0)
        {
            canvas.Line(b + up, c + up, rail, 1.4f * zoom);
            canvas.Line(b, b + up, rail, 1.4f * zoom);
        }
        if (world.Tile(x, y + 1) < 0)
        {
            canvas.Line(c + up, d + up, rail, 1.4f * zoom);
            canvas.Line(d, d + up, rail, 1.4f * zoom);
        }
    }
}

void Game::Building(const Prop& o)
{
    Vec2 p = o.Position();
    float w = o.Width(), d = o.Depth(), h = o.h;
    Color trim = o.variant == 1 ? Color(0xd19b62) : Color(0x6d9fa0);
    Box(p, w + .2f, d + .2f, 0, 9, Color(0x526164), Color(0x263a42), Color(0x1e3039));
    Box(p, w, d, 9, h, Color(0x596970), Color(0x31464d), Color(0x23363e));
    Box(p, w + .18f, d + .18f, h + 9, 7, Color(0x6c7879), Color(0x3c545b), Color(0x2c424b));
    // Recessed strips, windows, mullions, and an accessible entrance on the front face.
    for (int i = 0; i < 4; ++i)
    {
        float x = p.x - w * .4f + i * w * .22f;
        Vec2 a = P({x, p.y + d * .5f + .01f}, h * .66f),
             b = P({x + w * .14f, p.y + d * .5f + .01f}, h * .66f);
        Vec2 down = {0, h * .27f * zoom};
        Poly(a, b, b + down, a + down,
             world.ChapterCleared() ? Color(0xe3b373, .9f) : Color(0x7aafa8, .65f));
        canvas.Line(a + down * .5f, b + down * .5f, Color(0x22363d), 2 * zoom);
        Vec2 a2 = P({p.x + w * .5f + .01f, p.y - d * .4f + i * d * .22f}, h * .67f),
             b2 = P({p.x + w * .5f + .01f, p.y - d * .4f + i * d * .22f + d * .13f}, h * .67f);
        Poly(a2, b2, b2 + down, a2 + down, Color(0xd6b67d, .5f));
    }
    Vec2 door = P({p.x, p.y + d * .5f + .04f}, 8);
    Poly(door + Vec2{-13 * zoom, 0}, door + Vec2{11 * zoom, 12 * zoom},
         door + Vec2{11 * zoom, -37 * zoom}, door + Vec2{-13 * zoom, -49 * zoom}, Color(0x102932));
    canvas.Line(door + Vec2{-14 * zoom, -49 * zoom}, door + Vec2{12 * zoom, -36 * zoom}, trim,
                3 * zoom);
    Box(p + Vec2{-.3f, -.2f}, w * .55f, d * .45f, h + 16, 8, Color(0x344d58), Color(0x243b45),
        Color(0x172c35));
    for (int i = 0; i < 6; ++i)
    {
        Vec2 u = P(p + Vec2{-w * .26f + i * w * .07f, -d * .2f}, h + 24),
             v = P(p + Vec2{-w * .26f + i * w * .07f, d * .12f}, h + 24);
        canvas.Line(u, v, Color(0x7a9a9c, .5f * objectAlpha), 1.4f * zoom);
    }
    Box(p + Vec2{w * .3f, -d * .25f}, .38f, .4f, h + 16, 14, Color(0x899799), Color(0x485f67),
        Color(0x304951));
    Vec2 antenna = P(p + Vec2{-w * .3f, -d * .3f}, h + 16);
    canvas.Line(antenna, antenna + Vec2{0, -35 * zoom}, Color(0x809aa0, objectAlpha), 2 * zoom);
    canvas.QueueGlow(antenna + Vec2{0, -35 * zoom}, 12 * zoom, 12 * zoom,
                     Gold.Fade(.5f * objectAlpha));
    if (o.kind == PropKind::Archive)
    {
        Vec2 sign = P(p, h * .82f);
        canvas.Rect(sign.x - 58 * zoom, sign.y, 116 * zoom, 17 * zoom,
                    Color(0x071e28, .8f * objectAlpha));
        WorldText(sign.x, sign.y, L"A R C H I V E", (int)(10 * zoom), Teal.Fade(objectAlpha));
    }
}

void Game::Person(Vec2 foot, int kind, float scale, bool moving, float phase)
{
    float walk = moving ? std::sin(world.time * 10 + phase) : 0;
    float direction = kind < 2 && world.facing.x < -.1f ? -1.f : 1.f;
    auto v = [&](float x, float y)
    {
        return foot + Vec2{x * scale * direction, y * scale};
    };
    Color coat = kind == 0 ? Color(0xc9d5d4) : kind == 1 ? Color(0xa78358) : Color(0x688983);
    Color shadow = kind == 0 ? Color(0x6e8994) : kind == 1 ? Color(0x635448) : Color(0x3a555b);
    Color accent = kind == 0 ? Teal : Gold;
    SoftShadow(v(1, 0), 17 * scale, 6 * scale);
    canvas.Line(v(-5, -19), v(-6 + walk * 3, -2), Color(0x15242f), 6 * scale);
    canvas.Line(v(5, -18), v(6 - walk * 3, -2), Color(0x263a44), 6 * scale);
    canvas.Line(v(-6 + walk * 3, -2), v(-2 + walk * 3, -2), Color(0xabbcbd), 2 * scale);
    float bob = std::abs(walk) * 1.5f;
    canvas.Quad(v(-10, -46 - bob), v(9, -46 - bob), v(14 + walk * 2, -16), v(-13 - walk * 2, -17),
                shadow);
    canvas.Quad(v(-7, -46 - bob), v(8, -46 - bob), v(10, -20), v(-6, -24), coat);
    canvas.Triangle(v(-4, -42), v(-7, -20), v(0, -25), Color(0xeff2e4, .65f));
    canvas.Line(v(-12, -42), v(-15 - walk * 2, -26), shadow, 5 * scale);
    canvas.Line(v(11, -42), v(14 + walk * 2, -28), coat, 5 * scale);
    canvas.Ellipse(v(14 + walk * 2, -26), 2 * scale, 3 * scale, Color(0xc5a694));
    canvas.Rect(foot.x - 9 * scale, foot.y - 30 * scale, 19 * scale, 3 * scale, Color(0x243842));
    canvas.Rect(foot.x + 3 * scale, foot.y - 31 * scale, 3 * scale, 4 * scale, accent);
    canvas.Ellipse(v(0, -53 - bob), 8 * scale, 10 * scale, Color(0xccb8a5));
    Color hair = kind == 0 ? Color(0xe3e9e2) : Color(0x26363d);
    canvas.Ellipse(v(-1, -59 - bob), 9 * scale, 6 * scale, hair);
    canvas.Triangle(v(-9, -58 - bob), v(-8, -44 - bob), v(-2, -61 - bob), hair);
    if (kind == 0 || kind == 2)
    {
        canvas.Quad(v(-8, -54), v(-4, -50), v(-6, -34), v(-12, -40), Color(0xa7c0c4));
        canvas.Triangle(v(0, -62 - bob), v(8, -59 - bob), v(7, -50 - bob), hair);
    }
    canvas.Line(v(2, -52 - bob), v(5, -52 - bob), Color(0x354753), scale);
    canvas.Line(v(-7, -44 - bob), v(7, -44 - bob), accent, 3 * scale);
    canvas.Triangle(v(-7, -45 - bob), v(-12, -43), v(-21 - walk * 3, -36), accent.Fade(.85f));
    if (kind == 0)
    {
        canvas.QueueGlow(v(11, -34), 9 * scale, 9 * scale, Teal.Fade(.6f));
        canvas.Ellipse(v(10, -35), 1.6f * scale, 2.3f * scale, White);
    }
}

void Game::DrawProp(const Prop& o)
{
    if (HasModel(o.Id()))
    {
        return;
    }
    Vec2 s = P(o.Position());
    if (s.x < -350 || s.x > 1800 || s.y < -300 || s.y > 1300)
    {
        return;
    }
    objectAlpha = 1;
    if ((o.kind == PropKind::Habitat || o.kind == PropKind::Archive || o.kind == PropKind::Ship) &&
        GameWorld::Project(o.Position()).y > GameWorld::Project(world.PlayerPosition()).y)
    {
        Vec2 player = P(world.PlayerPosition(), 35);
        if (std::abs(player.x - s.x) < (o.Width() + o.Depth()) * 23 * zoom &&
            player.y > s.y - (o.h + 50) * zoom && player.y < s.y + 20 * zoom)
        {
            objectAlpha = .5f;
            playerOccluded = true;
        }
    }
    if (o.kind == PropKind::Habitat || o.kind == PropKind::Archive)
    {
        Building(o);
    }
    else if (o.kind == PropKind::Crate)
    {
        Box(o.Position(), o.Width(), o.Depth(), 0, o.h, Color(0x84918d), Color(0x52666b),
            Color(0x344950));
        Box(o.Position(), o.Width() + .06f, o.Depth() + .06f, o.h - 5, 5, Color(0x748b88),
            Color(0x465d61), Color(0x30454f));
        canvas.Line(P(o.Position() + Vec2{-.2f, .33f}, 5), P(o.Position() + Vec2{-.2f, .33f}, 22),
                    Gold.Fade(.6f), 2 * zoom);
    }
    else if (o.kind == PropKind::Lamp)
    {
        Box(o.Position(), .3f, .3f, 0, 5, Color(0x687e7b), Color(0x293c44), Color(0x1a3039));
        canvas.Line(s, P(o.Position(), o.h), Color(0x8a9e9b), 3.5f * zoom);
        canvas.Line(P(o.Position(), o.h), P(o.Position() + Vec2{.21f, .21f}, o.h), Color(0x96aaa6),
                    3 * zoom);
        Vec2 light = P(o.Position() + Vec2{.21f, .21f}, o.h);
        Color color = o.variant == 0 ? Gold : Teal;
        canvas.QueueGlow(light, 27 * zoom, 27 * zoom, color.Fade(.36f));
        canvas.Ellipse(light, 3 * zoom, 2 * zoom, White);
    }
    else if (o.kind == PropKind::Tree)
    {
        Box(o.Position(), .85f, .85f, 0, 12, Color(0x425952), Color(0x324347), Color(0x22383d));
        canvas.Line(P(o.Position(), 12), P(o.Position(), o.h * .83f), Color(0x697a66), 4 * zoom);
        for (int i = 0; i < 9; ++i)
        {
            float a = i * 2.399f, radius = 10 + (i % 3) * 6.f;
            Vec2 p = P(o.Position(), o.h * .66f) +
                     Vec2{std::cos(a) * radius * zoom,
                          std::sin(a) * radius * zoom * .65f - i * 2 * zoom};
            Color c = i % 2 ? Color(0x58786c) : Color(0x365c52);
            canvas.Quad(p + Vec2{-16 * zoom, 0}, p + Vec2{-3 * zoom, -17 * zoom},
                        p + Vec2{19 * zoom, -3 * zoom}, p + Vec2{6 * zoom, 12 * zoom}, c);
            canvas.Line(p + Vec2{-9 * zoom, 0}, p + Vec2{5 * zoom, -5 * zoom},
                        Color(0xa0ae86, .24f), zoom);
        }
        canvas.Ellipse(P(o.Position(), o.h * .78f) + Vec2{6 * zoom, -2 * zoom}, 2 * zoom, 2 * zoom,
                       Gold);
    }
    else if (o.kind == PropKind::Rock)
    {
        Box(o.Position(), o.Width(), o.Depth(), 0, o.h * .7f, Color(0x737e75), Color(0x515e59),
            Color(0x374743));
        Box(o.Position(), o.Width() * .62f, o.Depth() * .65f, o.h * .7f, o.h * .3f, Color(0x889187),
            Color(0x636f67), Color(0x48554e));
    }
    else if (o.kind == PropKind::GroundCover)
    {
        for (int i = -2; i <= 2; ++i)
        {
            const Vec2 tip = P(o.Position() + Vec2{.11f * i, -.08f * i}, o.h - std::abs(i) * 3);
            canvas.Line(s + Vec2{i * 2 * zoom, 0}, tip, Color(0x829173), 2 * zoom);
        }
    }
    else if (o.kind == PropKind::Relay)
    {
        Color light = world.restored[o.variant] ? Teal : Gold;
        Box(o.Position(), .85f, .85f, 0, 9, Color(0x5c7478), Color(0x344a53), Color(0x1e3944));
        Box(o.Position(), .42f, .42f, 9, 51, Color(0x698289), Color(0x49626b), Color(0x2c4956));
        Box(o.Position(), .7f, .65f, 60, 6, Color(0x88a3a6), Color(0x587982), Color(0x39596a));
        Vec2 top = P(o.Position(), 81 + std::sin(world.time * 2 + o.variant) * 3);
        canvas.QueueGlow(top, 38 * zoom, 40 * zoom, light.Fade(.3f));
        Marker(top, light, 9 * zoom);
        canvas.Line(P(o.Position(), 18), P(o.Position(), 48), light, 2 * zoom);
        canvas.Ellipse(P(o.Position(), 1), 33 * zoom, 16.5f * zoom, light.Fade(.6f), false, zoom);
    }
    else if (o.kind == PropKind::Core)
    {
        const Color light(0xf17d7c);
        Box(o.Position(), o.Width(), o.Depth(), 0, 8, Color(0x58717c), Color(0x324f5b),
            Color(0x203b48));
        Box(o.Position(), .55f, .55f, 8, 38, Color(0x789291), Color(0x324f5b), Color(0x203b48));
        Box(o.Position(), .8f, .8f, 46, 8, Color(0xadc6bb), Color(0x54767d), Color(0x385965));
        canvas.Ellipse(P(o.Position()), 33 * zoom, 16.5f * zoom, light.Fade(.55f), false, zoom);
        Vec2 hologram = P(o.Position(), 79 + std::sin(world.time * 2) * 3);
        canvas.QueueGlow(hologram, 32 * zoom, 40 * zoom, light.Fade(.25f));
        Marker(hologram, light, 12 * zoom);
        WorldText(hologram.x, hologram.y - 28 * zoom, L"ORACLE", 11, light);
    }
    else if (o.kind == PropKind::Ship)
    {
        // The simplified rendering uses the same nose direction and footprint as the model.
        const float wing = o.Width() * .35f;
        for (float side : {-1.f, 1.f})
        {
            Box(o.Position() + Vec2{side * wing, -.27f}, .65f, 2.02f, 17, 26, Color(0xb1bdbf),
                Color(0x354b56), Color(0x263d4a));
            Vec2 engine = P(o.Position() + Vec2{side * wing, -1.32f}, 29);
            canvas.QueueGlow(engine, 40 * zoom, 22 * zoom, Teal.Fade(.5f));
            canvas.Ellipse(engine, 7 * zoom, 5 * zoom, Teal);
            Box(o.Position() + Vec2{side * wing, -.73f}, .12f, .55f, 42, 21, Color(0xf0b15d),
                Color(0x95764a), Color(0x526671));
            canvas.Line(P(o.Position() + Vec2{side * wing, -.5f}, 0),
                        P(o.Position() + Vec2{side * wing, -.5f}, 22), Color(0xa1aaa8), 4 * zoom);
        }
        Box(o.Position() + Vec2{0, -.15f}, 1.48f, 2.17f, 23, 25, Color(0xc0ced1), Color(0x677e8b),
            Color(0x415965));
        const Vec2 nose = P(o.Position() + Vec2{0, o.Depth() * .5f}, 27);
        const Vec2 left = P(o.Position() + Vec2{-.74f, .94f}, 48);
        const Vec2 right = P(o.Position() + Vec2{.74f, .94f}, 48);
        canvas.Triangle(nose, left, right, Color(0xd2d9d5).Fade(objectAlpha));
        canvas.Triangle(nose, right, P(o.Position() + Vec2{.74f, .94f}, 23),
                        Color(0x687e8b).Fade(objectAlpha));
        Box(o.Position() + Vec2{0, .2f}, .95f, 1.21f, 48, 15, Color(0x547d97), Color(0x254764),
            Color(0x1c3d54));
        canvas.Line(P(o.Position() + Vec2{.8f, -.16f}, 40), P(o.Position() + Vec2{.8f, .17f}, 40),
                    Teal.Fade(.8f), 2 * zoom);
    }
    else if (o.kind == PropKind::Citizen)
    {
        auto resident = world.planet.residents.find(o.Id());
        bool moving = resident != world.planet.residents.end() && resident->second.moving;
        Person(s, 2, zoom * .92f, moving, (float)o.variant);
        DrawCitizenIndicators(o);
    }
    else if (o.kind == PropKind::Memory && !world.found[o.variant])
    {
        Vec2 p = P(o.Position(), 19 + std::sin(world.time * 2 + o.variant) * 4);
        canvas.QueueGlow(p, 22 * zoom, 26 * zoom, Gold.Fade(.3f));
        Marker(p, Gold, 4 * zoom);
        canvas.Ellipse(s, 13 * zoom, 6 * zoom, Gold.Fade(.35f), false);
    }
    objectAlpha = 1;
}

void Game::DrawCitizenIndicators(const Prop& prop)
{
    auto resident = world.planet.residents.find(prop.Id());
    if (resident == world.planet.residents.end())
    {
        return;
    }
    const Vec2 foot = P(prop.Position());
    if (resident->second.courier)
    {
        WorldText(foot.x, foot.y - 84 * zoom, L"편지 배달부", 11, Teal);
    }
    if (prop.Id() == world.planet.recovery.engineer)
    {
        WorldText(foot.x, foot.y - 84 * zoom, L"정비공 테오", 11, Teal);
    }
    if (prop.Id() == world.planet.garden.gardener)
    {
        WorldText(foot.x, foot.y - 84 * zoom, L"재배 담당 미라", 11, Teal);
    }
    auto bubble = world.RecoveryBubble(prop.Id());
    if (prop.Id() == world.planet.garden.gardener &&
        world.planet.garden.stage == GardenStage::Installing)
    {
        bubble = L"부품이 왔으니, 다시 길러 볼까요!";
    }
    if (prop.Id() == world.planet.garden.courier &&
        world.planet.garden.stage == GardenStage::Returning && world.planet.garden.workTime > 0)
    {
        bubble = L"미라 씨, 교체 부품을 가져왔어요.";
    }
    if (!bubble.empty() && GameWorld::Distance(prop.Position(), world.PlayerPosition()) < 9)
    {
        const Vec2 anchor = P(prop.Position(), 108);
        const float width = canvas.Measure(bubble, 12) + 20;
        canvas.Rect(anchor.x - width / 2, anchor.y - 5, width, 27, Ink.Fade(.93f));
        CenterText(anchor.x, anchor.y, bubble, 12, White);
    }
    if (resident->second.storyResident && !world.ChapterCleared())
    {
        Marker(P(prop.Position(), 88 + std::sin(world.time * 2) * 4), Gold, 6 * zoom);
    }
}

void Game::WorldScene()
{
    playerOccluded = false;
    staticDrawn.clear();
    if (modelsEnabled && modelRenderer)
    {
        modelRenderer->BeginWorld();
    }
    world.scene.Draw(*this);
    if (modelRenderer)
    {
        modelRenderer->EndWorld();
    }
    if (world.planetIndex != 0)
    {
        DrawNemeaWorld();
    }
    const auto& recovery = world.planet.recovery;
    const auto* pump = world.scene.Find<Prop>(recovery.pump);
    if (pump && pump->IsVisible() && InView(*pump))
    {
        const bool complete = recovery.stage == RecoveryStage::Complete;
        const Vec2 label = P(pump->Position(), pump->h + 40);
        const Vec2 entrance = P(pump->Position() + Vec2{0, PlanetRules::FacilityFrontOffset});
        const Color color = complete ? Teal : Gold;
        canvas.Ellipse(entrance, 28 * zoom, 13 * zoom, color.Fade(.75f), false, 2 * zoom);
        WorldText(label.x, label.y,
                  complete ? L"공동 급수·전력소 · 가동 중" : L"공동 급수·전력소 · 수리 필요", 12,
                  color);
        if (complete)
        {
            for (int i = 0; i < 7; ++i)
            {
                const float fall = std::fmod(world.time * 1.3f + i / 7.f, 1.f);
                const Vec2 drop = P(pump->Position() + Vec2{0, 1.75f}, 18 + 29 * (1 - fall));
                canvas.Line(drop, drop + Vec2{0, 5 * zoom}, Teal.Fade(.9f), 2 * zoom);
            }
        }
        else if (recovery.stage == RecoveryStage::Repairing)
        {
            const float width = 64 * zoom;
            canvas.Rect(label.x - width / 2, label.y + 17 * zoom, width, 5 * zoom, Ink);
            canvas.Rect(label.x - width / 2, label.y + 17 * zoom,
                        width * Clamp(recovery.interactionTime / 10, 0, 1), 5 * zoom, Gold);
        }
    }
    const auto& garden = world.planet.garden;
    const auto* bed = world.scene.Find<Prop>(garden.bed);
    if (bed && bed->IsVisible() && InView(*bed))
    {
        const bool growing = garden.stage == GardenStage::Complete;
        const Vec2 label = P(bed->Position(), bed->h + 42);
        WorldText(label.x, label.y,
                  growing ? L"정원 관개 시설 · 가동 중" : L"정원 관개 시설 · 교체 부품 필요", 12,
                  growing ? Teal : Gold);
        if (growing)
        {
            const float trays[] = {-1.74f, -.60f, .60f, 1.74f};
            for (int i = 0; i < 4; ++i)
            {
                const Vec2 stem = P(bed->Position() + Vec2{trays[i], 1.10f}, 35);
                const Vec2 leaf = stem + Vec2{std::sin(world.time * 2 + i) * 2, -22 * zoom};
                canvas.Line(stem, leaf, Teal, 2 * zoom);
                canvas.Ellipse(leaf, 5 * zoom, 3 * zoom, Color(0xa8c98c));
            }
        }
        else if (garden.stage == GardenStage::Installing)
        {
            canvas.Rect(label.x - 32 * zoom, label.y + 17 * zoom, 64 * zoom, 5 * zoom, Ink);
            canvas.Rect(label.x - 32 * zoom, label.y + 17 * zoom,
                        64 * zoom * Clamp(garden.workTime / 8, 0, 1), 5 * zoom, Teal);
        }
    }
    const auto& harbor = world.planet.harbor;
    const auto* terminal = world.scene.Find<Prop>(harbor.terminal);
    if (terminal && terminal->IsVisible() && InView(*terminal))
    {
        const Vec2 label = P(terminal->Position(), terminal->h + 49);
        WorldText(label.x, label.y,
                  harbor.complete ? L"흑항 화물 전송소 · 정비소 운영 중"
                                  : L"흑항 화물 전송소 · 복구 대기",
                  12, harbor.complete ? Teal : Gold);
    }
    const auto* parts = world.scene.Find(garden.parts);
    if (parts && parts->IsVisible() && InView(*parts))
    {
        Marker(P(parts->Position(), 55), Teal, 5 * zoom);
        WorldText(P(parts->Position()).x, P(parts->Position(), 81).y, L"정원 교체 부품 · E 회수",
                  12, Teal);
    }
    DrawFeedback();
    DrawOccludedPlayer();
    DrawAimGuide();
}
