// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Library.h"

#include <algorithm>

#include "Common.h"
#include "Settings.h"

namespace ff
{
std::string TabLabel(Tab tab)
{
  switch (tab.kind)
  {
  case Tab::All:
    return "All games";
  case Tab::ForConsole:
    return tab.console == Console::GameCube ? "GameCube" : ConsoleShortName(tab.console);
  case Tab::Favorites:
    return "Favorites";
  case Tab::Recent:
    return "Recently played";
  }
  return "";
}

std::vector<Tab> Library::Tabs() const
{
  std::vector<Tab> tabs{{Tab::All, Console::Unknown}};
  for (Console const console : kConsoles)
  {
    if (std::any_of(m_result.games.begin(), m_result.games.end(),
                    [console](GameEntry const& game) { return game.console == console; }))
      tabs.push_back({Tab::ForConsole, console});
  }
  tabs.push_back({Tab::Favorites, Console::Unknown});
  tabs.push_back({Tab::Recent, Console::Unknown});
  return tabs;
}

void Library::Apply(ScanResult&& result)
{
  m_result = std::move(result);
}

GameEntry const* Library::Find(std::string_view id) const
{
  for (const auto& game : m_result.games)
  {
    if (game.id == id)
      return &game;
  }
  return nullptr;
}

std::vector<GameEntry const*> Library::View(Tab tab, std::string_view query,
                                            Settings const& settings) const
{
  const std::string needle = ToLower(Trim(query));
  const Console console = tab.kind == Tab::ForConsole ? tab.console : Console::Unknown;

  std::vector<GameEntry const*> view;
  for (const auto& game : m_result.games)
  {
    if (console != Console::Unknown && game.console != console)
      continue;
    if (tab.kind == Tab::Favorites && !settings.IsFavorite(game.id))
      continue;
    if (tab.kind == Tab::Recent && settings.RecentRank(game.id) < 0)
      continue;
    if (!needle.empty())
    {
      const std::string haystack =
          ToLower(settings.TitleFor(game.id, game.title) + " " + game.game_id + " " +
                  Basename(game.path));
      if (haystack.find(needle) == std::string::npos)
        continue;
    }
    view.push_back(&game);
  }

  if (tab.kind == Tab::Recent)
  {
    std::sort(view.begin(), view.end(), [&settings](GameEntry const* left, GameEntry const* right) {
      return settings.RecentRank(left->id) < settings.RecentRank(right->id);
    });
  }
  else
  {
    std::sort(view.begin(), view.end(), [&settings](GameEntry const* left, GameEntry const* right) {
      return ToLower(settings.TitleFor(left->id, left->title)) <
             ToLower(settings.TitleFor(right->id, right->title));
    });
  }
  return view;
}
}  // namespace ff
