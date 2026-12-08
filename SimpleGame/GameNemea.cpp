#include "stdafx.h"
#include "Game.h"
#include "UiKit.h"
#include "WorldPalette.h"
#include <algorithm>
#include <cmath>

// 네메아 presentation: model clips for NPCs and enemies, attack telegraphs, world overlays,
// the boss / wave HUD banner and the open-ending card. Game state lives in GameWorld.
namespace
{
    // A grid-space circle of radius r projects to an ellipse with these semi-axes (pixels).
    constexpr float CircleX = 59.4f, CircleY = 29.7f;

    std::string EnemyClip(const Enemy& enemy)
    {
        const bool boss = enemy.kind == EnemyKind::SealGuardian;
        if (enemy.state == EnemyState::Windup)
        {
            if (boss)
            {
                return enemy.pattern == BossPattern::Charge    ? "ChargeWindup"
                       : enemy.pattern == BossPattern::Barrage ? "BarrageWindup"
                                                               : "ShockwaveWindup";
            }
            switch (enemy.kind)
            {
                case EnemyKind::ShardCrawler:
                    return "SlashWindup";
                case EnemyKind::EchoGunner:
                    return "Aim";
                case EnemyKind::BreachRam:
                    return "Brace";
                default:
                    return "Deploy";
            }
        }
        if (enemy.state == EnemyState::Attack)
        {
            if (boss)
            {
                return enemy.pattern == BossPattern::Charge    ? "Charge"
                       : enemy.pattern == BossPattern::Barrage ? "Barrage"
                                                               : "Shockwave";
            }
            switch (enemy.kind)
            {
                case EnemyKind::ShardCrawler:
                    return "Slash";
                case EnemyKind::EchoGunner:
                    return "Fire";
                case EnemyKind::BreachRam:
                    return "Charge";
                default:
                    return "Discharge";
            }
        }
        if (enemy.state == EnemyState::Recover && enemy.kind == EnemyKind::BreachRam)
        {
            return "Recover";
        }
        return "";
    }

    Vec2 Rotate(Vec2 v, float radians)
    {
        const float c = std::cos(radians), s = std::sin(radians);
        return {v.x * c - v.y * s, v.x * s + v.y * c};
    }
} // namespace

void Game::UpdateNemeaModels()
{
    auto& n = world.nemea;
    if (world.planetIndex == 0)
    {
        n.gestures.clear();
        return;
    }
    auto modelOf = [&](ActorId parent) -> ModelActor*
    {
        const auto attached = modelAttachments.find(parent);
        return attached == modelAttachments.end() ? nullptr
                                                  : world.scene.Find<ModelActor>(attached->second);
    };
    for (const auto& enemy : world.scene.Actors<Enemy>())
    {
        auto* model = modelOf(enemy.Id());
        if (!model)
        {
            continue;
        }
        const std::string clip = EnemyClip(enemy);
        auto& current = nemeaClips[enemy.Id()];
        if (clip != current)
        {
            current = clip;
            if (clip.empty())
            {
                model->automaticLocomotion = true;
                model->Play("Idle");
            }
            else
            {
                model->PlayAction(clip, true);
            }
        }
        if (!clip.empty())
        {
            // Telegraphs face the locked direction, not the current position of Liv.
            const Vec2 direction = GameWorld::Unproject(enemy.lockDirection);
            model->yaw = std::atan2(direction.x, direction.y);
        }
    }
    for (const auto& gesture : n.gestures)
    {
        if (auto* model = modelOf(gesture.actor))
        {
            model->PlayAction(gesture.clip, true);
        }
    }
    n.gestures.clear();
    // Looping work poses while an NPC stands at its job; walking returns to locomotion.
    auto loop = [&](ActorId id, const std::string& clip)
    {
        auto* model = modelOf(id);
        if (!model)
        {
            return;
        }
        auto& current = nemeaClips[id];
        if (!clip.empty())
        {
            if (model->automaticLocomotion || current != clip)
            {
                model->PlayAction(clip, current != clip);
                current = clip;
            }
        }
        else if (!current.empty())
        {
            current.clear();
            model->automaticLocomotion = true;
            model->Play("Idle");
        }
    };
    const bool analyzing = n.stage == NemeaStage::Analyzing;
    loop(n.arin, analyzing && n.arinWalk.arrived ? "Analyze" : "");
    const bool rookWorking = (analyzing && n.rookWalk.arrived) ||
                             (n.stage == NemeaStage::Complete && n.rookWalk.arrived);
    loop(n.rook, rookWorking ? "Repair" : "");
    std::string picoPose;
    if (n.pico == PicoState::Blocked)
    {
        bool threat = false;
        const auto* pico = world.scene.Find(n.picoBot);
        for (const auto& enemy : world.scene.Actors<Enemy>())
        {
            threat =
                threat || (pico && GameWorld::Distance(enemy.Position(), pico->Position()) < 8);
        }
        picoPose = threat ? "Warning" : "Standby";
    }
    else if (analyzing && n.picoWalk.arrived)
    {
        picoPose = "Standby";
    }
    loop(n.picoBot, picoPose);
    loop(n.wardenTerminal, n.storyCompleted ? "Unlocked" : "Locked");
    if (auto* wreck = modelOf(n.wreck))
    {
        auto& current = nemeaClips[n.wreck];
        if (current != "Death")
        {
            // The defeated guardian stays where it fell, frozen at the end of its death clip.
            current = "Death";
            wreck->automaticLocomotion = false;
            wreck->Play("Death", false, true);
        }
    }
    if (nemeaClips.size() > 256)
    {
        for (auto it = nemeaClips.begin(); it != nemeaClips.end();)
        {
            it = world.scene.Find(it->first) ? std::next(it) : nemeaClips.erase(it);
        }
    }
}

