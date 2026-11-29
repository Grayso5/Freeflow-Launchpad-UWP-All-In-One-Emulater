// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Covers.h"

#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Web.Http.h>

#include "Common.h"
#include "Log.h"

namespace ff
{
namespace
{
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

constexpr unsigned kMaxHeight = 300;  // stored size; plenty for a card on a 4K television
constexpr size_t kMaxResident = 240;  // textures kept on the GPU
constexpr auto kRetryAfter = std::chrono::minutes(3);
constexpr auto kMissLifetime = std::chrono::hours(24 * 14);
constexpr auto kIndexLifetime = std::chrono::hours(24 * 30);

std::wstring Widen(std::string const& text)
{
  return ToUtf16(text);
}

bool ReadFile(fs::path const& path, std::vector<std::uint8_t>& out)
{
  std::error_code ec;
  if (!fs::is_regular_file(path, ec))
    return false;
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file)
    return false;
  const std::streamsize size = file.tellg();
  if (size <= 0 || size > 32 * 1024 * 1024)
    return false;
  out.resize(static_cast<size_t>(size));
  file.seekg(0);
  return static_cast<bool>(file.read(reinterpret_cast<char*>(out.data()), size));
}

bool WriteFile(fs::path const& path, std::vector<std::uint8_t> const& bytes)
{
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file)
    return false;
  file.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(file);
}

bool IsFresh(fs::path const& path, std::chrono::hours lifetime)
{
  std::error_code ec;
  const auto written = fs::last_write_time(path, ec);
  if (ec)
    return false;
  return fs::file_time_type::clock::now() - written < lifetime;
}

// "Legend of Zelda, The - Wind Waker HD (USA) (En,Fr)" -> "legendofzeldawindwakerhd": the words
// without the article, tags and punctuation, so renamed and re-tagged dumps still line up.
std::string NormalizeTitle(std::string const& title)
{
  std::string out;
  std::string word;
  int depth = 0;
  const auto flush = [&] {
    if (!word.empty() && word != "the")
      out += word;
    word.clear();
  };
  for (const unsigned char c : title)
  {
    if (c == '(' || c == '[')
    {
      flush();
      ++depth;
    }
    else if (c == ')' || c == ']')
    {
      depth = std::max(0, depth - 1);
    }
    else if (depth == 0 && std::isalnum(c))
    {
      word.push_back(static_cast<char>(std::tolower(c)));
    }
    else if (depth == 0)
    {
      flush();
    }
  }
  flush();
  return out;
}

std::string UrlEncode(std::string const& text)
{
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  for (const unsigned char c : text)
  {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
    {
      out.push_back(static_cast<char>(c));
    }
    else
    {
      out.push_back('%');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 15]);
    }
  }
  return out;
}

// GameTDB sorts covers by region: the fourth character of a game ID names it.
std::vector<std::string> RegionFolders(char region)
{
  switch (region)
  {
  case 'E':
    return {"US", "EN"};
  case 'J':
    return {"JA", "US"};
  case 'K':
    return {"KO", "US"};
  case 'D':
    return {"DE", "EN", "US"};
  case 'F':
    return {"FR", "EN", "US"};
  case 'I':
    return {"IT", "EN", "US"};
  case 'S':
    return {"ES", "EN", "US"};
  case 'H':
    return {"NL", "EN", "US"};
  case 'U':
    return {"AU", "EN", "US"};
  default:
    return {"EN", "US"};
  }
}

char LibretroRegionOf(std::string const& name)
{
  if (name.find("(USA") != std::string::npos)
    return 'U';
  if (name.find("(Europe") != std::string::npos)
    return 'E';
  if (name.find("(Japan") != std::string::npos)
    return 'J';
  return 0;
}

