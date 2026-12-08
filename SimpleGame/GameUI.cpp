#include "stdafx.h"
#include "Game.h"
#include "UiKit.h"
#include "WorldPalette.h"
#include "StoryText.h"
#include <algorithm>
#include <cmath>
#include <string_view>

// Every 2D overlay drawn above the world lives here: the in-game HUD and all modal screens.
// Layout keeps the middle of the screen free; information sits in four corners:
//   좌상단 = 지금 할 일,  우상단 = 지도·자원,  좌하단 = 리브 상태,  하단 중앙 = 스킬.

using namespace Ui;

namespace
{
    std::wstring PlanetName(int planetIndex)
    {
        return planetIndex == 0 ? L"ELYSIUM" : L"NEMEA";
    }

    std::wstring ChapterLabel(int planetIndex)
    {
        return planetIndex == 0 ? L"CHAPTER 01  ·  아직 꺼지지 않은 별"
                                : L"CHAPTER 02  ·  남겨진 문장";
    }

    // Slot icons are drawn, not glyphs, so they never depend on font coverage.
    void ScanIcon(Canvas& c, Vec2 p, Color color)
    {
        c.Ellipse(p, 13, 13, color.Fade(.45f), false, 2);
        c.Ellipse(p, 7, 7, color, false, 2.2f);
        c.Ellipse(p, 2.5f, 2.5f, color);
    }

    void DashIcon(Canvas& c, Vec2 p, Color color)
    {
        for (int i = 0; i < 2; ++i)
        {
            const Vec2 o = p + Vec2{-7.f + i * 10.f, 0};
            c.Line(o + Vec2{-5, -9}, o + Vec2{4, 0}, color.Fade(i ? 1.f : .55f), 3);
            c.Line(o + Vec2{4, 0}, o + Vec2{-5, 9}, color.Fade(i ? 1.f : .55f), 3);
        }
    }

    void SupplyIcon(Canvas& c, Vec2 p, Color color)
    {
        RoundRect(c, p.x - 4, p.y - 12, 8, 24, 2, color);
        RoundRect(c, p.x - 12, p.y - 4, 24, 8, 2, color);
    }

    struct SkillSlot
    {
        std::wstring key, label;
        float cooldown, duration;
        int count; // -1: no stack count
        Color color;
        int icon;
    };

    void DrawSlot(Canvas& c, float x, float y, const SkillSlot& slot)
    {
        constexpr float S = 60;
        const bool empty = slot.count == 0;
        const bool cooling = slot.cooldown > 0;
        const bool ready = !empty && !cooling;
        Card(c, x, y, S, S, .86f, 12);
        if (ready)
        {
            RoundRect(c, x + 10, y + S - 4, S - 20, 3, 1.5f, slot.color);
        }
        const Vec2 center = {x + S * .5f, y + S * .5f};
        const Color iconColor = ready ? slot.color : Dim;
        if (slot.icon == 0)
        {
            ScanIcon(c, center, iconColor);
        }
        else if (slot.icon == 1)
        {
            DashIcon(c, center, iconColor);
        }
        else
        {
            SupplyIcon(c, center, iconColor);
        }
        if (cooling)
        {
            const float ratio = Clamp01(slot.cooldown / slot.duration);
            RoundRect(c, x, y, S, S * ratio, 12, Color(0x000000, .5f));
            Center(c, center.x, TextTop(center.y, 20),
                   std::to_wstring((int)std::ceil(slot.cooldown)), 20, Text, true);
        }
        if (slot.count >= 0)
        {
            const std::wstring count = L"x" + std::to_wstring(slot.count);
            Right(c, x + S - 7, y + S - 22, count, 12, empty ? Danger : Text, true);
        }
        KeyBadge(c, x - 6, y - 9, slot.key, 10);
        Center(c, x + S * .5f, y + S + 6, slot.label, 11, ready ? Sub : Dim);
    }
} // namespace

void Game::Portrait(float x, float y, float w, float h, PortraitKind kind, float opacity)
{
    if (kind == PortraitKind::Signal)
    {
        canvas.Rect(x, y, w, h, Color(0x152f39, opacity));
        if (world.planetIndex == 0)
        {
            const float size = (std::min)(w, h);
            canvas.Texture(elysiumNavigation, x + (w - size) * .5f, y + (h - size) * .5f,
                           size, size, Color(0xffffff, opacity));
            return;
        }
        Vec2 p = {x + w / 2, y + h * .46f};
        canvas.Glow(p, w * .45f, h * .4f, WorldPalette::Teal.Fade(.2f));
        canvas.Ellipse(p, w * .32f, h * .18f, WorldPalette::Teal.Fade(.55f), false);
        Marker(p, WorldPalette::Teal, w * .16f);
        CenterText(p.x, y + h * .78f, L"SIGNAL", 10, WorldPalette::Teal);
        return;
    }
    if (kind >= PortraitKind::Arin)
    {
        // Transparent 3/4-body art: crop the upper body around the head, over a dark backdrop.
        const int index = int(kind) - int(PortraitKind::Arin);
        canvas.Rect(x, y, w, h, Color(0x1b2a35, opacity));
        const float imageAspect = 1086.f / 1448.f;
        const float cropWidth = .66f;
        const float cropHeight = (std::min)(.98f, cropWidth * imageAspect / (w / h));
        const float centerU = index == 2 ? .55f : .5f;
        canvas.TextureRegion(nemeaPortraits[index], x, y, w, h, centerU - cropWidth * .5f,
                             .995f - cropHeight, centerU + cropWidth * .5f, .995f,
                             Color(0xffffff, opacity));
        return;
    }
    if (kind >= PortraitKind::Sera)
    {
        // Clip inside each cell to leave room for texture filtering across atlas boundaries.
        const int index = int(kind) - int(PortraitKind::Sera);
        const float centerU = (index % 3 + .5f) / 3;
        const float topV = 1.f - (index / 3) * .5f - .01f;
        const float aspect = w / h;
        const float cropWidth = (std::min)(.92f, .96f * aspect);
        const float cropHeight = cropWidth / aspect;
        canvas.TextureRegion(elysiumPortraits, x, y, w, h, centerU - cropWidth / 6,
                             topV - cropHeight / 2, centerU + cropWidth / 6, topV,
                             Color(0xffffff, opacity));
        return;
    }
    // Keep the original crew crop for Liv, Kael, and general residents.
    const int index = int(kind);
    float u0 = index / 3.f + .01f, u1 = (index + 1) / 3.f - .01f;
    const float panelAspect = portraitAspect * (u1 - u0) * 3;
    const float visibleHeight = panelAspect / (w / h);
    float v0 = 0;
    if (visibleHeight < 1)
    {
        v0 = 1 - visibleHeight;
    }
    else
    {
        const float trim = (u1 - u0) * (1 - 1 / visibleHeight) * .5f;
        u0 += trim;
        u1 -= trim;
    }
    canvas.TextureRegion(portraits, x, y, w, h, u0, v0, u1, 1, Color(0xffffff, opacity));
}

