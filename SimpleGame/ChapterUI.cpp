#include "stdafx.h"
#include "Game.h"
#include "UiKit.h"
#include <cmath>

using namespace Ui;

// Chapter banner: only appears when the chapter's clock matters (warning → survival → departure).
// Dash cooldown, scrap and supplies live in the regular HUD.
void Game::ChapterOverlay()
{
    if (world.planetIndex != 0)
    {
        NemeaOverlay();
        return;
    }
    if (world.phase == ChapterPhase::Restoring)
    {
        return;
    }
    const float w = 360, x = 720 - w * .5f, y = 22, h = 74;
    if (world.phase == ChapterPhase::Warning)
    {
        const float pulse = .6f + .4f * std::sin(world.time * 10);
        Card(canvas, x, y, w, h, .92f, 14);
        RoundRect(canvas, x, y, w, 3, 1.5f, Danger.Fade(pulse));
        Center(canvas, 720, y + 12, L"추적 신호 감지", 13, Danger, true);
        Center(canvas, 720, y + 32,
               L"추격 시작까지 " + std::to_wstring((int)std::ceil(world.warningRemaining)) + L"초",
               24, Text, true);
        return;
    }
    if (world.phase == ChapterPhase::Survival)
    {
        const bool closing = world.survivalRemaining <= 30;
        Card(canvas, x, y, w, h, .9f, 14);
        Center(canvas, 720, y + 10, L"도약 충전까지 생존", 12, Sub, true);
        Center(canvas, 720, y + 26, Clock(world.survivalRemaining), 28, closing ? Health : Text,
               true);
        Bar(canvas, x + 24, y + h - 14, w - 48, 6, 1 - world.survivalRemaining / 180,
            closing ? Health : Accent);
        return;
    }
    // Departure ready / departing.
    Card(canvas, x, y, w, h, .9f, 14);
    RoundRect(canvas, x, y, w, 3, 1.5f, Health);
    Center(canvas, 720, y + 12, L"도약 충전 완료", 13, Health, true);
    const float hw = HintWidth(canvas, L"E", L"노마드에 탑승", 13);
    Hint(canvas, 720 - hw * .5f, y + 36, L"E", L"노마드에 탑승", 13, Text);
}

