#include "stdafx.h"
#include "Game.h"
#include "RenderStats.h"
#include <cmath>
#include <algorithm>
#include <cwctype>
#include <stdexcept>

namespace
{
    const Color Ink(0x08151c), White(0xe9eee6), Muted(0x879b9f), Teal(0x70d7c7), Gold(0xe8bd7b);

    float Clamp(float x, float lo, float hi)
    {
        return (std::max)(lo, (std::min)(hi, x));
    }

    constexpr float FullMapX = 229, FullMapY = 240, FullMapWidth = 968, FullMapHeight = 418;

    struct MapLayout
    {
        Vec2 projectedCenter, panelCenter;
        float scale;

        Vec2 Point(Vec2 grid) const
        {
            return panelCenter + (GameWorld::Project(grid) - projectedCenter) * scale;
        }

        Vec2 GridAt(Vec2 pixel) const
        {
            return GameWorld::Unproject(projectedCenter + (pixel - panelCenter) * (1.f / scale));
        }
    };

    MapLayout LayoutMap(const std::vector<District>& districts, float x, float y, float w,
                        float h, float margin)
    {
        Vec2 minimum = {1e9f, 1e9f}, maximum = {-1e9f, -1e9f};
        for (const auto& district : districts)
        {
            const auto lower = GameWorld::Project({district.x0 - .5f, district.y0 - .5f});
            const auto upper = GameWorld::Project({district.x1 + .5f, district.y1 + .5f});
            const auto left = GameWorld::Project({district.x0 - .5f, district.y1 + .5f});
            const auto right = GameWorld::Project({district.x1 + .5f, district.y0 - .5f});
            minimum.x = (std::min)(minimum.x, left.x);
            minimum.y = (std::min)(minimum.y, lower.y);
            maximum.x = (std::max)(maximum.x, right.x);
            maximum.y = (std::max)(maximum.y, upper.y);
        }
        const float scale = (std::min)((w - margin * 2) / (maximum.x - minimum.x),
                                       (h - margin * 2) / (maximum.y - minimum.y));
        return {(minimum + maximum) * .5f, {x + w * .5f, y + h * .5f}, scale};
    }

    unsigned Hash(int x, int y)
    {
        unsigned v = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u;
        v ^= v >> 13;
        return v * 1274126177u;
    }
} // namespace

Game::Game(Renderer& r) : renderer(r)
{
    sky = renderer.LoadTexture("Resources/Textures/elysium_sky.png");
    portraits = renderer.LoadTexture("Resources/Textures/crew_portraits.png");
    const SpriteFrameGeometry heroGeometry{396, 267, 455};
    const bool spriteReady =
        protagonist.Load(renderer, "Resources/Textures/protagonist_idle_aseprite.png", 1, 1,
                         heroGeometry) &&
        protagonistWalk.Load(renderer, "Resources/Textures/protagonist_walk_aseprite.png", 8, 4,
                             heroGeometry);
    if (!sky || !portraits || !spriteReady || !canvas.Ready())
    {
        throw std::runtime_error("Required art texture or Canvas is missing");
    }
    for (GLuint texture : {sky, portraits})
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    SnapCamera();
    // Completed LowPoly art is the default presentation; F8 keeps the legacy fallback available.
    ToggleModels();
}

void Game::SnapCamera()
{
    camera = GameWorld::Project(world.PlayerPosition()) + Vec2{65, -30};
}

Vec2 Game::P(Vec2 grid, float z) const
{
    Vec2 s = (GameWorld::Project(grid) - camera) * zoom;
    return {720 + s.x, 450 + s.y - z * zoom};
}

void Game::ClearInput()
{
    for (bool& k : keys)
    {
        k = false;
    }
    for (bool& k : arrows)
    {
        k = false;
    }
    running = false;
    world.walking = false;
    mouseHeld = false;
    shotPressed = false;
    world.firing = false;
}

void Game::Tick(float dt)
{
    dt = Clamp(dt, 0, .05f);
    Vec2 input = {float((keys['d'] || arrows[3]) - (keys['a'] || arrows[2])),
                  float((keys['s'] || arrows[1]) - (keys['w'] || arrows[0]))};
    world.Move(input, dt, running);
    zoom += (desiredZoom - zoom) * (1 - std::exp(-dt * 8));
    if (world.view != View::Title)
    {
        Vec2 target = GameWorld::Project(world.PlayerPosition()) + Vec2{65, -30};
        camera = camera + (target - camera) * (1 - std::exp(-dt * 5));
        if (world.view == View::Explore)
        {
            arrival += dt;
        }
    }
    Vec2 aimDirection = mouse - P(world.PlayerPosition(), 24);
    float aimLength = GameWorld::Distance(aimDirection, {});
    if (aimLength > 1 && mouseInside && world.view == View::Explore)
    {
        world.aim = aimDirection * (1 / aimLength);
        world.facing = world.aim;
    }
    world.firing = (mouseHeld || shotPressed) && mouseInside && world.view == View::Explore &&
                   !(mouse.x > 1180 && mouse.y < 226);
    shotPressed = false;
    UpdateCharacterModels();
    world.Update(dt);
    if (modelsEnabled)
    {
        UpdateModelBindings();
        const auto& recovery = world.planet.recovery;
        if (recovery.stage == RecoveryStage::HandingOver ||
            recovery.stage == RecoveryStage::BriefingEngineer ||
            recovery.stage == RecoveryStage::Repairing)
        {
            const ActorId worker = recovery.stage == RecoveryStage::HandingOver
                                       ? recovery.courier : recovery.engineer;
            const ActorId target = recovery.stage == RecoveryStage::Repairing
                                       ? recovery.pump : recovery.recipient;
            const auto* subject = world.scene.Find(worker);
            const auto* partner = world.scene.Find(target);
            if (subject && partner)
            {
                for (const auto& pair : {std::make_pair(worker, target),
                                         std::make_pair(target, worker)})
                {
                    const auto attachment = modelAttachments.find(pair.first);
                    if (attachment != modelAttachments.end() && pair.first != recovery.pump)
                    {
                        auto* model = world.scene.Find<ModelActor>(attachment->second);
                        const Vec2 delta = world.scene.Find(pair.second)->Position() -
                                           world.scene.Find(pair.first)->Position();
                        if (model)
                        {
                            model->yaw = std::atan2(delta.x, delta.y);
                        }
                    }
                }
            }
        }
    }
    if (world.view != View::Explore)
    {
        ClearInput();
    }
    if (lastDialogueSize != world.dialogue.size())
    {
        typing = 0;
        lastDialogueSize = world.dialogue.size();
    }
    if (world.view == View::Dialogue)
    {
        typing += dt * 42;
    }
}

