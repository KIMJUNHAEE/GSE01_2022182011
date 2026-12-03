#pragma once
#include "Canvas.h"

// Colors for things drawn inside the world (actors, effects, labels above props).
// HUD and menus use Ui:: colors from UiKit.h instead.
namespace WorldPalette
{
    const Color Ink(0x08151c);     // shadows, outlines
    const Color White(0xe9eee6);   // highlights, flashes
    const Color Muted(0x879b9f);   // inactive details
    const Color Teal(0x70d7c7);    // player tech, working facilities
    const Color Gold(0xe8bd7b);    // quest props, critical hits
    const Color Red(0xf17d7c);     // enemies, hostile fire
    const Color Purple(0xb5a4ff);  // experience
    const Color Green(0x78e3aa);   // healing
} // namespace WorldPalette
