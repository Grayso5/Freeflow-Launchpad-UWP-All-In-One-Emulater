// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Storage.AccessCache.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.Profile.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <imgui.h>

#include "Common.h"
#include "CoreApi.h"
#include "CoreRegistry.h"
#include "Covers.h"
#include "GameMenu.h"
#include "Input.h"
#include "Library.h"
#include "Log.h"
#include "Renderer.h"
#include "Scanner.h"
#include "ff_menu_imgui.h"
#include "Settings.h"
#include "Ui.h"

namespace FreeFlowLaunchpad
{
namespace
{
namespace CoreApp = winrt::Windows::ApplicationModel::Core;
namespace Activation = winrt::Windows::ApplicationModel::Activation;
namespace UI = winrt::Windows::UI::Core;
namespace GamingInput = winrt::Windows::Gaming::Input;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::ViewManagement::ApplicationView;

constexpr float kBodyFontSize = 22.0f;

struct Layout
{
  std::uint32_t pixel_width = 1;
  std::uint32_t pixel_height = 1;
  float dpi_scale = 1.0f;
  float scale = 1.0f;

  float LogicalWidth() const { return pixel_width / scale; }
  float LogicalHeight() const { return pixel_height / scale; }
};

Layout Measure(UI::CoreWindow const& window)
{
  Layout layout;
  try
  {
    const auto bounds = window.Bounds();
    double dpi = 96.0;
    try
    {
      dpi = winrt::Windows::Graphics::Display::DisplayInformation::GetForCurrentView().LogicalDpi();
    }
    catch (winrt::hresult_error const&)
    {
    }
    layout.dpi_scale = static_cast<float>(std::max(0.5, dpi / 96.0));
    layout.pixel_width = static_cast<std::uint32_t>(
        std::max(1.0f, std::round(bounds.Width * layout.dpi_scale)));
    layout.pixel_height = static_cast<std::uint32_t>(
        std::max(1.0f, std::round(bounds.Height * layout.dpi_scale)));
  }
  catch (winrt::hresult_error const&)
  {
  }

  // A 4K surface with a small DPI factor would make the text unreadably small on a television.
  layout.scale =
      std::clamp(std::max(layout.dpi_scale, layout.pixel_height / 1080.0f), 1.0f, 3.0f);
  return layout;
}

// Compile stamp. Shows in the header and the log, so a screenshot from a console proves which
// build is actually installed instead of relying on the package version alone.
constexpr char kBuildId[] = __DATE__ " " __TIME__;

bool IsXbox()
{
  try
  {
    return winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() ==
           L"Windows.Xbox";
  }
  catch (winrt::hresult_error const&)
  {
    return false;
  }
}

std::wstring LocalStateDirectory()
{
  try
  {
    return std::wstring(
        winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path());
  }
  catch (winrt::hresult_error const&)
  {
    return L".";
  }
}

std::wstring InstalledDirectory()
{
  try
  {
    return std::wstring(
        winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path());
  }
  catch (winrt::hresult_error const&)
  {
    return L".";
  }
}

std::string PackageVersion()
{
  try
  {
    const auto v = winrt::Windows::ApplicationModel::Package::Current().Id().Version();
    return std::to_string(v.Major) + "." + std::to_string(v.Minor) + "." + std::to_string(v.Build) + "." +
           std::to_string(v.Revision);
  }
  catch (winrt::hresult_error const&)
  {
    return "0";
  }
}

std::string PackageFamilyName()
{
  try
  {
    return ff::ToUtf8(std::wstring(
        winrt::Windows::ApplicationModel::Package::Current().Id().FamilyName()));
  }
  catch (winrt::hresult_error const&)
  {
    return "FreeFlow.Launchpad";
  }
}

#pragma warning(push)
#pragma warning(disable : 4265 4946)

class App : public winrt::implements<App, CoreApp::IFrameworkView>
{
public:
  void Initialize(const CoreApp::CoreApplicationView& view)
  {
    view.Activated([this](auto&&, auto&&) { m_window.Activate(); });
    CoreApp::CoreApplication::Suspending([this](auto&&, auto&& args) { OnSuspending(args); });
    CoreApp::CoreApplication::Resuming([this](auto&&, auto&&) { OnResuming(); });
  }

  void SetWindow(const UI::CoreWindow& window)
  {
    m_window = window;
    if (IsXbox())
    {
      try
      {
        ApplicationView::GetForCurrentView().SetDesiredBoundsMode(
            winrt::Windows::UI::ViewManagement::ApplicationViewBoundsMode::UseCoreWindow);
      }
      catch (winrt::hresult_error const&)
      {
      }
    }

    window.SizeChanged([this](auto&&, auto&&) { m_resize_pending = true; });
    try
    {
      winrt::Windows::Graphics::Display::DisplayInformation::GetForCurrentView().DpiChanged(
          [this](auto&&, auto&&) { m_resize_pending = true; });
    }
    catch (winrt::hresult_error const&)
    {
    }

    window.Activated([this](auto&&, const UI::WindowActivatedEventArgs& args) {
      m_active = args.WindowActivationState() != UI::CoreWindowActivationState::Deactivated;
      if (!m_active)
        m_input.Reset();
    });

    window.Closed([this](auto&&, auto&&) { m_closed = true; });

    UI::SystemNavigationManager::GetForCurrentView().BackRequested(
        [this](auto&&, const UI::BackRequestedEventArgs& args) {
          args.Handled(true);
          ff::Nav back;
          back.back = true;
          m_ui.Handle(back);
        });

    window.KeyDown([this](auto&&, const UI::KeyEventArgs& args) { OnKey(args, true); });
    window.KeyUp([this](auto&&, const UI::KeyEventArgs& args) { OnKey(args, false); });
    window.PointerMoved([this](auto&&, const UI::PointerEventArgs& args) { OnPointer(args); });
    window.PointerPressed([this](auto&&, const UI::PointerEventArgs& args) { OnPointer(args); });
    window.PointerReleased([this](auto&&, const UI::PointerEventArgs& args) { OnPointer(args); });
    window.PointerExited([this](auto&&, auto&&) {
      m_input.SetPointer(-1.0f, -1.0f, false);
    });
    window.PointerWheelChanged([this](auto&&, const UI::PointerEventArgs& args) {
      if (!ImGui::GetCurrentContext())
        return;
      // Fractional wheel delta, a notch is 120. Three lines per notch matches desktop ImGui.
      const float steps = args.CurrentPoint().Properties().MouseWheelDelta() / 120.0f;
      ImGui::GetIO().AddMouseWheelEvent(0.0f, steps * 3.0f);
    });
  }