void Game::Panel(float x, float y, float w, float h, float alpha)
{
    Card(canvas, x, y, w, h, alpha);
}

void Game::Marker(Vec2 p, Color c, float size)
{
    canvas.Quad(p + Vec2{0, -size}, p + Vec2{size, 0}, p + Vec2{0, size}, p + Vec2{-size, 0}, c);
    canvas.Quad(p + Vec2{0, -size * .48f}, p + Vec2{size * .48f, 0}, p + Vec2{0, size * .48f},
                p + Vec2{-size * .48f, 0}, Color(0x08151c));
}

void Game::CenterText(float x, float y, const std::wstring& text, int size, Color c, bool bold)
{
    canvas.Text(x - canvas.Measure(text, size, bold) / 2, y, text, size, c, bold);
}

void Game::WorldText(float x, float y, const std::wstring& text, int size, Color c, bool bold)
{
    const float left = x - canvas.Measure(text, size, bold) / 2, px = canvas.PixelSize();
    const Color outline(0x05101a, c.a * .85f);
    const Vec2 offsets[] = {{-px, 0}, {px, 0}, {0, -px}, {0, px}, {px, px}};
    for (const Vec2 offset : offsets)
    {
        canvas.Text(left + offset.x, y + offset.y, text, size, outline, bold);
    }
    canvas.Text(left, y, text, size, c, bold);
}

void Game::Keycap(float x, float y, const std::wstring& key, bool active)
{
    KeyBadge(canvas, x, y, key, 12, active);
}

void Game::Paragraph(float x, float y, const std::wstring& text, float width, int size, Color color,
                     float lineHeight)
{
    Lines(canvas, x, y, Wrap(canvas, text, width, size), size, color, lineHeight);
}

// Layout keeps the middle of the screen free; information sits in four corners.
void Game::HUD()
{
    HudLowHealthWarning();
    HudObjective();
    HudMinimap();
    HudObjectiveMarker();
    HudPlayer();
    HudSkills();
    HudNotices();
    HudRadio();
}

Game::PortraitKind Game::SpeakerPortrait(const std::wstring& speaker) const
{
    if (speaker == L"카엘")
    {
        return PortraitKind::Kael;
    }
    if (speaker == L"리브")
    {
        return PortraitKind::Liv;
    }
    if (speaker == L"ORACLE" || speaker.find(L"기억") != std::wstring::npos ||
        speaker.find(L"문패") != std::wstring::npos)
    {
        return PortraitKind::Signal;
    }
    if (world.planetIndex != 0)
    {
        if (speaker == L"아린")
        {
            return PortraitKind::Arin;
        }
        if (speaker == L"로크")
        {
            return PortraitKind::Rook;
        }
        if (speaker == L"피코")
        {
            return PortraitKind::Pico;
        }
        if (speaker == L"문지기" || speaker == L"단말" || speaker == L"미확인 신호")
        {
            return PortraitKind::Signal;
        }
    }
    if (world.planetIndex == 0)
    {
        // Match the full speaker label. Procedural residents can have similar names.
        constexpr std::pair<std::wstring_view, PortraitKind> storyPortraits[] = {
            {L"세라", PortraitKind::Sera},
            {L"배달부 루나", PortraitKind::Luna},
            {L"정비공 테오", PortraitKind::Theo},
            {L"배달부 이안", PortraitKind::Ian},
            {L"정원 배달부 이안", PortraitKind::Ian},
            {L"재배 담당 미라", PortraitKind::Mira},
            {L"미라", PortraitKind::Mira},
            {L"보급관 레온", PortraitKind::Leon},
            {L"레온", PortraitKind::Leon},
        };
        for (const auto& [name, portrait] : storyPortraits)
        {
            if (speaker == name)
            {
                return portrait;
            }
        }
    }
    return PortraitKind::Resident;
}

// 좌하단 위: 무전. Messages play one after another without pausing the game.
void Game::HudRadio()
{
    if (world.radio.empty() || world.view != View::Explore)
    {
        return;
    }
    const auto& line = world.radio.front();
    const float t = world.radioTime, duration = world.RadioDuration();
    const float a = Clamp01(t / .25f) * Clamp01((duration - t) / .4f);
    if (a <= 0)
    {
        return;
    }
    const float x = 32, w = 440, pad = 14, portrait = 46;
    const float textX = x + pad + portrait + 14, textW = w - (textX - x) - pad;
    auto lines = Wrap(canvas, line.text, textW, 14);
    if (lines.size() > 3)
    {
        lines.resize(3);
    }
    const float h = (std::max)(portrait + pad * 2, 44 + lines.size() * 21.f);
    const float y = 776 - h;
    RoundRect(canvas, x, y, w, h, 12, Ink.Fade(.88f * a));
    RoundRect(canvas, x, y + 12, 3, h - 24, 1.5f, Info.Fade(a));
    RoundRect(canvas, x + pad, y + pad, portrait, portrait, 8, Raised.Fade(a));
    Portrait(x + pad + 1, y + pad + 1, portrait - 2, portrait - 2, SpeakerPortrait(line.speaker), a);
    const float live = .5f + .5f * std::sin(world.time * 8);
    canvas.Ellipse({textX + 4, y + pad + 8}, 3, 3, Info.Fade(a * live));
    canvas.Text(textX + 14, y + pad, line.speaker, 12, Accent.Fade(a), true);
    Right(canvas, x + w - pad, y + pad + 1, L"무전", 11, Dim.Fade(a));
    Lines(canvas, textX, y + pad + 22, lines, 14, Text.Fade(a), 21);
}

