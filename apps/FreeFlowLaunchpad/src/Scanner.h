// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Console.h"

namespace ff
{
enum class SourceKind
{
  LocalState,  // ApplicationData\LocalState\ROMs — filled through Device Portal
  Removable,   // <USB drive>\FreeFlow\ROMs
  Picked,      // A folder the user chose, remembered in the access cache
};

char const* SourceKindName(SourceKind kind);

struct RomSource
{
  std::string id;
  SourceKind kind = SourceKind::LocalState;
  std::string label;
  std::string root;   // folder that holds the per-console folders
  std::string token;  // Windows.Storage.AccessCache token, picked sources only
  bool available = true;
  std::string status;
};

struct GameEntry
{
  std::string id;
  std::string path;
  std::string title;   // title as it will be shown
  std::string game_id; // product code read from the file, when it has one
  Console console = Console::Unknown;
  std::uint64_t size = 0;
  std::string source_id;
};

struct ScanIssue
{
  std::string path;
  std::string reason;
};

struct ScanResult
{
  std::vector<GameEntry> games;
  std::vector<RomSource> sources;
  std::vector<ScanIssue> issues;
  std::uint64_t files_examined = 0;
  bool completed = false;
};

// ApplicationData\LocalState\ROMs, where the app creates one folder per console.
std::string LocalRomsRoot();
std::wstring LocalRomsRootWide();
void EnsureLocalRomsFolders();

// Scans the console folder, every removable drive and the remembered folders.
ScanResult ScanAll(std::vector<RomSource> const& picked);

// Tells the user which file types each core will accept.
bool IsSupportedExtension(std::string_view extension);
}  // namespace ff
