// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Ui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>

#include "Common.h"
#include "Console.h"
#include "Log.h"
#include "Settings.h"
#include "ff_menu_imgui.h"

namespace ff
{
namespace
{
// ---- Palette: black with red --------------------------------------------------------------------
constexpr ImU32 kBg = IM_COL32(8, 8, 10, 255);
constexpr ImU32 kPanel = IM_COL32(19, 19, 23, 255);
constexpr ImU32 kPanelHi = IM_COL32(30, 30, 36, 255);
constexpr ImU32 kBorder = IM_COL32(44, 44, 52, 255);
constexpr ImU32 kRed = IM_COL32(229, 32, 46, 255);
constexpr ImU32 kRedHi = IM_COL32(255, 70, 78, 255);
constexpr ImU32 kRedDeep = IM_COL32(140, 12, 26, 255);
constexpr ImU32 kText = IM_COL32(245, 245, 248, 255);
constexpr ImU32 kMuted = IM_COL32(160, 160, 172, 255);
constexpr ImU32 kDim = IM_COL32(100, 100, 112, 255);
constexpr ImU32 kGold = IM_COL32(252, 205, 64, 255);
constexpr ImU32 kWarning = IM_COL32(255, 178, 66, 255);
constexpr ImU32 kGood = IM_COL32(84, 214, 120, 255);

constexpr float kMargin = 56.0f;
constexpr float kHeaderHeight = 104.0f;
constexpr float kTabsHeight = 64.0f;
constexpr float kDetailsHeight = 112.0f;
constexpr float kFooterHeight = 66.0f;
constexpr int kSearchColumns = 10;
constexpr char kSearchKeys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -.";
constexpr int kSearchKeyCount = static_cast<int>(sizeof(kSearchKeys)) - 1;
constexpr int kSearchActionCount = 3;
constexpr int kFooterActions = 5;
constexpr int kSettingsRows = 6;

struct ConsoleStyle
{
  ImU32 top;
  ImU32 bottom;
  ImU32 chip;
};

ConsoleStyle StyleFor(Console console)
{
  const auto style = [](int r, int g, int b) {
    return ConsoleStyle{IM_COL32(r, g, b, 255), IM_COL32(r * 3 / 10, g * 3 / 10, b * 3 / 10, 255),
                        IM_COL32(std::min(255, r + 26), std::min(255, g + 14), std::min(255, b + 16), 255)};
  };
  switch (console)
  {
  case Console::ThreeDS:
    return {IM_COL32(196, 40, 52, 255), IM_COL32(64, 12, 20, 255), IM_COL32(222, 52, 66, 255)};
  case Console::GameCube:
    return {IM_COL32(104, 88, 190, 255), IM_COL32(30, 24, 70, 255), IM_COL32(122, 104, 214, 255)};
  case Console::Wii:
    return {IM_COL32(48, 168, 196, 255), IM_COL32(12, 52, 70, 255), IM_COL32(52, 178, 208, 255)};
  case Console::WiiU:
    return {IM_COL32(52, 112, 220, 255), IM_COL32(14, 34, 84, 255), IM_COL32(64, 126, 236, 255)};
  case Console::NES:
    return style(178, 46, 46);
  case Console::SNES:
    return style(112, 86, 168);
  case Console::GB:
    return style(118, 140, 62);
  case Console::GBC:
    return style(200, 120, 40);
  case Console::GBA:
    return style(88, 76, 170);
  case Console::NDS:
    return style(140, 140, 150);
  case Console::N64:
    return style(38, 150, 84);
  default:
    return {IM_COL32(84, 92, 110, 255), IM_COL32(34, 38, 50, 255), IM_COL32(120, 126, 140, 255)};
  }
}

ImFont* Font()
{
  return ImGui::GetFont();
}

float TextWidth(std::string const& text, float size)
{
  return Font()->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

std::string Ellipsize(std::string const& text, float width, float size)
{
  if (TextWidth(text, size) <= width)
    return text;
  std::string out = text;
  while (out.size() > 1 && TextWidth(out + "...", size) > width)
    out.pop_back();
  return out + "...";
}

void Label(ImDrawList* draw, ImVec2 position, ImU32 color, std::string const& text, float size)
{
  draw->AddText(Font(), size, position, color, text.c_str());
}

void Bold(ImDrawList* draw, ImVec2 position, ImU32 color, std::string const& text, float size)
{
  draw->AddText(Font(), size, position, color, text.c_str());
  draw->AddText(Font(), size, {position.x + size * 0.035f, position.y}, color, text.c_str());
}

// Wraps text inside a fixed width, returning the height it used.
float Paragraph(ImDrawList* draw, ImVec2 position, ImU32 color, std::string const& text, float width,
                float size, float line_height)
{
  float y = position.y;
  size_t begin = 0;
  while (begin <= text.size())
  {
    size_t end = text.find('\n', begin);
    const bool explicit_break = end != std::string::npos;
    if (!explicit_break)
      end = text.size();
    std::string line = text.substr(begin, end - begin);

    while (TextWidth(line, size) > width)
    {
      size_t cut = std::string::npos;
      for (size_t i = line.size(); i-- > 0;)
      {
        if (line[i] == ' ' && TextWidth(line.substr(0, i), size) <= width)
        {
          cut = i;
          break;
        }
      }
      if (cut == std::string::npos)
        cut = std::min<size_t>(line.size(), 40);
      Label(draw, {position.x, y}, color, line.substr(0, cut), size);
      y += line_height;
      line = line.substr(std::min(cut + 1, line.size()));
    }
    Label(draw, {position.x, y}, color, line, size);
    y += line_height;
    if (!explicit_break)
      break;
    begin = end + 1;
  }
  return y - position.y;
}

size_t CountFor(ScanResult const& result, Console console)
{
  return static_cast<size_t>(
      std::count_if(result.games.begin(), result.games.end(),
                    [console](GameEntry const& game) { return game.console == console; }));
}

size_t CountForSource(ScanResult const& result, std::string const& source_id)
{
  return static_cast<size_t>(
      std::count_if(result.games.begin(), result.games.end(),
                    [&source_id](GameEntry const& game) { return game.source_id == source_id; }));
}

// A button prompt: real controller glyph plus its label, optionally as a focusable pill.
float PromptWidth(char const* token, std::string const& label, float h)
{
  return ff_glyph::Width(token, h) + 10.0f + TextWidth(label, h * 0.72f);
}

void DrawPrompt(ImDrawList* draw, float x, float y, char const* token, std::string const& label, float h,
                ImU32 text)
{
  const float gw = ff_glyph::Draw(draw, Font(), x, y, token, h);
  Label(draw, {x + gw + 10.0f, y - h * 0.72f * 0.52f}, text, label, h * 0.72f);
}

void Star(ImDrawList* draw, ImVec2 centre, float radius, ImU32 color)
{
  ImVec2 points[10];
  for (int i = 0; i < 10; ++i)
  {
    const float angle = -1.5707963f + i * 0.62831853f;
    const float r = (i % 2 == 0) ? radius : radius * 0.45f;
    points[i] = {centre.x + std::cos(angle) * r, centre.y + std::sin(angle) * r};
  }
  draw->AddConvexPolyFilled(points, 10, color);
}

void Spinner(ImDrawList* draw, ImVec2 centre, float radius, ImU32 color)
{
  const float t = static_cast<float>(ImGui::GetTime()) * 5.0f;
  draw->PathClear();
  draw->PathArcTo(centre, radius, t, t + 4.4f, 24);
  draw->PathStroke(color, 0, radius * 0.28f);
}

// A red button face: solid red with a lighter top half, properly rounded.
void RedFill(ImDrawList* draw, ImVec2 p0, ImVec2 p1, float rounding)
{
  draw->AddRectFilled(p0, p1, IM_COL32(214, 28, 42, 255), rounding);
  draw->AddRectFilled(p0, {p1.x, (p0.y + p1.y) * 0.5f}, IM_COL32(255, 255, 255, 24), rounding, ImDrawFlags_RoundCornersTop);
}

// Soft red glow around a rectangle, so focus reads from across a living room.
void Glow(ImDrawList* draw, ImVec2 p0, ImVec2 p1, float rounding)
{
  for (int i = 5; i >= 1; --i)
  {
    const float grow = i * 3.0f;
    draw->AddRect({p0.x - grow, p0.y - grow}, {p1.x + grow, p1.y + grow}, IM_COL32(229, 32, 46, 26 + (6 - i) * 8),
                  rounding + grow, 0, 3.0f);
  }
}

constexpr char const* kSettingTitles[kSettingsRows] = {"Scan for games",       "Add a folder",
                                                       "Cover art downloads",  "Look for missing covers",
                                                       "How to add games",     "About FreeFlow"};
constexpr char const* kSettingNotes[kSettingsRows] = {
    "Find new games now", "Pick a folder or drive", "Fetch original box art", "Try the ones not found",
    "Device Portal and USB", "Version, cores, licenses"};
}  // namespace

void Ui::Notify(std::string message)
{
  m_notice = std::move(message);
  m_notice_until = ImGui::GetTime() + 5.0;
  LogLine(m_notice);
}

void Ui::ShowLaunching(std::string title)
{
  m_launching = title.empty() ? "your game" : std::move(title);
}

bool Ui::TakeRescanRequest()
{
  const bool requested = m_rescan;
  m_rescan = false;
  return requested;
}

bool Ui::TakeAddFolderRequest()
{
  const bool requested = m_add_folder;
  m_add_folder = false;
  return requested;
}

bool Ui::TakeLaunch(std::string& path, Console& console)
{
  if (m_launch_path.empty())
    return false;
  path = std::move(m_launch_path);
  console = m_launch_console;
  m_launch_path.clear();
  return true;
}

int Ui::TabIndex() const
{
  for (size_t i = 0; i < m_tabs.size(); ++i)
  {
    if (m_tabs[i] == m_tab)
      return static_cast<int>(i);
  }
  return 0;
}

void Ui::SetTab(int index)
{
  if (m_tabs.empty())
    m_tabs = {Tab{}};
  const int count = static_cast<int>(m_tabs.size());
  m_tab = m_tabs[((index % count) + count) % count];
  m_focus = 0;
  m_tab_focus = false;
}

void Ui::MoveFocus(int dx, int dy)
{
  if (m_view_count <= 0)
    return;

  int index = m_focus + dx + dy * m_columns;
  if (dy != 0 && index >= m_view_count)
    index = m_view_count - 1;  // a short last row still accepts a vertical move
  m_focus = std::clamp(index, 0, m_view_count - 1);
}

void Ui::HandleSettings(Nav const& nav)
{
  if (nav.back || nav.menu)
  {
    m_page = Page::Library;
    return;
  }
  if (nav.dy)
    m_settings_row = std::clamp(m_settings_row + nav.dy, 0, kSettingsRows - 1);
  if (nav.rescan)
    m_rescan = true;
  if (nav.accept || (m_settings_row == 2 && nav.dx))
    ActivateSetting(m_settings_row);
}

void Ui::ActivateSetting(int row)
{
  switch (row)
  {
  case 0:
    m_rescan = true;
    break;
  case 1:
    m_add_folder = true;
    break;
  case 2:
    m_settings_toggle_pending = true;
    break;
  case 3:
    m_settings_retry_covers = true;
    break;
  default:
    break;
  }
}

void Ui::Handle(Nav const& nav)
{
  if (m_searching)
  {
    HandleSearch(nav);
    return;
  }

  if (m_page == Page::Settings)
  {
    HandleSettings(nav);
    return;
  }

  if (nav.menu)
  {
    m_page = Page::Settings;
    m_settings_row = 0;
    return;
  }

  if (nav.rescan)
    m_rescan = true;

  if (nav.search)
  {
    m_searching = true;
    m_search_cursor = 0;
    return;
  }
  if (nav.back && !m_query.empty())
  {
    m_query.clear();
    m_focus = 0;
    return;
  }

  // The toolbar is its own focus row: left/right picks an action, A runs it, B or up returns.
  if (m_footer_focus >= 0)
  {
    if (nav.dx)
      m_footer_focus = std::clamp(m_footer_focus + nav.dx, 0, kFooterActions - 1);
    if (nav.dy < 0 || nav.back)
      m_footer_focus = -1;
    if (nav.accept)
    {
      const int action = m_footer_focus;
      m_footer_focus = -1;
      FooterAction(action);
    }
    return;
  }

  if (nav.prev_tab)
    SetTab(TabIndex() - 1);
  if (nav.next_tab)
    SetTab(TabIndex() + 1);

  if (m_tab_focus)
  {
    if (nav.dx)
      SetTab(TabIndex() + nav.dx);
    if (nav.dy > 0)
    {
      m_tab_focus = false;
      m_focus = 0;
    }
    return;
  }

  // An empty library has nothing to focus: A opens the how-to, and the toolbar is reachable.
  if (m_view_count == 0)
  {
    if (nav.accept)
    {
      m_page = Page::Settings;
      m_settings_row = 4;
    }
    if (nav.dy < 0)
      m_tab_focus = true;
    return;
  }

  if (nav.dy < 0 && m_focus < m_columns)
  {
    m_tab_focus = true;
    return;
  }
  // Down from the last row moves into the toolbar rather than going nowhere.
  if (nav.dy > 0 && m_focus + m_columns >= m_view_count)
  {
    m_footer_focus = 0;
    return;
  }
  if (nav.dx || nav.dy)
    MoveFocus(nav.dx, nav.dy);
  if (nav.page)
    MoveFocus(0, nav.page * 2);
  if (nav.accept)
    m_pending_accept = true;
  if (nav.favorite)
    m_pending_favorite = true;
}

void Ui::FooterAction(int index)
{
  switch (index)
  {
  case 0:
    m_pending_accept = true;
    break;
  case 1:
    m_pending_favorite = true;
    break;
  case 2:
    m_rescan = true;
    break;
  case 3:
    m_searching = true;
    m_search_cursor = 0;
    break;
  default:
    m_page = Page::Settings;
    m_settings_row = 0;
    break;
  }
}

void Ui::HandleSearch(Nav const& nav)
{
  const int total = kSearchKeyCount + kSearchActionCount;
  if (nav.back)
  {
    m_searching = false;
    return;
  }
  if (nav.favorite && !m_query.empty())
    m_query.pop_back();
  if (nav.dx)
    m_search_cursor = std::clamp(m_search_cursor + nav.dx, 0, total - 1);
  if (nav.dy)
    m_search_cursor = std::clamp(m_search_cursor + nav.dy * kSearchColumns, 0, total - 1);
  if (!nav.accept)
  {
    m_focus = 0;
    return;
  }

  if (m_search_cursor < kSearchKeyCount)
  {
    m_query += kSearchKeys[m_search_cursor];
    m_focus = 0;
  }
  else if (m_search_cursor == kSearchKeyCount)
  {
    if (!m_query.empty())
      m_query.pop_back();
    m_focus = 0;
  }
  else if (m_search_cursor == kSearchKeyCount + 1)
  {
    m_query.clear();
    m_focus = 0;
  }
  else
  {
    m_searching = false;
  }
}

void Ui::ApplyPending(UiContext const& ctx, std::vector<GameEntry const*> const& view)
{
  if (m_settings_toggle_pending)
  {
    const bool now = !ctx.settings.Flag("covers_online", true);
    ctx.settings.SetFlag("covers_online", now);
    ctx.covers.SetOnline(now);
    m_save = true;
    if (now)
      ctx.covers.RetryMissing();
    Notify(now ? "Cover art downloads are on" : "Cover art downloads are off. Saved covers still show");
    m_settings_toggle_pending = false;
  }
  if (m_settings_retry_covers)
  {
    ctx.covers.RetryMissing();
    Notify(ctx.covers.Online() ? "Looking for missing covers…" : "Turn on cover art downloads first");
    m_settings_retry_covers = false;
  }

  if (m_view_count == 0)
  {
    m_pending_accept = false;
    m_pending_favorite = false;
    return;
  }
  GameEntry const& game = *view[m_focus];
  if (m_pending_favorite)
  {
    ctx.settings.ToggleFavorite(game.id);
    m_save = true;
    Notify(ctx.settings.IsFavorite(game.id) ? "Added to favorites: " + game.title
                                            : "Removed from favorites: " + game.title);
  }
  if (m_pending_accept)
  {
    if ((ctx.core_consoles & ConsoleBit(game.console)) != 0u)
    {
      m_launch_path = game.path;
      m_launch_console = game.console;
    }
    else
    {
      Notify(std::string("The ") + ConsoleName(game.console) + " core is not installed in this build");
    }
  }
  m_pending_accept = false;
  m_pending_favorite = false;
}

void Ui::DrawBackdrop()
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  draw->AddRectFilled({0.0f, 0.0f}, size, kBg);
  // A red glow from the top-left corner and a slanted band, so the screen has a place to rest.
  draw->AddRectFilledMultiColor({0.0f, 0.0f}, {size.x, 420.0f}, IM_COL32(110, 10, 22, 120),
                                IM_COL32(40, 6, 12, 40), IM_COL32(8, 8, 10, 0), IM_COL32(8, 8, 10, 0));
  draw->AddQuadFilled({size.x * 0.62f, 0.0f}, {size.x * 0.74f, 0.0f}, {size.x * 0.58f, kHeaderHeight},
                      {size.x * 0.46f, kHeaderHeight}, IM_COL32(229, 32, 46, 16));
  draw->AddQuadFilled({size.x * 0.78f, 0.0f}, {size.x * 0.84f, 0.0f}, {size.x * 0.68f, kHeaderHeight},
                      {size.x * 0.62f, kHeaderHeight}, IM_COL32(229, 32, 46, 10));
}

void Ui::Draw(UiContext const& ctx)
{
  // Console tabs come and go with the library; a tab whose games vanished falls back to All.
  m_tabs = ctx.library.Tabs();
  if (std::find(m_tabs.begin(), m_tabs.end(), m_tab) == m_tabs.end())
    m_tab = Tab{};
  std::vector<GameEntry const*> view = ctx.library.View(m_tab, m_query, ctx.settings);
  m_view_count = static_cast<int>(view.size());
  m_focus = m_view_count > 0 ? std::clamp(m_focus, 0, m_view_count - 1) : 0;
  ApplyPending(ctx, view);

  ImGuiIO& io = ImGui::GetIO();
  ImGui::SetNextWindowPos({0.0f, 0.0f});
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, kBg);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin("##root", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PopStyleVar(2);

  DrawBackdrop();
  DrawHeader(ctx);
  if (m_page == Page::Settings)
  {
    DrawSettings(ctx);
  }
  else
  {
    DrawTabs(ctx);
    DrawGrid(ctx, view);
    DrawDetails(ctx, view);
  }
  DrawFooter(ctx);

  ImGui::End();
  ImGui::PopStyleColor();

  if (m_searching)
    DrawSearch();
  DrawToast();
  if (!m_launching.empty())
    DrawLaunching();
}

void Ui::DrawHeader(UiContext const& ctx)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;

