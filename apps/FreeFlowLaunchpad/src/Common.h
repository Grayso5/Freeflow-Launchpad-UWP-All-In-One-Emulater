// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ff
{
std::string ToUtf8(std::wstring_view text);
std::wstring ToUtf16(std::string_view text);

std::string ToLower(std::string_view text);
bool EqualsInsensitive(std::string_view left, std::string_view right);
bool StartsWithInsensitive(std::string_view text, std::string_view prefix);
std::string Trim(std::string_view text);

std::uint32_t Fnv1a(std::string_view text);
std::string FormatBytes(std::uint64_t bytes);

std::string Basename(std::string_view path);
std::string CleanTitleFromFilename(std::string_view filename);
}  // namespace ff
