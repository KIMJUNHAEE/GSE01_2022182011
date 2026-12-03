#pragma once

// Game controls are independent of the window library's numeric key codes.

// Control characters the window layer delivers through Game::Key.
namespace KeyCode
{
    constexpr unsigned char Tab = 9;
    constexpr unsigned char Enter = 13;
    constexpr unsigned char Escape = 27;
} // namespace KeyCode

enum class SpecialKey
{
    None,
    Up,
    Down,
    Left,
    Right,
    ReloadModels,
    ToggleModels
};