  ff_overlay::LogoMark(draw, {kMargin, 26.0f}, 56.0f);
  Bold(draw, {kMargin + 74.0f, 22.0f}, kText, "FREEFLOW", 38.0f);
  float x = kMargin + 76.0f;
  for (const char letter : std::string("LAUNCHPAD"))
  {
    const std::string one(1, letter);
    Label(draw, {x, 64.0f}, kRedHi, one, 17.0f);
    x += TextWidth(one, 17.0f) + 4.5f;
  }

  const size_t games = ctx.library.Result().games.size();
  std::string status;
  if (ctx.scanning)
    status = "Scanning for games";
  else
    status = std::to_string(games) + (games == 1 ? " game" : " games");
  const float width = TextWidth(status, 22.0f);
  Label(draw, {size.x - kMargin - width, 30.0f}, ctx.scanning ? kWarning : kText, status, 22.0f);
  if (ctx.scanning)
    Spinner(draw, {size.x - kMargin - width - 22.0f, 42.0f}, 9.0f, kRedHi);

  const Covers::Stats covers = ctx.covers.GetStats();
  std::string cover_line;
  if (covers.queued > 0)
    cover_line = "Fetching cover art… " + std::to_string(covers.queued) + " to go";
  else if (!ctx.covers.Online() && games > 0)
    cover_line = "Cover downloads off";
  else if (covers.offline > 0)
    cover_line = "Offline: covers will load when the internet is back";
  if (!cover_line.empty())
  {
    const float w = TextWidth(cover_line, 17.0f);
    Label(draw, {size.x - kMargin - w, 64.0f}, kDim, cover_line, 17.0f);
  }

