// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "Scanner.h"

namespace ff
{
class Settings;

// A library tab: every game, one console, the favourites or the play history.
struct Tab
{
  enum Kind
  {
    All,
    ForConsole,
    Favorites,
    Recent,
  };
  Kind kind = All;
  Console console = Console::Unknown;

  bool operator==(Tab const& other) const { return kind == other.kind && console == other.console; }
  bool operator!=(Tab const& other) const { return !(*this == other); }
};

std::string TabLabel(Tab tab);
class Library
{
public:
  void Apply(ScanResult&& result);
  ScanResult const& Result() const { return m_result; }
  bool IsEmpty() const { return m_result.games.empty(); }

  GameEntry const* Find(std::string_view id) const;

  // All games, one tab per console that has games, then Favorites and Recently played.
  std::vector<Tab> Tabs() const;

  // Favourites and the play history come from the settings, so the view is filtered here.
  std::vector<GameEntry const*> View(Tab tab, std::string_view query,
                                     Settings const& settings) const;

private:
  ScanResult m_result;
};
}  // namespace ff