void Game::UpgradeMenu()
{
    const bool perks = world.view == View::Perks;
    const auto& stats = world.stats;
    const float x = 380, y = 140, w = 680, h = 590;
    Modal(canvas, x, y, w, h, .8f);

    if (perks)
    {
        Center(canvas, 720, y + 30, L"LEVEL UP", 13, Xp, true);
        Center(canvas, 720, y + 54, L"새로운 특성을 하나 고르세요", 26, Text, true);
        Center(canvas, 720, y + 100, L"고르는 동안 시간이 멈춥니다", 13, Sub);
    }
    else
    {
        const bool nemea = world.planetIndex != 0;
        Center(canvas, 720, y + 30, nemea ? L"ROOK'S WORKBENCH" : L"HARBOR WORKSHOP", 13, Info,
               true);
        Center(canvas, 720, y + 54, nemea ? L"로크의 정비대 · 영구 강화" : L"흑항 정비소", 26, Text,
               true);
        const std::wstring owned = L"보유 고철  " + std::to_wstring(stats.scrap);
        const float ow = canvas.Measure(owned, 14, true) + 40;
        RoundRect(canvas, 720 - ow * .5f, y + 96, ow, 28, 14, Accent.Fade(.14f));
        Diamond(canvas, {720 - ow * .5f + 16, y + 110}, 5, Accent);
        canvas.Text(720 - ow * .5f + 28, TextTop(y + 110, 14), owned, 14, Accent, true);
    }

    const wchar_t* perkNames[] = {L"관통 사격", L"회피 사격", L"회수 전문가"};
    const wchar_t* perkHints[] = {L"탄환이 적 하나를 관통합니다. 지형에는 막힙니다.",
                                  L"회피 후 2초 안의 첫 사격 피해가 80% 증가합니다.",
                                  L"습득 범위 +50%, 회복 아이템 효과 +40%."};
    const bool nemeaShop = !perks && world.planetIndex != 0;
    std::wstring shopNames[] = {L"전신 회복", L"무기 강화 +1", L"비상 보급 +1"};
    std::wstring shopHints[] = {L"리브의 체력을 최대로 회복합니다.",
                                L"공격력과 연사 속도가 오릅니다. 최대 +20.",
                                L"H로 사용해 체력 45% 회복. 최대 3개 휴대."};
    // Mirrors GameWorld::BuyUpgrade / BuyStat so the menu shows why an option is unavailable.
    int costs[] = {5, 12, 8};
    bool maxed[] = {stats.health >= stats.MaxHealth(),
                    stats.weaponTier >= PlayerStats::MaxWeaponTier, stats.supplies >= 3};
    const wchar_t* maxedLabel[] = {L"체력 가득", L"최대 강화", L"최대 보유"};
    if (nemeaShop)
    {
        // 네메아: permanent stat levels bought with scrap (NemeaRules shop table).
        const wchar_t* names[] = {L"보호 장비 · 최대 체력", L"무기 출력 · 공격력",
                                  L"구동부 경량화 · 이동 속도"};
        const wchar_t* effects[] = {L"최대 체력 +12", L"공격력 +8%", L"이동 속도 +4%"};
        for (int i = 0; i < 3; ++i)
        {
            const int level = stats.upgrades[i];
            const int cap = NemeaRules::ShopMaxLevel[i];
            shopNames[i] = std::wstring(names[i]) + L"  Lv." + std::to_wstring(level) + L" / " +
                           std::to_wstring(cap);
            shopHints[i] = level >= cap ? L"장비가 버틸 수 있는 한계에 도달했습니다."
                                        : L"다음 단계: " + std::wstring(effects[i]) +
                                              L" (영구, 사망·재실행에도 유지)";
            costs[i] = NemeaRules::ShopCost(i, level);
            maxed[i] = level >= cap;
            maxedLabel[i] = L"최대 단계";
        }
    }

    // Card rows come from UiLayout, the same areas Game::Click reacts to.
    for (int i = 0; i < UiLayout::CardCount; ++i)
    {
        const auto area = UiLayout::CardHitArea(i);
        const float cx = area.x, cy = area.y, cw = area.w, ch = UiLayout::CardHeight;
        const bool owned = perks && stats.perks[i];
        const bool blocked = owned || (!perks && (maxed[i] || stats.scrap < costs[i]));
        const bool hover = !blocked && area.Contains(mouse);
        RoundRect(canvas, cx, cy, cw, ch, 14, hover ? Hover : Raised.Fade(blocked ? .5f : 1.f));
        if (hover)
        {
            RoundRect(canvas, cx, cy + 18, 4, ch - 36, 2, perks ? Xp : Accent);
        }
        const Color badge = blocked ? Dim : perks ? Xp : Accent;
        RoundRect(canvas, cx + 18, cy + 21, 44, 44, 10, badge);
        Center(canvas, cx + 40, TextTop(cy + 43, 20), std::to_wstring(i + 1), 20, Ink, true);
        canvas.Text(cx + 80, cy + 16, perks ? perkNames[i] : shopNames[i], 18, blocked ? Sub : Text,
                    true);
        canvas.Text(cx + 80, cy + 50, perks ? perkHints[i] : shopHints[i], 13, blocked ? Dim : Sub);

        // Right-side status: price, or why it can't be picked.
        std::wstring status;
        Color statusColor = Accent;
        if (owned)
        {
            status = L"보유 중";
            statusColor = Dim;
        }
        else if (!perks && maxed[i])
        {
            status = maxedLabel[i];
            statusColor = Dim;
        }
        else if (!perks)
        {
            status = L"고철 " + std::to_wstring(costs[i]);
            statusColor = stats.scrap >= costs[i] ? Accent : Danger;
        }
        if (!status.empty())
        {
            const float tw = canvas.Measure(status, 12, true) + 16;
            Tag(canvas, cx + cw - 18 - tw, cy + 16, status, statusColor, 12);
        }
    }

    if (perks)
    {
        HintRow(canvas, 720, y + h - 52, {{L"1-3", L"또는 클릭해서 선택"}});
    }
    else
    {
        if (nemeaShop)
        {
            Center(canvas, 720, y + h - 86, L"웨이브와 보스전 중에는 정비대를 쓸 수 없습니다.", 12,
                   Dim);
        }
        HintRow(canvas, 720, y + h - 52, {{L"1-3", L"구매"}, {L"ESC", L"닫기"}});
    }
}
