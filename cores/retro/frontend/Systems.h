// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The consoles the retro frontend runs, the libretro cores that can run each one (in order of
// preference), and the buttons of each console's controller.

#pragma once

#include <string>
#include <vector>

namespace ffretro
{
// RetroPad button ids (libretro.h), plus ids 16+ for controllers that have more buttons than a
// RetroPad; only FreeFlow's own cores (Mesen, melonDS) read those.
enum PadId
{
  PadB = 0,
  PadY = 1,
  PadSelect = 2,
  PadStart = 3,
  PadUp = 4,
  PadDown = 5,
  PadLeft = 6,
  PadRight = 7,
  PadA = 8,
  PadX = 9,
  PadL = 10,
  PadR = 11,
  PadL2 = 12,
  PadR2 = 13,
  PadL3 = 14,
  PadR3 = 15,
  PadExtra1 = 16,  // WonderSwan Y1..Y4
  PadExtra2 = 17,
  PadExtra3 = 18,
  PadExtra4 = 19,
  PadFastForward = 30,  // frontend hotkey, never sent to a core
};

struct Button
{
  int id;
  const char* label;
  const char* token;  // default Xbox control (ff_core.h binding token)
};

struct System
{
  unsigned bit;            // FF_CONSOLE_*
  const char* id;          // file names: bindings-<id>.ini
  const char* name;        // settings tab name, shown in the in-game menu
  std::vector<const char*> cores;  // libretro DLL base names, most preferred first
  std::vector<Button> buttons;
  bool digital = true;     // the left stick also drives the D-pad by default
};

const std::vector<System>& Systems();
const System* FindSystem(unsigned bit);
}  // namespace ffretro