char const* LibretroRepo(Console console)
{
  switch (console)
  {
  case Console::ThreeDS:
    return "Nintendo_-_Nintendo_3DS";
  case Console::GameCube:
    return "Nintendo_-_GameCube";
  case Console::Wii:
    return "Nintendo_-_Wii";
  case Console::WiiU:
    return "Nintendo_-_Wii_U";
  case Console::NES:
    return "Nintendo_-_Nintendo_Entertainment_System";
  case Console::SNES:
    return "Nintendo_-_Super_Nintendo_Entertainment_System";
  case Console::GB:
    return "Nintendo_-_Game_Boy";
  case Console::GBC:
    return "Nintendo_-_Game_Boy_Color";
  case Console::GBA:
    return "Nintendo_-_Game_Boy_Advance";
  case Console::NDS:
    return "Nintendo_-_Nintendo_DS";
  case Console::N64:
    return "Nintendo_-_Nintendo_64";
  default:
    return "";
  }
}

// Pulls every "Named_Boxarts/<name>.png" path out of a GitHub trees listing.
std::vector<std::string> ParseTree(std::string const& json)
{
  std::vector<std::string> names;
  const std::string key = "\"path\":\"Named_Boxarts/";
  size_t at = 0;
  while ((at = json.find(key, at)) != std::string::npos)
  {
    at += key.size();
    std::string name;
    while (at < json.size() && json[at] != '"')
    {
      if (json[at] == '\\' && at + 1 < json.size())
      {
        const char next = json[at + 1];
        if (next == 'u' && at + 5 < json.size())
        {
          const unsigned code = static_cast<unsigned>(std::strtoul(json.substr(at + 2, 4).c_str(), nullptr, 16));
          if (code < 0x80)
          {
            name.push_back(static_cast<char>(code));
          }
          else
          {
            const std::wstring wide(1, static_cast<wchar_t>(code));
            name += ToUtf8(wide);
          }
          at += 6;
          continue;
        }
        name.push_back(next);
        at += 2;
        continue;
      }
      name.push_back(json[at++]);
    }
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".png") == 0)
      names.push_back(name.substr(0, name.size() - 4));
  }
  return names;
}

bool Decode(ComPtr<IWICImagingFactory> const& factory, std::vector<std::uint8_t> const& bytes,
            std::vector<std::uint8_t>& rgba, unsigned& width, unsigned& height)
{
  if (!factory || bytes.empty())
    return false;
  ComPtr<IWICStream> stream;
  if (FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),
                                          static_cast<DWORD>(bytes.size()))))
    return false;
  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                              &decoder)))
    return false;
  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, &frame)))
    return false;
  UINT source_w = 0;
  UINT source_h = 0;
  if (FAILED(frame->GetSize(&source_w, &source_h)) || source_w == 0 || source_h == 0)
    return false;

  UINT target_h = std::min<UINT>(source_h, kMaxHeight);
  UINT target_w = std::max<UINT>(1, static_cast<UINT>(static_cast<double>(source_w) * target_h / source_h));

  ComPtr<IWICBitmapSource> source = frame;
  ComPtr<IWICBitmapScaler> scaler;
  if (target_h != source_h)
  {
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(frame.Get(), target_w, target_h, WICBitmapInterpolationModeFant)))
      return false;
    source = scaler;
  }
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                   nullptr, 0.0, WICBitmapPaletteTypeCustom)))
    return false;
  rgba.resize(static_cast<size_t>(target_w) * target_h * 4);
  if (FAILED(converter->CopyPixels(nullptr, target_w * 4, static_cast<UINT>(rgba.size()), rgba.data())))
    return false;
  width = target_w;
  height = target_h;
  return true;
}
}  // namespace

Covers::~Covers()
{
  Stop();
}

void Covers::Start(std::wstring cache_directory)
{
  if (m_running.exchange(true))
    return;
  m_directory = std::move(cache_directory);
  std::error_code ec;
  fs::create_directories(m_directory, ec);
  for (int i = 0; i < 3; ++i)
    m_threads.emplace_back([this] { Worker(); });
}