  void Load(const winrt::hstring&) {}

  void Run()
  {
    ff::LogOpen(LocalStateDirectory() + L"\\Logs");
    ff::LogInfo("FreeFlow Launchpad %s starting", kBuildId);

    m_settings_path = LocalStateDirectory() + L"\\settings.dat";
    m_settings.Load(m_settings_path);
    ff::EnsureLocalRomsFolders();
    StartScan();
    LoadAutoTest();
    m_covers.SetOnline(m_settings.Flag("covers_online", true));
    m_covers.Start(LocalStateDirectory() + L"\\Covers");

    if (!InitializeInterface())
    {
      m_closed = true;
      Shutdown();
      return;
    }
    if (!m_settings.Flag("welcomed", false))
    {
      m_settings.SetFlag("welcomed", true);
      m_settings.Save(m_settings_path);
      m_ui.Notify("Welcome! Press MENU any time for help and settings");
    }

    Loop();
    Shutdown();
  }

  void Uninitialize() {}

private:
  bool InitializeInterface()
  {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    LoadFont(io);

    // Every core DLL lives in the package; a missing one is not fatal, the library just cannot
    // start that console.
    m_cores.Scan(InstalledDirectory() + L"\\cores");
    ff::LogInfo("cores loaded: %s", m_cores.Summary().c_str());

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.FrameRounding = 8.0f;
    style.ScrollbarSize = 10.0f;
    style.ScrollbarRounding = 5.0f;
    style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.24f, 0.28f, 0.38f, 1.0f);

    const Layout layout = Measure(m_window);
    m_scale = layout.scale;
    m_dpi_scale = layout.dpi_scale;
    m_pixel_width = layout.pixel_width;
    m_pixel_height = layout.pixel_height;
    if (!m_renderer.Initialize(m_window, layout.pixel_width, layout.pixel_height))
    {
      ff::LogInfo("the renderer could not be created");
      return false;
    }
    m_last_frame = std::chrono::steady_clock::now();
    return true;
  }

