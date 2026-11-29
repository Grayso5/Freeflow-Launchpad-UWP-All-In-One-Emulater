// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "GameMenu.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>

#include "Log.h"

namespace ff
{
namespace
{
namespace WGI = winrt::Windows::Gaming::Input;

constexpr int kSlots = 10;
constexpr auto kCaptureTimeout = std::chrono::seconds(6);
constexpr auto kToastTime = std::chrono::milliseconds(2600);

bool IsConsoleCategory(std::string const& category)
{
  for (Console const console : kConsoles)
  {
    if (category == ConsoleCategory(console))
      return true;
  }
  return false;
}

std::string TabLabel(std::string const& category)
{
  if (category == "Controls")
    return "Controllers";
  return category;
}

int CategoryRank(std::string const& category)
{
  static char const* const order[] = {"General", "Graphics", "Audio", "Controls"};
  for (int i = 0; i < 4; ++i)
  {
    if (category == order[i])
      return i;
  }
  return 10;
}

std::vector<std::string> Split(std::string const& text)
{
  std::vector<std::string> parts;
  if (text.empty())
    return parts;
  size_t start = 0;
  while (true)
  {
    const size_t bar = text.find('|', start);
    parts.push_back(text.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
    if (bar == std::string::npos)
      break;
    start = bar + 1;
  }
  return parts;
}

bool Readable(WGI::GamepadReading& out)
{
  try
  {
    const auto pads = WGI::Gamepad::Gamepads();
    if (pads.Size() == 0)
      return false;
    out = pads.GetAt(0).GetCurrentReading();
    return true;
  }
  catch (winrt::hresult_error const&)
  {
    return false;
  }
}
}  // namespace

std::string HeldBindingToken()
{
  WGI::GamepadReading reading{};
  if (!Readable(reading))
    return {};

  struct ButtonToken
  {
    WGI::GamepadButtons button;
    char const* token;
  };
  static const ButtonToken buttons[] = {
      {WGI::GamepadButtons::A, "A"},
      {WGI::GamepadButtons::B, "B"},
      {WGI::GamepadButtons::X, "X"},
      {WGI::GamepadButtons::Y, "Y"},
      {WGI::GamepadButtons::LeftShoulder, "LB"},
      {WGI::GamepadButtons::RightShoulder, "RB"},
      {WGI::GamepadButtons::LeftThumbstick, "LS"},
      {WGI::GamepadButtons::RightThumbstick, "RS"},
      {WGI::GamepadButtons::View, "VIEW"},
      {WGI::GamepadButtons::Menu, "MENU"},
      {WGI::GamepadButtons::DPadUp, "DPAD_UP"},
      {WGI::GamepadButtons::DPadDown, "DPAD_DOWN"},
      {WGI::GamepadButtons::DPadLeft, "DPAD_LEFT"},
      {WGI::GamepadButtons::DPadRight, "DPAD_RIGHT"},
  };
  for (ButtonToken const& entry : buttons)
  {
    if ((reading.Buttons & entry.button) == entry.button)
      return entry.token;
  }
  if (reading.LeftTrigger > 0.5)
    return "LT";
  if (reading.RightTrigger > 0.5)
    return "RT";

  const auto stick = [](double x, double y, char const* up, char const* down, char const* left,
                        char const* right) -> char const* {
    if (std::abs(x) < 0.6 && std::abs(y) < 0.6)
      return nullptr;
    if (std::abs(y) >= std::abs(x))
      return y > 0 ? up : down;
    return x > 0 ? right : left;
  };
  if (char const* token = stick(reading.LeftThumbstickX, reading.LeftThumbstickY, "LS_UP",
                                "LS_DOWN", "LS_LEFT", "LS_RIGHT"))
    return token;
  if (char const* token = stick(reading.RightThumbstickX, reading.RightThumbstickY, "RS_UP",
                                "RS_DOWN", "RS_LEFT", "RS_RIGHT"))
    return token;
  return {};
}

bool AnyGamepadInputHeld()
{
  WGI::GamepadReading reading{};
  if (!Readable(reading))
    return false;
  return reading.Buttons != WGI::GamepadButtons::None || reading.LeftTrigger > 0.2 ||
         reading.RightTrigger > 0.2 || std::abs(reading.LeftThumbstickX) > 0.35 ||
         std::abs(reading.LeftThumbstickY) > 0.35 || std::abs(reading.RightThumbstickX) > 0.35 ||
         std::abs(reading.RightThumbstickY) > 0.35;
}

std::string BindingLabel(std::string const& token)
{
  struct Name
  {
    char const* token;
    char const* label;
  };
  static const Name names[] = {
      {"A", "A"},
      {"B", "B"},
      {"X", "X"},
      {"Y", "Y"},
      {"LB", "LB"},
      {"RB", "RB"},
      {"LT", "LT"},
      {"RT", "RT"},
      {"LS", "Left Stick Click"},
      {"RS", "Right Stick Click"},
      {"VIEW", "View"},
      {"MENU", "Menu"},
      {"DPAD_UP", "D-Pad Up"},
      {"DPAD_DOWN", "D-Pad Down"},
      {"DPAD_LEFT", "D-Pad Left"},
      {"DPAD_RIGHT", "D-Pad Right"},
      {"LS_UP", "Left Stick Up"},
      {"LS_DOWN", "Left Stick Down"},
      {"LS_LEFT", "Left Stick Left"},
      {"LS_RIGHT", "Left Stick Right"},
      {"RS_UP", "Right Stick Up"},
      {"RS_DOWN", "Right Stick Down"},
      {"RS_LEFT", "Right Stick Left"},
      {"RS_RIGHT", "Right Stick Right"},
  };
  if (token.empty())
    return "Unbound";
  for (Name const& name : names)
  {
    if (token == name.token)
      return name.label;
  }
  return "Custom";
}

void GameMenu::Open(CoreApi* api, ff_core* core, Console console, std::string title, bool states)
{
  m_states = states;
  m_api = api;
  m_core = core;
  m_console = console;
  m_title = std::move(title);
  m_open = true;
  m_capturing = false;
  m_tab = 0;
  BuildTabs();
  BuildRows();
  m_selected = 0;
  MoveSelection(0);
  Publish();
}

void GameMenu::Close()
{
  if (m_open && m_api && m_core && m_api->show_menu)
    m_api->show_menu(m_core, nullptr);
  m_open = false;
  m_capturing = false;
}

void GameMenu::Toast(std::string text)
{
  m_toast = std::move(text);
  m_toast_until = std::chrono::steady_clock::now() + kToastTime;
  if (m_open)
    Publish();
}

void GameMenu::BuildTabs()
{
  m_tabs = {"Game"};
  m_categories = {""};
  if (!m_api || !m_core)
    return;

  std::vector<std::string> found;
  const unsigned count = m_api->setting_count(m_core);
  for (unsigned i = 0; i < count; ++i)
  {
    ff_setting_info info{};
    if (m_api->setting_at(m_core, i, &info) != FF_OK || !info.category)
      continue;
    const std::string category = info.category;
    if (IsConsoleCategory(category) && category != ConsoleCategory(m_console))
      continue;
    if (std::find(found.begin(), found.end(), category) == found.end())
      found.push_back(category);
  }
  std::stable_sort(found.begin(), found.end(), [](std::string const& a, std::string const& b) {
    return CategoryRank(a) < CategoryRank(b);
  });
  for (std::string const& category : found)
  {
    m_categories.push_back(category);
    m_tabs.push_back(TabLabel(category));
  }
}

std::string GameMenu::ReadSetting(std::string const& key) const
{
  char buffer[1024] = {};
  if (!m_api || !m_core || m_api->get_setting(m_core, key.c_str(), buffer, sizeof(buffer)) != FF_OK)
    return {};
  return buffer;
}

void GameMenu::BuildRows()
{
  m_rows.clear();
  if (m_tab == 0)
  {
    m_rows.push_back({RowKind::Resume, "Resume", "", FF_ROW_NORMAL});
    if (m_states)
    {
      m_rows.push_back({RowKind::SaveState, "Save State", "", FF_ROW_NORMAL});
      m_rows.push_back({RowKind::LoadState, "Load State", "", FF_ROW_NORMAL});
      m_rows.push_back({RowKind::Slot, "State slot", std::to_string(m_slot), FF_ROW_NORMAL});
    }
    else
    {
      m_rows.push_back({RowKind::Header, "Save states are not available for this console; the game's own saves work as usual", "", FF_ROW_HEADER});
    }
    m_rows.push_back({RowKind::Header, "", "", FF_ROW_HEADER});
    m_rows.push_back({RowKind::Quit, "Quit to Launcher", "", FF_ROW_DANGER});
    return;
  }
  if (!m_api || !m_core || m_tab >= static_cast<int>(m_categories.size()))
    return;

  const std::string& category = m_categories[m_tab];
  std::string group;
  const unsigned count = m_api->setting_count(m_core);
  for (unsigned i = 0; i < count; ++i)
  {
    ff_setting_info info{};
    if (m_api->setting_at(m_core, i, &info) != FF_OK || !info.category || category != info.category)
      continue;
    const std::string this_group = info.group ? info.group : "";
    if (this_group != group)
    {
      group = this_group;
      if (!group.empty())
        m_rows.push_back({RowKind::Header, group, "", FF_ROW_HEADER});
    }

    Row row;
    row.kind = RowKind::Setting;
    row.key = info.key;
    row.type = info.type;
    row.restart = info.requires_restart != 0;
    row.label = std::string(info.label) + (row.restart ? "  *" : "");
    row.choices = Split(info.choices ? info.choices : "");
    row.minimum = info.minimum;
    row.maximum = info.maximum;
    const std::string value = ReadSetting(row.key);
    switch (info.type)
    {
    case FF_SETTING_BOOL:
      row.value = value == "1" ? "On" : "Off";
      break;
    case FF_SETTING_BINDING:
      row.value = BindingLabel(value);
      break;
    case FF_SETTING_ACTION:
      row.value = "";
      break;
    default:
      row.value = value;
      break;
    }
    m_rows.push_back(std::move(row));
  }
}

void GameMenu::Publish()
{
  if (!m_open || !m_api || !m_core || !m_api->show_menu)
    return;

  std::vector<char const*> tabs;
  for (std::string const& tab : m_tabs)
    tabs.push_back(tab.c_str());
  std::vector<ff_menu_row> rows;
  for (Row const& row : m_rows)
    rows.push_back({row.label.c_str(), row.value.c_str(), row.flags});

  std::string hint;
  if (m_tab == 0)
    hint = "[A] Select     [B] Resume     [LB][RB] Tabs";
  else if (std::any_of(m_rows.begin(), m_rows.end(),
                       [](Row const& row) { return row.kind == RowKind::Setting && row.type == FF_SETTING_BINDING; }))
    hint = "[A] Change button     [Y] Unbind     [LT][RT] Page     [B] Resume     [LB][RB] Tabs";
  else
    hint = "[A] Change     [LT][RT] Page     [B] Resume     [LB][RB] Tabs     *  needs a restart";

  std::string prompt;
  if (m_capturing)
  {
    prompt = m_capture_armed ? "Press the button for " + m_capture_label :
                               "Release all buttons...";
  }

  if (!m_toast.empty() && std::chrono::steady_clock::now() > m_toast_until)
    m_toast.clear();

  const std::string subtitle = std::string(ConsoleCategory(m_console)) + "  -  " +
                               (m_api->Info() ? m_api->Info()->name : "");
  ff_menu menu{};
  menu.title = m_title.c_str();
  menu.subtitle = subtitle.c_str();
  menu.tabs = tabs.data();
  menu.tab_count = static_cast<int>(tabs.size());
  menu.active_tab = m_tab;
  menu.rows = rows.data();
  menu.row_count = static_cast<int>(rows.size());
  menu.selected = m_selected;
  menu.hint = hint.c_str();
  menu.prompt = prompt.c_str();
  menu.toast = m_toast.c_str();
  m_api->show_menu(m_core, &menu);
}

void GameMenu::MoveSelection(int delta)
{
  if (m_rows.empty())
  {
    m_selected = 0;
    return;
  }
  const int count = static_cast<int>(m_rows.size());
  int index = std::clamp(m_selected, 0, count - 1);
  if (delta == 0)
  {
    // Lands on the nearest selectable row.
    for (int i = index; i < count; ++i)
    {
      if (m_rows[i].kind != RowKind::Header)
      {
        m_selected = i;
        return;
      }
    }
    for (int i = index; i >= 0; --i)
    {
      if (m_rows[i].kind != RowKind::Header)
      {
        m_selected = i;
        return;
      }
    }
    return;
  }
  for (int step = 0; step < count; ++step)
  {
    index = (index + delta + count) % count;
    if (m_rows[index].kind != RowKind::Header)
    {
      m_selected = index;
      return;
    }
  }
}

void GameMenu::Set(std::string const& key, std::string const& value, bool restart)
{
  const int result = m_api->set_setting(m_core, key.c_str(), value.c_str());
  if (result != FF_OK)
  {
    Toast("That setting could not be changed");
    LogInfo("setting %s = %s failed (%d): %s", key.c_str(), value.c_str(), result,
            m_api->last_error(m_core));
  }
  else if (restart)
  {
    Toast("Saved. Applies after restarting the game");
  }
  // A change can add or remove rows (a different controller type has different buttons).
  const int previous = m_selected;
  BuildRows();
  m_selected = std::min(previous, static_cast<int>(m_rows.size()) - 1);
  MoveSelection(0);
}

void GameMenu::Change(Row const& row, int direction)
{
  if (row.kind == RowKind::Slot)
  {
    m_slot = (m_slot - 1 + direction + kSlots) % kSlots + 1;
    BuildRows();
    return;
  }
  if (row.kind != RowKind::Setting)
    return;

  switch (row.type)
  {
  case FF_SETTING_BOOL:
    Set(row.key, row.value == "On" ? "0" : "1", row.restart);
    break;
  case FF_SETTING_INT:
  {
    const int span = std::max(1, row.maximum - row.minimum);
    const int step = std::max(1, span / 20);
    const int current = std::atoi(ReadSetting(row.key).c_str());
    const int next = std::clamp(current + direction * step, row.minimum, row.maximum);
    if (next != current)
      Set(row.key, std::to_string(next), row.restart);
    break;
  }
  case FF_SETTING_CHOICE:
  {
    if (row.choices.empty())
      break;
    const auto found = std::find(row.choices.begin(), row.choices.end(), row.value);
    int index = found == row.choices.end() ? 0 : static_cast<int>(found - row.choices.begin());
    const int count = static_cast<int>(row.choices.size());
    index = (index + direction + count) % count;
    Set(row.key, row.choices[index], row.restart);
    break;
  }
  default:
    break;
  }
}

void GameMenu::Activate(Row const& row)
{
  if (row.kind != RowKind::Setting)
    return;
  switch (row.type)
  {
  case FF_SETTING_BINDING:
    m_capturing = true;
    m_capture_armed = false;
    m_capture_key = row.key;
    m_capture_label = row.label;
    m_capture_deadline = std::chrono::steady_clock::now() + kCaptureTimeout;
    break;
  case FF_SETTING_ACTION:
    Set(row.key, "1", row.restart);
    Toast("Done");
    break;
  default:
    Change(row, 1);
    break;
  }
}

void GameMenu::UpdateCapture()
{
  const auto now = std::chrono::steady_clock::now();
  if (!m_capture_armed)
  {
    // The A press that started the capture must not become the binding.
    if (!AnyGamepadInputHeld())
    {
      m_capture_armed = true;
      m_capture_deadline = now + kCaptureTimeout;
    }
    return;
  }
  const std::string token = HeldBindingToken();
  if (!token.empty())
  {
    m_capturing = false;
    Set(m_capture_key, token, false);
    Toast(m_capture_label + " = " + BindingLabel(token));
    return;
  }
  if (now > m_capture_deadline)
  {
    m_capturing = false;
    Toast("No button pressed; binding unchanged");
  }
}

GameMenu::Result GameMenu::Update(Nav const& nav)
{
  if (!m_open)
    return Result::None;

  if (m_capturing)
  {
    UpdateCapture();
    Publish();
    return Result::None;
  }

  Result result = Result::None;
  if (nav.prev_tab || nav.next_tab)
  {
    const int count = static_cast<int>(m_tabs.size());
    m_tab = (m_tab + (nav.next_tab ? 1 : -1) + count) % count;
    BuildRows();
    m_selected = 0;
    MoveSelection(0);
  }
  else if (nav.back || nav.menu)
  {
    result = Result::Close;
  }
  else if (nav.dy != 0)
  {
    MoveSelection(nav.dy);
  }
  else if (nav.page != 0)
  {
    for (int i = 0; i < 8; ++i)
      MoveSelection(nav.page);
  }
  else if (!m_rows.empty())
  {
    Row const row = m_rows[std::clamp(m_selected, 0, static_cast<int>(m_rows.size()) - 1)];
    if (nav.dx != 0)
    {
      Change(row, nav.dx);
    }
    else if (nav.rescan && row.kind == RowKind::Setting && row.type == FF_SETTING_BINDING)
    {
      Set(row.key, "", false);
      Toast(row.label + " unbound");
    }
    else if (nav.accept)
    {
      switch (row.kind)
      {
      case RowKind::Resume:
        result = Result::Close;
        break;
      case RowKind::SaveState:
        result = Result::SaveState;
        break;
      case RowKind::LoadState:
        result = Result::LoadState;
        break;
      case RowKind::Quit:
        result = Result::Quit;
        break;
      case RowKind::Slot:
        Change(row, 1);
        break;
      default:
        Activate(row);
        break;
      }
    }
  }

  if (result == Result::None || result == Result::SaveState || result == Result::LoadState)
    Publish();
  return result;
}
}  // namespace ff