  draw->AddRectFilledMultiColor({kMargin, kHeaderHeight - 2.0f}, {size.x * 0.5f, kHeaderHeight},
                                kRed, IM_COL32(229, 32, 46, 0), IM_COL32(229, 32, 46, 0), kRed);
  draw->AddLine({size.x * 0.5f, kHeaderHeight - 1.0f}, {size.x - kMargin, kHeaderHeight - 1.0f}, kBorder, 1.0f);
}

void Ui::DrawTabs(UiContext const& ctx)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  float x = kMargin;
  const float y = kHeaderHeight + 14.0f;
  const float height = 42.0f;

  x += ff_glyph::Draw(draw, Font(), x, y + height * 0.5f, "LB", 30.0f) + 12.0f;

  // Every tab's width first, so the strip can scroll to keep the selected one in view.
  const float text_size = 20.0f;
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  std::vector<float> widths;
  std::vector<std::string> badges;
  for (Tab const& tab : m_tabs)
  {
    std::string badge;
    switch (tab.kind)
    {
    case Tab::All:
      badge = std::to_string(ctx.library.Result().games.size());
      break;
    case Tab::ForConsole:
      badge = std::to_string(CountFor(ctx.library.Result(), tab.console));
      break;
    case Tab::Favorites:
      badge = std::to_string(ctx.settings.FavoriteCount());
      break;
    default:
      break;
    }
    const float badge_width = badge.empty() ? 0.0f : TextWidth(badge, 16.0f) + 16.0f;
    widths.push_back(TextWidth(TabLabel(tab), text_size) + 36.0f + (badge.empty() ? 0.0f : badge_width + 4.0f));
    badges.push_back(std::move(badge));
  }
  const float strip_left = x;
  const float strip_right = display.x - kMargin - 44.0f;
  {
    float start = 0.0f;
    float total = 0.0f;
    for (size_t i = 0; i < widths.size(); ++i)
    {
      if (static_cast<int>(i) == TabIndex())
        start = total;
      total += widths[i] + 10.0f;
    }
    const float view = strip_right - strip_left;
    const float selected_end = start + widths[static_cast<size_t>(TabIndex())];
    if (start - m_tab_scroll < 0.0f)
      m_tab_scroll = start;
    if (selected_end - m_tab_scroll > view)
      m_tab_scroll = selected_end - view;
    m_tab_scroll = std::clamp(m_tab_scroll, 0.0f, std::max(0.0f, total - view));
  }
  x -= m_tab_scroll;
  draw->PushClipRect({strip_left - 4.0f, y - 6.0f}, {strip_right + 4.0f, y + height + 6.0f}, true);

  for (int index = 0; index < static_cast<int>(m_tabs.size()); ++index)
  {
    const Tab tab = m_tabs[static_cast<size_t>(index)];
    std::string text = TabLabel(tab);
    std::string const& badge = badges[static_cast<size_t>(index)];
    const float badge_width = badge.empty() ? 0.0f : TextWidth(badge, 16.0f) + 16.0f;
    const float width = widths[static_cast<size_t>(index)];

    // A real button on top of the pill so the mouse can switch tabs; the pill itself is drawn.
    ImGui::SetCursorScreenPos({x, y});
    ImGui::PushID(1000 + index);
    if (ImGui::InvisibleButton("tab", {width, height}))
      SetTab(index);
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    const bool selected = m_tab == tab;
    const bool focused = selected && m_tab_focus;
    if (selected)
      RedFill(draw, {x, y}, {x + width, y + height}, height * 0.5f);
    else
      draw->AddRectFilled({x, y}, {x + width, y + height}, hovered ? kPanelHi : kPanel, height * 0.5f);
    if (focused)
      draw->AddRect({x - 3.0f, y - 3.0f}, {x + width + 3.0f, y + height + 3.0f}, kText, height * 0.5f + 3.0f, 0, 2.5f);
    Label(draw, {x + 18.0f, y + 9.0f}, selected ? kText : (hovered ? kText : kMuted), text, text_size);
    if (!badge.empty())
    {
      const float bx = x + 18.0f + TextWidth(text, text_size) + 10.0f;
      draw->AddRectFilled({bx, y + 9.0f}, {bx + badge_width, y + height - 9.0f},
                          selected ? IM_COL32(0, 0, 0, 90) : kPanelHi, 12.0f);
      Label(draw, {bx + 8.0f, y + 11.0f}, selected ? kText : kMuted, badge, 16.0f);
    }
    x += width + 10.0f;
  }
  draw->PopClipRect();
  ff_glyph::Draw(draw, Font(), std::min(x, strip_right) + 6.0f, y + height * 0.5f, "RB", 30.0f);
}