// 체력 30% 미만: 화면 가장자리 붉은 경고
void Game::HudLowHealthWarning()
{
    const float hpRatio = Clamp01(world.stats.health / world.stats.MaxHealth());
    // Low health: a pulsing red edge is understood instantly, without reading a number.
    // A hit adds a short, stronger flash of the same edge.
    float lowHealth = 0;
    if (hpRatio < .3f && world.PlayerActive())
    {
        const float pulse = .65f + .35f * std::sin(world.time * 6);
        lowHealth = pulse * ((1 - hpRatio / .3f) * .5f + .5f);
    }
    const float amount = (std::max)(lowHealth, hitFlash * 1.4f);
    if (amount > 0)
    {
        const auto view = renderer.View();
        for (int i = 0; i < 10; ++i)
        {
            const float a = .055f * (1 - i / 10.f) * amount;
            const float t = 12;
            const Color band = Danger.Fade(a);
            canvas.Rect(view.origin.x, view.origin.y + i * t, view.width, t, band);
            canvas.Rect(view.origin.x, view.origin.y + view.height - (i + 1) * t, view.width, t,
                        band);
            canvas.Rect(view.origin.x + i * t, view.origin.y, t, view.height, band);
            canvas.Rect(view.origin.x + view.width - (i + 1) * t, view.origin.y, t, view.height,
                        band);
        }
    }
}

// 좌상단: 지금 할 일
void Game::HudObjective()
{
    const bool restoring = world.planetIndex == 0 && world.phase == ChapterPhase::Restoring;
    const float x = 32, y = 28, w = 380, pad = 18, textW = w - pad * 2 - 18;
    auto objective = Wrap(canvas, world.ObjectiveText(), textW, 17, true);
    if (objective.size() > 3)
    {
        objective.resize(3);
    }
    std::vector<std::wstring> project;
    if (restoring)
    {
        project = Wrap(canvas, world.ProjectText(), textW, 13);
        if (project.size() > 2)
        {
            project.resize(2);
        }
    }
    float h = pad + 18 + 10 + objective.size() * 25.f + pad - 4;
    if (restoring)
    {
        h += 14 + 24 + project.size() * 20.f + 30;
    }
    Card(canvas, x, y, w, h);
    float cy = y + pad;
    canvas.Text(x + pad, cy, ChapterLabel(world.planetIndex), 11, Dim);
    cy += 28;
    // Pulsing diamond pulls the eye to the single most important line on screen.
    const float pulse = .75f + .25f * std::sin(world.time * 3);
    Diamond(canvas, {x + pad + 5, cy + 11}, 6, Accent.Fade(pulse));
    Lines(canvas, x + pad + 18, cy, objective, 17, Text, 25, true);
    cy += objective.size() * 25.f;
    if (restoring)
    {
        cy += 10;
        Divider(canvas, x + pad, cy, w - pad * 2);
        cy += 14;
        canvas.Text(x + pad, cy, L"진행 중인 의뢰", 11, Info, true);
        const float tw = HintWidth(canvas, L"TAB", L"전환", 10);
        Hint(canvas, x + w - pad - tw, cy - 4, L"TAB", L"전환", 10);
        cy += 24;
        Lines(canvas, x + pad, cy, project, 13, Sub, 20);
        cy += project.size() * 20.f + 10;
        canvas.Text(x + pad, cy, L"마을 복구", 11, Dim);
        for (int i = 0; i < 3; ++i)
        {
            const float px = x + pad + 64 + i * 34.f;
            const bool selected = world.planet.selectedProject == i;
            RoundRect(canvas, px, cy + 4, 28, 7, 3.5f,
                      world.restored[i] ? Health
                      : selected        ? Accent.Fade(.55f)
                                        : Raised);
        }
        canvas.Text(x + pad + 64 + 3 * 34.f + 6, cy,
                    std::to_wstring(world.RestoredCount()) + L" / 3", 11,
                    world.RestoredCount() == 3 ? Health : Sub, true);
    }
}

// 우상단: 미니맵 · 자원
void Game::HudMinimap()
{
    const auto& stats = world.stats;
    // Stays inside UiLayout::OverMinimap: clicks there open the full map.
    const float x = 1190, y = 28, w = 216, h = 196;
    Card(canvas, x, y, w, h);
    Map(x + 8, y + 8, w - 16, 150, false);
    canvas.Text(x + 14, y + 166, world.Region(), 13, Text, true);
    const float kw = KeyWidth(canvas, L"M", 10);
    KeyBadge(canvas, x + w - 12 - kw, y + 165, L"M", 10);

    const float ry = y + h + 10;
    Card(canvas, x, ry, w, 40);
    Diamond(canvas, {x + 22, ry + 20}, 6, Accent);
    canvas.Text(x + 36, TextTop(ry + 20, 13), L"고철  " + std::to_wstring(stats.scrap), 13, Text,
                true);
    const std::wstring tier = L"무기 +" + std::to_wstring(stats.weaponTier);
    Right(canvas, x + w - 16, TextTop(ry + 20, 13), tier, 13, Sub);
}

