// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Renderer.h"

#include <algorithm>
#include <array>

#include <wincodec.h>
#include <d3dcompiler.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>

#include "Log.h"

namespace ff
{
Renderer::~Renderer()
{
  Shutdown();
}

bool Renderer::Initialize(winrt::Windows::UI::Core::CoreWindow const& window,
                          std::uint32_t pixel_width, std::uint32_t pixel_height)
{
  if (IsInitialized())
    return true;

  m_width = std::max<std::uint32_t>(1, pixel_width);
  m_height = std::max<std::uint32_t>(1, pixel_height);

  static constexpr std::array feature_levels{D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                             D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
  const HRESULT create = D3D11CreateDevice(
      nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
      feature_levels.data(), static_cast<UINT>(feature_levels.size()), D3D11_SDK_VERSION,
      m_device.GetAddressOf(), nullptr, m_context.GetAddressOf());
  if (FAILED(create))
  {
    LogInfo("D3D11CreateDevice failed: 0x%08x", static_cast<unsigned>(create));
    return false;
  }

  Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
  Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
  Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
  if (FAILED(m_device.As(&dxgi_device)) || FAILED(dxgi_device->GetAdapter(&adapter)) ||
      FAILED(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf()))))
  {
    LogInfo("no DXGI factory for the render device");
    Shutdown();
    return false;
  }

  DXGI_SWAP_CHAIN_DESC1 description{};
  description.Width = m_width;
  description.Height = m_height;
  description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  description.SampleDesc.Count = 1;
  description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  description.BufferCount = 2;
  description.Scaling = DXGI_SCALING_STRETCH;
  description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
  description.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

  const HRESULT chain = factory->CreateSwapChainForCoreWindow(
      m_device.Get(), static_cast<IUnknown*>(winrt::get_abi(window)), &description, nullptr,
      m_swap_chain.GetAddressOf());
  if (FAILED(chain))
  {
    LogInfo("CreateSwapChainForCoreWindow failed: 0x%08x", static_cast<unsigned>(chain));
    Shutdown();
    return false;
  }

  if (!CreateRenderTarget() || !ImGui_ImplDX11_Init(m_device.Get(), m_context.Get()))
  {
    LogInfo("the ImGui Direct3D backend could not start");
    Shutdown();
    return false;
  }
  m_imgui_backend = true;
  return true;
}

void Renderer::Shutdown()
{
  if (m_imgui_backend)
  {
    ImGui_ImplDX11_Shutdown();
    m_imgui_backend = false;
  }
  m_render_target.Reset();
  m_swap_chain.Reset();
  if (m_context)
  {
    m_context->ClearState();
    m_context->Flush();
  }
  m_context.Reset();
  m_device.Reset();
}

bool Renderer::CreateRenderTarget()
{
  Microsoft::WRL::ComPtr<ID3D11Texture2D> back_buffer;
  if (FAILED(m_swap_chain->GetBuffer(0, IID_PPV_ARGS(back_buffer.GetAddressOf()))))
    return false;
  return SUCCEEDED(
      m_device->CreateRenderTargetView(back_buffer.Get(), nullptr, m_render_target.GetAddressOf()));
}

void Renderer::Resize(std::uint32_t pixel_width, std::uint32_t pixel_height)
{
  pixel_width = std::max<std::uint32_t>(1, pixel_width);
  pixel_height = std::max<std::uint32_t>(1, pixel_height);
  if (!IsInitialized() || (pixel_width == m_width && pixel_height == m_height))
    return;

  m_context->OMSetRenderTargets(0, nullptr, nullptr);
  m_render_target.Reset();
  if (FAILED(m_swap_chain->ResizeBuffers(0, pixel_width, pixel_height, DXGI_FORMAT_UNKNOWN, 0)))
  {
    LogInfo("ResizeBuffers failed");
    return;
  }
  m_width = pixel_width;
  m_height = pixel_height;
  CreateRenderTarget();
}

void Renderer::BeginFrame(float delta_seconds, float logical_width, float logical_height,
                          float scale, float mouse_x, float mouse_y, bool mouse_down)
{
  ImGui_ImplDX11_NewFrame();

  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = {std::max(1.0f, logical_width), std::max(1.0f, logical_height)};
  io.DisplayFramebufferScale = {std::max(0.01f, scale), std::max(0.01f, scale)};
  io.DeltaTime = std::max(delta_seconds, 1.0f / 1000.0f);
  io.AddMousePosEvent(mouse_x, mouse_y);
  io.AddMouseButtonEvent(0, mouse_down);

  ImGui::NewFrame();
}

void Renderer::EndFrame()
{
  ImGui::Render();

  static constexpr std::array<float, 4> clear_color{0.031f, 0.031f, 0.039f, 1.0f};
  ID3D11RenderTargetView* const target = m_render_target.Get();
  if (target)
  {
    m_context->OMSetRenderTargets(1, &target, nullptr);
    m_context->ClearRenderTargetView(target, clear_color.data());
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  }
  if (!m_capture_path.empty())
    Capture();
  m_swap_chain->Present(1, 0);
}

void Renderer::Capture()
{
  const std::wstring path = std::move(m_capture_path);
  m_capture_path.clear();
  Microsoft::WRL::ComPtr<ID3D11Texture2D> back;
  if (FAILED(m_swap_chain->GetBuffer(0, IID_PPV_ARGS(back.GetAddressOf()))))
    return;
  D3D11_TEXTURE2D_DESC desc{};
  back->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
  if (FAILED(m_device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())))
    return;
  m_context->CopyResource(staging.Get(), back.Get());
  D3D11_MAPPED_SUBRESOURCE mapped{};
  if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
    return;

  Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
  if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(factory.GetAddressOf()))))
  {
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    if (SUCCEEDED(factory->CreateStream(stream.GetAddressOf())) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(desc.Width, desc.Height)))
    {
      WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
      frame->SetPixelFormat(&format);
      frame->WritePixels(desc.Height, mapped.RowPitch, mapped.RowPitch * desc.Height,
                         static_cast<BYTE*>(mapped.pData));
      frame->Commit();
      encoder->Commit();
      LogInfo("captured the frame to a PNG");
    }
  }
  m_context->Unmap(staging.Get(), 0);
}
}  // namespace ff
