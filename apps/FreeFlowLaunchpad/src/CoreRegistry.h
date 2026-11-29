// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Console.h"
#include "CoreApi.h"

namespace ff
{
// Every core DLL in the package, loaded once at start. A game is routed to the first core that
// advertises its console, so adding ff_core_3ds.dll or ff_core_wiiu.dll needs no host change.
class CoreRegistry
{
public:
  CoreRegistry() = default;
  ~CoreRegistry() = default;

  CoreRegistry(CoreRegistry const&) = delete;
  CoreRegistry& operator=(CoreRegistry const&) = delete;

  void Scan(std::wstring const& directory);
  void Unload();

  CoreApi* ForConsole(Console console) const;
  unsigned Consoles() const;
  std::string Summary() const;
  size_t Count() const { return m_cores.size(); }

private:
  std::vector<std::unique_ptr<CoreApi>> m_cores;
};
}  // namespace ff
