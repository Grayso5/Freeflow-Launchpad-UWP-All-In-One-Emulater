// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CoreApi.h"

#include <string>

#include "Log.h"

namespace ff
{
CoreApi::~CoreApi()
{
  Unload();
}

template <typename T>
bool CoreApi::Resolve(T& target, char const* name)
{
  target = reinterpret_cast<T>(::GetProcAddress(m_module, name));
  if (!target)
  {
    m_error = std::string("the core is missing ") + name;
    LogLine(m_error);
    return false;
  }
  return true;
}

bool CoreApi::Load(std::wstring const& path)
{
  Unload();

  // A packaged DLL is loaded through LoadPackagedLibrary; the fallback covers an unpackaged
  // build, where the DLL sits next to the executable.
  m_module = ::LoadPackagedLibrary(path.c_str(), 0);
  if (!m_module)
  {
    m_module = ::LoadLibraryExW(path.c_str(), nullptr,
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  }
  if (!m_module)
  {
    m_error = "the core DLL could not be loaded (" + std::to_string(::GetLastError()) + ")";
    LogLine(m_error);
    return false;
  }

  auto abi_version = reinterpret_cast<decltype(&ff_core_abi_version)>(
      ::GetProcAddress(m_module, "ff_core_abi_version"));
  auto get_info =
      reinterpret_cast<decltype(&ff_core_get_info)>(::GetProcAddress(m_module, "ff_core_get_info"));
  if (!abi_version || !get_info)
  {
    m_error = "the DLL does not expose the FreeFlow core interface";
    LogLine(m_error);
    Unload();
    return false;
  }
  if (abi_version() != FF_CORE_ABI_VERSION)
  {
    m_error = "the core speaks interface version " + std::to_string(abi_version()) +
              ", this host expects " + std::to_string(FF_CORE_ABI_VERSION);
    LogLine(m_error);
    Unload();
    return false;
  }

  m_info = get_info();
  const bool resolved =
      Resolve(create, "ff_core_create") && Resolve(destroy, "ff_core_destroy") &&
      Resolve(init, "ff_core_init") && Resolve(shutdown, "ff_core_shutdown") &&
      Resolve(load, "ff_core_load") && Resolve(run, "ff_core_run") && Resolve(pause, "ff_core_pause") &&
      Resolve(resume, "ff_core_resume") && Resolve(stop, "ff_core_stop") &&
      Resolve(get_state, "ff_core_get_state") && Resolve(resize, "ff_core_resize") &&
      Resolve(set_input, "ff_core_set_input") && Resolve(save_state, "ff_core_save_state") &&
      Resolve(load_state, "ff_core_load_state") && Resolve(poll_event, "ff_core_poll_event") &&
      Resolve(setting_count, "ff_core_setting_count") &&
      Resolve(setting_at, "ff_core_setting_at") && Resolve(get_setting, "ff_core_get_setting") &&
      Resolve(set_setting, "ff_core_set_setting") && Resolve(show_menu, "ff_core_show_menu") &&
      Resolve(last_error, "ff_core_last_error");
  if (!resolved)
  {
    Unload();
    return false;
  }

  LogInfo("core loaded: %s %s", m_info->id, m_info->version);
  return true;
}

void CoreApi::Unload()
{
  if (m_module)
  {
    ::FreeLibrary(m_module);
    m_module = nullptr;
  }
  m_info = nullptr;
  create = nullptr;
  destroy = nullptr;
  init = nullptr;
  shutdown = nullptr;
  load = nullptr;
  run = nullptr;
  pause = nullptr;
  resume = nullptr;
  stop = nullptr;
  get_state = nullptr;
  resize = nullptr;
  set_input = nullptr;
  save_state = nullptr;
  load_state = nullptr;
  poll_event = nullptr;
  setting_count = nullptr;
  setting_at = nullptr;
  get_setting = nullptr;
  set_setting = nullptr;
  show_menu = nullptr;
  last_error = nullptr;
}

bool CoreApi::Supports(Console console) const
{
  return m_info && (m_info->consoles & ConsoleBit(console)) != 0;
}

std::string CoreApi::Describe() const
{
  if (!m_info)
    return m_error.empty() ? "no core" : m_error;
  return std::string(m_info->name) + " " + m_info->version;
}
}  // namespace ff