void Covers::Stop()
{
  if (!m_running.exchange(false))
    return;
  m_wake.notify_all();
  for (auto& thread : m_threads)
  {
    if (thread.joinable())
      thread.join();
  }
  m_threads.clear();
}

Covers::Image Covers::Get(GameEntry const& game, std::string const& title)
{
  std::lock_guard lock(m_mutex);
  Item& item = m_items[game.id];
  item.used = m_frame;
  if (item.state == State::Uploaded && item.srv)
    return {reinterpret_cast<std::uint64_t>(item.srv.Get()),
            item.height ? static_cast<float>(item.width) / item.height : 0.0f};

  const bool retry_due = item.state == State::Missing && item.retry_at != std::chrono::steady_clock::time_point{} &&
                         std::chrono::steady_clock::now() >= item.retry_at;
  if (item.state == State::None || retry_due)
  {
    item.state = State::Queued;
    item.game = game;
    item.title = title;
    item.wanted = m_frame;
    m_wake.notify_one();
  }
  else if (item.state == State::Queued)
  {
    item.wanted = m_frame;  // still on screen: keep it at the front
  }
  return {};
}

void Covers::Pump(ID3D11Device* device)
{
  std::lock_guard lock(m_mutex);
  ++m_frame;
  if (!device)
    return;

  int uploads = 0;
  for (auto& [id, item] : m_items)
  {
    if (item.state != State::Decoded || uploads >= 3)
      continue;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = item.width;
    desc.Height = item.height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{item.rgba.data(), item.width * 4, 0};
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)) &&
        SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &item.srv)))
    {
      item.state = State::Uploaded;
      ++uploads;
    }
    else
    {
      item.state = State::Missing;
      item.retry_at = std::chrono::steady_clock::now() + kRetryAfter;
    }
    item.rgba.clear();
    item.rgba.shrink_to_fit();
  }

  // Keep the GPU footprint bounded on a big library: the covers furthest from the screen go first.
  size_t resident = 0;
  for (auto const& [id, item] : m_items)
    resident += item.state == State::Uploaded ? 1 : 0;
  if (resident > kMaxResident)
  {
    std::vector<Item*> candidates;
    for (auto& [id, item] : m_items)
    {
      if (item.state == State::Uploaded && m_frame - item.used > 90)
        candidates.push_back(&item);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](Item const* a, Item const* b) { return a->used < b->used; });
    for (Item* item : candidates)
    {
      if (resident <= kMaxResident - 20)
        break;
      item->srv.Reset();
      item->state = State::None;
      --resident;
    }
  }
}

void Covers::ReleaseTextures()
{
  std::lock_guard lock(m_mutex);
  for (auto& [id, item] : m_items)
  {
    item.srv.Reset();
    if (item.state == State::Uploaded || item.state == State::Decoded)
      item.state = State::None;
    item.rgba.clear();
  }
}

void Covers::RetryMissing()
{
  {
    std::lock_guard lock(m_mutex);
    for (auto& [id, item] : m_items)
    {
      if (item.state == State::Missing)
        item.state = State::None;
    }
  }
  std::error_code ec;
  for (auto const& entry : fs::directory_iterator(m_directory, ec))
  {
    if (entry.path().extension() == L".miss")
      fs::remove(entry.path(), ec);
  }
}

Covers::Stats Covers::GetStats() const
{
  std::lock_guard lock(m_mutex);
  Stats stats;
  for (auto const& [id, item] : m_items)
  {
    switch (item.state)
    {
    case State::Uploaded:
    case State::Decoded:
      ++stats.ready;
      break;
    case State::Queued:
    case State::Working:
      ++stats.queued;
      break;
    case State::Missing:
      if (item.retry_at != std::chrono::steady_clock::time_point{})
        ++stats.offline;
      else
        ++stats.missing;
      break;
    default:
      break;
    }
  }
  return stats;
}

