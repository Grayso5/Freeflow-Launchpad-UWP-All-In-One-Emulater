// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Video.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

#include <windows.h>

#include <d3dcompiler.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>

#include "ff_menu_imgui.h"

namespace ffretro
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr char kShader[] = R"(
Texture2D frame_texture : register(t0);
SamplerState frame_sampler : register(s0);
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut VS(uint id : SV_VertexID)
{
  VSOut o;
  float2 uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
  o.uv = uv;
  return o;
}
float4 PS(VSOut i) : SV_Target { return float4(frame_texture.Sample(frame_sampler, i.uv).rgb, 1.0); }
)";

ComPtr<ID3DBlob> Compile(char const* entry, char const* profile)
{
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, entry, profile, 0, 0, &code,
                        &errors)))
    return nullptr;
  return code;
}
}  // namespace

bool Video::Initialize(void* core_window, unsigned width, unsigned height, std::string const& font_path)
{
  m_width = std::max(1u, width);
  m_height = std::max(1u, height);
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                               static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, &m_device, nullptr,
                               &m_context)))
    return false;

  ComPtr<IDXGIDevice> dxgi;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIFactory2> factory;
  if (FAILED(m_device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
      FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
    return false;

  DXGI_SWAP_CHAIN_DESC1 desc{};
  desc.Width = m_width;
  desc.Height = m_height;
  desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.BufferCount = 2;
  desc.Scaling = DXGI_SCALING_STRETCH;
  desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
#if defined(FF_TARGET_WIN32)
  // The launcher hands over its HWND on Windows.
  if (FAILED(factory->CreateSwapChainForHwnd(m_device.Get(), static_cast<HWND>(core_window), &desc, nullptr,
                                             nullptr, &m_swap)))
    return false;
#else
  if (FAILED(factory->CreateSwapChainForCoreWindow(m_device.Get(), static_cast<IUnknown*>(core_window), &desc,
                                                   nullptr, &m_swap)))
    return false;
#endif
  if (!CreateTargets())
    return false;

  const ComPtr<ID3DBlob> vs = Compile("VS", "vs_4_0");
  const ComPtr<ID3DBlob> ps = Compile("PS", "ps_4_0");
  if (!vs || !ps ||
      FAILED(m_device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &m_vs)) ||
      FAILED(m_device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &m_ps)))
    return false;

  D3D11_SAMPLER_DESC sampler{};
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sampler.MaxLOD = D3D11_FLOAT32_MAX;
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  m_device->CreateSamplerState(&sampler, &m_point);
  sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  m_device->CreateSamplerState(&sampler, &m_linear);

  IMGUI_CHECKVERSION();
  m_imgui = ImGui::CreateContext();
  ImGui::SetCurrentContext(m_imgui);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  {
    std::ifstream file(font_path, std::ios::binary);
    m_font_data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  }
  if (!m_font_data.empty())
  {
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    m_font = io.Fonts->AddFontFromMemoryTTF(m_font_data.data(), static_cast<int>(m_font_data.size()), 26.0f, &config);
  }
  if (!m_font)
    m_font = io.Fonts->AddFontDefault();
  return ImGui_ImplDX11_Init(m_device.Get(), m_context.Get());
}

void Video::Shutdown()
{
  if (m_imgui)
  {
    ImGui::SetCurrentContext(m_imgui);
    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext(m_imgui);
    m_imgui = nullptr;
    m_font = nullptr;
  }
  m_srv.Reset();
  m_texture.Reset();
  m_point.Reset();
  m_linear.Reset();
  m_vs.Reset();
  m_ps.Reset();
  m_target.Reset();
  m_swap.Reset();
  if (m_context)
  {
    m_context->ClearState();
    m_context->Flush();
  }
  m_context.Reset();
  m_device.Reset();
  m_tex_w = m_tex_h = 0;
  m_have_frame = false;
}

bool Video::CreateTargets()
{
  ComPtr<ID3D11Texture2D> back;
  if (FAILED(m_swap->GetBuffer(0, IID_PPV_ARGS(&back))))
    return false;
  return SUCCEEDED(m_device->CreateRenderTargetView(back.Get(), nullptr, &m_target));
}

void Video::Resize(unsigned width, unsigned height)
{
  width = std::max(1u, width);
  height = std::max(1u, height);
  if (!m_swap || (width == m_width && height == m_height))
    return;
  m_context->OMSetRenderTargets(0, nullptr, nullptr);
  m_target.Reset();
  if (FAILED(m_swap->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0)))
    return;
  m_width = width;
  m_height = height;
  CreateTargets();
}

void Video::Submit(std::uint32_t const* pixels, unsigned width, unsigned height, double aspect)
{
  if (!pixels || width == 0 || height == 0)
    return;
  std::lock_guard lock(m_mutex);
  m_pending.assign(pixels, pixels + static_cast<size_t>(width) * height);
  m_pending_w = width;
  m_pending_h = height;
  m_pending_aspect = aspect > 0.0 ? aspect : static_cast<double>(width) / height;
  m_dirty = true;
}

