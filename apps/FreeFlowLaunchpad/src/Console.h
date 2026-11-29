// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <string_view>

namespace ff
{
enum class Console
{
  Unknown = 0,
  ThreeDS,
  GameCube,
  Wii,
  WiiU,
  NES,
  SNES,
  GB,
  GBC,
  GBA,
  NDS,
  N64,
};

// Library tab order: Nintendo by generation, then the other consoles.
inline constexpr std::array<Console, 11> kConsoles{
    Console::NES,  Console::SNES,  Console::N64,   Console::GB,  Console::GBC,  Console::GBA,
    Console::NDS,  Console::ThreeDS,  Console::GameCube, Console::Wii, Console::WiiU};

char const* ConsoleName(Console console);
char const* ConsoleShortName(Console console);
// Folder name used inside LocalState\ROMs and on USB drives.
char const* ConsoleFolderName(Console console);
Console ConsoleFromFolderName(std::string_view name);
// The FF_CONSOLE_* bit of ff_core.h.
unsigned ConsoleBit(Console console);
// The core's settings category that belongs to this console (the in-game menu shows only the
// running console's own one).
char const* ConsoleCategory(Console console);
}  // namespace ff
