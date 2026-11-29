// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Scanner.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <set>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.AccessCache.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

#include "Common.h"
#include "Log.h"

namespace ff
{
namespace
{
using winrt::Windows::Storage::StorageFile;
using winrt::Windows::Storage::StorageFolder;
using winrt::Windows::Storage::StorageItemTypes;

constexpr int kMaxDepth = 4;
constexpr std::uint64_t kMaxFiles = 20000;
constexpr const wchar_t* kRemovableFolder = L"FreeFlow";
constexpr const wchar_t* kRemovableRomsFolder = L"ROMs";

// Extensions a core accepts. The extension only suggests a console; the contents decide.
constexpr const char* kExtensions[] = {
    "3ds", "3dsx", "cia", "cci", "cxi",           // 3DS
    "iso", "gcm", "rvz", "wia", "wbfs", "gcz",    // GameCube / Wii
    "wud", "wux", "wua", "rpx", "rpl",            // Wii U
    "nes", "fds", "unf", "unif",                  // NES
    "sfc", "smc", "swc", "fig",                   // SNES
    "gb", "gbc", "sgb", "gba", "agb",             // Game Boy family
    "nds", "dsi", "z64", "n64", "v64", "u64",
};

std::uint32_t ReadBigEndian32(std::uint8_t const* data)
{
  return (static_cast<std::uint32_t>(data[0]) << 24) | (static_cast<std::uint32_t>(data[1]) << 16) |
         (static_cast<std::uint32_t>(data[2]) << 8) | static_cast<std::uint32_t>(data[3]);
}

std::uint32_t ReadLittleEndian32(std::uint8_t const* data)
{
  return static_cast<std::uint32_t>(data[0]) | (static_cast<std::uint32_t>(data[1]) << 8) |
         (static_cast<std::uint32_t>(data[2]) << 16) | (static_cast<std::uint32_t>(data[3]) << 24);
}

std::string PrintableField(std::uint8_t const* data, size_t length)
{
  std::string out;
  for (size_t i = 0; i < length; ++i)
  {
    const std::uint8_t c = data[i];
    if (c == 0)
      break;
    if (c < 0x20 || c > 0x7E)
      return {};
    out += static_cast<char>(c);
  }
  return Trim(out);
}

bool IsPlausibleGameId(std::string const& id)
{
  if (id.size() != 6)
    return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z');
  });
}

struct Sniffed
{
  Console console = Console::Unknown;
  std::string game_id;
  std::string title;
};

// A GameCube / Wii disc header: id at 0, Wii magic at 0x18, GameCube magic at 0x1C, title at 0x20.
bool SniffDisc(std::uint8_t const* d, size_t size, Sniffed& out)
{
  if (size < 0x60)
    return false;
  if (ReadBigEndian32(d + 0x1C) == 0xC2339F3D)
    out.console = Console::GameCube;
  else if (ReadBigEndian32(d + 0x18) == 0x5D1C9EA3)
    out.console = Console::Wii;
  else
    return false;
  const std::string id = PrintableField(d, 6);
  if (IsPlausibleGameId(id))
    out.game_id = id;
  out.title = PrintableField(d + 0x20, 0x40);
  return true;
}

