// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <winrt/Windows.UI.Core.h>

namespace ff
{
// Owns the device, the swap chain and the ImGui backend. Everything is presented through the
// CoreWindow, which is the render target the emulator cores will also use.
class Renderer
{
public:
  Renderer() = default;
  ~Renderer();

  Renderer(Renderer const&) = delete;
  Renderer& operator=(Renderer const&) = delete;

  bool Initialize(winrt::Windows::UI::Core::CoreWindow const& window, std::uint32_t pixel_width,
                  std::uint32_t pixel_height);
  void Shutdown();
  bool IsInitialized() const { return m_swap_chain != nullptr; }

  void Resize(std::uint32_t pixel_width, std::uint32_t pixel_height);

  void BeginFrame(float delta_seconds, float logical_width, float logical_height, float scale,
                  float mouse_x, float mouse_y, bool mouse_down);
  void EndFrame();

  // Saves the next presented frame as a PNG (used by the developer self-test).
  void RequestCapture(std::wstring path) { m_capture_path = std::move(path); }

  ID3D11Device* Device() const { return m_device.Get(); }
  ID3D11DeviceContext* Context() const { return m_context.Get(); }

private:
  bool CreateRenderTarget();

  Microsoft::WRL::ComPtr<ID3D11Device> m_device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
  Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swap_chain;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_render_target;
  std::uint32_t m_width = 1;
  std::uint32_t m_height = 1;
  bool m_imgui_backend = false;
  std::wstring m_capture_path;
  void Capture();
};
}  // namespace ff
