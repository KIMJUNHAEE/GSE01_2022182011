#include "stdafx.h"
#include "Game.h"
#include "RenderStats.h"
#include "UiKit.h"
#include "WorldPalette.h"
#include <cmath>
#include <algorithm>
#include <cwctype>
#include <stdexcept>

using namespace WorldPalette;

namespace
{
    constexpr float FullMapMargin = 28.f;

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

    MapLayout LayoutMap(const std::vector<District>& districts, float x, float y, float w, float h,
                        float margin)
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
} // namespace

Game::Game(Renderer& r) : renderer(r)
{
    const auto loadIllustration = [&](const char* path)
    {
        const GLuint texture = renderer.LoadTexture(path);
        if (!texture)
        {
            throw std::runtime_error(std::string("Required illustration is missing: ") + path);
        }
        // Keep illustrations clean when rendered as small portraits or map cards.
        glBindTexture(GL_TEXTURE_2D, texture);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        return texture;
    };
    sky = loadIllustration("Resources/Textures/elysium_sky.png");
    portraits = loadIllustration("Resources/Textures/crew_portraits.png");
    elysiumPortraits = loadIllustration("Resources/Textures/elysium_npc_portraits.png");
    elysiumNavigation = loadIllustration("Resources/Textures/elysium_navigation.png");
    nemeaPortraits[0] = loadIllustration("Resources/Textures/POR_NEM_Arin_Neutral.png");
    nemeaPortraits[1] = loadIllustration("Resources/Textures/POR_NEM_Rook_Neutral.png");
    nemeaPortraits[2] = loadIllustration("Resources/Textures/POR_NEM_Pico_Neutral.png");
    constexpr std::array<const char*, PlanetRules::VillageCount> districtPaths = {
        "Resources/Textures/elysium_landing.png", "Resources/Textures/elysium_residential.png",
        "Resources/Textures/elysium_garden.png", "Resources/Textures/elysium_harbor.png",
        "Resources/Textures/elysium_spire.png",
    };
    for (size_t i = 0; i < districtPaths.size(); ++i)
    {
        elysiumDistrictArt[i] = loadIllustration(districtPaths[i]);
    }
    const SpriteFrameGeometry heroGeometry{396, 267, 455};
    const bool spriteReady =
        protagonist.Load(renderer, "Resources/Textures/protagonist_idle_aseprite.png", 1, 1,
                         heroGeometry) &&
        protagonistWalk.Load(renderer, "Resources/Textures/protagonist_walk_aseprite.png", 8, 4,
                             heroGeometry);
    if (!spriteReady || !canvas.Ready())
    {
        throw std::runtime_error("Required sprite texture or Canvas is missing");
    }
    // Portrait panels are cropped, never stretched, so the atlas may be replaced at any size.
    GLint atlasWidth = 0, atlasHeight = 0;
    glBindTexture(GL_TEXTURE_2D, portraits);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &atlasWidth);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &atlasHeight);
    if (atlasWidth > 0 && atlasHeight > 0)
    {
        portraitAspect = atlasWidth / 3.f / atlasHeight;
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
    world.pursuitSpawnRadius =
        ((std::max)(renderer.View().width, renderer.View().height) + 400) / zoom;
    world.Move(MoveInput(), dt, running);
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
    float aimLength = Length(aimDirection);
    if (aimLength > 1 && mouseInside && world.view == View::Explore)
    {
        world.aim = aimDirection * (1 / aimLength);
        world.facing = world.aim;
    }
    world.firing = (mouseHeld || shotPressed) && mouseInside && world.view == View::Explore &&
                   !UiLayout::OverMinimap(mouse);
    shotPressed = false;
    UpdateCharacterModels();
    world.Update(dt);
    UpdateFeedback(dt);
    if (world.view == View::Explore && world.PendingPerks() > 0)
    {
        world.view = View::Perks;
        ClearInput();
    }
    if (modelsEnabled)
    {
        UpdateModelBindings();
        FaceRecoveryPartners();
        FaceCaptainAim();
        UpdateNemeaModels();
    }
    else
    {
        world.nemea.gestures.clear();
    }
    if (world.view != View::Explore)
    {
        ClearInput();
    }
    UpdateGrade(dt);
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

// Screen tone follows the story: tense red during the chase, warm dawn at departure, cool teal on
// the ruins, and a short brightening whenever a village comes back to life.
Renderer::ColorGrade Game::TargetGrade() const
{
    Renderer::ColorGrade target;
    target.saturation = 1.06f;
    if (world.view == View::Title || world.view == View::Ending)
    {
        return target;
    }
    const auto set = [&](float r, float g, float b, float exposure, float saturation)
    {
        target.tintR = r;
        target.tintG = g;
        target.tintB = b;
        target.exposure = exposure;
        target.saturation = saturation;
    };
    if (world.planetIndex != 0)
    {
        set(.95f, 1.f, 1.05f, 1.f, .96f);
    }
    else if (world.phase == ChapterPhase::Warning || world.phase == ChapterPhase::Survival)
    {
        set(1.08f, .92f, .9f, .96f, .88f);
    }
    else if (world.phase == ChapterPhase::DepartureReady || world.phase == ChapterPhase::Departing)
    {
        set(1.07f, 1.01f, .92f, 1.05f, 1.04f);
    }
    if (world.stats.health < world.stats.MaxHealth() * .3f)
    {
        target.saturation *= .75f;
    }
    target.tintR += .06f * restorePulse;
    target.tintG += .04f * restorePulse;
    target.exposure += .08f * restorePulse;
    return target;
}

float Game::EffectRandom()
{
    effectSeed = effectSeed * 1664525u + 1013904223u;
    return (effectSeed >> 8) * (1.f / 16777216.f);
}

void Game::UpdateFeedback(float dt)
{
    feedbackTime += dt;
    if (world.damageEvent > 0)
    {
        shake = (std::min)(1.f, shake + world.damageEvent / 18);
        hitFlash = 1;
        world.damageEvent = 0;
    }
    const Color palette[] = {Red, Gold, White};
    for (const Vec2 position : world.defeatEvents)
    {
        for (int i = 0; i < 14; ++i)
        {
            const float angle = EffectRandom() * 6.2831853f, speed = 1.4f + EffectRandom() * 2.2f;
            const float duration = .45f + EffectRandom() * .35f;
            sparks.push_back({position,
                              {std::cos(angle) * speed, std::sin(angle) * speed},
                              28,
                              60 + EffectRandom() * 90,
                              duration,
                              duration,
                              palette[i % 3]});
        }
    }
    world.defeatEvents.clear();
    shake = (std::max)(0.f, shake - dt * 2.5f);
    hitFlash = (std::max)(0.f, hitFlash - dt * 3);
    const float amplitude = shake * shake * 7;
    shakeOffset = {std::sin(feedbackTime * 93) * amplitude,
                   std::cos(feedbackTime * 71) * amplitude};
    for (auto& spark : sparks)
    {
        spark.grid = spark.grid + spark.velocity * dt;
        spark.velocity = spark.velocity * std::exp(-dt * 3);
        spark.height = (std::max)(0.f, spark.height + spark.rise * dt);
        spark.rise -= 260 * dt;
        spark.life -= dt;
    }
    sparks.erase(std::remove_if(sparks.begin(), sparks.end(),
                                [](const Spark& spark)
                                {
                                    return spark.life <= 0;
                                }),
                 sparks.end());
    afterimageTimer -= dt;
    if (world.dashRemaining > 0 && afterimageTimer <= 0 && world.PlayerActive())
    {
        afterimages.push_back({world.PlayerPosition(), .3f});
        afterimageTimer = .03f;
    }
    for (auto& image : afterimages)
    {
        image.life -= dt;
    }
    afterimages.erase(std::remove_if(afterimages.begin(), afterimages.end(),
                                     [](const Afterimage& image)
                                     {
                                         return image.life <= 0;
                                     }),
                      afterimages.end());
}

void Game::UpdateGrade(float dt)
{
    if (world.RestoredCount() > lastRestored)
    {
        restorePulse = 1;
    }
    lastRestored = world.RestoredCount();
    restorePulse = (std::max)(0.f, restorePulse - dt * .6f);
    const auto target = TargetGrade();
    const float k = 1 - std::exp(-dt * 2.5f);
    grade.exposure += (target.exposure - grade.exposure) * k;
    grade.saturation += (target.saturation - grade.saturation) * k;
    grade.tintR += (target.tintR - grade.tintR) * k;
    grade.tintG += (target.tintG - grade.tintG) * k;
    grade.tintB += (target.tintB - grade.tintB) * k;
}

Vec2 Game::MoveInput() const
{
    // Keys and arrows are combined per axis, so pressing both never doubles the input.
    return {float((keys['d'] || arrows[3]) - (keys['a'] || arrows[2])),
            float((keys['s'] || arrows[1]) - (keys['w'] || arrows[0]))};
}

void Game::OnWorldReplaced(bool showArrival)
{
    nemeaClips.clear();
    SnapCamera();
    ClearInput();
    UpdateCharacterModels(true);
    modelBindingRevision = uint64_t(-1);
    if (showArrival)
    {
        arrival = 0;
    }
}

void Game::BeginWorld(GameWorld next)
{
    world = std::move(next);
    world.Start();
    OnWorldReplaced(true);
}

void Game::Key(unsigned char key, bool down)
{
    key = (unsigned char)std::tolower(key);
    keys[key] = down;
    if (!down)
    {
        return;
    }
    switch (world.view)
    {
        case View::Title:
            KeyTitle(key);
            break;
        case View::Ending:
            KeyEnding(key);
            break;
        case View::Defeat:
            KeyDefeat(key);
            break;
        case View::Perks:
        case View::Shop:
            KeyUpgradeMenu(key);
            break;
        case View::Dialogue:
            KeyDialogue(key);
            break;
        default:
            KeyExplore(key);
            break;
    }
}

void Game::KeyTitle(unsigned char key)
{
    if (key == KeyCode::Enter || key == ' ')
    {
        world.Start();
        arrival = 0;
    }
    // Continue the 네메아 chapter from its save file.
    if (key == 'c' && !world.Started() && GameWorld::HasSaveFile() &&
        GameWorld::LoadProgress(world))
    {
        world.Start();
        OnWorldReplaced(true);
    }
    // Debug shortcut: skip 엘리시움 and start 네메아 fresh, as if Liv had just departed.
    if (key == '2' && !world.Started())
    {
        BeginWorld(GameWorld(world.mapSeed ^ 0x6ac1e581u, 1));
    }
    if (key == KeyCode::Escape)
    {
        exitRequested = true;
    }
}

void Game::KeyEnding(unsigned char key)
{
    if (key != KeyCode::Enter)
    {
        return;
    }
    if (world.planetIndex != 0)
    {
        // 네메아 ends openly: the ending card returns to free exploration on the same planet.
        world.view = View::Explore;
        ClearInput();
        return;
    }
    // Growth, perks, scrap and supplies travel to the next planet.
    GameWorld next(world.mapSeed ^ 0x6ac1e581u, 1);
    next.stats = world.stats;
    BeginWorld(std::move(next));
    world.SaveProgress();
}

void Game::KeyDefeat(unsigned char key)
{
    if (world.planetIndex != 0 && (key == 'r' || key == 'c'))
    {
        // R retries the boss from its checkpoint; otherwise (or with C) Liv wakes at the camp.
        if (key == 'r' && world.BossFightActive() && world.RetryBoss())
        {
            OnWorldReplaced(false);
        }
        else if (world.ResumeAtCamp())
        {
            OnWorldReplaced(false);
        }
        else
        {
            SnapCamera();
            ClearInput();
        }
        return;
    }
    if (key == 'r' && world.RetrySurvival())
    {
        OnWorldReplaced(false);
    }
    else if (key == 'r')
    {
        BeginWorld(GameWorld(world.mapSeed, world.planetIndex));
    }
    else if (key == 'n')
    {
        BeginWorld(GameWorld(0, 0));
    }
    else if (key == KeyCode::Escape)
    {
        exitRequested = true;
    }
}

void Game::KeyUpgradeMenu(unsigned char key)
{
    if (key >= '1' && key <= '3')
    {
        if (world.view == View::Perks)
        {
            world.ChoosePerk(key - '1');
        }
        else
        {
            world.BuyUpgrade(key - '1');
        }
    }
    else if (world.view == View::Shop && (key == KeyCode::Escape || key == 'e'))
    {
        world.view = View::Explore;
    }
    ClearInput();
}

void Game::KeyDialogue(unsigned char key)
{
    if (key != 'e' && key != ' ' && key != KeyCode::Enter)
    {
        return;
    }
    // The first press reveals the whole line, the next one advances.
    if (!world.dialogue.empty() && typing < world.dialogue.front().text.size())
    {
        typing = (float)world.dialogue.front().text.size();
    }
    else
    {
        world.Advance();
    }
}

void Game::KeyExplore(unsigned char key)
{
    // Explore and its overlays (pause, map, journal).
    if (key == KeyCode::Escape)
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
    if (key == KeyCode::Tab && world.view != View::Pause)
    {
        world.SelectNextProject();
        ClearInput();
        return;
    }
    if (world.view == View::Pause)
    {
        if (key == KeyCode::Enter)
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
    // The actions below check for View::Explore themselves; on the map or journal they do nothing.
    if (key == 'e')
    {
        world.Interact();
        ClearInput();
    }
    if (key == 'q')
    {
        world.Scan();
    }
    if (world.view == View::Explore && key == ' ')
    {
        world.Dash(MoveInput());
    }
    if (key == 'h')
    {
        world.UseSupply();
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
    const Vec2 point = {x, y};
    const int card = UiLayout::CardAt(point);
    if (world.view == View::Title && UiLayout::TitleButton.Contains(point))
    {
        world.Start();
        arrival = 0;
    }
    else if (IsUpgradeMenu(world.view) && card >= 0)
    {
        const int index = card;
        if (world.view == View::Perks)
        {
            world.ChoosePerk(index);
        }
        else
        {
            world.BuyUpgrade(index);
        }
    }
    else if (world.view == View::Dialogue)
    {
        Key('e', true);
    }
    else if (world.view == View::Map && world.CanFastTravel())
    {
        if (world.TravelToVillage(MapVillageAt(point)))
        {
            ClearInput();
            UpdateCharacterModels(true);
            SnapCamera();
        }
    }
    else if (world.view == View::Explore && UiLayout::OverMinimap(point))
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
    if (world.view == View::Explore && !UiLayout::OverMinimap({x, y}))
    {
        mouseHeld = true;
        shotPressed = true;
        return;
    }
    // UI clicks are consumed; entering exploration requires a fresh press to shoot.
    ClearInput();
    Click(x, y);
}

int Game::MapVillageAt(Vec2 point) const
{
    const auto bounds = UiLayout::FullMap(world.planetIndex);
    if (!bounds.Contains(point))
    {
        return -1;
    }
    const auto layout = LayoutMap(world.districts, bounds.x, bounds.y, bounds.w, bounds.h,
                                  FullMapMargin);
    return world.VillageAt(layout.GridAt(point));
}

void Game::Map(float x, float y, float w, float h, bool full)
{
    // Same marker language as the HUD: amber = 할 일, green = 완료, red = 위험, blue = 동료.
    const auto layout = LayoutMap(world.districts, x, y, w, h, full ? FullMapMargin : 7.f);
    auto point = [&](Vec2 grid)
    {
        return layout.Point(grid);
    };
    const bool travel = full && world.CanFastTravel();
    const int hovered = full && mouseInside && UiLayout::FullMap(world.planetIndex).Contains(mouse)
                            ? world.VillageAt(layout.GridAt(mouse)) : -1;
    for (const auto& district : world.districts)
    {
        const int tile = district.kind;
        Color color(tile == 6   ? 0x1f2a26  // wilderness
                    : tile == 5 ? 0x3a4250  // roads
                    : tile == 0 ? 0x2c3a52  // landing site
                    : tile == 3 ? 0x4a3b45  // harbor
                    : tile == 2 ? 0x2f4a3c  // garden
                                : 0x34404f, // settlements
                    .95f);
        if (district.kind == hovered)
        {
            color = travel && world.CanFastTravelTo(hovered) ? Ui::Accent.Fade(.45f)
                                                             : Ui::Info.Fade(.35f);
        }
        canvas.Quad(point({district.x0 - .5f, district.y0 - .5f}),
                    point({district.x1 + .5f, district.y0 - .5f}),
                    point({district.x1 + .5f, district.y1 + .5f}),
                    point({district.x0 - .5f, district.y1 + .5f}), color);
    }
    const float s = full ? 1.f : .45f;
    auto diamond = [&](Vec2 p, float size, Color c)
    {
        Ui::Diamond(canvas, p, size * s + 1.5f, Ui::Ink);
        Ui::Diamond(canvas, p, size * s, c);
    };
    const int signals = world.planetIndex == 0 ? 3 : 0;
    for (int i = 0; i < signals; ++i)
    {
        diamond(point(world.RelayPosition(i)), 8, world.restored[i] ? Ui::Health : Ui::Accent);
    }
    for (int i = 0; i < signals; ++i)
    {
        if (!world.found[i])
        {
            canvas.Ellipse(point(world.MemoryPosition(i)), 3.5f * s, 3.5f * s, Ui::Text.Fade(.8f));
        }
    }
    if (world.planetIndex == 0)
    {
        diamond(point(world.CorePosition()), 9, Ui::Danger);
    }
    else
    {
        diamond(point(world.Objective()), 9, Ui::Accent);
        if (world.NemeaShopAvailable())
        {
            if (const auto* bench = world.scene.Find(world.nemea.workbench))
            {
                diamond(point(bench->Position()), 6, Ui::Health);
            }
        }
        if (world.nemea.storyCompleted)
        {
            if (const auto* relay = world.scene.Find(world.nemea.waveRelay))
            {
                diamond(point(relay->Position()), 7, Ui::Info);
            }
        }
    }
    if (world.planetIndex == 0 && world.planet.recovery.stage != RecoveryStage::Complete)
    {
        diamond(point(world.RecoveryObjective()), 6, Ui::Accent.Fade(.8f));
    }
    if (world.planetIndex == 0 && world.planet.garden.stage != GardenStage::Complete)
    {
        diamond(point(world.GardenObjective()), 6, Ui::Accent.Fade(.8f));
    }
    for (const auto& enemy : world.scene.Actors<Enemy>())
    {
        canvas.Ellipse(point(enemy.Position()), 3.5f * s + .5f, 3.5f * s + .5f, Ui::Danger);
    }
    canvas.Ellipse(point(world.CaptainPosition()), 4.5f * s + .5f, 4.5f * s + .5f, Ui::Info);
    const Vec2 p = point(world.PlayerPosition());
    canvas.Glow(p, full ? 24.f : 11.f, full ? 24.f : 11.f, Ui::Text.Fade(.35f));
    const float t = full ? 1.4f : 1.f;
    canvas.Triangle(p + Vec2{0, -7 * t}, p + Vec2{5 * t, 5 * t}, p + Vec2{-5 * t, 5 * t}, Ui::Text);
    if (!full)
    {
        return;
    }
    if (world.planetIndex != 0)
    {
        static const wchar_t* zones[] = {L"탐사 거점", L"외곽 유적", L"기록 보관소", L"신호 중심부",
                                         L"동남쪽 들판"};
        for (const auto& district : world.districts)
        {
            if (district.kind < 0 || district.kind >= NemeaRules::ZoneCount)
            {
                continue;
            }
            const Vec2 v =
                point({(district.x0 + district.x1) * .5f, (district.y0 + district.y1) * .5f});
            const bool locked =
                district.kind == NemeaRules::Core && world.nemea.stage < NemeaStage::BossReady;
            const std::wstring name = zones[district.kind];
            if (travel && world.CanFastTravelTo(district.kind))
            {
                const Vec2 icon = v + Vec2{0, -16};
                canvas.Ellipse(icon, 10, 10, Ui::Ink.Fade(.9f));
                Ui::Diamond(canvas, icon, 5, district.kind == hovered ? Ui::Text : Ui::Accent);
            }
            const float bw = canvas.Measure(name, 13, true) + 20;
            Ui::RoundRect(canvas, v.x - bw * .5f, v.y - 4, bw, locked ? 40.f : 24.f, 8,
                          Ui::Ink.Fade(.78f));
            Ui::Center(canvas, v.x, v.y, name, 13, Ui::Text, true);
            if (locked)
            {
                Ui::Center(canvas, v.x, v.y + 18, L"봉쇄됨", 11, Ui::Dim);
            }
        }
        return;
    }
    for (const auto& village : world.planet.villages)
    {
        if (village.id < 0)
        {
            continue;
        }
        int population = 0;
        for (const auto& entry : world.planet.residents)
        {
            population += entry.second.village == village.id;
        }
        const Vec2 center = point(village.center);
        const bool visited = world.HasVisitedVillage(village.id);
        if (travel && visited)
        {
            const Vec2 icon = center + Vec2{0, -16};
            canvas.Ellipse(icon, 10, 10, Ui::Ink.Fade(.9f));
            Ui::Diamond(canvas, icon, 5, village.id == hovered ? Ui::Text : Ui::Accent);
        }
        const Vec2 v = point(village.center + Vec2{0, 13});
        const std::wstring name = world.monitoring.villages[village.id].name;
        const std::wstring detail = visited ? std::to_wstring(population) + L"명" : L"미방문";
        const float nw = canvas.Measure(name, 13, true), dw = canvas.Measure(detail, 11);
        const float bw = (std::max)(nw, dw) + 20;
        Ui::RoundRect(canvas, v.x - bw * .5f, v.y - 4, bw, 40, 8, Ui::Ink.Fade(.78f));
        Ui::Center(canvas, v.x, v.y, name, 13, visited ? Ui::Text : Ui::Sub, true);
        Ui::Center(canvas, v.x, v.y + 18, detail, 11, visited ? Ui::Sub : Ui::Dim);
    }
}

void Game::Render()
{
    // Screen shake moves the camera for this frame only; gameplay math in Tick stays steady.
    const Vec2 steadyCamera = camera;
    camera = camera - shakeOffset * (1 / zoom);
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
        Haze haze;
        haze.strength = .45f;
        RenderStats::DisplayInfo().haze = haze.strength;
        canvas.SetHaze(haze);
        if (modelRenderer)
        {
            modelRenderer->SetHaze(haze);
        }
        WorldScene();
        // Every glow queued while drawing the world (lamps, relays, enemies,
        // projectiles, ...) is submitted together here instead of interleaved
        // with each actor's opaque shapes, so they batch into one draw call
        // instead of breaking the batch after every single actor. See
        // Canvas::QueueGlow for the trade-off this introduces.
        canvas.FlushQueuedGlows();
        canvas.SetHaze({});
        if (modelRenderer)
        {
            modelRenderer->SetHaze({});
        }
    }
    canvas.Flush();
    renderer.SetColorGrade(grade);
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
        ChapterOverlay();
        if (IsUpgradeMenu(world.view))
        {
            UpgradeMenu();
        }
        else if (world.view == View::Dialogue)
        {
            Dialogue();
        }
        else if (world.view == View::Map)
        {
            MapScreen();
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
            PauseMenu();
        }
    }
    canvas.Flush();
    camera = steadyCamera;
}