// 화면 밖 목표 방향 표시
void Game::HudObjectiveMarker()
{
    const bool exploring = world.view == View::Explore;
    if (exploring)
    {
        Vec2 target = P(world.Objective(), 92), screen = target;
        screen.x = (std::max)(440.f, (std::min)(1150.f, screen.x));
        screen.y = (std::max)(150.f, (std::min)(700.f, screen.y));
        const float distance = GameWorld::Distance(world.PlayerPosition(), world.Objective());
        if (distance > 2)
        {
            canvas.Glow(screen, 22, 22, Accent.Fade(.18f));
            Diamond(canvas, screen, 9, Accent);
            Diamond(canvas, screen, 4, Ink);
            const std::wstring meters = std::to_wstring((int)(distance * 10)) + L" m";
            const float mw = canvas.Measure(meters, 12, true) + 14;
            RoundRect(canvas, screen.x - mw * .5f, screen.y + 14, mw, 20, 10, Ink.Fade(.75f));
            Center(canvas, screen.x, TextTop(screen.y + 24, 12), meters, 12, Accent, true);
            if (GameWorld::Distance(screen, target) > 10)
            {
                Vec2 d = target - screen;
                d = d * (1 / Length(d));
                const Vec2 tip = screen + d * 22, side = {-d.y, d.x};
                canvas.Triangle(tip, screen + d * 14 + side * 5, screen + d * 14 - side * 5,
                                Accent);
            }
        }
    }
}

// 좌하단: 리브 상태
void Game::HudPlayer()
{
    const auto& stats = world.stats;
    const float hpRatio = Clamp01(stats.health / stats.MaxHealth());
    const float x = 32, y = 788, w = 384, h = 84;
    Card(canvas, x, y, w, h);
    RoundRect(canvas, x + 12, y + 12, 60, 60, 10, Raised);
    Portrait(x + 14, y + 12, 56, 60, PortraitKind::Liv);
    const float tx = x + 86, barW = w - 86 - 18;
    canvas.Text(tx, y + 12, L"리브", 16, Text, true);
    Tag(canvas, tx + canvas.Measure(L"리브", 16, true) + 10, y + 13,
        stats.level >= PlayerStats::MaxLevel ? L"Lv.MAX" : L"Lv." + std::to_wstring(stats.level),
        Xp);
    const Color hpColor = hpRatio < .3f ? Danger : hpRatio < .6f ? Accent : Health;
    Right(canvas, tx + barW, y + 14,
          std::to_wstring((int)std::ceil(stats.health)) + L" / " +
              std::to_wstring((int)stats.MaxHealth()),
          13, hpRatio < .3f ? Danger : Text, true);
    Bar(canvas, tx, y + 40, barW, 14, hpRatio, hpColor);
    const float xp = stats.level >= PlayerStats::MaxLevel
                         ? 1.f
                         : (float)stats.experience / stats.NextLevelExperience();
    Bar(canvas, tx, y + 62, barW, 6, xp, Xp);
}

// 하단 중앙: 스킬
void Game::HudSkills()
{
    const auto& stats = world.stats;
    const SkillSlot slots[] = {
        {L"Q", L"공명 탐지", world.scanCooldown, 5, -1, Info, 0},
        {L"Space", L"회피", world.dashCooldown, 2, -1, Text, 1},
        {L"H", L"비상 보급", 0, 1, stats.supplies, Health, 2},
    };
    constexpr float S = 60, Gap = 18;
    const float total = 3 * S + 2 * Gap;
    for (int i = 0; i < 3; ++i)
    {
        DrawSlot(canvas, 720 - total * .5f + i * (S + Gap), 794, slots[i]);
    }
}

// 화면 중앙 안내: 상호작용, 첫 안내 문구, 알림, 행성 도착 타이틀
void Game::HudNotices()
{
    const bool exploring = world.view == View::Explore;
    // ── 상호작용 안내 ────────────────────────────────────────────────────
    if ((world.nearby != InvalidActor || world.captainNearby) && exploring)
    {
        const auto label = world.NearbyText();
        const float kw = KeyWidth(canvas, L"E", 14);
        const float w = 14 + kw + 12 + canvas.Measure(label, 16) + 22, h = 46, y = 688;
        RoundRect(canvas, 720 - w * .5f, y, w, h, h * .5f, Ink.Fade(.9f));
        RoundRect(canvas, 720 - w * .5f, y, w, 1, .5f, Accent.Fade(.4f));
        KeyBadge(canvas, 720 - w * .5f + 14, y + 11, L"E", 14);
        canvas.Text(720 - w * .5f + 14 + kw + 12, TextTop(y + h * .5f, 16), label, 16, Text);
    }

    // ── 첫 안내 문구: 처음 잠깐, 생존전 시작 직후에만 ────────────────────
    const bool showTutorial =
        world.time < 45 || (world.phase == ChapterPhase::Survival && world.survivalRemaining > 165);
    if (exploring && showTutorial)
    {
        const auto tip = world.TutorialText();
        const float w = canvas.Measure(tip, 13) + 32;
        RoundRect(canvas, 720 - w * .5f, 748, w, 28, 14, Ink.Fade(.7f));
        Center(canvas, 720, TextTop(762, 13), tip, 13, Sub);
    }

    // ── 알림 ─────────────────────────────────────────────────────────────
    if (world.toastTime > 0 && exploring)
    {
        const float a = Clamp01(world.toastTime);
        const auto lines = Wrap(canvas, world.toast, 620, 14);
        float w = 0;
        for (const auto& line : lines)
        {
            w = (std::max)(w, canvas.Measure(line, 14));
        }
        w += 48;
        const float h = 18 + lines.size() * 22.f, y = 100;
        RoundRect(canvas, 720 - w * .5f, y, w, h, 12, Ink.Fade(.9f * a));
        RoundRect(canvas, 720 - w * .5f + 12, y + 10, 4, h - 20, 2, Info.Fade(a));
        Lines(canvas, 720 - w * .5f + 28, y + 9, lines, 14, Text.Fade(a), 22);
    }

    // ── 행성 도착 타이틀 ─────────────────────────────────────────────────
    if (arrival < 4.8f && exploring)
    {
        const float a = Clamp01(arrival * 1.5f) * Clamp01(4.8f - arrival);
        Center(canvas, 720, 200, PlanetName(world.planetIndex), 40, Text.Fade(a), true);
        Center(canvas, 720, 256, ChapterLabel(world.planetIndex), 15, Accent.Fade(a));
    }
}