void Game::Key(unsigned char key, bool down)
{
    key = (unsigned char)std::tolower(key);
    keys[key] = down;
    if (!down)
    {
        return;
    }
    if (world.view == View::Title)
    {
        if (key == 13 || key == ' ')
        {
            world.Start();
            arrival = 0;
        }
        if (key == 27)
        {
            exitRequested = true;
        }
        return;
    }
    if (world.view == View::Ending)
    {
        if (key == 13)
        {
            world = GameWorld();
            SnapCamera();
            arrival = 0;
            ClearInput();
        }
        return;
    }
    if (world.view == View::Defeat)
    {
        if (key == 'r' || key == 'n')
        {
            uint32_t seed = key == 'r' ? world.mapSeed : 0;
            world = GameWorld(seed);
            world.Start();
            SnapCamera();
            arrival = 0;
            ClearInput();
        }
        else if (key == 27)
        {
            exitRequested = true;
        }
        return;
    }
    if (world.view == View::Dialogue)
    {
        if (world.choicePending && world.dialogue.empty())
        {
            if (key == '1' || key == '2')
            {
                world.Choose(key - '1');
            }
        }
        else if (key == 'e' || key == ' ' || key == 13)
        {
            if (!world.dialogue.empty() && typing < world.dialogue.front().text.size())
            {
                typing = (float)world.dialogue.front().text.size();
            }
            else
            {
                world.Advance();
            }
        }
        return;
    }
    if (key == 27)
    {
        world.view = world.view == View::Explore ? View::Pause : View::Explore;
        ClearInput();
        return;
    }
    if (key == 'm')
    {
        world.view = world.view == View::Map ? View::Explore : View::Map;
        ClearInput();
        return;
    }
    if (key == 'j')
    {
        world.view = world.view == View::Journal ? View::Explore : View::Journal;
        ClearInput();
        return;
    }
    if (key == 9 && world.view != View::Pause)
    {
        world.planet.gardenSelected = !world.planet.gardenSelected;
        ClearInput();
        return;
    }
    if (world.view == View::Pause)
    {
        if (key == 13)
        {
            world.view = View::Explore;
        }
        if (key == 't')
        {
            world.view = View::Title;
            ClearInput();
        }
        return;
    }
    if (key == 'e')
    {
        world.Interact();
        ClearInput();
    }
    if (key == 'q')
    {
        world.Scan();
    }
}

void Game::Arrow(SpecialKey key, bool down)
{
    if (down && key == SpecialKey::ToggleModels)
    {
        ClearInput();
        ToggleModels();
        return;
    }
    if (down && key == SpecialKey::ReloadModels)
    {
        ClearInput();
        ReloadModels();
        return;
    }
    if (key == SpecialKey::Up)
    {
        arrows[0] = down;
    }
    if (key == SpecialKey::Down)
    {
        arrows[1] = down;
    }
    if (key == SpecialKey::Left)
    {
        arrows[2] = down;
    }
    if (key == SpecialKey::Right)
    {
        arrows[3] = down;
    }
}

void Game::Wheel(int direction)
{
    if (world.view == View::Explore)
    {
        desiredZoom = Clamp(desiredZoom + direction * .10f, .72f, 1.45f);
    }
}

void Game::Click(float x, float y)
{
    if (world.view == View::Title && x >= 100 && x <= 445 && y >= 581 && y <= 648)
    {
        world.Start();
        arrival = 0;
    }
    else if (world.view == View::Dialogue)
    {
        if (world.choicePending && world.dialogue.empty())
        {
            if (x > 120 && x < 1320 && y >= 699 && y < 755)
            {
                world.Choose(0);
            }
            if (x > 120 && x < 1320 && y >= 765 && y < 821)
            {
                world.Choose(1);
            }
        }
        else
        {
            Key('e', true);
        }
    }
    else if (world.view == View::Map && world.CanFastTravel())
    {
        const auto layout =
            LayoutMap(world.districts, FullMapX, FullMapY, FullMapWidth, FullMapHeight, 28);
        const int village = world.VillageAt(layout.GridAt({x, y}));
        if (world.TravelToVillage(village))
        {
            ClearInput();
            UpdateCharacterModels(true);
            SnapCamera();
        }
    }
    else if (world.view == View::Explore && x > 1180 && y < 226)
    {
        Key('m', true);
    }
}