Covers::Fetch Covers::Download(std::wstring const& url, std::vector<std::uint8_t>& bytes)
{
  using namespace winrt::Windows::Web::Http;
  try
  {
    HttpClient client;
    client.DefaultRequestHeaders().UserAgent().ParseAdd(L"FreeFlowLaunchpad/0.5");
    auto operation = client.GetAsync(winrt::Windows::Foundation::Uri(url));
    if (operation.wait_for(std::chrono::seconds(25)) != winrt::Windows::Foundation::AsyncStatus::Completed)
    {
      operation.Cancel();
      return Fetch::Network;
    }
    const HttpResponseMessage response = operation.GetResults();
    const int status = static_cast<int>(response.StatusCode());
    if (status == 404 || status == 410)
      return Fetch::NotFound;
    if (status < 200 || status >= 300)
      return Fetch::Network;
    const auto buffer = response.Content().ReadAsBufferAsync().get();
    bytes.resize(buffer.Length());
    if (bytes.empty())
      return Fetch::NotFound;
    winrt::Windows::Storage::Streams::DataReader::FromBuffer(buffer).ReadBytes(
        winrt::array_view<std::uint8_t>(bytes.data(), bytes.data() + bytes.size()));
    return Fetch::Found;
  }
  catch (winrt::hresult_error const&)
  {
    return Fetch::Network;
  }
}

// The names of every box art in the libretro-thumbnails set for a console, fetched once and kept.
std::vector<std::string> Covers::NameIndex(Console console)
{
  std::lock_guard lock(m_index_mutex);
  auto& names = m_indexes[static_cast<int>(console)];
  if (!names.empty())
    return names;

  const fs::path file = fs::path(m_directory) / (std::string("index_") + ConsoleFolderName(console) + ".txt");
  std::vector<std::uint8_t> cached;
  if (IsFresh(file, kIndexLifetime) && ReadFile(file, cached))
  {
    std::string text(cached.begin(), cached.end());
    size_t start = 0;
    while (start < text.size())
    {
      size_t end = text.find('\n', start);
      if (end == std::string::npos)
        end = text.size();
      if (end > start)
        names.push_back(text.substr(start, end - start));
      start = end + 1;
    }
    if (!names.empty())
      return names;
  }

  std::vector<std::uint8_t> bytes;
  const std::wstring url = L"https://api.github.com/repos/libretro-thumbnails/" + Widen(LibretroRepo(console)) +
                           L"/git/trees/master?recursive=1";
  if (Download(url, bytes) == Fetch::Found)
  {
    names = ParseTree(std::string(bytes.begin(), bytes.end()));
    if (!names.empty())
    {
      std::string text;
      for (auto const& name : names)
        text += name + "\n";
      WriteFile(file, std::vector<std::uint8_t>(text.begin(), text.end()));
    }
  }
  if (names.empty() && ReadFile(file, cached))  // an old copy beats nothing
  {
    std::string text(cached.begin(), cached.end());
    size_t start = 0;
    while (start < text.size())
    {
      size_t end = text.find('\n', start);
      if (end == std::string::npos)
        end = text.size();
      if (end > start)
        names.push_back(text.substr(start, end - start));
      start = end + 1;
    }
  }
  return names;
}