void Game::CombatHUD()
{
    if (mouseInside && world.view == View::Explore && !UiLayout::OverMinimap(mouse))
    {
        const bool inRange =
            GameWorld::Distance(mouse, P(world.PlayerPosition(), 24)) <= world.stats.Range() * zoom;
        const Color color = inRange ? Text : Dim;
        canvas.Ellipse(mouse, 9, 9, Ink.Fade(.6f), false, 4);
        canvas.Ellipse(mouse, 9, 9, color, false, 1.5f);
        canvas.Ellipse(mouse, 1.6f, 1.6f, inRange ? Accent : Dim);
        canvas.Line(mouse + Vec2{-16, 0}, mouse + Vec2{-6, 0}, color, 1.6f);
        canvas.Line(mouse + Vec2{6, 0}, mouse + Vec2{16, 0}, color, 1.6f);
        canvas.Line(mouse + Vec2{0, -16}, mouse + Vec2{0, -6}, color, 1.6f);
        canvas.Line(mouse + Vec2{0, 6}, mouse + Vec2{0, 16}, color, 1.6f);
    }
}

void Game::Dialogue()
{
    canvas.Fill(Color(0x05070b, .3f));
    const float x = 80, y = 632, w = 1280, h = 236;
    RoundRect(canvas, x, y + 6, w, h, 18, Color(0x000000, .35f));
    RoundRect(canvas, x, y, w, h, 18, Ink.Fade(.95f));
    if (world.dialogue.empty())
    {
        return;
    }
    const auto& line = world.dialogue.front();
    const PortraitKind kind = SpeakerPortrait(line.speaker);
    if (world.planetIndex == 0)
    {
        canvas.Rect(x + 23, y + 1, w - 46, 1, Info.Fade(.38f));
        canvas.Rect(x + 23, y + 1, 128, 2, Accent.Fade(.8f));
    }
    RoundRect(canvas, 102, 652, 128, 196, 12, Raised);
    Portrait(106, 656, 120, 188, kind);
    const float nameW = canvas.Measure(line.speaker, 16, true) + 28;
    RoundRect(canvas, 254, 652, nameW, 32, 16, Accent.Fade(.16f));
    canvas.Text(268, TextTop(668, 16), line.speaker, 16, Accent, true);
    const auto visible = line.text.substr(0, (size_t)typing);
    Paragraph(256, 702, visible, 1060, 22, Text, 36);
    const bool finished = typing >= (float)line.text.size();
    const float hw = HintWidth(canvas, L"E", finished ? L"계속" : L"넘기기", 11);
    Hint(canvas, 1330 - hw, 830, L"E", finished ? L"계속" : L"넘기기", 11, Dim);
    if (finished)
    {
        const float bob = std::sin(world.time * 5) * 3;
        const Vec2 p = {1330 - hw - 18, 841 + bob};
        canvas.Triangle(p + Vec2{-6, -4}, p + Vec2{6, -4}, p + Vec2{0, 4}, Accent);
    }
}

void Game::Journal()
{
    const float x = 200, y = 92, w = 1040, h = 716;
    Modal(canvas, x, y, w, h, .75f);
    canvas.Text(x + 40, y + 32, L"항해 일지", 26, Text, true);
    canvas.Text(x + 40, y + 74, ChapterLabel(world.planetIndex), 12, Dim);
    const float cw = HintWidth(canvas, L"J", L"닫기");
    Hint(canvas, x + w - 40 - cw, y + 38, L"J", L"닫기");
    Divider(canvas, x + 40, y + 108, w - 80);

    // Left column: what to do next.
    const float lx = x + 40, lw = 470;
    float ly = y + 132;
    canvas.Text(lx, ly, L"현재 목표", 12, Accent, true);
    ly += 26;
    Diamond(canvas, {lx + 5, ly + 12}, 6, Accent);
    ly += Lines(canvas, lx + 20, ly, Wrap(canvas, world.ObjectiveText(), lw - 20, 19, true), 19,
                Text, 28, true);
    ly += 26;
    canvas.Text(lx, ly, L"진행 중인 의뢰", 12, Info, true);
    if (world.planetIndex == 0)
    {
        const float tw = HintWidth(canvas, L"TAB", L"전환", 10);
        Hint(canvas, lx + lw - tw, ly - 4, L"TAB", L"전환", 10);
    }
    ly += 26;
    ly +=
        Lines(canvas, lx, ly, Wrap(canvas, world.ProjectText(), lw, 16, true), 16, Text, 24, true);
    ly += 6;
    ly += Lines(canvas, lx, ly, Wrap(canvas, world.ProjectHint(), lw, 13), 13, Sub, 21);
    const auto& history = world.ProjectHistory();
    if (!history.empty())
    {
        ly += 18;
        canvas.Text(lx, ly, L"최근 기록", 11, Dim, true);
        ly += 22;
        const size_t first = history.size() > 4 ? history.size() - 4 : 0;
        for (size_t i = first; i < history.size() && ly < y + h - 70; ++i)
        {
            canvas.Ellipse({lx + 4, ly + 9}, 2.5f, 2.5f, Dim);
            ly += Lines(canvas, lx + 16, ly, Wrap(canvas, history[i], lw - 16, 12), 12, Sub, 19);
            ly += 4;
        }
    }

    // Right column: who Liv has become.
    const float rx = x + 570, rw = 430;
    float ry = y + 132;
    RoundRect(canvas, rx - 20, ry - 16, rw + 40, 252, 14, Raised.Fade(.55f));
    canvas.Text(rx, ry, L"리브의 상태", 12, Xp, true);
    ry += 30;
    const auto& stats = world.stats;
    const std::pair<std::wstring, std::wstring> rows[] = {
        {L"레벨", stats.level >= PlayerStats::MaxLevel ? L"MAX" : std::to_wstring(stats.level)},
        {L"체력", std::to_wstring((int)std::ceil(stats.health)) + L" / " +
                      std::to_wstring((int)stats.MaxHealth())},
        {L"공격력", std::to_wstring((int)stats.Damage())},
        {L"연사 간격", std::to_wstring((int)std::round(1000 * stats.ShotInterval())) + L" ms"},
        {L"치명타", std::to_wstring((int)(stats.CriticalChance() * 100)) + L"%"},
        {L"사거리", std::to_wstring((int)stats.Range())},
        {L"무기 강화", L"+" + std::to_wstring(stats.weaponTier)},
        {L"처치 / 습득",
         std::to_wstring(world.kills) + L" / " + std::to_wstring(world.itemsCollected)},
    };
    for (int i = 0; i < 8; ++i)
    {
        const float colX = rx + (i % 2) * (rw * .5f + 10);
        const float rowY = ry + (i / 2) * 46.f;
        canvas.Text(colX, rowY, rows[i].first, 11, Dim);
        canvas.Text(colX, rowY + 16, rows[i].second, 16, Text, true);
    }
    ry += 4 * 46.f + 26;

    canvas.Text(rx, ry, L"특성", 12, Xp, true);
    ry += 26;
    const wchar_t* perkNames[] = {L"관통 사격", L"회피 사격", L"회수 전문가"};
    float px = rx;
    bool anyPerk = false;
    for (int i = 0; i < 3; ++i)
    {
        if (stats.perks[i])
        {
            px += Tag(canvas, px, ry, perkNames[i], Xp, 12) + 8;
            anyPerk = true;
        }
    }
    if (!anyPerk)
    {
        canvas.Text(rx, ry + 2, L"아직 없음 · 레벨 2 / 4 / 6에서 선택", 12, Dim);
    }
    ry += 46;

    canvas.Text(rx, ry, L"기억의 잔향  " + std::to_wstring(world.MemoryCount()) + L" / 3", 12,
                Accent, true);
    ry += 28;
    for (int i = 0; i < 3; ++i)
    {
        const bool found = world.found[i];
        Diamond(canvas, {rx + 6, ry + 10}, 6, found ? Accent : Raised);
        ry += Lines(canvas, rx + 22, ry,
                    Wrap(canvas, found ? Story::Memories[i].summary : L"아직 발견하지 못한 기록",
                         rw - 22, 13),
                    13, found ? Text : Dim, 20);
        ry += 10;
    }

    canvas.Text(x + 40, y + h - 34,
                L"MAP SEED " + std::to_wstring(world.mapSeed) +
                    L"  ·  성장은 탐사가 끝나면 저장되지 않습니다",
                11, Dim);
}