void Ui::DrawGrid(UiContext const& ctx, std::vector<GameEntry const*> const& view)
{
  ImGuiIO& io = ImGui::GetIO();
  const float top = kHeaderHeight + kTabsHeight + 14.0f;
  const float height = io.DisplaySize.y - top - kDetailsHeight - kFooterHeight;

  if (view.empty())
  {
    if (ctx.library.IsEmpty() && m_query.empty())
      DrawWelcome(ctx);
    else
      DrawEmptyTab(ctx);
    return;
  }

  const float available = io.DisplaySize.x - kMargin * 2.0f;
  m_columns = std::clamp(static_cast<int>(available / 236.0f), 3, 8);
  constexpr float gap = 22.0f;
  const float card_width = (available - gap * (m_columns - 1)) / m_columns;
  const float cover_height = card_width * 1.28f;
  const float card_height = cover_height + 38.0f;
  const float row_height = card_height + gap;

  ImGui::SetCursorPos({0.0f, top});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
  ImGui::BeginChild("##grid", {io.DisplaySize.x, height}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
  ImGui::PopStyleVar();

  const float scroll = ImGui::GetScrollY();
  for (int index = 0; index < m_view_count; ++index)
  {
    const int column = index % m_columns;
    const int row = index / m_columns;
    const float y = row * row_height + 10.0f;
    // Off-screen rows are neither drawn nor asked for covers, which keeps 500+ games light.
    const bool visible = y + card_height > scroll - 20.0f && y < scroll + height + 20.0f;
    if (!visible && index != m_focus)
      continue;

    ImGui::SetCursorPos({kMargin + column * (card_width + gap), y});
    ImGui::PushID(index);
    if (ImGui::InvisibleButton("card", {card_width, card_height}))
    {
      m_focus = index;
      m_pending_accept = true;
    }
    // Only a mouse that actually moved may steal focus; a stale hover with a controller snapped the
    // selection back to the first card every frame.
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)
    {
      if (ImGui::IsItemHovered())
        m_focus = index;
    }
    const ImVec2 origin = ImGui::GetItemRectMin();
    ImGui::PopID();

    GameEntry const& game = *view[index];
    DrawCard(ctx, origin, {card_width, card_height}, game, ctx.settings.TitleFor(game.id, game.title),
             index == m_focus);
  }

  const int focus_row = m_focus / m_columns;
  const float row_top = focus_row * row_height;
  const float row_bottom = row_top + row_height + 10.0f;
  const float view_height = ImGui::GetWindowHeight();
  if (row_top < scroll)
    ImGui::SetScrollY(row_top);
  else if (row_bottom > scroll + view_height)
    ImGui::SetScrollY(row_bottom - view_height);

  ImGui::EndChild();
}

