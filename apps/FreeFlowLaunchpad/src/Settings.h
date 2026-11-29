// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Scanner.h"

namespace ff
{
struct RecentEntry
{
  std::string id;
  std::int64_t when = 0;
};

// Small tab-separated store in LocalState\settings.dat. Favourites, play history, per-game
// title overrides and remembered folders must survive updates, so nothing here lives in the
// package.
class Settings
{
public:
  bool Load(std::wstring const& path);
  bool Save(std::wstring const& path) const;

  bool IsFavorite(std::string_view id) const;
  void ToggleFavorite(std::string_view id);
  int FavoriteCount() const { return static_cast<int>(m_favorites.size()); }

  void MarkPlayed(std::string_view id);
  int RecentRank(std::string_view id) const;
  std::vector<RecentEntry> const& Recent() const { return m_recent; }

  std::string TitleFor(std::string_view id, std::string const& fallback) const;
  void SetTitle(std::string_view id, std::string title);

  std::vector<RomSource> const& PickedSources() const { return m_picked; }
  void AddPickedSource(RomSource source);
  void RemovePickedSource(std::string_view id);

  // Simple named on/off switches (cover downloads, welcome shown, ...).
  bool Flag(std::string const& name, bool fallback) const;
  void SetFlag(std::string const& name, bool value);

private:
  std::unordered_map<std::string, bool> m_flags;
  std::vector<std::string> m_favorites;
  std::vector<RecentEntry> m_recent;
  std::unordered_map<std::string, std::string> m_titles;
  std::vector<RomSource> m_picked;
};
}  // namespace ff
