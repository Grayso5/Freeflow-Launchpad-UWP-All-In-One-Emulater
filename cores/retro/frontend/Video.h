// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Presents emulated frames on the launcher's CoreWindow with Direct3D 11, scaled the way the user
// chose, with the in-game menu and short messages drawn over them by Dear ImGui.

#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

struct ImGuiContext;
struct ImFont;

namespace ff_overlay
{
struct Model;
}

namespace ffretro
{
enum class Scale
{
  Fit,
  Integer,
  Stretch,
};

enum class Aspect
{
  Core,
  FourThree,
  Square,
};

class Video
{
public:
  bool Initialize(void* core_window, unsigned width, unsigned height, std::string const& font_path);
  void Shutdown();
  void Resize(unsigned width, unsigned height);

  // Emulator thread: one finished frame as 32-bit BGRX pixels.
  void Submit(std::uint32_t const* pixels, unsigned width, unsigned height, double aspect);

  // Launcher thread.
  void Present(ff_overlay::Model const* menu, std::string const& toast);

  // The last emulated frame, for the developer self-test's screenshots.
  bool CopyLastFrame(std::vector<std::uint32_t>* pixels, unsigned* width, unsigned* height);

  Scale scale = Scale::Fit;
  Aspect aspect = Aspect::Core;
  bool smooth = false;

private:
  bool CreateTargets();
  bool EnsureTexture(unsigned width, unsigned height);

  Microsoft::WRL::ComPtr<ID3D11Device> m_device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
  Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swap;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_target;
  Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vs;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps;
  Microsoft::WRL::ComPtr<ID3D11SamplerState> m_point;
  Microsoft::WRL::ComPtr<ID3D11SamplerState> m_linear;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texture;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srv;
  unsigned m_tex_w = 0;
  unsigned m_tex_h = 0;
  unsigned m_width = 1;
  unsigned m_height = 1;

  std::mutex m_mutex;
  std::vector<std::uint32_t> m_pending;
  unsigned m_pending_w = 0;
  unsigned m_pending_h = 0;
  double m_pending_aspect = 4.0 / 3.0;
  bool m_dirty = false;
  double m_aspect = 4.0 / 3.0;
  bool m_have_frame = false;

  ImGuiContext* m_imgui = nullptr;
  ImFont* m_font = nullptr;
  std::vector<unsigned char> m_font_data;
  float m_menu_scroll = 0.0f;
};
}  // namespace ffretro
