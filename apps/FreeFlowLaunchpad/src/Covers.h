// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Scanner.h"

namespace ff
{
// Original box art for every game, found in this order: an image next to the game file, the cache,
// then (when enabled) the public GameTDB cover database by game ID and the libretro-thumbnails
// box-art sets by title. Everything is cached under LocalState\Covers, so the app is fully usable
// offline and a game is only ever looked up once.
class Covers
{
public:
  ~Covers();

  void Start(std::wstring cache_directory);
  void Stop();

  void SetOnline(bool online) { m_online = online; }
  bool Online() const { return m_online; }

  struct Image
  {
    std::uint64_t texture = 0;  // ID3D11ShaderResourceView*, as an ImTextureID
    float aspect = 0.0f;        // width / height
  };

  // The cover to draw now (texture 0 while it is still loading or not available). Asking for a
  // game also queues it, newest requests first, so the visible page loads before the rest.
  Image Get(GameEntry const& game, std::string const& title);

  // Uploads finished images; call once per frame on the render thread.
  void Pump(ID3D11Device* device);
  // Drops every GPU texture; call before the renderer is torn down.
  void ReleaseTextures();
  // Forgets "no cover found" results so the next view looks again.
  void RetryMissing();

  struct Stats
  {
    int ready = 0;
    int queued = 0;
    int missing = 0;
    int offline = 0;
  };
  Stats GetStats() const;

private:
  enum class State
  {
    None,
    Queued,
    Working,
    Decoded,
    Uploaded,
    Missing,
  };

  struct Item
  {
    State state = State::None;
    std::uint64_t wanted = 0;
    std::uint64_t used = 0;
    GameEntry game;
    std::string title;
    std::vector<std::uint8_t> rgba;
    unsigned width = 0;
    unsigned height = 0;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    std::chrono::steady_clock::time_point retry_at{};
  };

  enum class Fetch
  {
    Found,
    NotFound,
    Network,
  };

  void Worker();
  bool Resolve(Item const& item, std::vector<std::uint8_t>& bytes, Fetch& outcome);
  Fetch Download(std::wstring const& url, std::vector<std::uint8_t>& bytes);
  std::vector<std::string> NameIndex(Console console);

  std::wstring m_directory;
  std::atomic<bool> m_online{true};
  std::atomic<bool> m_running{false};
  std::vector<std::thread> m_threads;

  mutable std::mutex m_mutex;
  std::condition_variable m_wake;
  std::unordered_map<std::string, Item> m_items;
  std::uint64_t m_frame = 0;

  std::mutex m_index_mutex;
  std::unordered_map<int, std::vector<std::string>> m_indexes;
};
}  // namespace ff