void Ui::DrawCard(UiContext const& ctx, ImVec2 origin, ImVec2 size, GameEntry const& game,
                  std::string const& title, bool focused)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ConsoleStyle style = StyleFor(game.console);
  const float cover_height = size.y - 38.0f;
  const ImVec2 cover_end{origin.x + size.x, origin.y + cover_height};
  const float rounding = 12.0f;

  if (focused)
    Glow(draw, origin, cover_end, rounding);

  draw->AddRectFilled(origin, cover_end, IM_COL32(15, 15, 19, 255), rounding);

  const Covers::Image cover = ctx.covers.Get(game, title);
  if (cover.texture != 0 && cover.aspect > 0.0f)
  {
    // The whole box is shown, never cropped; the dark card behind it fills any spare room.
    const float pad = 6.0f;
    float w = size.x - pad * 2.0f;
    float h = w / cover.aspect;
    if (h > cover_height - pad * 2.0f)
    {
      h = cover_height - pad * 2.0f;
      w = h * cover.aspect;
    }
    const ImVec2 p0{origin.x + (size.x - w) * 0.5f, origin.y + (cover_height - h) * 0.5f};
    draw->AddImageRounded(ImTextureRef(static_cast<ImTextureID>(cover.texture)), p0, {p0.x + w, p0.y + h},
                          {0.0f, 0.0f}, {1.0f, 1.0f}, IM_COL32_WHITE, 6.0f);
  }
  else
  {
    // No cover yet: a console-coloured plate that still says what the game is.
    draw->AddRectFilled(origin, cover_end, style.bottom, rounding);
    draw->AddRectFilled(origin, {cover_end.x, origin.y + cover_height * 0.55f}, style.top, rounding, ImDrawFlags_RoundCornersTop);
    draw->AddRectFilledMultiColor({origin.x, origin.y + cover_height * 0.45f}, {cover_end.x, origin.y + cover_height * 0.6f},
                                  style.top, style.top, style.bottom, style.bottom);
    const std::string glyph = ConsoleShortName(game.console);
    const float glyph_size = std::max(30.0f, size.x * 0.26f);
    const float gw = TextWidth(glyph, glyph_size);
    Bold(draw, {origin.x + (size.x - gw) * 0.5f, origin.y + cover_height * 0.3f}, IM_COL32(255, 255, 255, 215),
         glyph, glyph_size);
    std::string name = title;
    const float name_size = 17.0f;
    float ny = origin.y + cover_height * 0.58f;
    for (int line = 0; line < 3 && !name.empty(); ++line)
    {
      std::string row = name;
      while (row.size() > 1 && TextWidth(row, name_size) > size.x - 24.0f)
      {
        const size_t cut = row.find_last_of(' ');
        row = cut == std::string::npos ? row.substr(0, row.size() - 1) : row.substr(0, cut);
      }
      const float rw = TextWidth(row, name_size);
      Label(draw, {origin.x + (size.x - rw) * 0.5f, ny}, IM_COL32(255, 255, 255, 235), row, name_size);
      ny += 22.0f;
      name = name.size() > row.size() ? name.substr(std::min(name.size(), row.size() + 1)) : std::string();
    }
  }

  // Console chip, bottom-left of the cover.
  {
    const std::string chip = ConsoleShortName(game.console);
    const float cw = TextWidth(chip, 14.0f) + 16.0f;
    const ImVec2 c0{origin.x + 8.0f, cover_end.y - 28.0f};
    draw->AddRectFilled(c0, {c0.x + cw, c0.y + 20.0f}, style.chip, 10.0f);
    Label(draw, {c0.x + 8.0f, c0.y + 2.0f}, IM_COL32(255, 255, 255, 255), chip, 14.0f);
  }
  if (ctx.settings.IsFavorite(game.id))
  {
    draw->AddCircleFilled({cover_end.x - 20.0f, origin.y + 20.0f}, 15.0f, IM_COL32(0, 0, 0, 170), 20);
    Star(draw, {cover_end.x - 20.0f, origin.y + 20.0f}, 10.0f, kGold);
  }

  draw->AddRect(origin, cover_end, focused ? kRedHi : kBorder, rounding, 0, focused ? 3.5f : 1.0f);

  const float title_size = focused ? 19.0f : 18.0f;
  const std::string line = Ellipsize(title, size.x, title_size);
  if (focused)
    Bold(draw, {origin.x + 2.0f, cover_end.y + 9.0f}, kText, line, title_size);
  else
    Label(draw, {origin.x + 2.0f, cover_end.y + 9.0f}, kMuted, line, title_size);
}

void Ui::DrawWelcome(UiContext const& ctx)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const float top = kHeaderHeight + kTabsHeight + 10.0f;
  const float centre = size.x * 0.5f;

  const std::string heading = ctx.scanning ? "Looking for your games…" : "Welcome! Let's add your games";
  const float hw = TextWidth(heading, 44.0f);
  Bold(draw, {centre - hw * 0.5f, top + 6.0f}, kText, heading, 44.0f);
  const std::string sub = ctx.scanning
                              ? "This only takes a moment."
                              : "Nothing is in the library yet. Pick whichever way is easiest below, then press Y to scan.";
  const float sw = TextWidth(sub, 21.0f);
  Label(draw, {centre - sw * 0.5f, top + 66.0f}, kMuted, sub, 21.0f);

  const float card_w = std::min(520.0f, (size.x - kMargin * 2.0f - 48.0f) / 3.0f);
  const float card_h = 300.0f;
  const float total = card_w * 3.0f + 48.0f;
  const float x0 = centre - total * 0.5f;
  const float y0 = top + 120.0f;

  struct Step
  {
    char const* number;
    char const* title;
    std::string body;
  };
  const Step steps[3] = {
      {"1", "Copy games from a PC",
       "Open Xbox Device Portal in a browser, then File explorer > LocalAppData > " + ctx.package_family +
           " > LocalState > ROMs. Drop each game in its console's folder (NES, SNES, GBA, NDS, 3DS, GameCube, Wii, WiiU and more are already there)."},
      {"2", "Or use a USB drive",
       "On the drive, create FreeFlow\\ROMs with a folder per console (for example NES, SNES, GBA, NDS, 3DS, GameCube, "
       "Wii, WiiU). Copy your games in and plug it into the Xbox. Nothing else to set up."},
      {"3", "Press Y to scan",
       "Games show up here by themselves, with their original box art downloaded automatically when the Xbox is "
       "online. You can always find these steps again under MENU > How to add games."},
  };
  for (int i = 0; i < 3; ++i)
  {
    const ImVec2 p0{x0 + i * (card_w + 24.0f), y0};
    const ImVec2 p1{p0.x + card_w, p0.y + card_h};
    draw->AddRectFilled(p0, p1, kPanel, 16.0f);
    draw->AddRect(p0, p1, kBorder, 16.0f, 0, 1.5f);
    draw->AddRectFilledMultiColor({p0.x + 18.0f, p0.y}, {p1.x - 18.0f, p0.y + 4.0f}, kRed, kRedHi, kRedHi, kRed);
    draw->AddCircleFilled({p0.x + 46.0f, p0.y + 52.0f}, 25.0f, kRed, 28);
    Bold(draw, {p0.x + 46.0f - TextWidth(steps[i].number, 28.0f) * 0.5f, p0.y + 36.0f}, kText, steps[i].number, 28.0f);
    Bold(draw, {p0.x + 86.0f, p0.y + 38.0f}, kText, Ellipsize(steps[i].title, card_w - 100.0f, 24.0f), 24.0f);
    Paragraph(draw, {p0.x + 24.0f, p0.y + 94.0f}, kMuted, steps[i].body, card_w - 48.0f, 19.0f, 26.0f);
  }

  const std::string where = "Your console's game folder:  " + ctx.rom_root;
  const std::string clipped = Ellipsize(where, size.x - kMargin * 2.0f, 17.0f);
  Label(draw, {centre - TextWidth(clipped, 17.0f) * 0.5f, y0 + card_h + 26.0f}, kDim, clipped, 17.0f);

  const float hint_w = ff_glyph::Hint(nullptr, Font(), 0, 0, 30.0f, "[A] Step-by-step help     [Y] Scan now     [MENU] Settings", kText);
  ff_glyph::Hint(draw, Font(), centre - hint_w * 0.5f, y0 + card_h + 78.0f, 30.0f,
                 "[A] Step-by-step help     [Y] Scan now     [MENU] Settings", kText);
}