void Game::DrawNemeaWarning(const Enemy& enemy)
{
    using namespace WorldPalette;
    const Vec2 foot = P(enemy.Position());
    if (enemy.elite)
    {
        canvas.Ellipse(foot, 28 * zoom, 13 * zoom, Gold.Fade(.6f), false, 2 * zoom);
    }
    if (enemy.state != EnemyState::Windup &&
        !(enemy.state == EnemyState::Attack && enemy.kind == EnemyKind::SealGuardian &&
          enemy.pattern == BossPattern::Charge))
    {
        return;
    }
    const float pulse = .5f + .25f * std::sin(world.time * 16);
    const Color warning = Red.Fade(pulse);
    const Vec2 direction = enemy.lockDirection;
    auto band = [&](float length, float width)
    {
        const Vec2 side = Vec2{-direction.y, direction.x} * (width * .5f * zoom);
        const Vec2 end = foot + direction * (length * zoom);
        canvas.Quad(foot + side, end + side, end - side, foot - side, Red.Fade(.14f + .1f * pulse));
        canvas.Line(foot + side, end + side, warning, 1.5f * zoom);
        canvas.Line(foot - side, end - side, warning, 1.5f * zoom);
    };
    auto circle = [&](Vec2 center, float radius, float progress)
    {
        const Vec2 p = P(center);
        canvas.Ellipse(p, radius * CircleX * zoom, radius * CircleY * zoom,
                       Red.Fade(.12f + .08f * pulse));
        canvas.Ellipse(p, radius * CircleX * zoom, radius * CircleY * zoom, warning, false,
                       2 * zoom);
        const float inner = radius * Clamp(progress, 0, 1);
        canvas.Ellipse(p, inner * CircleX * zoom, inner * CircleY * zoom, Red.Fade(.18f));
    };
    switch (enemy.kind)
    {
        case EnemyKind::ShardCrawler:
            band(52, 26);
            break;
        case EnemyKind::EchoGunner:
            for (float offset : {-.26f, 0.f, .26f})
            {
                const Vec2 source = P(enemy.Position(), 30);
                canvas.Line(source, source + Rotate(direction, offset) * (300 * zoom), warning,
                            1.5f * zoom);
            }
            break;
        case EnemyKind::BreachRam:
            band(380, 30);
            break;
        case EnemyKind::SealEmitter:
            circle(enemy.lockTarget, 1.35f, enemy.stateTime / 1.15f);
            break;
        default:
            if (enemy.pattern == BossPattern::Charge)
            {
                band(enemy.state == EnemyState::Attack ? 460 - enemy.travelled : 460, 58);
            }
            else if (enemy.pattern == BossPattern::Barrage)
            {
                const Vec2 source = P(enemy.Position(), 60);
                for (int i = 0; i < 7; ++i)
                {
                    const float angle = -.7f + 1.4f * i / 6;
                    canvas.Line(source, source + Rotate(direction, angle) * (260 * zoom), warning,
                                1.5f * zoom);
                }
            }
            else
            {
                circle(enemy.lockTarget, 2.4f, enemy.stateTime / 1.1f);
            }
            break;
    }
}