bool Covers::Resolve(Item const& item, std::vector<std::uint8_t>& bytes, Fetch& outcome)
{
  outcome = Fetch::NotFound;
  const fs::path rom = fs::path(Widen(item.game.path));

  // 1. A picture the user put next to the game, named like the game, always wins.
  for (const wchar_t* extension : {L".png", L".jpg", L".jpeg"})
  {
    fs::path beside = rom;
    beside.replace_extension(extension);
    if (ReadFile(beside, bytes))
    {
      outcome = Fetch::Found;
      return true;
    }
  }

  // 2. The cache.
  for (const wchar_t* extension : {L".png", L".jpg"})
  {
    const fs::path cached = fs::path(m_directory) / (Widen(item.game.id) + extension);
    if (ReadFile(cached, bytes))
    {
      outcome = Fetch::Found;
      return true;
    }
  }
  const fs::path miss = fs::path(m_directory) / (Widen(item.game.id) + L".miss");
  if (IsFresh(miss, kMissLifetime))
    return false;
  if (!m_online.load())
  {
    outcome = Fetch::Network;  // nothing was looked up, so nothing is remembered
    return false;
  }

  // 3. GameTDB by game ID: the flat original box art.
  std::vector<std::pair<std::wstring, std::wstring>> urls;  // url, file extension
  const std::string& code = item.game.game_id;
  if ((item.game.console == Console::GameCube || item.game.console == Console::Wii) && code.size() == 6)
  {
    for (auto const& region : RegionFolders(code[3]))
      urls.push_back({L"https://art.gametdb.com/wii/cover/" + Widen(region) + L"/" + Widen(code) + L".png", L".png"});
  }
  else if (item.game.console == Console::ThreeDS && code.size() >= 4 && code.rfind("CTR-", 0) == 0)
  {
    const std::string id = code.substr(code.size() - 4);
    for (auto const& region : RegionFolders(id[3]))
      urls.push_back({L"https://art.gametdb.com/3ds/box/" + Widen(region) + L"/" + Widen(id) + L".png", L".png"});
  }

  else if (item.game.console == Console::NDS && code.size() == 4)
  {
    // GameTDB serves DS covers by the 4-letter game code; the last letter is the region.
    for (auto const& region : RegionFolders(code[3]))
    {
      urls.push_back({L"https://art.gametdb.com/ds/cover/" + Widen(region) + L"/" + Widen(code) + L".jpg", L".jpg"});
      urls.push_back({L"https://art.gametdb.com/ds/coverM/" + Widen(region) + L"/" + Widen(code) + L".jpg", L".jpg"});
    }
  }
  bool network_problem = false;
  for (auto const& [url, extension] : urls)
  {
    std::vector<std::uint8_t> data;
    const Fetch result = Download(url, data);
    if (result == Fetch::Found)
    {
      bytes = std::move(data);
      WriteFile(fs::path(m_directory) / (Widen(item.game.id) + extension), bytes);
      outcome = Fetch::Found;
      return true;
    }
    network_problem |= result == Fetch::Network;
  }

  // 4. libretro-thumbnails by title (this is how Wii U games are found: their files carry no ID).
  const std::string stem = Basename(item.game.path);
  const size_t dot = stem.find_last_of('.');
  const std::string file_stem = dot == std::string::npos ? stem : stem.substr(0, dot);
  const std::set<std::string> keys{NormalizeTitle(file_stem), NormalizeTitle(item.title)};
  const std::vector<std::string> names = NameIndex(item.game.console);
  if (names.empty())
    network_problem = true;

  const char wanted_region = LibretroRegionOf(file_stem);
  const std::string* best = nullptr;
  int best_score = -1;
  for (auto const& name : names)
  {
    if (keys.count(NormalizeTitle(name)) == 0)
      continue;
    const char region = LibretroRegionOf(name);
    int score = 1;
    if (wanted_region != 0 && region == wanted_region)
      score = 4;
    else if (region == 'U')
      score = 3;
    else if (region == 'E')
      score = 2;
    if (name == file_stem)
      score = 100;  // the exact file name always wins
    else if (name.find("Beta") != std::string::npos || name.find("Debug") != std::string::npos ||
             name.find("GameCube") != std::string::npos || name.find("Proto") != std::string::npos ||
             name.find("Demo") != std::string::npos || name.find("Redux") != std::string::npos)
      score -= 1;  // unofficial and alternate dumps lose to the plain release
    if (score > best_score)
    {
      best = &name;
      best_score = score;
    }
  }
  LogInfo("covers: %s | stem '%s' | %zu names | match %s", item.title.c_str(), file_stem.c_str(), names.size(), best ? best->c_str() : "(none)");
  if (best)
  {
    const std::wstring url = L"https://raw.githubusercontent.com/libretro-thumbnails/" +
                             Widen(LibretroRepo(item.game.console)) + L"/master/Named_Boxarts/" +
                             Widen(UrlEncode(*best)) + L".png";
    std::vector<std::uint8_t> data;
    Fetch result = Download(url, data);
    // libretro-thumbnails stores duplicate pictures as git symlinks: the file is just the target's name.
    for (int hop = 0; hop < 3 && result == Fetch::Found && data.size() < 300 && !(data.size() > 4 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G'); ++hop)
    {
      std::string target(data.begin(), data.end());
      while (!target.empty() && (target.back() == '\n' || target.back() == '\r' || target.back() == ' '))
        target.pop_back();
      const size_t slash = target.find_last_of('/');
      if (slash != std::string::npos)
        target = target.substr(slash + 1);
      data.clear();
      result = Download(L"https://raw.githubusercontent.com/libretro-thumbnails/" + Widen(LibretroRepo(item.game.console)) +
                            L"/master/Named_Boxarts/" + Widen(UrlEncode(target)), data);
    }
    if (result == Fetch::Found)
    {
      bytes = std::move(data);
      WriteFile(fs::path(m_directory) / (Widen(item.game.id) + L".png"), bytes);
      outcome = Fetch::Found;
      return true;
    }
    network_problem |= result == Fetch::Network;
  }

  outcome = network_problem ? Fetch::Network : Fetch::NotFound;
  if (!network_problem)
    WriteFile(miss, {});
  return false;
}

void Covers::Worker()
{
  try
  {
    winrt::init_apartment();
  }
  catch (winrt::hresult_error const&)
  {
  }
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory))))
    LogInfo("covers: the image decoder (WIC) is not available");

  while (m_running.load())
  {
    std::string id;
    Item snapshot;
    {
      std::unique_lock lock(m_mutex);
      m_wake.wait_for(lock, std::chrono::milliseconds(500), [this] {
        return !m_running.load() ||
               std::any_of(m_items.begin(), m_items.end(),
                           [](auto const& entry) { return entry.second.state == State::Queued; });
      });
      if (!m_running.load())
        break;
      Item* chosen = nullptr;
      for (auto& [key, item] : m_items)
      {
        if (item.state == State::Queued && (!chosen || item.wanted > chosen->wanted))
        {
          chosen = &item;
          id = key;
        }
      }
      if (!chosen)
        continue;
      chosen->state = State::Working;
      snapshot.game = chosen->game;
      snapshot.title = chosen->title;
    }

    std::vector<std::uint8_t> bytes;
    Fetch outcome = Fetch::NotFound;
    std::vector<std::uint8_t> rgba;
    unsigned width = 0;
    unsigned height = 0;
    bool ok = Resolve(snapshot, bytes, outcome) && Decode(factory, bytes, rgba, width, height);
    if (!ok && outcome == Fetch::Found)
    {
      // A cached file that no longer decodes (or a bad download): forget it and look again later.
      std::error_code ec;
      fs::remove(fs::path(m_directory) / (Widen(id) + L".png"), ec);
      fs::remove(fs::path(m_directory) / (Widen(id) + L".jpg"), ec);
      outcome = Fetch::Network;
    }

    std::lock_guard lock(m_mutex);
    auto found = m_items.find(id);
    if (found == m_items.end())
      continue;
    Item& item = found->second;
    if (ok)
    {
      item.rgba = std::move(rgba);
      item.width = width;
      item.height = height;
      item.state = State::Decoded;
    }
    else
    {
      item.state = State::Missing;
      item.retry_at = outcome == Fetch::Network ? std::chrono::steady_clock::now() + kRetryAfter
                                                : std::chrono::steady_clock::time_point{};
    }
  }
}
}  // namespace ff