// Cartridge dumps: each family has a fixed signature in its header.
bool SniffCartridge(std::uint8_t const* h, size_t n, Sniffed& out)
{
  static const std::uint8_t kNintendoLogo[4] = {0x24, 0xFF, 0xAE, 0x51};  // GBA and DS
  static const std::uint8_t kGameBoyLogo[4] = {0xCE, 0xED, 0x66, 0x66};
  // Nintendo 64: the first word says which byte order the dump is in.
  if (n >= 0x40)
  {
    const std::uint8_t b0 = h[0], b1 = h[1];
    int order = -1;  // 0 big endian (.z64), 1 byte-swapped (.v64), 2 little endian (.n64)
    if (b0 == 0x80 && b1 == 0x37) order = 0;
    else if (b0 == 0x37 && b1 == 0x80) order = 1;
    else if (b0 == 0x40 && b1 == 0x12) order = 2;
    if (order >= 0)
    {
      std::uint8_t d[0x40];
      for (int i = 0; i < 0x40; i += 4)
      {
        const std::uint8_t* s4 = h + i;
        if (order == 0) { d[i] = s4[0]; d[i + 1] = s4[1]; d[i + 2] = s4[2]; d[i + 3] = s4[3]; }
        else if (order == 1) { d[i] = s4[1]; d[i + 1] = s4[0]; d[i + 2] = s4[3]; d[i + 3] = s4[2]; }
        else { d[i] = s4[3]; d[i + 1] = s4[2]; d[i + 2] = s4[1]; d[i + 3] = s4[0]; }
      }
      out.console = Console::N64;
      out.title = PrintableField(d + 0x20, 20);
      const std::string code = PrintableField(d + 0x3B, 4);
      if (code.size() == 4)
        out.game_id = code;
      return true;
    }
  }
  if (n >= 16 && (std::memcmp(h, "NES\x1A", 4) == 0 || std::memcmp(h, "FDS\x1A", 4) == 0 ||
                  std::memcmp(h, "UNIF", 4) == 0))
  {
    out.console = Console::NES;
    return true;
  }
  if (n >= 0x160 && std::memcmp(h + 0xC0, kNintendoLogo, 4) == 0 &&
      (static_cast<unsigned>(h[0x15C]) | (static_cast<unsigned>(h[0x15D]) << 8)) == 0xCF56)
  {
    out.console = Console::NDS;
    const std::string code = PrintableField(h + 0x0C, 4);
    if (code.size() == 4)
      out.game_id = code;
    out.title = PrintableField(h, 12);
    return true;
  }
  if (n >= 0xC0 && std::memcmp(h + 0x04, kNintendoLogo, 4) == 0 && h[0xB2] == 0x96)
  {
    out.console = Console::GBA;
    const std::string code = PrintableField(h + 0xAC, 4);
    if (code.size() == 4)
      out.game_id = code;
    out.title = PrintableField(h + 0xA0, 12);
    return true;
  }
  if (n >= 0x150 && std::memcmp(h + 0x104, kGameBoyLogo, 4) == 0)
  {
    // 0x80: works on both and adds colour; 0xC0: Game Boy Color only.
    out.console = (h[0x143] == 0x80 || h[0x143] == 0xC0) ? Console::GBC : Console::GB;
    out.title = PrintableField(h + 0x134, out.console == Console::GBC ? 11 : 16);
    return true;
  }
  return false;
}