void Game::DrawNemeaWorld()
{
    using namespace WorldPalette;
    const auto& n = world.nemea;
    for (const auto& blast : n.blasts)
    {
        const float a = Clamp(blast.life / .45f, 0, 1);
        const float grow = 1 + (1 - a) * .25f;
        const Vec2 p = P(blast.position);
        canvas.QueueGlow(p, blast.radius * CircleX * zoom * grow,
                         blast.radius * CircleY * zoom * grow, Gold.Fade(.35f * a));
        canvas.Ellipse(p, blast.radius * CircleX * zoom * grow,
                       blast.radius * CircleY * zoom * grow, White.Fade(.6f * a), false, 3 * zoom);
    }
    // The closed bridge seal reads as an energy barrier, not only as a ruined wall.
    if (const auto* barrier = world.scene.Find<Prop>(n.coreBarrier); barrier && InView(*barrier))
    {
        const float half = barrier->Width() * .5f;
        const float glow = .45f + .25f * std::sin(world.time * 3 + barrier->Position().x);
        for (float z : {18.f, 42.f, 66.f})
        {
            canvas.Line(P(barrier->Position() + Vec2{-half, 0}, z),
                        P(barrier->Position() + Vec2{half, 0}, z), Teal.Fade(glow), 2 * zoom);
        }
    }
    if (n.stage == NemeaStage::Analyzing)
    {
        if (const auto* desk = world.scene.Find<Prop>(n.analysisDesk); desk && InView(*desk))
        {
            const Vec2 label = P(desk->Position(), 95);
            const float width = 72 * zoom;
            WorldText(label.x, label.y, L"기록 비교 중", 12, Teal);
            canvas.Rect(label.x - width / 2, label.y + 17 * zoom, width, 5 * zoom, Ink);
            canvas.Rect(label.x - width / 2, label.y + 17 * zoom,
                        width * Clamp(n.analysisTime / NemeaRules::AnalysisSeconds, 0, 1), 5 * zoom,
                        Teal);
        }
    }
    if (n.pico == PicoState::Blocked)
    {
        if (const auto* pico = world.scene.Find<Prop>(n.picoBot); pico && InView(*pico))
        {
            const Vec2 label = P(pico->Position(), 70);
            WorldText(label.x, label.y, L"운반 보류", 12, Gold);
        }
    }
    // Rook's workbench is easy to miss on the open map: label it while the shop can be used.
    if (world.NemeaShopAvailable())
    {
        if (const auto* bench = world.scene.Find<Prop>(n.workbench); bench && InView(*bench))
        {
            const Vec2 label = P(bench->Position(), 78);
            WorldText(label.x, label.y, L"정비대 · 스탯 강화", 12, Gold);
        }
    }
    if (n.storyCompleted && !n.wave.active)
    {
        if (const auto* relay = world.scene.Find<Prop>(n.waveRelay); relay && InView(*relay))
        {
            const float pulse = .35f + .25f * std::sin(world.time * 4);
            canvas.Ellipse(P(relay->Position()), 30 * zoom, 14 * zoom, Teal.Fade(pulse), false,
                           2 * zoom);
        }
    }
}