void Game::MapScreen()
{
    const float x = 175, y = 92, w = 1090, h = 716;
    Modal(canvas, x, y, w, h);
    const bool elysium = world.planetIndex == 0;
    const float titleX = x + (elysium ? 85 : 40);
    if (elysium)
    {
        canvas.Texture(elysiumNavigation, x + 36, y + 17, 44, 44);
    }
    canvas.Text(titleX, y + 28, L"행성 지도", 24, Text, true);
    canvas.Text(titleX + canvas.Measure(L"행성 지도", 24, true) + 14, y + 36,
                PlanetName(world.planetIndex), 14, Dim, true);
    const float cw = HintWidth(canvas, L"M", L"닫기");
    Hint(canvas, x + w - 40 - cw, y + 32, L"M", L"닫기");

    Diamond(canvas, {x + 46, y + 88}, 6, Accent);
    canvas.Text(x + 60, TextTop(y + 88, 15), world.ObjectiveText(), 15, Text, true);
    const bool travel = world.CanFastTravel();
    const std::wstring status = travel && !elysium ? L"빠른 이동 가능  ·  방문한 구역을 클릭하세요"
                                : travel           ? L"빠른 이동 가능  ·  방문한 마을을 클릭하세요"
                                : !elysium ? L"보스전·웨이브 중에는 빠른 이동을 쓸 수 없습니다"
                                : world.phase == ChapterPhase::Restoring
                                    ? L"빠른 이동 잠김  ·  마을을 가동하면 열립니다"
                                    : L"지금 단계에서는 빠른 이동을 쓸 수 없습니다";
    const float sw = canvas.Measure(status, 12, true) + 20;
    RoundRect(canvas, x + w - 40 - sw, y + 76, sw, 26, 13, (travel ? Health : Dim).Fade(.16f));
    canvas.Text(x + w - 40 - sw + 10, TextTop(y + 89, 12), status, 12, travel ? Health : Sub, true);

    const auto map = UiLayout::FullMap(world.planetIndex);
    RoundRect(canvas, map.x - 10, map.y - 12, map.w + 20, map.h + 24, 14, Ink.Fade(.7f));
    Map(map.x, map.y, map.w, map.h, true);
    if (elysium)
    {
        const int hoveredVillage = mouseInside ? MapVillageAt(mouse) : -1;
        const int currentVillage = world.VillageAt(world.PlayerPosition());
        const int focus = hoveredVillage >= 0 ? hoveredVillage : currentVillage;
        constexpr float gap = 10;
        constexpr int count = PlanetRules::VillageCount;
        const float cardWidth = (map.w - gap * (count - 1)) / count;
        const float cardHeight = cardWidth * 941 / 1672;
        const float cardY = map.y + map.h + 17;
        for (int village = 0; village < count; ++village)
        {
            const float cardX = map.x + village * (cardWidth + gap);
            const bool highlighted = focus == village;
            canvas.Rect(cardX - 1, cardY - 1, cardWidth + 2, cardHeight + 2,
                        highlighted ? Info : Raised);
            canvas.Texture(elysiumDistrictArt[village], cardX, cardY, cardWidth, cardHeight,
                           highlighted ? Color() : Color(0xc3d4ef));
            canvas.Rect(cardX, cardY + cardHeight - 25, cardWidth, 25, Ink.Fade(.88f));
            Center(canvas, cardX + cardWidth * .5f, cardY + cardHeight - 20,
                   world.monitoring.villages[village].name, 13, Text, true);
        }
    }

    const float ly = y + h - 46;
    Divider(canvas, x + 40, ly - 18, w - 80);
    float lx = x + 44;
    auto legend = [&](const std::wstring& label)
    {
        canvas.Text(lx + 16, TextTop(ly, 12), label, 12, Sub);
        lx += 16 + canvas.Measure(label, 12) + 30;
    };
    Diamond(canvas, {lx + 5, ly}, 6, Accent);
    legend(L"미복구 신호");
    Diamond(canvas, {lx + 5, ly}, 6, Health);
    legend(L"복구된 신호");
    canvas.Ellipse({lx + 5, ly}, 3.5f, 3.5f, Text);
    legend(L"기억의 잔향");
    canvas.Ellipse({lx + 5, ly}, 3.5f, 3.5f, Danger);
    legend(L"적");
    canvas.Ellipse({lx + 5, ly}, 4, 4, Info);
    legend(L"카엘");
    canvas.Triangle({lx + 5, ly - 6}, {lx + 9, ly + 4}, {lx + 1, ly + 4}, Text);
    legend(L"리브");
}

