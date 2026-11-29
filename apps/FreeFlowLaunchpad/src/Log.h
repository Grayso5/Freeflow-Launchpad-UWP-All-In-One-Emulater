// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <string_view>

namespace ff
{
// Creates the directory, rotates an oversized log and appends every later line there.
void LogOpen(std::wstring const& directory);
void LogLine(std::string_view line);
void LogInfo(char const* format, ...);
}  // namespace ff