Sniffed SniffHeader(std::vector<std::uint8_t> const& header)
{
  Sniffed out;
  const std::uint8_t* h = header.data();
  const size_t n = header.size();
  if (n >= 4 && std::memcmp(h, "3DSX", 4) == 0)
  {
    out.console = Console::ThreeDS;
    return out;
  }
  // Compressed discs keep an uncompressed copy of the disc header inside their own header.
  if (n >= 0xE0 && (std::memcmp(h, "RVZ\x01", 4) == 0 || std::memcmp(h, "WIA\x01", 4) == 0))
  {
    SniffDisc(h + 0x58, n - 0x58, out);
    return out;
  }
  if (n >= 4 && std::memcmp(h, "WBFS", 4) == 0)
  {
    out.console = Console::Wii;
    if (n > 0x300)
      SniffDisc(h + 0x200, n - 0x200, out);
    return out;
  }
  if (n >= 4 && std::memcmp(h, "CISO", 4) == 0)
  {
    if (n > 0x8060)
      SniffDisc(h + 0x8000, n - 0x8000, out);
    return out;
  }
  if (n > 0x104 && std::memcmp(h + 0x100, "NCSD", 4) == 0)
  {
    out.console = Console::ThreeDS;
    // The first partition is an NCCH whose header carries the product code ("CTR-P-AREE").
    const size_t partition = static_cast<size_t>(ReadLittleEndian32(h + 0x120)) * 0x200;
    if (partition > 0 && partition + 0x160 <= n)
    {
      const std::string code = PrintableField(h + partition + 0x150, 16);
      if (code.rfind("CTR-", 0) == 0)
        out.game_id = code;
    }
    return out;
  }
  if (n > 0x104 && std::memcmp(h + 0x100, "NCCH", 4) == 0)
  {
    out.console = Console::ThreeDS;
    if (n > 0x160)
    {
      const std::string code = PrintableField(h + 0x150, 16);
      if (code.rfind("CTR-", 0) == 0)
        out.game_id = code;
    }
    return out;
  }
  if (n > 0x104 && std::memcmp(h + 0x100, "WUP-", 4) == 0)
  {
    out.console = Console::WiiU;
    out.game_id = PrintableField(h + 0x100, 12);
    return out;
  }
  if (SniffCartridge(h, n, out))
    return out;
  SniffDisc(h, n, out);
  return out;
}
std::string ExtensionOf(std::string_view name)
{
  const size_t dot = name.find_last_of('.');
  if (dot == std::string_view::npos || dot + 1 >= name.size())
    return {};
  return ToLower(name.substr(dot + 1));
}

Console ConsoleFromExtension(std::string_view extension)
{
  if (extension == "3ds" || extension == "3dsx" || extension == "cia" || extension == "cci" ||
      extension == "cxi")
    return Console::ThreeDS;
  if (extension == "wud" || extension == "wux" || extension == "wua" || extension == "rpx" ||
      extension == "rpl")
    return Console::WiiU;
  if (extension == "iso" || extension == "gcm" || extension == "rvz" || extension == "wia" ||
      extension == "wbfs" || extension == "gcz")
    return Console::GameCube;  // refined below by the folder and the disc header
  if (extension == "nes" || extension == "fds" || extension == "unf" || extension == "unif")
    return Console::NES;
  if (extension == "sfc" || extension == "smc" || extension == "swc" || extension == "fig")
    return Console::SNES;
  if (extension == "gb" || extension == "sgb")
    return Console::GB;
  if (extension == "gbc")
    return Console::GBC;
  if (extension == "gba" || extension == "agb")
    return Console::GBA;
  if (extension == "nds" || extension == "dsi")
    return Console::NDS;
  if (extension == "z64" || extension == "n64" || extension == "v64" || extension == "u64")
    return Console::N64;
  return Console::Unknown;
}

StorageFolder GetFolderFromPath(std::wstring const& path)
{
  return StorageFolder::GetFolderFromPathAsync(winrt::hstring(path)).get();
}

bool ReadHeader(StorageFile const& file, std::vector<std::uint8_t>& header, std::string& error)
{
  using winrt::Windows::Storage::Streams::DataReader;
  header.assign(0x8100, 0);
  try
  {
    const auto stream = file.OpenReadAsync().get();
    DataReader reader(stream.GetInputStreamAt(0));
    const std::uint32_t loaded = reader.LoadAsync(static_cast<std::uint32_t>(header.size())).get();
    if (loaded == 0)
    {
      error = "the file is empty";
      return false;
    }
    header.resize(loaded);
    reader.ReadBytes(header);
    return true;
  }
  catch (winrt::hresult_error const& failure)
  {
    error = winrt::to_string(failure.message());
    return false;
  }
}

struct ScanState
{
  ScanResult result;
  std::set<std::string> seen_paths;
  std::string source_id;
};

std::string MakeGameId(std::string const& path)
{
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "g%08x", Fnv1a(path));
  return buffer;
}

