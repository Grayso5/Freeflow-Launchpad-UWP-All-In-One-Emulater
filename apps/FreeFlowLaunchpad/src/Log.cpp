// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace ff
{
namespace
{
std::mutex g_mutex;
std::filesystem::path g_path;
std::string g_timestamp;
}  // namespace

void LogOpen(std::wstring const& directory)
{
  std::lock_guard lock(g_mutex);
  std::error_code error;
  const std::filesystem::path folder(directory);
  std::filesystem::create_directories(folder, error);
  g_path = folder / L"launchpad.log";

  constexpr std::uintmax_t kMaxSize = 2u * 1024u * 1024u;
  if (std::filesystem::exists(g_path, error) && std::filesystem::file_size(g_path, error) > kMaxSize)
  {
    auto rotated = g_path;
    rotated += L".1";
    std::filesystem::remove(rotated, error);
    std::filesystem::rename(g_path, rotated, error);
  }
}

void LogLine(std::string_view line)
{
  std::lock_guard lock(g_mutex);
  if (g_path.empty())
    return;

  SYSTEMTIME now{};
  ::GetLocalTime(&now);
  char stamp[32];
  std::snprintf(stamp, sizeof(stamp), "%04u-%02u-%02u %02u:%02u:%02u ", now.wYear, now.wMonth,
                now.wDay, now.wHour, now.wMinute, now.wSecond);

  std::ofstream file(g_path, std::ios::binary | std::ios::app);
  if (!file)
    return;
  file << stamp;
  file.write(line.data(), static_cast<std::streamsize>(line.size()));
  file << "\r\n";
}

void LogInfo(char const* format, ...)
{
  char buffer[1024]{};
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(buffer, sizeof(buffer), format, arguments);
  va_end(arguments);
  LogLine(buffer);
}
}  // namespace ff
