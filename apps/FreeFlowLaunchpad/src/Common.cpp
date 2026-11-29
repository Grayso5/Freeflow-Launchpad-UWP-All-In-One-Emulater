// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Common.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace ff
{
std::string ToUtf8(std::wstring_view text)
{
  if (text.empty())
    return {};
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
  if (size <= 0)
    return {};
  std::string out(static_cast<size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
  return out;
}

std::wstring ToUtf16(std::string_view text)
{
  if (text.empty())
    return {};
  const int size =
      ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  if (size <= 0)
    return {};
  std::wstring out(static_cast<size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

std::string ToLower(std::string_view text)
{
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool EqualsInsensitive(std::string_view left, std::string_view right)
{
  return left.size() == right.size() && ToLower(left) == ToLower(right);
}

bool StartsWithInsensitive(std::string_view text, std::string_view prefix)
{
  return text.size() >= prefix.size() && EqualsInsensitive(text.substr(0, prefix.size()), prefix);
}

std::string Trim(std::string_view text)
{
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && static_cast<unsigned char>(text[begin]) <= ' ')
    ++begin;
  while (end > begin && static_cast<unsigned char>(text[end - 1]) <= ' ')
    --end;
  return std::string(text.substr(begin, end - begin));
}

std::uint32_t Fnv1a(std::string_view text)
{
  std::uint32_t hash = 2166136261u;
  for (const char c : ToLower(text))
  {
    hash ^= static_cast<std::uint8_t>(c);
    hash *= 16777619u;
  }
  return hash;
}

std::string FormatBytes(std::uint64_t bytes)
{
  static constexpr const char* units[] = {"B", "KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  size_t unit = 0;
  constexpr size_t unit_count = sizeof(units) / sizeof(units[0]);
  while (value >= 1024.0 && unit + 1 < unit_count)
  {
    value /= 1024.0;
    ++unit;
  }
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), unit == 0 ? "%.0f %s" : "%.1f %s", value, units[unit]);
  return buffer;
}

std::string Basename(std::string_view path)
{
  const size_t separator = path.find_last_of("\\/");
  return std::string(separator == std::string_view::npos ? path : path.substr(separator + 1));
}

std::string CleanTitleFromFilename(std::string_view filename)
{
  std::string name = Basename(filename);
  if (const size_t dot = name.find_last_of('.'); dot != std::string::npos && dot > 0)
    name.erase(dot);

  // Region, revision and dump tags live in brackets: "Game (USA) (Rev 1)".
  std::string out;
  int depth = 0;
  for (const char c : name)
  {
    if (c == '(' || c == '[')
    {
      ++depth;
      continue;
    }
    if (c == ')' || c == ']')
    {
      if (depth > 0)
        --depth;
      continue;
    }
    if (depth > 0)
      continue;
    out += c == '_' ? ' ' : c;
  }

  std::string cleaned;
  bool last_space = true;
  for (const char c : out)
  {
    const bool space = static_cast<unsigned char>(c) <= ' ';
    if (space)
    {
      if (!last_space)
        cleaned += ' ';
      last_space = true;
      continue;
    }
    cleaned += c;
    last_space = false;
  }
  cleaned = Trim(cleaned);
  if (cleaned.empty())
    return Basename(filename);

  // Dump-set naming: "Legend of Zelda, The - Wind Waker" reads better as "The Legend of Zelda: Wind Waker".
  const size_t article = cleaned.find(", The");
  if (article != std::string::npos &&
      (article + 5 == cleaned.size() || cleaned.compare(article + 5, 3, " - ") == 0))
    cleaned = "The " + cleaned.substr(0, article) + cleaned.substr(article + 5);
  for (size_t at = cleaned.find(" - "); at != std::string::npos; at = cleaned.find(" - ", at + 2))
    cleaned.replace(at, 3, ": ");
  return cleaned;
}
}  // namespace ff