void Game::PauseMenu()
{
    const float x = 440, y = 150, w = 560, h = 600;
    Modal(canvas, x, y, w, h);
    Center(canvas, 720, y + 34, L"일시정지", 28, Text, true);
    Center(canvas, 720, y + 82, L"잠시, 별을 바라보며", 13, Dim);

    struct Row
    {
        const wchar_t *key, *label;
        bool primary;
    };

    const Row menu[] = {{L"ESC", L"계속하기", true},
                        {L"T", L"타이틀로 돌아가기", false},
                        {L"F11", L"전체화면 전환", false}};
    float ry = y + 122;
    for (const auto& row : menu)
    {
        RoundRect(canvas, x + 40, ry, w - 80, 44, 10, row.primary ? Accent.Fade(.16f) : Raised);
        KeyBadge(canvas, x + 56, ry + 11, row.key, 11);
        canvas.Text(x + 130, TextTop(ry + 22, 15), row.label, 15, row.primary ? Text : Sub,
                    row.primary);
        ry += 52;
    }

    ry += 14;
    canvas.Text(x + 40, ry, L"조작법", 12, Info, true);
    ry += 30;
    const HintItem controls[] = {
        {L"WASD", L"이동"},   {L"Shift", L"달리기"}, {L"좌클릭", L"사격"},  {L"Space", L"회피"},
        {L"Q", L"공명 탐지"}, {L"E", L"상호작용"},   {L"H", L"비상 보급"},  {L"TAB", L"의뢰 전환"},
        {L"M", L"지도"},      {L"J", L"일지"},       {L"휠", L"확대·축소"}, {L"ESC", L"일시정지"},
    };
    for (int i = 0; i < 12; ++i)
    {
        Hint(canvas, x + 40 + (i % 2) * 250.f, ry + (i / 2) * 32.f, controls[i].key,
             controls[i].label, 11);
    }
    Center(canvas, 720, y + h - 34,
           L"F7 에셋 다시 읽기  ·  F8 기존 그래픽과 비교  ·  지도·일지를 열면 시간이 멈춥니다", 11,
           Dim);
}

void Game::Title()
{
    // Translucent bands keep the illustrated sky visible on the right.
    for (int i = 0; i < 72; ++i)
    {
        canvas.Rect(i * 20.f, 0, 20, 900, Ink.Fade(.82f * (1 - i / 72.f)));
    }
    canvas.Text(106, 95, L"A JOURNEY TOWARD OUR OWN TOMORROW", 13, Accent, true);
    RoundRect(canvas, 108, 130, 80, 3, 1.5f, Accent);
    canvas.Text(100, 263, L"STAR", 84, Text, true);
    canvas.Text(100, 349, L"DRIFTER", 84, Text, true);
    canvas.Text(107, 462, L"기억을 잃어도, 내일은 선택할 수 있다.", 23, Text);
    canvas.Text(108, 510, ChapterLabel(0), 14, Sub);

    // Drawn exactly on the area Game::Click reacts to.
    const auto button = UiLayout::TitleButton;
    const float mid = button.y + button.h * .5f;
    const bool hover = button.Contains(mouse);
    RoundRect(canvas, button.x, button.y + 6, button.w, button.h, 14, Color(0x000000, .3f));
    RoundRect(canvas, button.x, button.y, button.w, button.h, 14, hover ? Color(0xffd77f) : Accent);
    canvas.Text(button.x + 26, TextTop(mid, 22), world.Started() ? L"여정 계속" : L"여정 시작", 22,
                Ink, true);
    const float ew = canvas.Measure(L"ENTER", 12, true) + 16;
    const float ex = button.x + button.w - 24 - ew;
    RoundRect(canvas, ex, mid - 12, ew, 24, 6, Ink.Fade(.85f));
    canvas.Text(ex + 8, TextTop(mid, 12), L"ENTER", 12, Accent, true);
    if (!world.Started())
    {
        float sx = 108;
        if (GameWorld::HasSaveFile())
        {
            sx += Hint(canvas, sx, 658, L"C", L"네메아 저장 이어하기", 13, Accent) + 22;
        }
        Hint(canvas, sx, 658, L"2", L"네메아 바로 시작 (디버그)", 13, Dim);
    }

    float hx = 108;
    for (const auto& item : std::vector<HintItem>{
             {L"WASD", L"이동"}, {L"좌클릭", L"사격"}, {L"Space", L"회피"}, {L"E", L"상호작용"}})
    {
        hx += Hint(canvas, hx, 690, item.key, item.label) + 22;
    }
    hx = 108;
    for (const auto& item :
         std::vector<HintItem>{{L"M", L"지도"}, {L"J", L"일지"}, {L"ESC", L"일시정지"}})
    {
        hx += Hint(canvas, hx, 728, item.key, item.label) + 22;
    }
    canvas.Text(106, 836, L"2.5D EXPLORATION RPG", 11, Dim);
}