void Ui::DrawEmptyTab(UiContext const& ctx)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const float cy = size.y * 0.42f;
  std::string message;
  std::string hint;
  if (!m_query.empty())
  {
    message = "Nothing matches \"" + m_query + "\"";
    hint = "[B] Clear the search";
  }
  else if (m_tab.kind == Tab::Favorites)
  {
    message = "No favorites yet";
    hint = "Highlight a game and press [X] to add it here";
  }
  else if (m_tab.kind == Tab::Recent)
  {
    message = "Nothing played yet";
    hint = "Games you play show up here, most recent first";
  }
  else
  {
    const Console console = m_tab.console;
    message = std::string("No ") + ConsoleName(console) + " games found";
    hint = std::string("Put them in the folder named ") + ConsoleFolderName(console) + " next to your other games, then press [Y]";
  }
  const float mw = TextWidth(message, 34.0f);
  Bold(draw, {(size.x - mw) * 0.5f, cy}, kText, message, 34.0f);
  const float hw = ff_glyph::Hint(nullptr, Font(), 0, 0, 28.0f, hint.c_str(), kMuted);
  ff_glyph::Hint(draw, Font(), (size.x - hw) * 0.5f, cy + 68.0f, 28.0f, hint.c_str(), kMuted);
  (void)ctx;
}

void Ui::DrawDetails(UiContext const& ctx, std::vector<GameEntry const*> const& view)
{
  if (view.empty())
    return;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const float top = size.y - kDetailsHeight - kFooterHeight;
  draw->AddRectFilledMultiColor({0.0f, top}, {size.x, top + kDetailsHeight}, IM_COL32(24, 10, 14, 255),
                                IM_COL32(16, 16, 20, 255), IM_COL32(16, 16, 20, 255), IM_COL32(24, 10, 14, 255));
  draw->AddLine({0.0f, top}, {size.x, top}, kBorder, 1.0f);

  GameEntry const& game = *view[m_focus];
  const std::string title = ctx.settings.TitleFor(game.id, game.title);
  const ConsoleStyle style = StyleFor(game.console);

  Bold(draw, {kMargin, top + 16.0f}, kText, Ellipsize(title, size.x * 0.62f, 30.0f), 30.0f);

  const std::string chip = ConsoleName(game.console);
  const float cw = TextWidth(chip, 16.0f) + 20.0f;
  draw->AddRectFilled({kMargin, top + 62.0f}, {kMargin + cw, top + 86.0f}, style.chip, 12.0f);
  Label(draw, {kMargin + 10.0f, top + 65.0f}, IM_COL32(255, 255, 255, 255), chip, 16.0f);
  std::string meta;
  if (game.size > 0)
    meta += FormatBytes(game.size);
  if (!game.game_id.empty())
    meta += (meta.empty() ? "" : "   ·   ") + game.game_id;
  if (ctx.settings.IsFavorite(game.id))
    meta += (meta.empty() ? "" : "   ·   ") + std::string("Favorite");
  Label(draw, {kMargin + cw + 16.0f, top + 65.0f}, kMuted, meta, 17.0f);

  // The one big call to action.
  const float bw = 220.0f;
  const ImVec2 b0{size.x - kMargin - bw, top + 26.0f};
  const ImVec2 b1{size.x - kMargin, top + 86.0f};
  RedFill(draw, b0, b1, 16.0f);
  ff_glyph::Draw(draw, Font(), b0.x + 24.0f, (b0.y + b1.y) * 0.5f, "A", 36.0f);
  Bold(draw, {b0.x + 78.0f, b0.y + 15.0f}, kText, "Play", 30.0f);
}

void Ui::DrawFooter(UiContext const& ctx)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const float top = size.y - kFooterHeight;
  draw->AddRectFilled({0.0f, top}, size, IM_COL32(10, 10, 13, 255));
  draw->AddLine({0.0f, top}, {size.x, top}, kBorder, 1.0f);
  const float cy = top + kFooterHeight * 0.5f;

  if (m_page == Page::Library)
  {
    // Real buttons, not a legend: each one is focusable from the grid and clickable.
    struct Action
    {
      char const* glyph;
      char const* label;
    };
    const Action actions[kFooterActions] = {{"A", "Play"}, {"X", "Favorite"}, {"Y", "Rescan"},
                                            {"VIEW", "Search"}, {"MENU", "Settings"}};
    float x = kMargin;
    for (int index = 0; index < kFooterActions; ++index)
    {
      const float h = 32.0f;
      const float width = PromptWidth(actions[index].glyph, actions[index].label, h) + 36.0f;
      ImGui::SetCursorScreenPos({x, cy - 22.0f});
      ImGui::PushID(2000 + index);
      if (ImGui::InvisibleButton("action", {width, 44.0f}))
        FooterAction(index);
      const bool hovered = ImGui::IsItemHovered();
      ImGui::PopID();

      const bool focused = m_footer_focus == index;
      if (focused)
        draw->AddRectFilled({x, cy - 22.0f}, {x + width, cy + 22.0f}, kRed, 22.0f);
      else if (hovered)
        draw->AddRectFilled({x, cy - 22.0f}, {x + width, cy + 22.0f}, kPanelHi, 22.0f);
      DrawPrompt(draw, x + 18.0f, cy, actions[index].glyph, actions[index].label, h, focused ? kText : kMuted);
      x += width + 8.0f;
    }
    const std::string right = "[LB][RB] Switch tab";
    const float rw = ff_glyph::Hint(nullptr, Font(), 0, 0, 28.0f, right.c_str(), kDim);
    ff_glyph::Hint(draw, Font(), size.x - kMargin - rw, cy, 28.0f, right.c_str(), kDim);
  }
  else
  {
    const std::string line = m_settings_row == 2 ? "[A] Switch on / off     [B] Back     [Y] Rescan     [MENU] Close"
                                                 : "[A] Select     [B] Back     [Y] Rescan     [MENU] Close";
    ff_glyph::Hint(draw, Font(), kMargin, cy, 30.0f, line.c_str(), kMuted);
  }

  if (ctx.library.Result().issues.size() > 0 && !ctx.scanning && m_page == Page::Library)
  {
    const std::string warning = std::to_string(ctx.library.Result().issues.size()) + " file(s) skipped";
    const float width = TextWidth(warning, 17.0f);
    Label(draw, {size.x - kMargin - width - 270.0f, cy - 10.0f}, kWarning, warning, 17.0f);
  }
}