void Game::Pointer(float x, float y)
{
    mouse = {x, y};
    const auto view = renderer.View();
    mouseInside = x >= view.origin.x && x <= view.origin.x + view.width && y >= view.origin.y &&
                  y <= view.origin.y + view.height;
    if (!mouseInside)
    {
        mouseHeld = false;
        shotPressed = false;
        world.firing = false;
    }
}

void Game::MouseButton(float x, float y, bool down)
{
    Pointer(x, y);
    if (!down || !mouseInside)
    {
        mouseHeld = false;
        world.firing = false;
        return;
    }
    if (world.view == View::Explore && !(x > 1180 && y < 226))
    {
        mouseHeld = true;
        shotPressed = true;
        return;
    }
    // UI clicks are consumed; entering exploration requires a fresh press to shoot.
    ClearInput();
    Click(x, y);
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
    if (tile != 2 && tile != 6 && hash % 3 == 0)
    {
        canvas.Line(P(p + Vec2{-.32f, -.32f}), P(p + Vec2{.30f, -.32f}), Color(0x71858a, .25f),
                    .6f * zoom);
        canvas.Line(P(p + Vec2{.30f, -.32f}), P(p + Vec2{.30f, .3f}), Color(0x172c33, .6f),
                    .7f * zoom);
    }
    if (tile != 2 && tile != 6 && hash % 7 == 0)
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
    Color edge = world.quest >= 3 ? Gold.Fade(.65f) : Teal.Fade(.40f);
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
             world.quest >= 3 ? Color(0xe3b373, .9f) : Color(0x7aafa8, .65f));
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
        CenterText(sign.x, sign.y, L"A R C H I V E", (int)(10 * zoom), Teal.Fade(objectAlpha));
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
    canvas.Ellipse(v(1, 0), 17 * scale, 6 * scale, Color(0x031419, .4f));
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

