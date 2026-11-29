// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "Console.h"
#include "CoreApi.h"
#include "Input.h"

namespace ff
{
// The in-game menu that View + Menu opens. It owns the menu's contents and navigation; the core
// draws it over the game (ff_core_show_menu) because the core owns the screen while a game runs.
// Every settings tab is built from the core's own ff_core_setting_* list, so each console shows
// the options its emulator really has.
class GameMenu
{
public:
  enum class Result
  {
    None,
    Close,     // resume the game
    Quit,      // back to the library
    SaveState, // save to the current slot
    LoadState, // load the current slot
  };

  void Open(CoreApi* api, ff_core* core, Console console, std::string title, bool states = true);
  void Close();
  bool IsOpen() const { return m_open; }

  // One frame of navigation. Returns what the host has to do.
  Result Update(Nav const& nav);

  int Slot() const { return m_slot; }
  void Toast(std::string text);

private:
  enum class RowKind
  {
    Header,
    Resume,
    SaveState,
    LoadState,
    Slot,
    Quit,
    Setting,
  };

  struct Row
  {
    RowKind kind = RowKind::Setting;
    std::string label;
    std::string value;
    int flags = 0;
    // Setting rows only.
    std::string key;
    int type = 0;
    std::vector<std::string> choices;
    int minimum = 0;
    int maximum = 0;
    bool restart = false;
  };

  void BuildTabs();
  void BuildRows();
  void Publish();
  void MoveSelection(int delta);
  void Change(Row const& row, int direction);
  void Activate(Row const& row);
  void Set(std::string const& key, std::string const& value, bool restart);
  std::string ReadSetting(std::string const& key) const;
  void UpdateCapture();

  CoreApi* m_api = nullptr;
  ff_core* m_core = nullptr;
  Console m_console = Console::Unknown;
  std::string m_title;
  bool m_open = false;
  bool m_states = true;

  std::vector<std::string> m_tabs;      // labels shown
  std::vector<std::string> m_categories; // core categories behind tabs 1..n
  int m_tab = 0;
  std::vector<Row> m_rows;
  int m_selected = 0;
  int m_slot = 1;

  // Binding capture: waits for every input to be released, then takes the next one.
  bool m_capturing = false;
  bool m_capture_armed = false;
  std::string m_capture_key;
  std::string m_capture_label;
  std::chrono::steady_clock::time_point m_capture_deadline;

  std::string m_toast;
  std::chrono::steady_clock::time_point m_toast_until;
};

// The Xbox controller input currently held, as an ff_core binding token, or "" when none.
std::string HeldBindingToken();
// True while any button, trigger or stick of the first controller is in use.
bool AnyGamepadInputHeld();
// "LB" -> "LB", "DPAD_UP" -> "D-Pad Up", "" -> "Unbound", anything else -> "Custom".
std::string BindingLabel(std::string const& token);
}  // namespace ff
