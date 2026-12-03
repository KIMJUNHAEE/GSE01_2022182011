#pragma once
#include "Canvas.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// Shared HUD look: one palette and a handful of primitives so every screen reads the same.
// Colors carry meaning, not decoration:
//   Accent = 지금 해야 할 일(목표·선택),  Health = 체력·완료,  Danger = 위험·부족,
//   Info   = 도움·탐지·알림,          Xp     = 성장(레벨·경험치)
namespace Ui
{
    const Color Ink(0x0b0e14);       // panel base
    const Color Surface(0x151b25);   // modal body
    const Color Raised(0x232c3a);    // cards, empty bars
    const Color Hover(0x2f3b4d);     // hovered card
    const Color Text(0xf5f2ea);      // primary text
    const Color Sub(0xaab1bd);       // secondary text
    const Color Dim(0x6c7482);       // tertiary text, disabled
    const Color Accent(0xffc857);    // objective, primary action
    const Color Health(0x4ade80);
    const Color Danger(0xff5d5d);
    const Color Info(0x5cc8ff);
    const Color Xp(0x9b8cff);

    constexpr float Pi = 3.14159265f;

    inline float Clamp01(float x)
    {
        return (std::max)(0.f, (std::min)(1.f, x));
    }

    // Top of a text line whose visual middle sits on centerY.
    inline float TextTop(float centerY, int size)
    {
        return centerY - size * .66f;
    }

    // Rounded rectangle without overlapping pieces, so translucent fills stay even.
    inline void RoundRect(Canvas& c, float x, float y, float w, float h, float r, Color color)
    {
        r = (std::min)(r, (std::min)(w, h) * .5f);
        if (w <= 0 || h <= 0)
        {
            return;
        }
        if (r < 1)
        {
            c.Rect(x, y, w, h, color);
            return;
        }
        c.Rect(x + r, y, w - 2 * r, h, color);
        c.Rect(x, y + r, r, h - 2 * r, color);
        c.Rect(x + w - r, y + r, r, h - 2 * r, color);
        const Vec2 centers[4] = {{x + r, y + r}, {x + w - r, y + r}, {x + w - r, y + h - r},
                                 {x + r, y + h - r}};
        const float start[4] = {Pi, Pi * 1.5f, 0, Pi * .5f};
        constexpr int Steps = 5;
        for (int i = 0; i < 4; ++i)
        {
            for (int s = 0; s < Steps; ++s)
            {
                const float a0 = start[i] + s * (Pi * .5f / Steps);
                const float a1 = a0 + Pi * .5f / Steps;
                c.Triangle(centers[i], centers[i] + Vec2{std::cos(a0) * r, std::sin(a0) * r},
                           centers[i] + Vec2{std::cos(a1) * r, std::sin(a1) * r}, color);
            }
        }
    }

    // HUD panel: dark glass with a faint top highlight.
    inline void Card(Canvas& c, float x, float y, float w, float h, float alpha = .82f,
                     float r = 12)
    {
        RoundRect(c, x, y, w, h, r, Ink.Fade(alpha));
        c.Rect(x + r, y, w - 2 * r, 1, Color(0xffffff, .07f));
    }

    inline void Bar(Canvas& c, float x, float y, float w, float h, float ratio, Color fill,
                    Color back = Raised)
    {
        ratio = Clamp01(ratio);
        RoundRect(c, x, y, w, h, h * .5f, back);
        if (ratio > 0)
        {
            RoundRect(c, x, y, (std::max)(h, w * ratio), h, h * .5f, fill);
        }
    }

    inline void Diamond(Canvas& c, Vec2 p, float size, Color color)
    {
        c.Quad(p + Vec2{0, -size}, p + Vec2{size, 0}, p + Vec2{0, size}, p + Vec2{-size, 0},
               color);
    }

    inline float KeyWidth(Canvas& c, const std::wstring& key, int size = 12)
    {
        const float h = size + 10.f;
        return (std::max)(h, c.Measure(key, size, true) + 14);
    }

    // Light keycap with dark glyph: the most readable way to say "press this".
    inline float KeyBadge(Canvas& c, float x, float y, const std::wstring& key, int size = 12,
                          bool enabled = true)
    {
        const float h = size + 10.f, w = KeyWidth(c, key, size);
        RoundRect(c, x, y + 2, w, h, 5, Color(0x000000, .35f));
        RoundRect(c, x, y, w, h, 5, enabled ? Text : Dim);
        const float tw = c.Measure(key, size, true);
        c.Text(x + (w - tw) * .5f, TextTop(y + h * .5f, size), key, size, Ink, true);
        return w;
    }

    inline float HintWidth(Canvas& c, const std::wstring& key, const std::wstring& label,
                           int size = 12)
    {
        return KeyWidth(c, key, size) + 7 + c.Measure(label, size + 1);
    }

    // [KEY] label — returns the width so hints can be laid out in a row.
    inline float Hint(Canvas& c, float x, float y, const std::wstring& key,
                      const std::wstring& label, int size = 12, Color labelColor = Sub)
    {
        const float w = KeyBadge(c, x, y, key, size);
        c.Text(x + w + 7, TextTop(y + (size + 10) * .5f, size + 1), label, size + 1, labelColor);
        return HintWidth(c, key, label, size);
    }

