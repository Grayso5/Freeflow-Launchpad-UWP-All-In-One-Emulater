// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Console.h"

#include "Common.h"
#include "ff_core.h"

namespace ff
{
namespace
{
struct ConsoleInfo
{
  Console console;
  char const* name;
  char const* short_name;
  char const* folder;
  unsigned bit;
  char const* category;
  // Other folder names people use for the same console.
  std::array<char const*, 4> aliases;
};

constexpr ConsoleInfo kInfo[] = {
    {Console::ThreeDS, "Nintendo 3DS", "3DS", "3DS", FF_CONSOLE_3DS, "3DS", {"N3DS", "Nintendo3DS"}},
    {Console::GameCube, "Nintendo GameCube", "GC", "GameCube", FF_CONSOLE_GAMECUBE, "GameCube", {"GCN", "NGC"}},
    {Console::Wii, "Nintendo Wii", "Wii", "Wii", FF_CONSOLE_WII, "Wii", {}},
    {Console::WiiU, "Nintendo Wii U", "Wii U", "WiiU", FF_CONSOLE_WIIU, "Wii U", {"Wii_U"}},
    {Console::NES, "Nintendo Entertainment System", "NES", "NES", FF_CONSOLE_NES, "NES", {"Famicom", "FC", "FDS"}},
    {Console::SNES, "Super Nintendo", "SNES", "SNES", FF_CONSOLE_SNES, "SNES", {"SuperFamicom", "SFC", "SuperNintendo"}},
    {Console::GB, "Game Boy", "GB", "GB", FF_CONSOLE_GB, "Game Boy", {"GameBoy"}},
    {Console::GBC, "Game Boy Color", "GBC", "GBC", FF_CONSOLE_GBC, "Game Boy Color", {"GameBoyColor"}},
    {Console::GBA, "Game Boy Advance", "GBA", "GBA", FF_CONSOLE_GBA, "Game Boy Advance", {"GameBoyAdvance"}},
    {Console::NDS, "Nintendo DS", "DS", "NDS", FF_CONSOLE_NDS, "Nintendo DS", {"DS", "NintendoDS"}},
    {Console::N64, "Nintendo 64", "N64", "N64", FF_CONSOLE_N64, "Nintendo 64", {"Nintendo64"}},



};

ConsoleInfo const* Find(Console console)
{
  for (ConsoleInfo const& info : kInfo)
  {
    if (info.console == console)
      return &info;
  }
  return nullptr;
}
}  // namespace

char const* ConsoleName(Console console)
{
  ConsoleInfo const* info = Find(console);
  return info ? info->name : "Unknown";
}

char const* ConsoleShortName(Console console)
{
  ConsoleInfo const* info = Find(console);
  return info ? info->short_name : "?";
}

char const* ConsoleFolderName(Console console)
{
  ConsoleInfo const* info = Find(console);
  return info ? info->folder : "";
}

unsigned ConsoleBit(Console console)
{
  ConsoleInfo const* info = Find(console);
  return info ? info->bit : 0u;
}

char const* ConsoleCategory(Console console)
{
  ConsoleInfo const* info = Find(console);
  return info ? info->category : "";
}

Console ConsoleFromFolderName(std::string_view name)
{
  for (ConsoleInfo const& info : kInfo)
  {
    if (EqualsInsensitive(name, info.folder) || EqualsInsensitive(name, info.short_name) ||
        EqualsInsensitive(name, info.name))
      return info.console;
    for (char const* alias : info.aliases)
    {
      if (alias && EqualsInsensitive(name, alias))
        return info.console;
    }
  }
  return Console::Unknown;
}
}  // namespace ff