void Game::Ending()
{
    if (world.planetIndex != 0)
    {
        NemeaEnding();
        return;
    }
    const float x = 340, y = 140, w = 760, h = 620;
    Modal(canvas, x, y, w, h, .6f);
    Center(canvas, 720, y + 48, L"CHAPTER 01 COMPLETE", 14, Accent, true);
    Center(canvas, 720, y + 84, L"다시 이어진 삶, 다음 별로", 36, Text, true);

    const std::wstring chips[] = {L"세 마을 복구", L"180초 생존", L"노마드 출항"};
    float total = 0;
    for (const auto& chip : chips)
    {
        total += canvas.Measure(chip, 13, true) + 16 + 10;
    }
    float cx = 720 - (total - 10) * .5f;
    for (const auto& chip : chips)
    {
        cx += Tag(canvas, cx, y + 168, chip, Health, 13) + 10;
    }

    RoundRect(canvas, x + 60, y + 206, w - 120, 96, 14, Raised.Fade(.7f));
    Center(canvas, 720, y + 226, L"“살아서 돌아왔구나, 리브. 이제 같이 떠나자.”", 20, Text);
    Center(canvas, 720, y + 264, L"카엘 · 노마드의 선장", 13, Accent);

    // Farewells from the three villages (스토리_대사.md 4.15).
    const std::pair<const wchar_t*, const wchar_t*> farewells[] = {
        {L"세라", L"길이 열렸으니, 이번엔 우리가 서로를 찾아갈게요."},
        {L"미라", L"다음에 오면 정원에서 딴 걸 먹여 줄게요."},
        {L"레온", L"…누나 대신 전한다. 고맙다."},
    };
    for (int i = 0; i < 3; ++i)
    {
        const float rowY = y + 316 + i * 32.f;
        const float left = x + 112;
        Portrait(left, rowY, 28, 28, SpeakerPortrait(farewells[i].first));
        canvas.Text(left + 40, TextTop(rowY + 14, 13), farewells[i].first, 13, Info, true);
        canvas.Text(left + 95, TextTop(rowY + 14, 14), farewells[i].second, 14, Sub);
    }
    Center(canvas, 720, y + 420, L"리브의 문양이 먼 유적 행성의 신호에 반응합니다.", 15, Text);
    Center(canvas, 720, y + 446, L"서명 'L'의 주인은 아직 모릅니다.", 13, Dim);

    const float bw = 320, by = y + 490;
    RoundRect(canvas, 720 - bw * .5f, by, bw, 58, 14, Accent);
    Center(canvas, 720, TextTop(by + 29, 19), L"ENTER  유적 행성에 착륙", 19, Ink, true);
    Center(canvas, 720, by + 82, L"성장 · 특성 · 고철 · 보급은 다음 행성으로 이어집니다.", 13, Dim);
}

void Game::Defeat()
{
    const float x = 420, y = 230, w = 600, h = 440;
    Modal(canvas, x, y, w, h, .82f);
    Center(canvas, 720, y + 40, L"탐사 중단", 14, Danger, true);
    Center(canvas, 720, y + 72, L"여정은 아직 끝나지 않았다", 28, Text, true);

    const std::wstring chips[] = {
        L"Lv." + std::to_wstring(world.stats.level), L"처치 " + std::to_wstring(world.kills),
        world.planetIndex != 0 ? L"기록 " + std::to_wstring(world.NemeaModulesDelivered()) + L" / 2"
                               : L"복구 " + std::to_wstring(world.RestoredCount()) + L" / 3"};
    float total = 0;
    for (const auto& chip : chips)
    {
        total += canvas.Measure(chip, 12, true) + 16 + 10;
    }
    float cx = 720 - (total - 10) * .5f;
    for (const auto& chip : chips)
    {
        cx += Tag(canvas, cx, y + 132, chip, Sub, 12) + 10;
    }

    const bool survival =
        world.phase == ChapterPhase::Survival || world.phase == ChapterPhase::Warning;
    const bool nemea = world.planetIndex != 0;
    const bool boss = world.BossFightActive();

    struct Row
    {
        std::wstring key, label, detail;
        bool primary;
    };

    std::vector<Row> rows;
    if (boss)
    {
        rows = {{L"R", L"보스전 재도전", L"협업·분석·구매는 그대로, 보스 직전으로", true},
                {L"C", L"거점으로 돌아가기", L"정비대에서 준비한 뒤 다시 도전", false}};
    }
    else if (nemea)
    {
        rows = {{L"R", L"거점에서 다시 출발",
                 world.WaveRunning() ? L"웨이브는 보상 없이 종료됩니다"
                                     : L"스토리·구매·성장은 그대로 유지됩니다",
                 true}};
    }
    else
    {
        rows = {{L"R", survival ? L"생존전 재도전" : L"같은 지형에서 다시",
                 survival ? L"복구와 준비는 그대로, 생존전 진입 직전으로"
                          : L"레벨과 아이템은 초기화됩니다",
                 true},
                {L"N", L"새로운 지형으로 시작", L"랜덤 지형을 새로 만듭니다", false}};
    }
    rows.push_back({L"ESC", L"종료", L"", false});
    float ry = y + 186;
    for (const auto& row : rows)
    {
        const float rh = row.detail.empty() ? 44.f : 58.f;
        RoundRect(canvas, x + 48, ry, w - 96, rh, 12, row.primary ? Accent.Fade(.16f) : Raised);
        KeyBadge(canvas, x + 66, ry + rh * .5f - 11, row.key, 12);
        const float tx = x + 130;
        if (row.detail.empty())
        {
            canvas.Text(tx, TextTop(ry + rh * .5f, 15), row.label, 15, Sub);
        }
        else
        {
            canvas.Text(tx, ry + 10, row.label, 15, row.primary ? Accent : Text, true);
            canvas.Text(tx, ry + 33, row.detail, 12, Sub);
        }
        ry += rh + 10;
    }
    Center(canvas, 720, y + h - 30, L"MAP SEED " + std::to_wstring(world.mapSeed), 11, Dim);
}