    struct HintItem
    {
        std::wstring key, label;
    };

    // A centered row of key hints, e.g. footers of modal screens.
    inline void HintRow(Canvas& c, float centerX, float y, const std::vector<HintItem>& items,
                        int size = 12, float gap = 26)
    {
        float total = 0;
        for (const auto& item : items)
        {
            total += HintWidth(c, item.key, item.label, size) + gap;
        }
        float x = centerX - (total - gap) * .5f;
        for (const auto& item : items)
        {
            x += Hint(c, x, y, item.key, item.label, size) + gap;
        }
    }

    inline void Center(Canvas& c, float x, float y, const std::wstring& text, int size,
                       Color color, bool bold = false)
    {
        c.Text(x - c.Measure(text, size, bold) * .5f, y, text, size, color, bold);
    }

    inline void Right(Canvas& c, float right, float y, const std::wstring& text, int size,
                      Color color, bool bold = false)
    {
        c.Text(right - c.Measure(text, size, bold), y, text, size, color, bold);
    }

    // Small rounded tag with text, e.g. "Lv.12" or "보유".
    inline float Tag(Canvas& c, float x, float y, const std::wstring& text, Color color,
                     int size = 11)
    {
        const float w = c.Measure(text, size, true) + 16, h = size + 9.f;
        RoundRect(c, x, y, w, h, h * .5f, color.Fade(.18f));
        c.Text(x + 8, TextTop(y + h * .5f, size), text, size, color, true);
        return w;
    }

    // Word wrap; explicit newlines are honored.
    inline std::vector<std::wstring> Wrap(Canvas& c, const std::wstring& text, float width,
                                          int size, bool bold = false)
    {
        std::vector<std::wstring> lines;
        std::wstring line, word;
        auto append = [&]()
        {
            if (word.empty())
            {
                return;
            }
            if (!line.empty() && c.Measure(line + word, size, bold) > width)
            {
                lines.push_back(line);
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
                lines.push_back(line);
                line.clear();
                continue;
            }
            word += ch;
            if (ch == L' ')
            {
                append();
            }
        }
        append();
        if (!line.empty())
        {
            lines.push_back(line);
        }
        return lines;
    }

    // Draws wrapped text and returns the height used.
    inline float Lines(Canvas& c, float x, float y, const std::vector<std::wstring>& lines,
                       int size, Color color, float lineHeight, bool bold = false)
    {
        for (size_t i = 0; i < lines.size(); ++i)
        {
            c.Text(x, y + i * lineHeight, lines[i], size, color, bold);
        }
        return lines.size() * lineHeight;
    }

    inline std::wstring Clock(float seconds)
    {
        const int s = (std::max)(0, (int)std::ceil(seconds));
        return std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60);
    }

    // Shared modal backdrop + body. Returns nothing; callers lay out inside (x, y, w, h).
    inline void Modal(Canvas& c, float x, float y, float w, float h, float dim = .72f)
    {
        c.Fill(Color(0x05070b, dim));
        RoundRect(c, x, y + 6, w, h, 18, Color(0x000000, .35f));
        RoundRect(c, x, y, w, h, 18, Surface.Fade(.98f));
        c.Rect(x + 18, y, w - 36, 1, Color(0xffffff, .08f));
    }

    inline void Divider(Canvas& c, float x, float y, float w)
    {
        c.Rect(x, y, w, 1, Color(0xffffff, .08f));
    }
} // namespace Ui

// Hit areas shared by drawing code and input code. A screen element and the area that reacts to
// the mouse must come from the same numbers, otherwise "what you see" and "what you click" drift.
namespace UiLayout
{
    struct Box
    {
        float x, y, w, h;

        bool Contains(Vec2 p) const
        {
            return p.x >= x && p.x <= x + w && p.y >= y && p.y < y + h;
        }
    };

    // Top-right minimap: clicking opens the full map, and aiming/firing is ignored there.
    constexpr float MinimapLeft = 1180, MinimapBottom = 226;

    inline bool OverMinimap(Vec2 p)
    {
        return p.x > MinimapLeft && p.y < MinimapBottom;
    }

    // Title screen "start" button.
    constexpr Box TitleButton = {100, 581, 345, 67};

    // Dialogue choices (two rows).
    constexpr float ChoiceLeft = 120, ChoiceRight = 1320, ChoiceTop = 699;
    constexpr float ChoiceStride = 66, ChoiceHeight = 56;

    inline Box Choice(int index)
    {
        return {ChoiceLeft, ChoiceTop + index * ChoiceStride, ChoiceRight - ChoiceLeft,
                ChoiceHeight};
    }

    // Perk / workshop cards (three rows). The whole stride reacts, not only the drawn card.
    constexpr float CardLeft = 420, CardRight = 1020, CardTop = 280, CardStride = 100;
    constexpr float CardHeight = 86;
    constexpr int CardCount = 3;

    inline Box CardHitArea(int index)
    {
        return {CardLeft, CardTop + index * CardStride, CardRight - CardLeft, CardStride};
    }

    // Index of the card under p, or -1.
    inline int CardAt(Vec2 p)
    {
        for (int i = 0; i < CardCount; ++i)
        {
            if (CardHitArea(i).Contains(p))
            {
                return i;
            }
        }
        return -1;
    }
} // namespace UiLayout
