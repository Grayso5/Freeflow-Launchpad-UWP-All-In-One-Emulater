// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>

#include <imgui.h>

#include "Covers.h"
#include "Input.h"
#include "Library.h"
#include "Scanner.h"

namespace ff
{
class Settings;

struct UiContext
{
  Library const& library;
  Settings& settings;
  Covers& covers;
  bool scanning = false;
  unsigned core_consoles = 0;  // FF_CONSOLE_* bits a loaded core serves; 0 when none
  std::string rom_root;
  std::string package_family;
  std::string core_name;
  std::string build;  // compile stamp, so a console screenshot says which build is running
  std::string version;
};

// Draws the library, the settings page, the first-run guide and the search keyboard, and owns the
// focus that the controller moves. No pointer or keyboard state is kept here: everything arrives
// as Nav.
class Ui
{
public:
  void Handle(Nav const& nav);
  void Draw(UiContext const& ctx);

  bool TakeRescanRequest();
  bool TakeAddFolderRequest();
  // Set when a setting changed that should be written to disk now.
  bool TakeSaveRequest()
  {
    const bool requested = m_save;
    m_save = false;
    return requested;
  }
  // Set when the user pressed Play on a game a loaded core can run.
  bool TakeLaunch(std::string& path, Console& console);

  void Notify(std::string message);
  bool IsTyping() const { return m_searching; }

  // The "Starting..." screen is shown for a frame before the core takes the window over.
  void ShowLaunching(std::string title);
  void HideLaunching() { m_launching.clear(); }
  bool IsLaunching() const { return !m_launching.empty(); }

private:
  enum class Page
  {
    Library,
    Settings,
  };

  void ApplyPending(UiContext const& ctx, std::vector<GameEntry const*> const& view);
  void DrawBackdrop();
  void DrawHeader(UiContext const& ctx);
  void DrawTabs(UiContext const& ctx);
  void DrawGrid(UiContext const& ctx, std::vector<GameEntry const*> const& view);
  void DrawCard(UiContext const& ctx, ImVec2 top_left, ImVec2 size, GameEntry const& game,
                std::string const& title, bool focused);
  void DrawWelcome(UiContext const& ctx);
  void DrawEmptyTab(UiContext const& ctx);
  void DrawDetails(UiContext const& ctx, std::vector<GameEntry const*> const& view);
  void DrawFooter(UiContext const& ctx);
  void DrawSettings(UiContext const& ctx);
  void DrawSearch();
  void DrawToast();
  void DrawLaunching();
  void HandleSearch(Nav const& nav);
  void HandleSettings(Nav const& nav);
  void ActivateSetting(int row);
  void MoveFocus(int dx, int dy);
  void FooterAction(int index);
  void SetTab(int index);
  int TabIndex() const;

  Page m_page = Page::Library;
  Tab m_tab{};
  std::vector<Tab> m_tabs{Tab{}};
  float m_tab_scroll = 0.0f;
  int m_focus = 0;
  int m_view_count = 0;
  int m_columns = 6;
  bool m_tab_focus = false;
  int m_footer_focus = -1;  // -1 while the toolbar is not focused

  int m_settings_row = 0;
  bool m_settings_toggle_pending = false;
  bool m_settings_retry_covers = false;
  float m_info_scroll = 0.0f;

  bool m_searching = false;
  std::string m_query;
  int m_search_cursor = 0;

  bool m_pending_accept = false;
  bool m_pending_favorite = false;
  std::string m_launch_path;
  Console m_launch_console = Console::Unknown;
  bool m_rescan = false;
  bool m_add_folder = false;
  bool m_open_help = false;
  bool m_save = false;

  std::string m_launching;
  std::string m_notice;
  double m_notice_until = 0.0;
};
}  // namespace ff