void Ui::DrawSettings(UiContext const& ctx)
{
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const float top = kHeaderHeight + 26.0f;

  Bold(draw, {kMargin, top}, kText, "Settings", 34.0f);

  const float list_w = 560.0f;
  const float row_h = 76.0f;
  const float list_top = top + 62.0f;
  for (int row = 0; row < kSettingsRows; ++row)
  {
    const ImVec2 p0{kMargin, list_top + row * (row_h + 8.0f)};
    const ImVec2 p1{p0.x + list_w, p0.y + row_h};

    ImGui::SetCursorScreenPos(p0);
    ImGui::PushID(3000 + row);
    if (ImGui::InvisibleButton("row", {list_w, row_h}))
    {
      m_settings_row = row;
      ActivateSetting(row);
    }
    if (ImGui::IsItemHovered() && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f))
      m_settings_row = row;
    ImGui::PopID();

    const bool selected = row == m_settings_row;
    if (selected)
    {
      RedFill(draw, p0, p1, 14.0f);
      draw->AddRect(p0, p1, kRedHi, 14.0f, 0, 2.0f);
    }
    else
    {
      draw->AddRectFilled(p0, p1, kPanel, 14.0f);
      draw->AddRect(p0, p1, kBorder, 14.0f, 0, 1.0f);
    }
    Bold(draw, {p0.x + 24.0f, p0.y + 13.0f}, kText, kSettingTitles[row], 25.0f);
    Label(draw, {p0.x + 24.0f, p0.y + 45.0f}, selected ? IM_COL32(255, 220, 222, 255) : kDim, kSettingNotes[row], 17.0f);
    if (row == 2)
    {
      ff_overlay::Toggle(draw, p1.x - 24.0f, (p0.y + p1.y) * 0.5f, 30.0f, ctx.settings.Flag("covers_online", true),
                         selected);
    }
  }

  // The right side explains whatever is selected.
  const float px = kMargin + list_w + 40.0f;
  const float pw = size.x - px - kMargin;
  const ImVec2 q0{px, list_top};
  const ImVec2 q1{px + pw, size.y - kFooterHeight - 26.0f};
  draw->AddRectFilled(q0, q1, kPanel, 16.0f);
  draw->AddRect(q0, q1, kBorder, 16.0f, 0, 1.5f);
  draw->AddRectFilledMultiColor({q0.x + 18.0f, q0.y}, {q1.x - 18.0f, q0.y + 4.0f}, kRed, kRedHi, kRedHi, kRed);
  const float tx = q0.x + 32.0f;
  const float tw = pw - 64.0f;
  float y = q0.y + 28.0f;
  ImGui::PushClipRect(q0, q1, true);

  const auto heading = [&](std::string const& text) {
    Bold(draw, {tx, y}, kText, text, 28.0f);
    y += 46.0f;
  };
  const auto body = [&](std::string const& text, ImU32 color = kMuted) {
    y += Paragraph(draw, {tx, y}, color, text, tw, 20.0f, 28.0f) + 10.0f;
  };

  switch (m_settings_row)
  {
  case 0:
  {
    heading("Your library");
    int line = 0;
    for (const Console console : kConsoles)
    {
      const ConsoleStyle style = StyleFor(console);
      const std::string name = ConsoleName(console);
      const size_t count = CountFor(ctx.library.Result(), console);
      // Two columns: fourteen consoles fit without scrolling.
      const float col_w = (tw - 30.0f) * 0.5f;
      const float lx = tx + (line % 2) * (col_w + 30.0f);
      const float ly = y + (line / 2) * 36.0f;
      draw->AddRectFilled({lx, ly}, {lx + 7.0f, ly + 26.0f}, style.chip, 4.0f);
      const std::string n = std::to_string(count);
      Label(draw, {lx + 20.0f, ly + 2.0f}, count ? kText : kDim,
            Ellipsize(name, col_w - 70.0f - TextWidth(n, 19.0f), 19.0f), 19.0f);
      Label(draw, {lx + col_w - TextWidth(n, 19.0f), ly + 2.0f}, count ? kText : kDim, n, 19.0f);
      ++line;
    }
    y += ((line + 1) / 2) * 36.0f + 14.0f;
    body(ctx.scanning ? "Scanning now…" : "Press A to look for new games. This happens by itself when the app opens.");
    if (!ctx.library.Result().issues.empty() && !ctx.scanning)
    {
      Bold(draw, {tx, y}, kWarning, "Skipped files", 20.0f);
      y += 32.0f;
      int shown = 0;
      for (const ScanIssue& issue : ctx.library.Result().issues)
      {
        if (++shown > 5)
        {
          Label(draw, {tx, y}, kWarning, "… and " + std::to_string(ctx.library.Result().issues.size() - 5) + " more", 17.0f);
          break;
        }
        Label(draw, {tx, y}, kMuted, Ellipsize(Basename(issue.path) + " — " + issue.reason, tw, 17.0f), 17.0f);
        y += 25.0f;
      }
    }
    break;
  }
  case 1:
  {
    heading("Add a folder or drive");
    body("Games on a USB drive are found automatically when the drive has a FreeFlow\\ROMs folder. "
         "To use any other folder, press A and pick it; FreeFlow remembers it.");
    for (const RomSource& source : ctx.library.Result().sources)
    {
      std::string line = std::string(SourceKindName(source.kind)) + "  ·  " + source.label + "  ·  " +
                         std::to_string(CountForSource(ctx.library.Result(), source.id)) + " games";
      Label(draw, {tx, y}, kText, Ellipsize(line, tw, 19.0f), 19.0f);
      y += 27.0f;
      Label(draw, {tx, y}, source.available ? kDim : kWarning,
            Ellipsize(source.available ? source.root : source.root + " — " + source.status, tw, 16.0f), 16.0f);
      y += 32.0f;
    }
    body("Unplugging a drive never breaks anything: its games come back when you plug it in again.");
    break;
  }
  case 2:
  {
    heading("Cover art");
    const bool on = ctx.settings.Flag("covers_online", true);
    body(on ? "Original box art is downloaded for each game the first time it shows up, then kept on the console. "
              "It comes from the public GameTDB and libretro-thumbnails collections."
            : "Downloads are off. Covers already saved still show, and games without one get a plain colored card.");
    const Covers::Stats stats = ctx.covers.GetStats();
    body("Loaded: " + std::to_string(stats.ready) + "     Waiting: " + std::to_string(stats.queued) +
             "     Not found: " + std::to_string(stats.missing) + (stats.offline ? "     Offline: " + std::to_string(stats.offline) : ""),
         kText);
    body("Want your own picture? Put a PNG or JPG next to the game with the same file name, for example "
         "\"Mario Kart 8.wua\" and \"Mario Kart 8.png\". It always wins.");
    break;
  }
  case 3:
  {
    heading("Look for missing covers");
    body("Some games have no box art online (homebrew, unusual dumps). Press A to try again for every game that "
         "has none yet, for example after you turn downloads on or get back online.");
    break;
  }
  case 4:
  {
    heading("How to add games");
    Bold(draw, {tx, y}, kRedHi, "From a PC (Xbox Device Portal)", 21.0f);
    y += 34.0f;
    body("1. On the Xbox turn on Device Portal in Dev Home and note the address it shows.\n"
         "2. Open that address in a browser on a PC on the same network and sign in.\n"
         "3. Choose File explorer > LocalAppData > " + ctx.package_family + " > LocalState > ROMs.\n"
         "4. Upload each game into its console's folder: NES, SNES, GB, GBC, GBA, NDS, 3DS, GameCube, Wii or WiiU. "
         "Cartridge games (.nes .sfc .gba .nds ...) are recognised in any folder.\n"
         "5. Come back here and press Y. Done!");
    Bold(draw, {tx, y}, kRedHi, "From a USB drive", 21.0f);
    y += 34.0f;
    body("Create FreeFlow\\ROMs on the drive with the same console folders, copy your games in, plug it into the "
         "Xbox and press Y.");
    break;
  }
  default:
  {
    heading("FreeFlow Launchpad");
    body("Version " + ctx.version + "   (build " + ctx.build + ")", kText);
    body("Engines: " + (ctx.core_name.empty() ? std::string("none loaded") : ctx.core_name));
    body("You bring your own games and system files; nothing is included or downloaded for you except cover "
         "pictures. Opening the in-game menu: press View and Menu together while playing.");
    body("Free software under the GPL-3.0. Built on Dolphin (GPL-2.0+), Cemu (MPL-2.0), Azahar (GPL-2.0+), "
         "Mesen (GPL-3.0), melonDS (GPL-3.0), mGBA (MPL-2.0), Snes9x (its own non-commercial licence), "
         "Dear ImGui (MIT) and the Lato font (SIL OFL). Cover art from GameTDB and libretro-thumbnails.",
         kDim);
    break;
  }
  }
  ImGui::PopClipRect();
}