// Top-center banner: boss health, relay wave timer or analysis progress.
void Game::NemeaOverlay()
{
    using namespace Ui;
    const auto& n = world.nemea;
    if (world.view != View::Explore && world.view != View::Dialogue)
    {
        return;
    }
    if (n.stage == NemeaStage::BossFight && n.bossMaxHealth > 0)
    {
        const float w = 560, x = 720 - w * .5f, y = 22, h = 70;
        const bool enraged = n.bossPhase >= 2;
        Card(canvas, x, y, w, h, .92f, 14);
        RoundRect(canvas, x, y, w, 3, 1.5f, enraged ? Danger : Accent);
        canvas.Text(x + 22, y + 12, L"봉쇄 수호자", 15, Text, true);
        canvas.Text(x + 22 + canvas.Measure(L"봉쇄 수호자", 15, true) + 12, y + 14,
                    L"문지기 경계 집행체", 11, Sub);
        if (enraged)
        {
            const std::wstring tag = L"2단계 · 공격 가속";
            const float tw = canvas.Measure(tag, 11, true) + 16;
            Tag(canvas, x + w - 22 - tw, y + 10, tag, Danger, 11);
        }
        const float ratio = (std::max)(0.f, n.bossHealth / n.bossMaxHealth);
        Bar(canvas, x + 22, y + 42, w - 44, 12, ratio, enraged ? Danger : Accent);
        return;
    }
    if (n.wave.active)
    {
        const float w = 380, x = 720 - w * .5f, y = 22, h = 78;
        Card(canvas, x, y, w, h, .92f, 14);
        if (n.wave.warning > 0)
        {
            const float pulse = .6f + .4f * std::sin(world.time * 10);
            RoundRect(canvas, x, y, w, 3, 1.5f, Danger.Fade(pulse));
            Center(canvas, 720, y + 12, L"중계기 신호 송출", 13, Danger, true);
            Center(canvas, 720, y + 34,
                   L"기계 유도까지 " + std::to_wstring((int)std::ceil(n.wave.warning)) + L"초", 24,
                   Text, true);
            return;
        }
        const bool closing = n.wave.remaining <= 30;
        Center(canvas, 720, y + 10,
               L"중계기 웨이브 " + std::to_wstring(n.wave.round) + L"회차 · 처치 " +
                   std::to_wstring(n.wave.kills),
               12, Sub, true);
        Center(canvas, 720, y + 28, Clock(n.wave.remaining), 28, closing ? Health : Text, true);
        Bar(canvas, x + 24, y + h - 14, w - 48, 6, 1 - n.wave.remaining / NemeaRules::WaveSeconds,
            closing ? Health : Accent);
        return;
    }
    if (n.stage == NemeaStage::Analyzing)
    {
        const float w = 340, x = 720 - w * .5f, y = 22, h = 60;
        Card(canvas, x, y, w, h, .88f, 14);
        const bool safe = world.NemeaAreaSafe(n.arinDeskSpot, 8);
        Center(canvas, 720, y + 10,
               safe ? L"아린·로크·피코 · 기록 비교 중" : L"분석 중단 · 주변 위협", 12,
               safe ? Info : Danger, true);
        Bar(canvas, x + 24, y + 36, w - 48, 8, n.analysisTime / NemeaRules::AnalysisSeconds, Info);
    }
}

void Game::NemeaEnding()
{
    using namespace Ui;
    const float x = 340, y = 150, w = 760, h = 600;
    Modal(canvas, x, y, w, h, .6f);
    Center(canvas, 720, y + 48, L"CHAPTER 02 COMPLETE", 14, Accent, true);
    Center(canvas, 720, y + 84, L"남겨진 문장", 36, Text, true);

    const std::wstring chips[] = {L"두 기록 회수", L"봉쇄 수호자 처치", L"선택권 조항 복원"};
    float total = 0;
    for (const auto& chip : chips)
    {
        total += canvas.Measure(chip, 13, true) + 16 + 10;
    }
    float cx = 720 - (total - 10) * .5f;
    for (const auto& chip : chips)
    {
        cx += Tag(canvas, cx, y + 160, chip, Health, 13) + 10;
    }

    RoundRect(canvas, x + 60, y + 200, w - 120, 96, 14, Raised.Fade(.7f));
    Center(canvas, 720, y + 222, L"“...돌아오지 마.”", 22, Text);
    Center(canvas, 720, y + 260, L"미확인 신호 · 발신지 불명", 13, Danger);

    const std::pair<PortraitKind, const wchar_t*> farewells[] = {
        {PortraitKind::Arin, L"우리가 스스로 문을 열었다고요."},
        {PortraitKind::Rook, L"길이 늘었으니 비컨도 더 세워야죠."},
        {PortraitKind::Pico, L"경로 갱신. 다음 배달을 시작합니다."},
    };
    for (int i = 0; i < 3; ++i)
    {
        const float rowY = y + 318 + i * 40.f;
        Portrait(x + 120, rowY, 32, 32, farewells[i].first);
        canvas.Text(x + 166, rowY + 7, farewells[i].second, 15, Sub);
    }
    Center(canvas, 720, y + 456, L"리브의 항해는 계속됩니다.", 20, Accent, true);
    Center(canvas, 720, y + 490, L"자유 탐험 · 로크의 정비대 · 중계기 3분 웨이브가 열려 있습니다.",
           13, Sub);
    HintRow(canvas, 720, y + h - 52, {{L"ENTER", L"네메아로 돌아가기"}});
}