  void LoadFont(ImGuiIO& io)
  {
    // Two independent routes, because they fail in different places: a plain ifstream works on a
    // desktop install but not on a console, and the packaged storage API is the reverse. Whichever
    // succeeds is named in the log, so a console screenshot plus one log line says which failed.
    {
      std::ifstream file(InstalledDirectory() + L"\\Assets\\fonts\\Lato-Medium.ttf",
                         std::ios::binary | std::ios::ate);
      if (file)
      {
        const std::streamsize size = file.tellg();
        file.seekg(0, std::ios::beg);
        m_font_data.resize(static_cast<size_t>(std::max<std::streamsize>(size, 0)));
        if (!m_font_data.empty() &&
            file.read(reinterpret_cast<char*>(m_font_data.data()), size))
        {
          ff::LogInfo("interface font: %u bytes from the install folder",
                      static_cast<unsigned>(m_font_data.size()));
          goto have_font;
        }
        m_font_data.clear();
      }
      ff::LogInfo("interface font: install folder gave nothing, trying ms-appx");
    }

    try
    {
      const auto uri = winrt::Windows::Foundation::Uri(L"ms-appx:///Assets/fonts/Lato-Medium.ttf");
      const auto file =
          winrt::Windows::Storage::StorageFile::GetFileFromApplicationUriAsync(uri).get();
      const auto buffer = winrt::Windows::Storage::FileIO::ReadBufferAsync(file).get();
      m_font_data.resize(buffer.Length());
      if (!m_font_data.empty())
      {
        const auto reader = winrt::Windows::Storage::Streams::DataReader::FromBuffer(buffer);
        reader.ReadBytes(winrt::array_view<std::uint8_t>(
            reinterpret_cast<std::uint8_t*>(m_font_data.data()),
            reinterpret_cast<std::uint8_t*>(m_font_data.data()) + m_font_data.size()));
      }
      ff::LogInfo("interface font: %u bytes from ms-appx", static_cast<unsigned>(m_font_data.size()));
    }
    catch (winrt::hresult_error const& failure)
    {
      ff::LogInfo("interface font unavailable (0x%08x: %s); using the built-in font",
                  static_cast<unsigned>(failure.code()),
                  winrt::to_string(failure.message()).c_str());
      io.Fonts->AddFontDefault();
      return;
    }

  have_font:
    if (m_font_data.empty())
    {
      io.Fonts->AddFontDefault();
      return;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.OversampleH = 2;
    config.OversampleV = 2;
    if (!io.Fonts->AddFontFromMemoryTTF(m_font_data.data(), static_cast<int>(m_font_data.size()),
                                        kBodyFontSize, &config))
    {
      io.Fonts->AddFontDefault();
    }
  }

  void Loop()
  {
    const auto dispatcher = m_window.Dispatcher();
    while (!m_closed)
    {
      dispatcher.ProcessEvents(UI::CoreProcessEventsOption::ProcessAllIfPresent);
      PollScan();

      const Layout layout = Measure(m_window);
      m_scale = layout.scale;
      m_dpi_scale = layout.dpi_scale;
      if (m_resize_pending || layout.pixel_width != m_pixel_width ||
          layout.pixel_height != m_pixel_height)
      {
        m_resize_pending = false;
        m_pixel_width = layout.pixel_width;
        m_pixel_height = layout.pixel_height;
        m_renderer.Resize(m_pixel_width, m_pixel_height);
      }

      m_input.Poll();
      if (m_autotest.active)
        AutoTestTick();
      if (m_game_running)
      {
        TickGame();
        // The emulator runs on its own threads. While a menu or pause is up there is nothing to
        // pump quickly; otherwise just yield, as the first builds did (a real sleep here changes
        // timer behaviour for the cores).
        ::Sleep(m_menu.IsOpen() || m_resume_pending ? 8 : 0);
        continue;
      }

      const ff::Nav nav = m_input.Read();
      m_ui.Handle(nav);
      if (m_ui.TakeRescanRequest())
        StartScan();
      if (m_ui.TakeAddFolderRequest())
        PickFolder();

      const auto now = std::chrono::steady_clock::now();
      const float delta = std::clamp(
          std::chrono::duration<float>(now - m_last_frame).count(), 1.0f / 1000.0f, 0.1f);
      m_last_frame = now;

      m_renderer.BeginFrame(delta, layout.LogicalWidth(), layout.LogicalHeight(), layout.scale,
                            m_input.MouseX(), m_input.MouseY(), m_input.MouseDown());
      m_covers.Pump(m_renderer.Device());
      ff::UiContext context{m_library,
                            m_settings,
                            m_covers,
                            m_scanning.load(),
                            m_cores.Consoles(),
                            ff::LocalRomsRoot(),
                            PackageFamilyName(),
                            m_cores.Summary(),
                            kBuildId,
                            PackageVersion()};
      m_ui.Draw(context);
      if (m_preview_overlay)
      {
        ff_overlay::Model preview;
        preview.title = "Super Mario Sunshine";
        preview.subtitle = "GameCube  -  Dolphin";
        preview.tabs = {"Game", "General", "Graphics", "Audio", "Controllers", "GameCube"};
        preview.active_tab = m_preview_overlay == 2 ? 4 : 2;
        if (m_preview_overlay == 2)
        {
          preview.rows = {{"Player 1", "", FF_ROW_HEADER}, {"Controller", "GameCube Controller", 0}, {"Restore default bindings", "", 0},
                          {"Player 1 - Buttons", "", FF_ROW_HEADER}, {"A", "A", 0}, {"B", "X", 0}, {"X", "B", 0}, {"Y", "Y", 0},
                          {"Z", "RB", 0}, {"START", "Menu", 0}, {"Player 1 - Triggers", "", FF_ROW_HEADER}, {"L", "LT", 0}, {"R", "RT", 0}};
          preview.selected = 5;
          preview.prompt = "Press the button for B";
          preview.hint = "[A] Change button     [Y] Unbind     [LT][RT] Page     [B] Resume     [LB][RB] Tabs";
        }
        else
        {
          preview.rows = {{"Renderer", "", FF_ROW_HEADER}, {"Backend", "Direct3D 12  *", 0}, {"V-Sync", "On", 0}, {"Aspect ratio", "Auto", 0},
                          {"Enhancements", "", FF_ROW_HEADER}, {"Internal resolution", "3x Native (1080p)", 0}, {"Anti-aliasing", "None", 0},
                          {"Per-pixel lighting", "Off", 0}, {"Widescreen hack", "On", 0}, {"Quit", "", 0}};
          preview.selected = 5;
          preview.hint = "[A] Change     [LT][RT] Page     [B] Resume     [LB][RB] Tabs     *  needs a restart";
          preview.toast = "Saved. Applies after restarting the game";
        }
        ff_overlay::Draw(preview, ImGui::GetFont(), &m_preview_scroll);
      }
      m_renderer.EndFrame();

      // Settings changed in the UI (cover downloads, favorites) are saved right away.
      if (m_ui.TakeSaveRequest())
        m_settings.Save(m_settings_path);

      // The "Starting..." screen is drawn first; the core takes the window over a couple of frames
      // later, because starting a game blocks while the emulator boots.
      if (m_launch_frames > 0)
      {
        if (--m_launch_frames == 0)
        {
          StartGame(m_launch_path, m_launch_console);
          m_ui.HideLaunching();
        }
      }
      else
      {
        std::string launch_path;
        ff::Console launch_console = ff::Console::Unknown;
        if (m_ui.TakeLaunch(launch_path, launch_console))
        {
          std::string title = ff::CleanTitleFromFilename(ff::Basename(launch_path));
          for (const auto& game : m_library.Result().games)
          {
            if (game.path == launch_path)
            {
              title = m_settings.TitleFor(game.id, game.title);
              break;
            }
          }
          m_launch_path = launch_path;
          m_launch_console = launch_console;
          m_ui.ShowLaunching(title);
          m_launch_frames = 3;
        }
      }
    }
  }

  // Developer self-test, never active unless LocalState\autotest.txt exists (only a developer can
  // put it there, through Device Portal or on a PC). It boots games, opens the in-game menu, logs
  // every tab and setting, changes one, saves a state, resumes, quits to the library and starts
  // the next game, so a run proves boot, menu, settings and re-initialization from the log alone.
  //   launch=Sunshine|Galaxy     substrings of game paths, run in order, then the first again
  //   boot_seconds=15            how long each game runs before the menu opens
  struct AutoTest
  {
    bool active = false;
    std::vector<std::string> patterns;
    std::vector<std::string> ui_steps;  // "shot:name", "nav:down", "wait" ... for UI checks
    size_t ui_index = 0;
    size_t run = 0;
    int stage = 0;
    int boot_seconds = 15;
    unsigned hold_buttons = 0;  // "hold=A": pressed for the whole run, to prove input reaches games
    std::chrono::steady_clock::time_point at{};
  };

  void LoadAutoTest()
  {
    const std::wstring path = LocalStateDirectory() + L"\\autotest.txt";
    std::ifstream file(path);
    if (!file)
      return;
    std::string line;
    while (std::getline(file, line))
    {
      line = ff::Trim(line);
      if (line.rfind("launch=", 0) == 0)
      {
        std::string list = line.substr(7);
        size_t start = 0;
        while (start <= list.size())
        {
          const size_t bar = list.find('|', start);
          const std::string part =
              ff::Trim(list.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
          if (!part.empty())
            m_autotest.patterns.push_back(ff::ToLower(part));
          if (bar == std::string::npos)
            break;
          start = bar + 1;
        }
      }
      else if (line.rfind("ui=", 0) == 0)
      {
        std::string list = line.substr(3);
        size_t start = 0;
        while (start <= list.size())
        {
          const size_t semi = list.find(";", start);
          m_autotest.ui_steps.push_back(ff::Trim(list.substr(start, semi == std::string::npos ? std::string::npos : semi - start)));
          if (semi == std::string::npos)
            break;
          start = semi + 1;
        }
      }
      else if (line.rfind("hold=", 0) == 0)
      {
        const std::string held = line.substr(5);
        struct { char const* name; unsigned bit; } const names[] = {
            {"A", FF_BUTTON_A}, {"B", FF_BUTTON_B}, {"X", FF_BUTTON_X}, {"Y", FF_BUTTON_Y},
            {"START", FF_BUTTON_START}, {"UP", FF_BUTTON_DPAD_UP}, {"RIGHT", FF_BUTTON_DPAD_RIGHT}};
        for (auto const& name : names)
        {
          if (held.find(name.name) != std::string::npos)
            m_autotest.hold_buttons |= name.bit;
        }
      }
      else if (line.rfind("boot_seconds=", 0) == 0)
      {
        m_autotest.boot_seconds = std::max(3, std::atoi(line.c_str() + 13));
      }
    }
    file.close();
    // Renamed first, so a crash during the test never repeats it on the next start.
    ::MoveFileExW(path.c_str(), (LocalStateDirectory() + L"\\autotest.done").c_str(),
                  MOVEFILE_REPLACE_EXISTING);
    if (m_autotest.patterns.empty() && m_autotest.ui_steps.empty())
      m_autotest.patterns.push_back("");
    m_autotest.active = true;
    m_autotest.at = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    ff::LogInfo("autotest: %zu game pattern(s), %d s per boot", m_autotest.patterns.size(),
                m_autotest.boot_seconds);
  }

  void AutoTestLogMenu()
  {
    const unsigned count = m_core_api->setting_count(m_core);
    ff::LogInfo("autotest: core exposes %u settings", count);
    for (unsigned i = 0; i < count; ++i)
    {
      ff_setting_info info{};
      if (m_core_api->setting_at(m_core, i, &info) != FF_OK)
        continue;
      char value[512] = {};
      m_core_api->get_setting(m_core, info.key, value, sizeof(value));
      ff::LogInfo("autotest:   [%s / %s] %s (%s) = %s", info.category ? info.category : "",
                  info.group ? info.group : "", info.label, info.key, value);
    }
  }

  void AutoTestTick()
  {
    AutoTest& test = m_autotest;
    const auto now = std::chrono::steady_clock::now();
    if (now < test.at)
      return;

    if (!m_game_running && !test.ui_steps.empty())
    {
      if (test.ui_index >= test.ui_steps.size())
      {
        ff::LogInfo("autotest: ui script finished");
        test.active = false;
        return;
      }
      const std::string step = test.ui_steps[test.ui_index++];
      ff::Nav nav;
      if (step.rfind("shot:", 0) == 0)
        m_renderer.RequestCapture(LocalStateDirectory() + L"\\Logs\\shot_" + ff::ToUtf16(step.substr(5)) + L".png");
      else if (step == "overlay:on") m_preview_overlay = 1;
      else if (step == "overlay:controls") m_preview_overlay = 2;
      else if (step == "overlay:off") m_preview_overlay = 0;
      else if (step == "nav:down") nav.dy = 1;
      else if (step == "nav:up") nav.dy = -1;
      else if (step == "nav:left") nav.dx = -1;
      else if (step == "nav:right") nav.dx = 1;
      else if (step == "nav:accept") nav.accept = true;
      else if (step == "nav:back") nav.back = true;
      else if (step == "nav:menu") nav.menu = true;
      else if (step == "nav:search") nav.search = true;
      else if (step == "nav:fav") nav.favorite = true;
      else if (step == "nav:tab+") nav.next_tab = true;
      else if (step == "nav:tab-") nav.prev_tab = true;
      if (step.rfind("nav:", 0) == 0)
        m_ui.Handle(nav);
      test.at = now + std::chrono::milliseconds(step.rfind("wait", 0) == 0 ? std::atoi(step.c_str() + 4) : 900);
      return;
    }
    if (!m_game_running)
    {
      if (m_scanning.load())
        return;
      // Every pattern once, then the first again: A -> library -> B -> library -> A.
      const size_t total = test.patterns.size() + (test.patterns.size() > 1 ? 1 : 0);
      if (test.run >= total)
      {
        ff::LogInfo("autotest: finished, %zu runs", test.run);
        test.active = false;
        return;
      }
      const std::string& pattern = test.patterns[test.run % test.patterns.size()];
      const ff::GameEntry* chosen = nullptr;
      for (const auto& game : m_library.Result().games)
      {
        if (pattern.empty() || ff::ToLower(game.path).find(pattern) != std::string::npos)
        {
          chosen = &game;
          break;
        }
      }
      ++test.run;
      if (!chosen)
      {
        ff::LogInfo("autotest: no game matches '%s'", pattern.c_str());
        test.at = now + std::chrono::seconds(1);
        return;
      }
      ff::LogInfo("autotest: run %zu starts %s", test.run, chosen->path.c_str());
      const std::string path = chosen->path;
      const ff::Console console = chosen->console;
      if (!StartGame(path, console))
        ff::LogInfo("autotest: start failed");
      test.stage = 1;
      test.at = now + std::chrono::seconds(test.boot_seconds);
      return;
    }

    switch (test.stage)
    {
    case 1:
    {
      // Cores that can, save what the game shows (the Logs folder, shot_run<N>.png).
      const std::string shot = ff::ToUtf8(LocalStateDirectory() + L"\\Logs\\shot_run" + std::to_wstring(test.run) + L".png");
      if (m_core_api->set_setting(m_core, "debug.capture", shot.c_str()) == FF_OK)
        ff::LogInfo("autotest: captured %s", shot.c_str());
    }
      OpenMenu();
      m_menu_guard = false;
      ff::LogInfo("autotest: menu open, core state %d (2 = paused)",
                  m_core_api->get_state(m_core));
      AutoTestLogMenu();
      test.stage = 2;
      test.at = now + std::chrono::milliseconds(1500);
      break;
    case 2:
    {
      char before[16] = {};
      m_core_api->get_setting(m_core, "general.show_fps", before, sizeof(before));
      const int set = m_core_api->set_setting(m_core, "general.show_fps",
                                              std::string(before) == "1" ? "0" : "1");
      char after[16] = {};
      m_core_api->get_setting(m_core, "general.show_fps", after, sizeof(after));
      ff::LogInfo("autotest: show_fps %s -> %s (set returned %d)", before, after, set);
      const std::wstring path = StatePath();
      CreateDirectoryTree(path.substr(0, path.find_last_of(L'\\')));
      const int saved = m_core_api->save_state(m_core, ff::ToUtf8(path).c_str());
      ff::LogInfo("autotest: save state returned %d -> %s", saved, ff::ToUtf8(path).c_str());
      test.stage = 3;
      test.at = now + std::chrono::seconds(3);
      break;
    }
    case 3:
    {
      const DWORD attributes = ::GetFileAttributesW(StatePath().c_str());
      if (attributes != INVALID_FILE_ATTRIBUTES)
        ff::LogInfo("autotest: load state returned %d", m_core_api->load_state(m_core, ff::ToUtf8(StatePath()).c_str()));
      ff::LogInfo("autotest: state file %s", attributes == INVALID_FILE_ATTRIBUTES ? "missing" :
                                                                                       "present");
      m_menu.Close();
      m_resume_pending = true;
      test.stage = 4;
      test.at = now + std::chrono::seconds(4);
      break;
    }
    case 4:
      ff::LogInfo("autotest: resumed, core state %d (1 = running)", m_core_api->get_state(m_core));
      OpenMenu();
      m_menu_guard = false;
      test.stage = 5;
      test.at = now + std::chrono::seconds(1);
      break;
    case 5:
      ff::LogInfo("autotest: quit to launcher");
      m_menu.Close();
      m_core_api->stop(m_core);
      test.stage = 0;
      test.at = now + std::chrono::seconds(3);
      break;
    default:
      break;
    }
  }

  bool StartGame(std::string const& path, ff::Console console)
  {
    ff::CoreApi* api = m_cores.ForConsole(console);
    if (!api || m_core)
      return false;
    m_core_api = api;

    m_current_game_id.clear();
    m_current_title = ff::CleanTitleFromFilename(ff::Basename(path));
    for (const auto& game : m_library.Result().games)
    {
      if (game.path == path)
      {
        m_current_game_id = game.id;
        m_current_title = m_settings.TitleFor(game.id, game.title.empty() ? m_current_title :
                                                                             game.title);
        break;
      }
    }
    m_current_console = console;

    // The core creates its own swap chain for this window, so ours has to go first, and the
    // ImGui context is parked while the core runs.
    m_covers.ReleaseTextures();
    m_renderer.Shutdown();
    m_shell_context = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(nullptr);

    m_core = m_core_api->create();
    if (!m_core)
    {
      m_core_api = nullptr;
      RestoreShell();
      m_ui.Notify("The core could not be created");
      return false;
    }

    // Each core keeps its saves, states, shader caches and config in its own folder, which app
    // updates never touch.
    const std::string core_id = m_core_api->Info() ? m_core_api->Info()->id : "core";
    const std::string user_directory =
        ff::ToUtf8(LocalStateDirectory() + L"\\Cores\\" + ff::ToUtf16(core_id));
    const std::string log_directory = ff::ToUtf8(LocalStateDirectory() + L"\\Logs");
    const std::string install_directory = ff::ToUtf8(InstalledDirectory());
    const std::string font_path =
        ff::ToUtf8(InstalledDirectory() + L"\\Assets\\fonts\\Lato-Medium.ttf");
    ff_init_desc desc{};
    desc.abi_version = FF_CORE_ABI_VERSION;
    desc.surface.window = winrt::get_abi(m_window);
    desc.surface.width = static_cast<int>(m_pixel_width);
    desc.surface.height = static_cast<int>(m_pixel_height);
    desc.surface.scale = m_scale;
    desc.user_directory = user_directory.c_str();
    desc.log_directory = log_directory.c_str();
    desc.install_directory = install_directory.c_str();
    desc.font_path = font_path.c_str();

    int result = m_core_api->init(m_core, &desc);
    if (result == FF_OK)
      result = m_core_api->load(m_core, path.c_str(), CoreConsole(console));
    if (result != FF_OK)
    {
      const std::string message = m_core_api->last_error(m_core);
      DrainCoreEvents();
      ff::LogInfo("game could not start: %s", message.c_str());
      EndCore();
      RestoreShell();
      m_ui.Notify(message);
      return false;
    }

    m_game_running = true;
    m_combo_was_held = true;  // the A press that launched must not count towards View + Menu
    m_resume_pending = false;
    ff::LogInfo("game started: %s", path.c_str());
    return true;
  }

  static int CoreConsole(ff::Console console)
  {
    return static_cast<int>(ff::ConsoleBit(console));
  }

  // Writes the core's diagnostics into launchpad.log. Returns false once the game has ended.
  bool DrainCoreEvents()
  {
    if (!m_core || !m_core_api)
      return false;
    ff_event event{};
    while (m_core_api->poll_event(m_core, &event) == FF_OK)
    {
      switch (event.type)
      {
      case FF_EVENT_LOG:
        ff::LogInfo("core: %s", event.text);
        break;
      case FF_EVENT_TITLE:
        ff::LogInfo("core title: %s", event.text);
        break;
      case FF_EVENT_READY:
        ff::LogInfo("core ready: %s", event.text);
        break;
      case FF_EVENT_ERROR:
        ff::LogInfo("core error: %s", event.text);
        m_pending_end_message = event.text;
        return false;
      case FF_EVENT_FINISHED:
        return false;
      default:
        break;
      }
    }
    return true;
  }

  std::wstring StatePath() const
  {
    const std::string core_id =
        m_core_api && m_core_api->Info() ? m_core_api->Info()->id : "core";
    const std::string game = m_current_game_id.empty() ? "game" : m_current_game_id;
    std::wstring safe = ff::ToUtf16(game);
    for (wchar_t& c : safe)
    {
      if (wcschr(L"\\/:*?\"<>|", c))
        c = L'_';
    }
    return LocalStateDirectory() + L"\\States\\" + ff::ToUtf16(core_id) + L"\\" + safe +
           L"\\slot" + std::to_wstring(m_menu.Slot()) + L".state";
  }

  void TickGame()
  {
    if (!m_core)
    {
      m_game_running = false;
      return;
    }

    // The controller goes to the core as one snapshot per frame (3DS reads its pad this way); it is
    // all zeros while the in-game menu or the post-menu release wait owns the buttons.
    {
      ff_input pad{};
      if (!m_menu.IsOpen() && !m_resume_pending && !m_menu_guard)
        pad = ff::Input::Snapshot();
      if (m_autotest.active && !m_menu.IsOpen())
        pad.buttons |= m_autotest.hold_buttons;
      m_core_api->set_input(m_core, &pad);
    }
    m_core_api->run(m_core);
    if (!DrainCoreEvents())
    {
      EndGame(std::exchange(m_pending_end_message, {}));
      return;
    }
    if (m_core_api->get_state(m_core) == FF_STATE_IDLE)
    {
      EndGame({});
      return;
    }

    if (m_menu.IsOpen())
    {
      UpdateMenu();
      return;
    }

    // After the menu closes the game stays paused until every button is up, so the press that
    // closed the menu never reaches the game and nothing is left stuck down.
    if (m_resume_pending)
    {
      if (!ff::AnyGamepadInputHeld() && !m_input.IsDown(VK_ESCAPE) && !m_input.IsDown(VK_RETURN))
      {
        m_resume_pending = false;
        m_core_api->resume(m_core);
      }
      return;
    }

    if (MenuComboPressed())
      OpenMenu();
  }

  void OpenMenu()
  {
    m_core_api->pause(m_core);
    // A core without save states answers FF_UNSUPPORTED even to an empty request.
    const bool states = m_core_api->load_state(m_core, nullptr) != FF_UNSUPPORTED;
    m_menu.Open(m_core_api, m_core, m_current_console, m_current_title, states);
    // The combo is still held: absorb its edges, and ignore the pad until it is released.
    (void)m_input.Read();
    m_menu_guard = true;
    ff::LogInfo("in-game menu opened");
  }

  void UpdateMenu()
  {
    ff::Nav nav = m_input.Read();
    if (m_menu_guard)
    {
      if (ff::AnyGamepadInputHeld() || m_input.IsDown(VK_ESCAPE))
        return;
      m_menu_guard = false;
      nav = {};
    }

    switch (m_menu.Update(nav))
    {
    case ff::GameMenu::Result::Close:
      m_menu.Close();
      m_resume_pending = true;
      break;
    case ff::GameMenu::Result::Quit:
      ff::LogInfo("quit to launcher");
      m_menu.Close();
      m_core_api->stop(m_core);
      break;
    case ff::GameMenu::Result::SaveState:
    {
      const std::wstring path = StatePath();
      CreateDirectoryTree(path.substr(0, path.find_last_of(L'\\')));
      const bool saved = m_core_api->save_state(m_core, ff::ToUtf8(path).c_str()) == FF_OK;
      m_menu.Toast(saved ? "Saved to slot " + std::to_string(m_menu.Slot()) :
                           std::string("Saving failed: ") + m_core_api->last_error(m_core));
      ff::LogInfo("save state slot %d: %s", m_menu.Slot(), saved ? "ok" : "failed");
      break;
    }
    case ff::GameMenu::Result::LoadState:
    {
      const std::wstring path = StatePath();
      if (m_core_api->load_state(m_core, ff::ToUtf8(path).c_str()) == FF_OK)
      {
        ff::LogInfo("load state slot %d", m_menu.Slot());
        m_menu.Close();
        m_resume_pending = true;
      }
      else
      {
        m_menu.Toast(m_core_api->last_error(m_core));
      }
      break;
    }
    default:
      break;
    }
  }

  static void CreateDirectoryTree(std::wstring const& path)
  {
    for (size_t at = path.find(L'\\', 3); at != std::wstring::npos; at = path.find(L'\\', at + 1))
      ::CreateDirectoryW(path.substr(0, at).c_str(), nullptr);
    ::CreateDirectoryW(path.c_str(), nullptr);
  }

  // View + Menu pressed together (or Escape on a keyboard) opens the in-game menu.
  bool MenuComboPressed()
  {
    bool held = m_input.IsDown(VK_ESCAPE);
    try
    {
      const auto pads = GamingInput::Gamepad::Gamepads();
      if (pads.Size() > 0)
      {
        const GamingInput::GamepadReading reading = pads.GetAt(0).GetCurrentReading();
        const auto combo =
            GamingInput::GamepadButtons::View | GamingInput::GamepadButtons::Menu;
        held = held || (reading.Buttons & combo) == combo;
      }
    }
    catch (winrt::hresult_error const&)
    {
    }
    const bool pressed = held && !m_combo_was_held;
    m_combo_was_held = held;
    return pressed;
  }

  void EndCore()
  {
    if (!m_core || !m_core_api)
      return;
    m_menu.Close();
    m_core_api->stop(m_core);
    for (int attempt = 0; attempt < 500 && m_core_api->get_state(m_core) != FF_STATE_IDLE;
         ++attempt)
    {
      m_core_api->run(m_core);
      ::Sleep(4);
    }
    m_core_api->shutdown(m_core);
    m_core_api->destroy(m_core);
    m_core = nullptr;
    m_core_api = nullptr;
  }

  void EndGame(const std::string& message)
  {
    EndCore();
    m_game_running = false;
    m_resume_pending = false;
    m_menu_guard = false;

    if (!m_current_game_id.empty())
    {
      m_settings.MarkPlayed(m_current_game_id);
      m_settings.Save(m_settings_path);
      m_current_game_id.clear();
    }

    RestoreShell();
    if (!message.empty())
      m_ui.Notify(message);
  }

  void RestoreShell()
  {
    if (m_shell_context)
      ImGui::SetCurrentContext(m_shell_context);
    m_shell_context = nullptr;

    const Layout layout = Measure(m_window);
    m_pixel_width = layout.pixel_width;
    m_pixel_height = layout.pixel_height;
    if (!m_renderer.Initialize(m_window, m_pixel_width, m_pixel_height))
      ff::LogInfo("the interface renderer could not be recreated");

    m_input.Reset();
    m_last_frame = std::chrono::steady_clock::now();
  }

  void StartScan()
  {
    if (m_scanning.exchange(true))
      return;
    if (m_scan_thread.joinable())
      m_scan_thread.join();

    const auto picked = m_settings.PickedSources();
    m_scan_thread = std::thread([this, picked] {
      try
      {
        winrt::init_apartment();
      }
      catch (winrt::hresult_error const&)
      {
      }

      ff::ScanResult result;
      try
      {
        result = ff::ScanAll(picked);
        ff::LogInfo("scan finished: %llu games from %zu sources, %zu files ignored",
                    static_cast<unsigned long long>(result.games.size()), result.sources.size(),
                    result.issues.size());
      }
      catch (winrt::hresult_error const& failure)
      {
        ff::LogInfo("scan failed: %s", winrt::to_string(failure.message()).c_str());
      }
      catch (std::exception const& failure)
      {
        ff::LogInfo("scan failed: %s", failure.what());
      }
      try
      {
        winrt::uninit_apartment();
      }
      catch (winrt::hresult_error const&)
      {
      }

      {
        std::lock_guard lock(m_scan_mutex);
        m_scan_result = std::move(result);
      }
      m_scanning.store(false);
    });
  }

  void PollScan()
  {
    if (m_scanning.load())
      return;
    if (m_scan_thread.joinable())
      m_scan_thread.join();

    std::optional<ff::ScanResult> result;
    {
      std::lock_guard lock(m_scan_mutex);
      if (m_scan_result)
      {
        result = std::move(m_scan_result);
        m_scan_result.reset();
      }
    }
    if (result)
      m_library.Apply(std::move(*result));
  }

  void PickFolder()
  {
    PickFolderAsync();
  }

  winrt::fire_and_forget PickFolderAsync()
  {
    const auto lifetime = get_strong();
    try
    {
      winrt::Windows::Storage::Pickers::FolderPicker picker;
      picker.SuggestedStartLocation(
          winrt::Windows::Storage::Pickers::PickerLocationId::ComputerFolder);
      picker.FileTypeFilter().Append(L"*");
      const auto folder = co_await picker.PickSingleFolderAsync();
      if (!folder)
        co_return;

      ff::RomSource source;
      source.kind = ff::SourceKind::Picked;
      source.token = winrt::to_string(
          winrt::Windows::Storage::AccessCache::StorageApplicationPermissions::FutureAccessList()
              .Add(folder));
      source.root = ff::ToUtf8(std::wstring(folder.Path()));
      source.label = ff::ToUtf8(std::wstring(folder.Name()));
      source.id = "picked:" + ff::ToLower(source.token);
      m_settings.AddPickedSource(source);
      m_settings.Save(m_settings_path);
      m_ui.Notify("Added " + source.label);
      StartScan();
    }
    catch (winrt::hresult_error const& failure)
    {
      m_ui.Notify("A folder cannot be chosen here: " + winrt::to_string(failure.message()));
    }
  }

  void OnKey(const UI::KeyEventArgs& args, bool down)
  {
    m_input.SetKey(static_cast<int>(args.VirtualKey()), down);
    if (down && args.VirtualKey() == VirtualKey::Escape)
      args.Handled(true);
  }

  void OnPointer(const UI::PointerEventArgs& args)
  {
    // CoreWindow pointer positions are already in DIPs, which is exactly the space ImGui draws
    // in (io.DisplaySize is the logical size), so they must not be scaled again here.
    const auto point = args.CurrentPoint();
    m_input.SetPointer(point.Position().X, point.Position().Y,
                       point.Properties().IsLeftButtonPressed());
  }

  void OnSuspending(const winrt::Windows::ApplicationModel::SuspendingEventArgs& args)
  {
    const auto deferral = args.SuspendingOperation().GetDeferral();
    if (m_game_running && m_core && m_core_api)
      m_core_api->pause(m_core);
    m_settings.Save(m_settings_path);
    ff::LogInfo("suspended");
    deferral.Complete();
  }

  void OnResuming()
  {
    // A game whose menu was open stays paused behind it.
    if (m_game_running && m_core && m_core_api && !m_menu.IsOpen() && !m_resume_pending)
      m_core_api->resume(m_core);
    m_last_frame = std::chrono::steady_clock::now();
    m_input.Reset();
    m_resize_pending = true;
    m_settings.Load(m_settings_path);
    StartScan();
  }

  void Shutdown()
  {
    if (m_scan_thread.joinable())
      m_scan_thread.join();
    m_settings.Save(m_settings_path);
    m_covers.Stop();
    m_renderer.Shutdown();
    if (ImGui::GetCurrentContext())
      ImGui::DestroyContext();
    ff::LogInfo("FreeFlow Launchpad stopped");
  }

  UI::CoreWindow m_window{nullptr};
  ff::Renderer m_renderer;
  ff::Input m_input;
  ff::Library m_library;
  ff::Settings m_settings;
  ff::Ui m_ui;

  std::wstring m_settings_path;
  std::thread m_scan_thread;
  std::mutex m_scan_mutex;
  std::optional<ff::ScanResult> m_scan_result;
  std::atomic<bool> m_scanning{false};

  ff::CoreRegistry m_cores;
  ff::CoreApi* m_core_api = nullptr;
  ff_core* m_core = nullptr;
  bool m_game_running = false;
  std::string m_current_game_id;
  std::string m_current_title;
  ff::Console m_current_console = ff::Console::Unknown;
  ImGuiContext* m_shell_context = nullptr;
  ff::GameMenu m_menu;
  bool m_combo_was_held = false;
  bool m_menu_guard = false;
  bool m_resume_pending = false;
  std::string m_pending_end_message;
  AutoTest m_autotest;
  ff::Covers m_covers;
  int m_preview_overlay = 0;
  float m_preview_scroll = 0.0f;
  int m_launch_frames = 0;
  std::string m_launch_path;
  ff::Console m_launch_console = ff::Console::Unknown;

  std::vector<char> m_font_data;
  std::chrono::steady_clock::time_point m_last_frame;

  std::uint32_t m_pixel_width = 0;
  std::uint32_t m_pixel_height = 0;
  float m_scale = 1.0f;
  float m_dpi_scale = 1.0f;
  bool m_resize_pending = true;
  bool m_active = true;
  bool m_closed = false;
};

class AppSource : public winrt::implements<AppSource, CoreApp::IFrameworkViewSource>
{
public:
  CoreApp::IFrameworkView CreateView() { return winrt::make<App>(); }
};

#pragma warning(pop)
}  // namespace
}  // namespace FreeFlowLaunchpad

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
  try
  {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
  }
  catch (const winrt::hresult_error& error)
  {
    if (static_cast<HRESULT>(error.code()) != RPC_E_CHANGED_MODE)
      return 1;
  }

  winrt::Windows::ApplicationModel::Core::CoreApplication::Run(
      winrt::make<FreeFlowLaunchpad::AppSource>());
  return 0;
}