void AddFile(ScanState& state, StorageFile const& file, Console hint)
{
  if (state.result.files_examined >= kMaxFiles)
    return;

  const std::string name = ToUtf8(std::wstring(file.Name()));
  const std::string extension = ExtensionOf(name);
  if (!IsSupportedExtension(extension))
    return;

  ++state.result.files_examined;
  const std::string path = ToUtf8(std::wstring(file.Path()));
  if (!state.seen_paths.insert(ToLower(path)).second)
    return;

  std::vector<std::uint8_t> header;
  std::string error;
  if (!ReadHeader(file, header, error))
  {
    state.result.issues.push_back({path, "could not be read: " + error});
    return;
  }

  const Sniffed sniffed = SniffHeader(header);
  Console console = sniffed.console;
  // Cartridge extensions name one console; only disc images (.iso and friends) need the folder.
  const Console by_extension = ConsoleFromExtension(extension);
  if (console == Console::Unknown && by_extension != Console::GameCube)
    console = by_extension;
  if (console == Console::Unknown)
    console = hint;
  if (console == Console::Unknown)
    console = ConsoleFromExtension(extension);
  if (console == Console::Unknown)
  {
    state.result.issues.push_back({path, "the file is not a disc or cartridge image"});
    return;
  }

  GameEntry game;
  game.id = MakeGameId(path);
  game.path = path;
  game.game_id = sniffed.game_id;
  game.console = console;
  // A dump's file name is usually a better title than the disc's internal one ("SUPER MARIO GALAXY
  // MORE" is Galaxy 2); the disc header is the fallback for a generic name.
  const std::string from_name = CleanTitleFromFilename(name);
  game.title = (from_name.size() >= 3 && !sniffed.title.empty() && from_name.size() < 5 ? sniffed.title : from_name);
  game.source_id = state.source_id;
  try
  {
    game.size = file.GetBasicPropertiesAsync().get().Size();
  }
  catch (winrt::hresult_error const&)
  {
  }
  state.result.games.push_back(std::move(game));
}

void ScanFolder(ScanState& state, StorageFolder const& folder, Console hint, int depth)
{
  if (depth > kMaxDepth || state.result.files_examined >= kMaxFiles)
    return;

  winrt::Windows::Foundation::Collections::IVectorView<winrt::Windows::Storage::IStorageItem> items;
  try
  {
    items = folder.GetItemsAsync().get();
  }
  catch (winrt::hresult_error const& failure)
  {
    state.result.issues.push_back(
        {ToUtf8(std::wstring(folder.Path())), winrt::to_string(failure.message())});
    return;
  }

  for (auto const& item : items)
  {
    if (state.result.files_examined >= kMaxFiles)
      return;
    try
    {
      if (item.IsOfType(StorageItemTypes::Folder))
      {
        const std::string child_name = ToUtf8(std::wstring(item.Name()));
        Console child_hint = ConsoleFromFolderName(child_name);
        if (child_hint == Console::Unknown)
          child_hint = hint;
        ScanFolder(state, item.as<StorageFolder>(), child_hint, depth + 1);
      }
      else if (item.IsOfType(StorageItemTypes::File))
      {
        AddFile(state, item.as<StorageFile>(), hint);
      }
    }
    catch (winrt::hresult_error const& failure)
    {
      state.result.issues.push_back(
          {ToUtf8(std::wstring(item.Path())), winrt::to_string(failure.message())});
    }
  }
}

void ScanSource(ScanState& state, RomSource& source)
{
  state.source_id = source.id;
  try
  {
    StorageFolder root = source.kind == SourceKind::Picked
                             ? winrt::Windows::Storage::AccessCache::StorageApplicationPermissions::
                                   FutureAccessList()
                                       .GetFolderAsync(winrt::hstring(ToUtf16(source.token)))
                                       .get()
                             : GetFolderFromPath(ToUtf16(source.root));

    // A folder that is itself named after a console is scanned as that console.
    Console hint = ConsoleFromFolderName(ToUtf8(std::wstring(root.Name())));
    if (hint != Console::Unknown)
    {
      ScanFolder(state, root, hint, 0);
    }
    else
    {
      ScanFolder(state, root, Console::Unknown, 0);
    }
    source.available = true;
    source.status.clear();
  }
  catch (winrt::hresult_error const& failure)
  {
    source.available = false;
    source.status = winrt::to_string(failure.message());
  }

  state.result.sources.push_back(source);
}