void Ui::DrawSearch()
{
  ImGuiIO& io = ImGui::GetIO();
  ImDrawList* background = ImGui::GetBackgroundDrawList();
  background->AddRectFilled({0.0f, 0.0f}, io.DisplaySize, IM_COL32(0, 0, 0, 190));

  const float width = std::min(960.0f, io.DisplaySize.x - 120.0f);
  const float height = 520.0f;
  ImGui::SetNextWindowPos({(io.DisplaySize.x - width) * 0.5f, (io.DisplaySize.y - height) * 0.5f});
  ImGui::SetNextWindowSize({width, height});
  ImGui::PushStyleColor(ImGuiCol_WindowBg, kPanel);
  ImGui::Begin("##search", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
  ImGui::PopStyleColor();

  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetWindowPos();
  draw->AddRect(origin, {origin.x + width, origin.y + height}, kRed, 6.0f, 0, 2.5f);
  Label(draw, {origin.x + 32.0f, origin.y + 24.0f}, kRedHi, "SEARCH", 17.0f);
  Bold(draw, {origin.x + 32.0f, origin.y + 50.0f}, m_query.empty() ? kDim : kText,
       m_query.empty() ? "Type a title" : m_query, 30.0f);
  Label(draw, {origin.x + 32.0f, origin.y + 94.0f}, kMuted, std::to_string(m_view_count) + " match(es)", 17.0f);

  const float key_width = (width - 64.0f - 6.0f * (kSearchColumns - 1)) / kSearchColumns;
  const float key_height = 50.0f;
  for (int index = 0; index < kSearchKeyCount + kSearchActionCount; ++index)
  {
    const int column = index % kSearchColumns;
    const int row = index / kSearchColumns;
    const ImVec2 top_left{origin.x + 32.0f + column * (key_width + 6.0f), origin.y + 132.0f + row * (key_height + 6.0f)};
    const ImVec2 bottom_right{top_left.x + key_width, top_left.y + key_height};

    std::string caption;
    if (index < kSearchKeyCount)
      caption = std::string(1, kSearchKeys[index]);
    else if (index == kSearchKeyCount)
      caption = "Del";
    else if (index == kSearchKeyCount + 1)
      caption = "Clear";
    else
      caption = "Done";

    const bool focused = index == m_search_cursor;
    draw->AddRectFilled(top_left, bottom_right, focused ? kRed : kPanelHi, 10.0f);
    const float cap_size = 21.0f;
    const float cw = TextWidth(caption, cap_size);
    Label(draw, {top_left.x + (key_width - cw) * 0.5f, top_left.y + (key_height - cap_size) * 0.5f - 1.0f},
          focused ? kText : kMuted, caption, cap_size);

    ImGui::SetCursorScreenPos(top_left);
    ImGui::PushID(index);
    if (ImGui::InvisibleButton("key", {key_width, key_height}))
    {
      m_search_cursor = index;
      Nav press;
      press.accept = true;
      HandleSearch(press);
    }
    ImGui::PopID();
  }
  ff_glyph::Hint(draw, Font(), origin.x + 32.0f, origin.y + height - 34.0f, 28.0f,
                 "[A] Type     [X] Delete     [B] Close", kMuted);

  ImGui::End();
}

void Ui::DrawToast()
{
  if (m_notice.empty() || ImGui::GetTime() > m_notice_until)
    return;

  ImDrawList* draw = ImGui::GetForegroundDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const std::string text = Ellipsize(m_notice, size.x - 300.0f, 20.0f);
  const float w = TextWidth(text, 20.0f);
  const float padding = 20.0f;
  const ImVec2 top_left{size.x - w - padding * 2.0f - kMargin, kHeaderHeight + 14.0f};
  const ImVec2 bottom_right{size.x - kMargin, top_left.y + 20.0f + padding * 2.0f};
  draw->AddRectFilled(top_left, bottom_right, IM_COL32(24, 24, 29, 245), 14.0f);
  draw->AddRect(top_left, bottom_right, kRed, 14.0f, 0, 2.0f);
  draw->AddRectFilled({top_left.x, top_left.y + 10.0f}, {top_left.x + 5.0f, bottom_right.y - 10.0f}, kRed, 2.0f);
  Label(draw, {top_left.x + padding, top_left.y + padding - 1.0f}, kText, text, 20.0f);
}

void Ui::DrawLaunching()
{
  ImDrawList* draw = ImGui::GetForegroundDrawList();
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  draw->AddRectFilled({0.0f, 0.0f}, size, IM_COL32(6, 6, 8, 240));
  draw->AddRectFilledMultiColor({0.0f, size.y * 0.35f}, {size.x, size.y}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                IM_COL32(120, 10, 22, 120), IM_COL32(120, 10, 22, 120));
  ff_overlay::LogoMark(draw, {size.x * 0.5f - 44.0f, size.y * 0.30f}, 88.0f);
  const std::string title = Ellipsize(m_launching, size.x - 240.0f, 40.0f);
  Bold(draw, {(size.x - TextWidth(title, 40.0f)) * 0.5f, size.y * 0.30f + 126.0f}, kText, title, 40.0f);
  const std::string sub = "Starting…";
  Label(draw, {(size.x - TextWidth(sub, 22.0f)) * 0.5f, size.y * 0.30f + 184.0f}, kMuted, sub, 22.0f);
  Spinner(draw, {size.x * 0.5f, size.y * 0.30f + 262.0f}, 22.0f, kRedHi);
  const char* hint = "Press View and Menu together during the game to open its menu";
  Label(draw, {(size.x - TextWidth(hint, 19.0f)) * 0.5f, size.y - 90.0f}, kDim, hint, 19.0f);
}
}  // namespace ff
