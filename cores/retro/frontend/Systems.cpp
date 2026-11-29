// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Systems.h"

#include "ff_core.h"

namespace ffretro
{
namespace
{
// Defaults follow the face-button positions, as RetroArch does: the Nintendo "A" (right) is the
// Xbox B button, "B" (bottom) is Xbox A, "X" (top) is Xbox Y and "Y" (left) is Xbox X.
const Button kDpad[] = {
    {PadUp, "Up", "DPAD_UP"},
    {PadDown, "Down", "DPAD_DOWN"},
    {PadLeft, "Left", "DPAD_LEFT"},
    {PadRight, "Right", "DPAD_RIGHT"},
};

std::vector<Button> With(std::initializer_list<Button> face)
{
  std::vector<Button> buttons(face);
  for (const Button& b : kDpad)
    buttons.push_back(b);
  return buttons;
}

std::vector<System> Build()
{
  std::vector<System> s;
  s.push_back({FF_CONSOLE_NES, "nes", "NES", {"mesen_libretro"},
               With({{PadA, "A", "B"}, {PadB, "B", "A"}, {PadSelect, "Select", "VIEW"}, {PadStart, "Start", "MENU"},
                     {PadX, "Turbo A", "Y"}, {PadY, "Turbo B", "X"}})});
  s.push_back({FF_CONSOLE_SNES, "snes", "SNES", {"snes9x_libretro", "mesen_libretro"},
               With({{PadA, "A", "B"}, {PadB, "B", "A"}, {PadX, "X", "Y"}, {PadY, "Y", "X"}, {PadL, "L", "LB"},
                     {PadR, "R", "RB"}, {PadSelect, "Select", "VIEW"}, {PadStart, "Start", "MENU"}})});
  s.push_back({FF_CONSOLE_GB, "gb", "Game Boy", {"sameboy_libretro", "mgba_libretro", "mesen_libretro"},
               With({{PadA, "A", "B"}, {PadB, "B", "A"}, {PadSelect, "Select", "VIEW"}, {PadStart, "Start", "MENU"}})});
  s.push_back({FF_CONSOLE_GBC, "gbc", "Game Boy Color", {"sameboy_libretro", "mgba_libretro", "mesen_libretro"},
               With({{PadA, "A", "B"}, {PadB, "B", "A"}, {PadSelect, "Select", "VIEW"}, {PadStart, "Start", "MENU"}})});
  s.push_back({FF_CONSOLE_GBA, "gba", "Game Boy Advance", {"mgba_libretro", "mesen_libretro"},
               With({{PadA, "A", "B"}, {PadB, "B", "A"}, {PadL, "L", "LB"}, {PadR, "R", "RB"},
                     {PadSelect, "Select", "VIEW"}, {PadStart, "Start", "MENU"}})});
  s.push_back({FF_CONSOLE_NDS, "nds", "Nintendo DS", {"melonds_libretro"},
               With({{PadA, "A", "B"}, {PadB, "B", "A"}, {PadX, "X", "Y"}, {PadY, "Y", "X"}, {PadL, "L", "LB"},
                     {PadR, "R", "RB"}, {PadSelect, "Select", "VIEW"}, {PadStart, "Start", "MENU"},
                     {PadR3, "Touch the screen (aim with the right stick)", "RT"}, {PadL3, "Swap screens", "LS"}})});
  return s;
}
}  // namespace

const std::vector<System>& Systems()
{
  static const std::vector<System> systems = Build();
  return systems;
}

const System* FindSystem(unsigned bit)
{
  for (const System& system : Systems())
  {
    if (system.bit == bit)
      return &system;
  }
  return nullptr;
}
}  // namespace ffretro
