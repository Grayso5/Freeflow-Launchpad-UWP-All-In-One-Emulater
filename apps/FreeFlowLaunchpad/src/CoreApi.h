// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include <windows.h>

#include "Console.h"
#include "ff_core.h"

namespace ff
{
// Loads one core DLL and resolves the shared interface. Nothing here knows which emulator it is
// talking to: the host asks the core what it can run.
class CoreApi
{
public:
  CoreApi() = default;
  ~CoreApi();

  CoreApi(CoreApi const&) = delete;
  CoreApi& operator=(CoreApi const&) = delete;

  bool Load(std::wstring const& path);
  void Unload();

  bool IsLoaded() const { return m_module != nullptr; }
  ff_core_info const* Info() const { return m_info; }
  bool Supports(Console console) const;
  std::string Describe() const;

  decltype(&ff_core_create) create = nullptr;
  decltype(&ff_core_destroy) destroy = nullptr;
  decltype(&ff_core_init) init = nullptr;
  decltype(&ff_core_shutdown) shutdown = nullptr;
  decltype(&ff_core_load) load = nullptr;
  decltype(&ff_core_run) run = nullptr;
  decltype(&ff_core_pause) pause = nullptr;
  decltype(&ff_core_resume) resume = nullptr;
  decltype(&ff_core_stop) stop = nullptr;
  decltype(&ff_core_get_state) get_state = nullptr;
  decltype(&ff_core_resize) resize = nullptr;
  decltype(&ff_core_set_input) set_input = nullptr;
  decltype(&ff_core_save_state) save_state = nullptr;
  decltype(&ff_core_load_state) load_state = nullptr;
  decltype(&ff_core_poll_event) poll_event = nullptr;
  decltype(&ff_core_setting_count) setting_count = nullptr;
  decltype(&ff_core_setting_at) setting_at = nullptr;
  decltype(&ff_core_get_setting) get_setting = nullptr;
  decltype(&ff_core_set_setting) set_setting = nullptr;
  decltype(&ff_core_show_menu) show_menu = nullptr;
  decltype(&ff_core_last_error) last_error = nullptr;

private:
  template <typename T>
  bool Resolve(T& target, char const* name);

  HMODULE m_module = nullptr;
  ff_core_info const* m_info = nullptr;
  std::string m_error;
};
}  // namespace ff