RomSource MakeLocalSource()
{
  RomSource source;
  source.kind = SourceKind::LocalState;
  source.id = "local";
  source.label = "Console storage";
  source.root = LocalRomsRoot();
  return source;
}

std::vector<RomSource> DiscoverRemovableSources()
{
  std::vector<RomSource> sources;
  try
  {
    const auto drives = winrt::Windows::Storage::KnownFolders::RemovableDevices().GetFoldersAsync().get();
    for (auto const& drive : drives)
    {
      try
      {
        const auto freeflow = drive.TryGetItemAsync(winrt::hstring(kRemovableFolder)).get();
        if (!freeflow || !freeflow.IsOfType(StorageItemTypes::Folder))
          continue;
        const auto roms_item =
            freeflow.as<StorageFolder>().TryGetItemAsync(winrt::hstring(kRemovableRomsFolder)).get();
        if (!roms_item || !roms_item.IsOfType(StorageItemTypes::Folder))
          continue;

        const auto roms = roms_item.as<StorageFolder>();
        RomSource source;
        source.kind = SourceKind::Removable;
        source.root = ToUtf8(std::wstring(roms.Path()));
        source.id = "usb:" + ToLower(source.root);
        source.label = "USB " + ToUtf8(std::wstring(drive.Name()));
        sources.push_back(std::move(source));
      }
      catch (winrt::hresult_error const& failure)
      {
        LogInfo("removable drive skipped: %s", winrt::to_string(failure.message()).c_str());
      }
    }
  }
  catch (winrt::hresult_error const& failure)
  {
    LogInfo("removable storage unavailable: %s", winrt::to_string(failure.message()).c_str());
  }
  return sources;
}
}  // namespace

char const* SourceKindName(SourceKind kind)
{
  switch (kind)
  {
  case SourceKind::LocalState:
    return "Console storage";
  case SourceKind::Removable:
    return "USB drive";
  case SourceKind::Picked:
    return "Chosen folder";
  }
  return "Unknown";
}

std::string LocalRomsRoot()
{
  try
  {
    return ToUtf8(std::wstring(winrt::Windows::Storage::ApplicationData::Current()
                                   .LocalFolder()
                                   .Path())) +
           "\\ROMs";
  }
  catch (winrt::hresult_error const&)
  {
    return "ROMs";
  }
}

std::wstring LocalRomsRootWide()
{
  return ToUtf16(LocalRomsRoot());
}

void EnsureLocalRomsFolders()
{
  std::error_code error;
  const std::filesystem::path root(LocalRomsRootWide());
  std::filesystem::create_directories(root, error);
  for (const Console console : kConsoles)
    std::filesystem::create_directories(root / ConsoleFolderName(console), error);
}

bool IsSupportedExtension(std::string_view extension)
{
  const std::string lower = ToLower(extension);
  for (const char* supported : kExtensions)
  {
    if (lower == supported)
      return true;
  }
  return false;
}

ScanResult ScanAll(std::vector<RomSource> const& picked)
{
  ScanState state;
  state.result.completed = true;

  RomSource local = MakeLocalSource();
  ScanSource(state, local);

  for (auto& source : DiscoverRemovableSources())
    ScanSource(state, source);

  for (auto const source : picked)
  {
    RomSource copy = source;
    ScanSource(state, copy);
  }

  std::sort(state.result.games.begin(), state.result.games.end(),
            [](GameEntry const& left, GameEntry const& right) {
              return ToLower(left.title) < ToLower(right.title);
            });
  return std::move(state.result);
}
}  // namespace ff