void Game::Portrait(float x, float y, float w, float h, int kind)
{
    if (kind > 2)
    {
        canvas.Rect(x, y, w, h, Color(0x152f39));
        Vec2 p = {x + w / 2, y + h * .46f};
        canvas.Glow(p, w * .45f, h * .4f, Teal.Fade(.2f));
        canvas.Ellipse(p, w * .32f, h * .18f, Teal.Fade(.55f), false);
        Marker(p, Teal, w * .16f);
        CenterText(p.x, y + h * .78f, L"SIGNAL", 10, Teal);
        return;
    }
    // Atlas thirds match the female wanderer, captain, and colony resident.
    float u0 = kind / 3.f + .01f, u1 = (kind + 1) / 3.f - .01f;
    float bottom = h / w < 1.3f ? .22f : 0;
    canvas.TextureRegion(portraits, x, y, w, h, u0, bottom, u1, 1);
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
    if ((o.kind == PropKind::Habitat || o.kind == PropKind::Archive) &&
        GameWorld::Project(o.Position()).y > GameWorld::Project(world.PlayerPosition()).y)
    {
        Vec2 player = P(world.PlayerPosition(), 35);
        if (std::abs(player.x - s.x) < (o.Width() + o.Depth()) * 23 * zoom &&
            player.y > s.y - (o.h + 50) * zoom && player.y < s.y + 20 * zoom)
        {
            objectAlpha = .35f;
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
        Box(o.Position(), o.Width() * .62f, o.Depth() * .65f, o.h * .7f, o.h * .3f,
            Color(0x889187), Color(0x636f67), Color(0x48554e));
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
        Color light = world.bossDefeated ? Teal : Color(0xf17d7c);
        Box(o.Position(), o.Width(), o.Depth(), 0, 8, Color(0x58717c), Color(0x324f5b),
            Color(0x203b48));
        Box(o.Position(), .55f, .55f, 8, 38, Color(0x789291), Color(0x324f5b), Color(0x203b48));
        Box(o.Position(), .8f, .8f, 46, 8, Color(0xadc6bb), Color(0x54767d), Color(0x385965));
        canvas.Ellipse(P(o.Position()), 33 * zoom, 16.5f * zoom, light.Fade(.55f), false, zoom);
        Vec2 hologram = P(o.Position(), 79 + std::sin(world.time * 2) * 3);
        canvas.QueueGlow(hologram, 32 * zoom, 40 * zoom, light.Fade(.25f));
        Marker(hologram, light, 12 * zoom);
        CenterText(hologram.x, hologram.y - 28 * zoom, L"ORACLE", 11, light);
    }
    else if (o.kind == PropKind::Ship)
    {
        // Angled hull, inset canopy, paired engine nacelles and landing struts.
        for (float side : {-1.f, 1.f})
        {
            Box(o.Position() + Vec2{-.2f, side * .9f}, 1.7f, .48f, 11, 22, Color(0x727d80),
                Color(0x354b56), Color(0x263d4a));
            Vec2 engine = P(o.Position() + Vec2{-.95f, side * .9f}, 24);
            canvas.QueueGlow(engine, 40 * zoom, 22 * zoom, Teal.Fade(.5f));
            canvas.Ellipse(engine, 7 * zoom, 5 * zoom, Teal);
            canvas.Line(P(o.Position() + Vec2{.4f, side * .8f}, 0),
                        P(o.Position() + Vec2{.4f, side * .8f}, 24), Color(0xa1aaa8), 4 * zoom);
        }
        Box(o.Position(), 2.5f, 1.3f, 25, 28, Color(0x8c9796), Color(0x526771), Color(0x314955));
        Vec2 a = P(o.Position() + Vec2{1.9f, 0}, 31), b = P(o.Position() + Vec2{.5f, -.67f}, 53),
             d = P(o.Position() + Vec2{.5f, .67f}, 53);
        canvas.Triangle(a, b, d, Color(0x9ea8a2));
        canvas.Triangle(a, d, P(o.Position() + Vec2{.5f, .67f}, 25), Color(0x566d76));
        Box(o.Position() + Vec2{.18f, 0}, 1.05f, .8f, 53, 18, Color(0x739d9e), Color(0x315867),
            Color(0x1c404f));
        canvas.Line(P(o.Position() + Vec2{-.25f, .41f}, 68), P(o.Position() + Vec2{.55f, .41f}, 68),
                    Teal.Fade(.8f), 2 * zoom);
        canvas.Line(P(o.Position() + Vec2{-.8f, .7f}, 43), P(o.Position() + Vec2{-.2f, .7f}, 43),
                    Gold, 3 * zoom);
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
        CenterText(foot.x, foot.y - 84 * zoom, L"편지 배달부", 11, Teal);
    }
    if (prop.Id() == world.planet.recovery.engineer)
    {
        CenterText(foot.x, foot.y - 84 * zoom, L"정비공 테오", 11, Teal);
    }
    if (prop.Id() == world.planet.garden.gardener)
    {
        CenterText(foot.x, foot.y - 84 * zoom, L"재배 담당 미라", 11, Teal);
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
    if (resident->second.storyResident && world.quest < 3)
    {
        Marker(P(prop.Position(), 88 + std::sin(world.time * 2) * 4), Gold, 6 * zoom);
    }
}

void Game::WorldScene()
{
    world.scene.Draw(*this);
    const auto& recovery = world.planet.recovery;
    const auto* pump = world.scene.Find(recovery.pump);
    if (pump && pump->IsVisible() && InView(*pump))
    {
        const bool complete = recovery.stage == RecoveryStage::Complete;
        const Vec2 foot = P(pump->Position());
        const Color color = complete ? Teal : Gold;
        canvas.Ellipse(foot, 28 * zoom, 13 * zoom, color.Fade(.75f), false, 2 * zoom);
        CenterText(foot.x, foot.y - 78 * zoom, complete ? L"공동 급수대 · 가동 중"
                                                     : L"공동 급수대 · 수리 필요", 12, color);
        if (complete)
        {
            for (int i = 0; i < 7; ++i)
            {
                const float fall = std::fmod(world.time * 1.3f + i / 7.f, 1.f);
                const Vec2 drop = P(pump->Position() + Vec2{.5f, .4f}, 35 * (1 - fall));
                canvas.Line(drop, drop + Vec2{0, 5 * zoom}, Teal.Fade(.9f), 2 * zoom);
            }
        }
        else if (recovery.stage == RecoveryStage::Repairing)
        {
            const float width = 64 * zoom;
            canvas.Rect(foot.x - width / 2, foot.y - 61 * zoom, width, 5 * zoom, Ink);
            canvas.Rect(foot.x - width / 2, foot.y - 61 * zoom,
                        width * Clamp(recovery.interactionTime / 10, 0, 1), 5 * zoom, Gold);
        }
    }
    const auto& garden = world.planet.garden;
    const auto* bed = world.scene.Find(garden.bed);
    if (bed && bed->IsVisible() && InView(*bed))
    {
        const bool growing = garden.stage == GardenStage::Complete;
        const Vec2 foot = P(bed->Position());
        CenterText(foot.x, foot.y - 73 * zoom, growing ? L"정원 재배대 · 가동 중"
                                                     : L"정원 재배대 · 교체 부품 필요",
                   12, growing ? Teal : Gold);
        if (growing)
        {
            for (int i = 0; i < 5; ++i)
            {
                const Vec2 stem = P(bed->Position() + Vec2{-.4f + i * .2f, 0}, 22);
                const Vec2 leaf = stem + Vec2{std::sin(world.time * 2 + i) * 2, -22 * zoom};
                canvas.Line(stem, leaf, Teal, 2 * zoom);
                canvas.Ellipse(leaf, 5 * zoom, 3 * zoom, Color(0xa8c98c));
            }
        }
        else if (garden.stage == GardenStage::Installing)
        {
            canvas.Rect(foot.x - 32 * zoom, foot.y - 54 * zoom, 64 * zoom, 5 * zoom, Ink);
            canvas.Rect(foot.x - 32 * zoom, foot.y - 54 * zoom,
                        64 * zoom * Clamp(garden.workTime / 8, 0, 1), 5 * zoom, Teal);
        }
    }
    const auto* parts = world.scene.Find(garden.parts);
    if (parts && parts->IsVisible() && InView(*parts))
    {
        Marker(P(parts->Position(), 55), Teal, 5 * zoom);
        CenterText(P(parts->Position()).x, P(parts->Position(), 81).y,
                   L"정원 교체 부품 · E 회수", 12, Teal);
    }
    DrawAimGuide();
}

void Game::Panel(float x, float y, float w, float h, float alpha)
{
    canvas.Rect(x, y, w, h, Ink.Fade(alpha));
    canvas.Line({x, y}, {x + w, y}, Color(0x91b4b5, .25f));
    canvas.Line({x, y + h}, {x + w, y + h}, Color(0x91b4b5, .15f));
    canvas.Line({x, y}, {x, y + 12}, Gold.Fade(.7f));
    canvas.Line({x, y}, {x + 12, y}, Gold.Fade(.7f));
    canvas.Line({x + w, y + h}, {x + w, y + h - 12}, Gold.Fade(.4f));
}

void Game::Marker(Vec2 p, Color c, float size)
{
    canvas.Quad(p + Vec2{0, -size}, p + Vec2{size, 0}, p + Vec2{0, size}, p + Vec2{-size, 0}, c);
    canvas.Quad(p + Vec2{0, -size * .48f}, p + Vec2{size * .48f, 0}, p + Vec2{0, size * .48f},
                p + Vec2{-size * .48f, 0}, Ink);
}

void Game::CenterText(float x, float y, const std::wstring& text, int size, Color c, bool bold)
{
    canvas.Text(x - canvas.Measure(text, size, bold) / 2, y, text, size, c, bold);
}

void Game::Keycap(float x, float y, const std::wstring& key, bool active)
{
    canvas.Rect(x, y, 28, 27, Color(active ? 0x365b5f : 0x1b3039, .95f));
    canvas.Line({x, y + 26}, {x + 28, y + 26}, active ? Teal : Muted.Fade(.6f));
    CenterText(x + 14, y + 3, key, 14, White);
}

void Game::Paragraph(float x, float y, const std::wstring& text, float width, int size, Color color,
                     float lineHeight)
{
    // Wrap at word boundaries; explicit newlines are honored for journal paragraphs.
    std::wstring line, word;
    auto append = [&]()
    {
        if (word.empty())
        {
            return;
        }
        if (!line.empty() && canvas.Measure(line + word, size) > width)
        {
            canvas.Text(x, y, line, size, color);
            y += lineHeight;
            line.clear();
        }
        line += word;
        word.clear();
    };
    for (wchar_t ch : text)
    {
        if (ch == L'\n')
        {
            append();
            canvas.Text(x, y, line, size, color);
            y += lineHeight;
            line.clear();
        }
        else
        {
            word += ch;
            if (ch == L' ')
            {
                append();
            }
        }
    }
    append();
    if (!line.empty())
    {
        canvas.Text(x, y, line, size, color);
    }
}

void Game::Map(float x, float y, float w, float h, bool full)
{
    const auto layout = LayoutMap(world.districts, x, y, w, h, full ? 28.f : 7.f);
    auto point = [&](Vec2 grid) { return layout.Point(grid); };
    const bool travel = full && world.CanFastTravel();
    const int hovered = travel && mouseInside ? world.VillageAt(layout.GridAt(mouse)) : -1;
    for (const auto& district : world.districts)
    {
        int tile = district.kind;
        Color color(tile == 6   ? 0x273c35
                    : tile == 2 ? 0x46665b
                    : tile == 5 ? 0x677571
                    : tile == 3 ? 0x665054
                                : 0x42565e,
                    .9f);
        if (district.kind == hovered && world.HasVisitedVillage(hovered))
        {
            color = Teal.Fade(.43f);
        }
        canvas.Quad(point({district.x0 - .5f, district.y0 - .5f}),
                    point({district.x1 + .5f, district.y0 - .5f}),
                    point({district.x1 + .5f, district.y1 + .5f}),
                    point({district.x0 - .5f, district.y1 + .5f}), color);
    }
    for (int i = 0; i < 3; ++i)
    {
        Marker(point(world.RelayPosition(i)), world.restored[i] ? Teal : Gold, full ? 7.f : 3.f);
    }
    for (int i = 0; i < 3; ++i)
    {
        if (!world.found[i])
        {
            canvas.Ellipse(point(world.MemoryPosition(i)), full ? 3.f : 1.5f, full ? 3.f : 1.5f,
                           White.Fade(.6f));
        }
    }
    Marker(point(world.CorePosition()), world.bossDefeated ? Teal : Color(0xf17d7c),
           full ? 9.f : 4.f);
    if (world.planet.recovery.stage != RecoveryStage::Complete)
    {
        Marker(point(world.RecoveryObjective()), Teal, full ? 6.f : 3.f);
    }
    if (world.planet.garden.stage != GardenStage::Complete)
    {
        Marker(point(world.GardenObjective()), Color(0xa8c98c), full ? 6.f : 3.f);
    }
    for (const auto& enemy : world.scene.Actors<Enemy>())
    {
        canvas.Ellipse(point(enemy.Position()), full ? 3.f : 1.5f, full ? 3.f : 1.5f,
                       Color(0xf17d7c));
    }
    canvas.Ellipse(point(world.CaptainPosition()), full ? 4.f : 2.f, full ? 4.f : 2.f, Gold);
    Vec2 p = point(world.PlayerPosition());
    canvas.Glow(p, full ? 21.f : 9.f, full ? 21.f : 9.f, Teal.Fade(.5f));
    canvas.Triangle(p + Vec2{0, -6}, p + Vec2{4, 4}, p + Vec2{-4, 4}, White);
    if (full)
    {
        for (const auto& village : world.planet.villages)
        {
            int population = 0;
            for (const auto& entry : world.planet.residents)
            {
                population += entry.second.village == village.id;
            }
            const Vec2 center = point(village.center);
            const bool visited = world.HasVisitedVillage(village.id);
            if (travel && visited)
            {
                const Vec2 icon = center + Vec2{0, -14};
                canvas.Ellipse(icon, 7, 7, Ink);
                Marker(icon, village.id == hovered ? White : Teal, 4);
            }
            Vec2 v = point(village.center + Vec2{0, 13});
            CenterText(v.x, v.y,
                       world.monitoring.villages[village.id].name + L" · " +
                           (visited ? std::to_wstring(population) + L"명" : L"미방문"),
                       12, visited ? White : Muted);
        }
        CenterText(x + w * .5f, y + h + 12,
                   L"이웃 마을 중심 간 도보 약 30초 · 편지는 배달부가 도착한 뒤 전달됩니다.", 12,
                   Gold);
    }
}

void Game::HUD()
{
    // Sparse typography at the edges leaves the center of the world unobstructed.
    canvas.Text(42, 31, L"S T A R   D R I F T E R", 15, White, true);
    canvas.Text(42, 61, L"CHAPTER 01   /   아직 꺼지지 않은 별", 12, Gold);
    canvas.Line({42, 88}, {292, 88}, Gold.Fade(.32f));
    canvas.Text(41, 100, L"ELYSIUM", 34, White, true);
    canvas.Text(43, 146, world.Region() + L"  ·  통제된 행성", 14, Muted);
    Panel(42, 193, 306, 107, .8f);
    Marker({61, 216}, Gold, 4);
    canvas.Text(75, 205, L"현재의 여정", 12, Gold);
    Paragraph(60, 232, world.ObjectiveText(), 270, 16, White, 26);
    canvas.Text(60, 274, L"J  항해 일지    ·    M  행성 지도", 11, Muted);
    Panel(42, 473, 306, 150, .8f);
    canvas.Text(60, 484, L"TAB 의뢰 전환  /  주거구역 · 정원", 12, Teal);
    Paragraph(60, 512, world.ProjectText(), 270, 14, White, 23);
    Paragraph(60, 560, world.ProjectHint(), 270, 12, Muted, 20);
    Panel(1190, 34, 207, 187, .82f);
    canvas.Text(1205, 43, L"S E C T O R   0 7", 11, Muted);
    canvas.Text(1363, 42, L"M", 12, Gold);
    Map(1199, 69, 187, 119, false);
    canvas.Line({1205, 192}, {1382, 192}, Muted.Fade(.2f));
    canvas.Text(1205, 199, L"신호 연결  " + std::to_wstring(world.RestoredCount()) + L" / 3", 11,
                Teal);
    // Quest marker stays within the safe gameplay area when its destination is off screen.
    Vec2 target = P(world.Objective(), 92), screen = target;
    screen.x = Clamp(screen.x, 385, 1135);
    screen.y = Clamp(screen.y, 165, 714);
    if (GameWorld::Distance(world.PlayerPosition(), world.Objective()) > 2)
    {
        canvas.Glow(screen, 22, 22, Gold.Fade(.15f));
        Marker(screen, Gold, 7);
        int distance = (int)(GameWorld::Distance(world.PlayerPosition(), world.Objective()) * 10);
        CenterText(screen.x, screen.y + 13, std::to_wstring(distance) + L" m", 12, Gold);
        if (GameWorld::Distance(screen, target) > 10)
        {
            Vec2 d = target - screen;
            float len = GameWorld::Distance(d, {});
            d = d * (1 / len);
            canvas.Line(screen + d * 15, screen + d * 23, Gold, 1.5f);
        }
    }
    // Crew cards: protagonist and one captain, matching the reduced design scope.
    Panel(42, 788, 246, 73, .85f);
    Portrait(54, 801, 43, 49, 0);
    canvas.Text(109, 796, L"개척자  Lv." + std::to_wstring(world.stats.level), 16, White, true);
    canvas.Text(109, 819,
                L"HP " + std::to_wstring((int)world.stats.health) + L" / " +
                    std::to_wstring((int)world.stats.MaxHealth()),
                11, Teal);
    canvas.Rect(109, 844, 162, 5, Color(0x293d45));
    canvas.Rect(109, 844, 162 * world.stats.health / world.stats.MaxHealth(), 5,
                world.stats.health < world.stats.MaxHealth() * .3f ? Color(0xf17d7c) : Teal);
    Panel(298, 788, 212, 73, .85f);
    Portrait(310, 801, 43, 49, 1);
    canvas.Text(365, 800, L"카엘", 17, White, true);
    canvas.Text(365, 829, L"노마드의 선장", 11, Gold);
    Panel(584, 794, 268, 66, .88f);
    Keycap(601, 814, L"Q", world.scanCooldown <= 0);
    canvas.Text(640, 804, L"공명 탐지", 14, White);
    canvas.Text(640, 829,
                world.scanCooldown <= 0 ? L"주변의 기억과 신호를 찾습니다" : L"재충전 중…", 11,
                Muted);
    canvas.Rect(600, 853, 233, 2, Color(0x344c53));
    canvas.Rect(600, 853, 233 * (1 - world.scanCooldown / 5), 2, Teal);
    canvas.Text(1070, 804, L"WASD  이동   /   SHIFT  달리기", 12, White.Fade(.85f));
    canvas.Text(1000, 829, L"좌클릭  사격   /   휠  확대   /   ESC  일시정지", 11, Muted);
    if (world.nearby != InvalidActor && world.view == View::Explore)
    {
        const auto label = world.NearbyText();
        float width = canvas.Measure(label, 15) + 66;
        Panel(720 - width / 2, 709, width, 43, .92f);
        Keycap(731 - width / 2, 717, L"E", true);
        canvas.Text(769 - width / 2, 719, label, 15, White);
    }
    if (world.toastTime > 0 && world.view == View::Explore)
    {
        float a = Clamp(world.toastTime, 0, 1);
        float width = canvas.Measure(world.toast, 13) + 40;
        canvas.Rect(720 - width / 2, 89, width, 37, Ink.Fade(.86f * a));
        CenterText(720, 98, world.toast, 13, White.Fade(a));
    }
    if (arrival < 4.8f && world.view == View::Explore)
    {
        float a = Clamp(arrival * 1.5f, 0, 1) * Clamp(4.8f - arrival, 0, 1);
        CenterText(720, 190, L"E L Y S I U M", 27, White.Fade(a));
        CenterText(720, 231, L"아직 꺼지지 않은 별", 14, Gold.Fade(a));
    }
}

void Game::Dialogue()
{
    canvas.Fill(Ink.Fade(.20f));
    Panel(80, 620, 1280, 237, .97f);
    if (world.dialogue.empty() && world.choicePending)
    {
        canvas.Text(115, 637, L"이 도시의 내일을 여는 방법", 21, White, true);
        canvas.Text(115, 673,
                    L"어떤 선택도 남은 문제를 없애지는 못합니다. 결정권은 주민에게 돌아갑니다.", 13,
                    Muted);
        for (int i = 0; i < 2; ++i)
        {
            float y = 699 + i * 66.f;
            canvas.Rect(114, y, 1212, 55, Color(i == 0 ? 0x25413f : 0x273a41));
            Keycap(130, y + 14, std::to_wstring(i + 1), true);
            canvas.Text(176, y + 15,
                        i == 0 ? L"지금 문을 열고, 주민 의회에 도시의 결정권을 돌려준다."
                               : L"생명 유지 장치를 지키며, 주민 투표로 구역을 하나씩 개방한다.",
                        18, White);
        }
        return;
    }
    if (world.dialogue.empty())
    {
        return;
    }
    const auto& line = world.dialogue.front();
    int kind = line.speaker.find(L"카엘") != std::wstring::npos ? 1
               : (line.speaker.find(L"세라") != std::wstring::npos ||
                  line.speaker.find(L"주민") != std::wstring::npos)
                   ? 2
                   : (line.speaker.find(L"개척자") != std::wstring::npos ? 0 : 3);
    Portrait(101, 641, 123, 189, kind);
    canvas.Text(253, 645, line.speaker, 18, Gold, true);
    canvas.Line({254, 678}, {1315, 678}, Muted.Fade(.2f));
    auto visible = line.text.substr(0, (size_t)typing);
    Paragraph(253, 703, visible, 1045, 23, White, 38);
    canvas.Text(1130, 818, L"E / SPACE   계속", 12, Muted);
}

void Game::Journal()
{
    canvas.Fill(Ink.Fade(.75f));
    Panel(230, 106, 980, 685, .97f);
    canvas.Text(275, 137, L"J O U R N A L   /   항해 일지", 16, Gold);
    canvas.Text(274, 180, L"아직 꺼지지 않은 별", 32, White, true);
    canvas.Text(275, 235, world.ProjectText(), 18, Teal);
    const auto& history = world.ProjectHistory();
    const size_t first = history.size() > 3 ? history.size() - 3 : 0;
    for (size_t i = first; i < history.size(); ++i)
    {
        canvas.Text(275, 273 + float(i - first) * 24, history[i], 13, Muted);
    }
    canvas.Line({276, 349}, {1160, 349}, Muted.Fade(.25f));
    canvas.Text(275, 374, L"현재 목표", 13, Gold);
    canvas.Text(275, 403, world.ObjectiveText(), 21, White);
    canvas.Text(275, 474, L"기억의 잔향   " + std::to_wstring(world.MemoryCount()) + L" / 3", 14,
                Gold);
    const wchar_t* notes[] = {L"항해 기록 — 이름을 잊어도, 내민 손은 누군가 기억한다.",
                              L"정원의 편지 — 기다리는 것도 내가 고른 일이다.",
                              L"삭제된 명령 — 보호는 선택권을 대체하지 않는다."};
    for (int i = 0; i < 3; ++i)
    {
        canvas.Text(288, 518 + i * 47.f, world.found[i] ? notes[i] : L"아직 발견하지 못한 기록", 17,
                    world.found[i] ? White : Muted.Fade(.55f));
    }
    canvas.Text(275, 663,
                L"치명타 " + std::to_wstring((int)(world.stats.CriticalChance() * 100)) +
                    L"%  ·  사거리 " + std::to_wstring((int)world.stats.Range()) +
                    L"  ·  최대 레벨 80",
                14, Teal);
    canvas.Text(275, 696,
                L"MAP SEED  " + std::to_wstring(world.mapSeed) +
                    L"  ·  현재 탐사 내 성장 (종료 시 저장되지 않음)",
                12, Muted);
    canvas.Text(275, 738, L"TAB 의뢰 전환  ·  주거구역 / 정원", 12, Teal);
    canvas.Text(1000, 730, L"J / ESC  닫기", 12, Gold);
}

void Game::Title()
{
    // Gradient is built from translucent bands so the illustrated sky remains visible.
    for (int i = 0; i < 72; ++i)
    {
        canvas.Rect(i * 20.f, 0, 20, 900, Ink.Fade(.78f * (1 - i / 72.f)));
    }
    canvas.Text(106, 95, L"A JOURNEY TOWARD OUR OWN TOMORROW", 13, Gold);
    canvas.Line({108, 134}, {188, 134}, Gold, .9f);
    canvas.Text(100, 263, L"STAR", 84, White, true);
    canvas.Text(100, 349, L"DRIFTER", 84, White, true);
    canvas.Text(107, 462, L"기억을 잃어도, 내일은 선택할 수 있다.", 23, White);
    canvas.Text(108, 510, L"CHAPTER 01    /    아직 꺼지지 않은 별", 14, Gold);
    Panel(106, 581, 338, 67, .6f);
    canvas.Text(130, 600, world.quest > 0 ? L"여정 계속" : L"여정 시작", 21, White);
    canvas.Text(358, 608, L"ENTER  →", 12, Gold);
    canvas.Text(108, 674, L"WASD  이동   ·   마우스 조준 / 좌클릭 사격   ·   E  상호작용", 13,
                Muted);
    canvas.Text(108, 701, L"M  지도   ·   J  항해 일지   ·   휠  확대·축소", 13, Muted);
    canvas.Text(106, 836, L"2.5D EXPLORATION RPG", 11, Muted);
    canvas.Text(1110, 836, L"LEVEL 01  /  FARM & FIGHT", 11, Muted);
}

void Game::Ending()
{
    canvas.Fill(Ink.Fade(.66f));
    CenterText(720, 167, L"C H A P T E R   C O M P L E T E", 15, Gold);
    CenterText(720, 236, L"창문 너머의 별", 49, White, true);
    CenterText(720, 327,
               world.choice == 0
                   ? L"도시의 문이 열리고, 첫 번째 시민 의회가 시작되었습니다."
                   : L"주민들이 투표한 첫 구역의 문이 열렸습니다. 다음 개방도 그들이 정합니다.",
               19, White);
    CenterText(720, 373,
               L"모든 문제가 사라진 것은 아닙니다. 하지만 이제, 내일을 고르는 목소리가 있습니다.",
               18, Muted);
    canvas.Line({570, 433}, {870, 433}, Gold.Fade(.4f));
    CenterText(720, 473, L"“네가 누구였는지보다, 지금 어디로 가고 싶은지가 더 궁금해.”", 21, White);
    CenterText(720, 520, L"— 카엘, 노마드의 선장", 14, Gold);
    CenterText(720, 583,
               L"복구한 중계기  3 / 3       되찾은 기억  " + std::to_wstring(world.MemoryCount()) +
                   L" / 3",
               14, Muted);
    CenterText(720, 697, L"ENTER   새로운 여정", 16, Gold);
    CenterText(720, 805, L"첫 행성의 이야기는 여기까지입니다. 다음 행성은 후속 개발 범위입니다.",
               13, Muted);
}

void Game::Render()
{
    RenderStats::Reset();
    renderer.BeginSceneCapture();
    const auto view = renderer.View();
    canvas.SetView(view);
    if (modelRenderer)
    {
        modelRenderer->SetView(view);
    }
    glDisable(GL_DEPTH_TEST);
    glClearColor(.025f, .045f, .06f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    float parallaxX = std::sin(world.time * .025f) * 8 - camera.x * .018f;
    canvas.Texture(sky, view.origin.x - 80 + parallaxX, view.origin.y - 65, view.width + 160,
                   view.height + 100, Color(0xffffff, 1));
    if (world.view != View::Title && world.view != View::Ending)
    {
        canvas.Fill(Ink.Fade(.28f));
        WorldScene();
        // Every glow queued while drawing the world (lamps, relays, enemies,
        // projectiles, ...) is submitted together here instead of interleaved
        // with each actor's opaque shapes, so they batch into one draw call
        // instead of breaking the batch after every single actor. See
        // Canvas::QueueGlow for the trade-off this introduces.
        canvas.FlushQueuedGlows();
    }
    canvas.Flush();
    renderer.EndSceneCaptureAndComposite(.25f, .27f, 0.f);
    if (world.view == View::Title)
    {
        Title();
    }
    else if (world.view == View::Ending)
    {
        Ending();
    }
    else
    {
        HUD();
        CombatHUD();
        if (world.view == View::Dialogue)
        {
            Dialogue();
        }
        else if (world.view == View::Map)
        {
            canvas.Fill(Ink.Fade(.72f));
            Panel(175, 92, 1090, 715, .98f);
            canvas.Text(218, 123, L"E L Y S I U M   /   행성 지도", 22, White, true);
            canvas.Text(220, 170, world.ObjectiveText(), 16, Gold);
            const bool travel = world.CanFastTravel();
            canvas.Text(220, 200,
                        travel ? L"빠른 이동  ·  직접 방문한 마을을 클릭하세요."
                               : L"빠른 이동 잠김  ·  경비를 정리하고 중계기 하나를 복구하세요.",
                        14, travel ? Teal : Muted);
            Map(FullMapX, FullMapY, FullMapWidth, FullMapHeight, true);
            canvas.Line({220, 707}, {1215, 707}, Muted.Fade(.2f));
            Marker({227, 744}, Gold, 5);
            canvas.Text(245, 734, L"미복구 신호", 13, Muted);
            Marker({401, 744}, Teal, 5);
            canvas.Text(419, 734, L"연결된 신호", 13, Muted);
            canvas.Ellipse({585, 744}, 3, 3, White);
            canvas.Text(601, 734, L"기억의 잔향", 13, Muted);
            canvas.Text(1093, 734, L"M / ESC  닫기", 12, Gold);
        }
        else if (world.view == View::Journal)
        {
            Journal();
        }
        else if (world.view == View::Defeat)
        {
            Defeat();
        }
        else if (world.view == View::Pause)
        {
            canvas.Fill(Ink.Fade(.72f));
            Panel(488, 298, 464, 303, .96f);
            CenterText(720, 332, L"잠시, 별을 바라보며", 27, White, true);
            CenterText(720, 398, L"ENTER / ESC    여정 계속", 17, Gold);
            CenterText(720, 447, L"T    타이틀로 돌아가기", 16, Muted);
            CenterText(720, 499, L"F11 / Alt+Enter   전체화면 전환", 13, Gold);
            CenterText(720, 531, L"F7 에셋 다시 읽기  ·  F8 기존 그래픽과 비교", 12, Muted);
            CenterText(720, 565, L"지도와 일지를 열면 탐험 시간이 멈춥니다.", 12, Muted);
        }
    }
    canvas.Flush();
}
