// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CoreRegistry.h"

#include <algorithm>
#include <filesystem>

#include "Common.h"
#include "Log.h"

namespace ff
{
void CoreRegistry::Scan(std::wstring const& directory)
{
  Unload();

  std::error_code error;
  const std::filesystem::path folder(directory);
  if (!std::filesystem::is_directory(folder, error))
  {
    LogInfo("no core directory at %s", ToUtf8(directory).c_str());
    return;
  }

  std::vector<std::filesystem::path> candidates;
  for (const auto& entry : std::filesystem::directory_iterator(folder, error))
  {
    if (!entry.is_regular_file(error))
      continue;
    if (ToLower(ToUtf8(std::wstring(entry.path().extension()))) != ".dll")
      continue;
    candidates.push_back(entry.path());
  }
  std::sort(candidates.begin(), candidates.end());

  for (const auto& path : candidates)
  {
    auto core = std::make_unique<CoreApi>();
    // A DLL without the interface (an FFmpeg dependency, for example) is skipped; CoreApi::Load
    // has already logged why.
    if (!core->Load(path.wstring()))
      continue;
    LogInfo("core %s serves %u console(s)", core->Info()->id, core->Info()->consoles);
    m_cores.push_back(std::move(core));
  }
}

void CoreRegistry::Unload()
{
  m_cores.clear();
}

CoreApi* CoreRegistry::ForConsole(Console console) const
{
  for (const auto& core : m_cores)
  {
    if (core->Supports(console))
      return core.get();
  }
  return nullptr;
}

unsigned CoreRegistry::Consoles() const
{
  unsigned consoles = 0;
  for (const auto& core : m_cores)
  {
    if (core->Info())
      consoles |= core->Info()->consoles;
  }
  return consoles;
}

std::string CoreRegistry::Summary() const
{
  std::string summary;
  for (const auto& core : m_cores)
  {
    if (!summary.empty())
      summary += " + ";
    summary += core->Describe();
  }
  return summary;
}
}  // namespace ff