bool Video::EnsureTexture(unsigned width, unsigned height)
{
  if (m_texture && width == m_tex_w && height == m_tex_h)
    return true;
  m_srv.Reset();
  m_texture.Reset();
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = width;
  desc.Height = height;
  desc.MipLevels = 1;
  desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_DYNAMIC;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_texture)) ||
      FAILED(m_device->CreateShaderResourceView(m_texture.Get(), nullptr, &m_srv)))
    return false;
  m_tex_w = width;
  m_tex_h = height;
  return true;
}

bool Video::CopyLastFrame(std::vector<std::uint32_t>* pixels, unsigned* width, unsigned* height)
{
  std::lock_guard lock(m_mutex);
  if (m_pending.empty())
    return false;
  *pixels = m_pending;
  *width = m_pending_w;
  *height = m_pending_h;
  return true;
}

void Video::Present(ff_overlay::Model const* menu, std::string const& toast)
{
  if (!m_swap)
    return;

  {
    std::lock_guard lock(m_mutex);
    if (m_dirty && EnsureTexture(m_pending_w, m_pending_h))
    {
      D3D11_MAPPED_SUBRESOURCE mapped{};
      if (SUCCEEDED(m_context->Map(m_texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
      {
        for (unsigned y = 0; y < m_pending_h; ++y)
          std::memcpy(static_cast<std::uint8_t*>(mapped.pData) + y * mapped.RowPitch,
                      m_pending.data() + static_cast<size_t>(y) * m_pending_w, m_pending_w * 4);
        m_context->Unmap(m_texture.Get(), 0);
        m_have_frame = true;
        m_aspect = m_pending_aspect;
      }
      m_dirty = false;
    }
  }

  ID3D11RenderTargetView* const target = m_target.Get();
  const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  m_context->OMSetRenderTargets(1, &target, nullptr);
  m_context->ClearRenderTargetView(target, black);

  if (m_have_frame)
  {
    double aspect = m_aspect;
    if (this->aspect == Aspect::Square)
      aspect = static_cast<double>(m_tex_w) / m_tex_h;
    if (this->aspect == Aspect::FourThree)
      aspect = 4.0 / 3.0;

    float w = static_cast<float>(m_width);
    float h = static_cast<float>(m_height);
    if (scale != Scale::Stretch)
    {
      if (w / h > aspect)
        w = static_cast<float>(h * aspect);
      else
        h = static_cast<float>(w / aspect);
      if (scale == Scale::Integer)
      {
        // Whole multiples of the source height keep every pixel the same size.
        const float factor = std::max(1.0f, std::floor(h / m_tex_h));
        h = factor * m_tex_h;
        w = static_cast<float>(h * aspect);
        if (w > m_width)
        {
          w = static_cast<float>(m_width);
          h = static_cast<float>(w / aspect);
        }
      }
    }
    D3D11_VIEWPORT viewport{(m_width - w) * 0.5f, (m_height - h) * 0.5f, w, h, 0.0f, 1.0f};
    m_context->RSSetViewports(1, &viewport);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->IASetInputLayout(nullptr);
    m_context->VSSetShader(m_vs.Get(), nullptr, 0);
    m_context->PSSetShader(m_ps.Get(), nullptr, 0);
    ID3D11ShaderResourceView* const srv = m_srv.Get();
    m_context->PSSetShaderResources(0, 1, &srv);
    ID3D11SamplerState* const sampler = smooth ? m_linear.Get() : m_point.Get();
    m_context->PSSetSamplers(0, 1, &sampler);
    m_context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    m_context->Draw(3, 0);
  }

  if (m_imgui && (menu || !toast.empty()))
  {
    ImGui::SetCurrentContext(m_imgui);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {static_cast<float>(m_width), static_cast<float>(m_height)};
    io.DeltaTime = 1.0f / 60.0f;
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    if (menu)
      ff_overlay::Draw(*menu, m_font, &m_menu_scroll);
    if (!toast.empty() && !menu)
    {
      ImDrawList* draw = ImGui::GetForegroundDrawList();
      const float unit = std::max(m_height / 1080.0f, 0.5f);
      const float size = 24.0f * unit;
      const float tw = m_font->CalcTextSizeA(size, FLT_MAX, 0.0f, toast.c_str()).x;
      const ImVec2 p0{40.0f * unit, 40.0f * unit};
      const ImVec2 p1{p0.x + tw + 40.0f * unit, p0.y + size + 28.0f * unit};
      draw->AddRectFilled(p0, p1, IM_COL32(16, 16, 20, 230), 12.0f * unit);
      draw->AddRect(p0, p1, IM_COL32(229, 32, 46, 255), 12.0f * unit, 0, 2.0f * unit);
      draw->AddText(m_font, size, {p0.x + 20.0f * unit, p0.y + 14.0f * unit}, IM_COL32(255, 255, 255, 255),
                    toast.c_str());
    }
    ImGui::Render();
    D3D11_VIEWPORT full{0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, 1.0f};
    m_context->RSSetViewports(1, &full);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
  }

  m_swap->Present(1, 0);
}
}  // namespace ffretro
