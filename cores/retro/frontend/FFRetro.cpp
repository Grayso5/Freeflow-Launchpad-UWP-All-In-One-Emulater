// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// ff_core_retro.dll: one FreeFlow core that runs the classic consoles. Each console's emulator is a
// libretro core DLL in cores\libretro\ (Snes9x, mGBA, SameBoy, Mesen, melonDS), loaded at game
// start. This file is the libretro frontend: it feeds the controller in, shows the picture and
// plays the sound, keeps SRAM and save states, and turns each emulator's own options into
// FreeFlow settings for the in-game menu.

#define FF_CORE_BUILD
#include "ff_core.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "Audio.h"
#include "Systems.h"
#include "Video.h"
#include "ff_menu_imgui.h"
#include "libretro.h"

using namespace ffretro;

namespace
{
// ---------------------------------------------------------------------------------------------
// Small helpers

std::wstring Widen(std::string const& text)
{
  if (text.empty())
    return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(size, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

std::string Narrow(std::wstring const& text)
{
  if (text.empty())
    return {};
  const int size =
      WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
  return out;
}

void MakeDirectories(std::string const& path)
{
  const std::wstring wide = Widen(path);
  for (size_t at = wide.find(L'\\', 3); at != std::wstring::npos; at = wide.find(L'\\', at + 1))
    CreateDirectoryW(wide.substr(0, at).c_str(), nullptr);
  CreateDirectoryW(wide.c_str(), nullptr);
}

bool ReadFile(std::string const& path, std::vector<std::uint8_t>* out)
{
  std::ifstream file(Widen(path), std::ios::binary);
  if (!file)
    return false;
  file.seekg(0, std::ios::end);
  const std::streamoff size = file.tellg();
  if (size < 0)
    return false;
  file.seekg(0, std::ios::beg);
  out->resize(static_cast<size_t>(size));
  if (size > 0)
    file.read(reinterpret_cast<char*>(out->data()), size);
  return static_cast<bool>(file) || file.eof();
}

bool WriteFile(std::string const& path, void const* data, size_t size)
{
  const std::string temp = path + ".tmp";
  {
    std::ofstream file(Widen(temp), std::ios::binary | std::ios::trunc);
    if (!file)
      return false;
    file.write(static_cast<char const*>(data), static_cast<std::streamsize>(size));
    if (!file)
      return false;
  }
  return MoveFileExW(Widen(temp).c_str(), Widen(path).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::string StemOf(std::string const& path)
{
  const size_t slash = path.find_last_of("\\/");
  std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  const size_t dot = name.find_last_of('.');
  if (dot != std::string::npos && dot > 0)
    name.resize(dot);
  return name;
}

std::string ModuleDirectory()
{
  HMODULE self = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&ModuleDirectory), &self);
  wchar_t buffer[MAX_PATH * 2] = {};
  GetModuleFileNameW(self, buffer, static_cast<DWORD>(std::size(buffer)));
  std::wstring path = buffer;
  const size_t slash = path.find_last_of(L'\\');
  if (slash != std::wstring::npos)
    path.resize(slash);
  return Narrow(path);
}

bool FileExists(std::string const& path)
{
  const DWORD attributes = GetFileAttributesW(Widen(path).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// Writes 32-bit BGRX pixels as a PNG (developer self-test screenshots).
bool SavePng(std::string const& path, std::vector<std::uint32_t> const& pixels, unsigned width, unsigned height)
{
  using Microsoft::WRL::ComPtr;
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
    return false;
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> encoder;
  ComPtr<IWICBitmapFrameEncode> frame;
  if (FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromFilename(Widen(path).c_str(), GENERIC_WRITE)) ||
      FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
      FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
      FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
      FAILED(frame->SetSize(width, height)))
    return false;
  // The PNG encoder takes BGRA; it may answer with another format, which this writer cannot feed.
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat32bppBGRA)
    return false;
  std::vector<std::uint32_t> copy = pixels;
  for (std::uint32_t& pixel : copy)
    pixel |= 0xFF000000u;  // XRGB8888 cores leave the top byte undefined
  return SUCCEEDED(frame->WritePixels(height, width * 4, static_cast<UINT>(copy.size() * 4),
                                      reinterpret_cast<BYTE*>(copy.data()))) &&
         SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
// ---------------------------------------------------------------------------------------------
// Crash reports: an access violation anywhere in the process writes the faulting call stack as
// module+offset lines to Logs\retro-crash.txt, so a crash on a console can be looked up in the
// .map files of the build.

std::string g_crash_path;

LONG CALLBACK CrashHandler(EXCEPTION_POINTERS* info)
{
  if (!info || !info->ExceptionRecord || g_crash_path.empty())
    return EXCEPTION_CONTINUE_SEARCH;
  const DWORD code = info->ExceptionRecord->ExceptionCode;
  if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
      code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_INT_DIVIDE_BY_ZERO)
    return EXCEPTION_CONTINUE_SEARCH;
  FILE* file = nullptr;
  if (_wfopen_s(&file, Widen(g_crash_path).c_str(), L"a") != 0 || !file)
    return EXCEPTION_CONTINUE_SEARCH;
  fprintf(file, "exception %08lx at %p, access %p\n", code, info->ExceptionRecord->ExceptionAddress,
          info->ExceptionRecord->NumberParameters > 1 ? reinterpret_cast<void*>(info->ExceptionRecord->ExceptionInformation[1]) : nullptr);
  CONTEXT context = *info->ContextRecord;
  for (int frame = 0; frame < 24 && context.Rip; ++frame)
  {
    HMODULE module = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(context.Rip), &module))
      GetModuleFileNameW(module, name, MAX_PATH);
    const wchar_t* base = wcsrchr(name, L'\\');
    fprintf(file, "  %ls+0x%llx\n", base ? base + 1 : name,
            static_cast<unsigned long long>(context.Rip - reinterpret_cast<DWORD64>(module)));
    DWORD64 image = 0;
    RUNTIME_FUNCTION* function = RtlLookupFunctionEntry(context.Rip, &image, nullptr);
    if (!function)
    {
      // A leaf function: the return address is on top of the stack.
      context.Rip = *reinterpret_cast<DWORD64*>(context.Rsp);
      context.Rsp += 8;
      continue;
    }
    void* handler_data = nullptr;
    DWORD64 frame_pointer = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context, &handler_data, &frame_pointer, nullptr);
  }
  fclose(file);
  return EXCEPTION_CONTINUE_SEARCH;
}
std::string Clean(char const* text)
{
  std::string out = text ? text : "";
  std::replace(out.begin(), out.end(), '|', '/');
  std::replace(out.begin(), out.end(), '\n', ' ');
  return out;
}

// ---------------------------------------------------------------------------------------------
// The emulators FreeFlow ships, by DLL base name.

struct CoreName
{
  const char* file;
  const char* name;
};
const CoreName kCoreNames[] = {
    {"snes9x_libretro", "Snes9x"}, {"mgba_libretro", "mGBA"},       {"sameboy_libretro", "SameBoy"},
    {"mesen_libretro", "Mesen"},   {"melonds_libretro", "melonDS"},
};

const char* DisplayName(std::string const& file)
{
  for (const CoreName& entry : kCoreNames)
  {
    if (file == entry.file)
      return entry.name;
  }
  return file.c_str();
}

std::string CorePath(std::string const& file)
{
  // The libretro DLLs sit in a subfolder of the folder holding this DLL (cores\libretro\), where
  // the launcher's scan for FreeFlow cores does not look.
  return ModuleDirectory() + "\\libretro\\" + file + ".dll";
}

std::vector<std::string> AvailableCores(const System& system)
{
  std::vector<std::string> out;
  for (const char* file : system.cores)
  {
    if (FileExists(CorePath(file)))
      out.emplace_back(file);
  }
  return out;
}

// ---------------------------------------------------------------------------------------------
// Controller tokens (ff_core.h) against one ff_input snapshot.

bool TokenHeld(const ff_input& in, std::string const& token)
{
  constexpr float kStick = 0.5f;
  struct Bit
  {
    const char* token;
    unsigned bit;
  };
  static const Bit bits[] = {
      {"A", FF_BUTTON_A},
      {"B", FF_BUTTON_B},
      {"X", FF_BUTTON_X},
      {"Y", FF_BUTTON_Y},
      {"LB", FF_BUTTON_LEFT_SHOULDER},
      {"RB", FF_BUTTON_RIGHT_SHOULDER},
      {"LS", FF_BUTTON_LEFT_STICK},
      {"RS", FF_BUTTON_RIGHT_STICK},
      {"VIEW", FF_BUTTON_BACK},
      {"MENU", FF_BUTTON_START},
      {"DPAD_UP", FF_BUTTON_DPAD_UP},
      {"DPAD_DOWN", FF_BUTTON_DPAD_DOWN},
      {"DPAD_LEFT", FF_BUTTON_DPAD_LEFT},
      {"DPAD_RIGHT", FF_BUTTON_DPAD_RIGHT},
  };
  for (const Bit& entry : bits)
  {
    if (token == entry.token)
      return (in.buttons & entry.bit) != 0;
  }
  if (token == "LT")
    return in.left_trigger > kStick;
  if (token == "RT")
    return in.right_trigger > kStick;
  if (token == "LS_UP")
    return in.left_y > kStick;
  if (token == "LS_DOWN")
    return in.left_y < -kStick;
  if (token == "LS_LEFT")
    return in.left_x < -kStick;
  if (token == "LS_RIGHT")
    return in.left_x > kStick;
  if (token == "RS_UP")
    return in.right_y > kStick;
  if (token == "RS_DOWN")
    return in.right_y < -kStick;
  if (token == "RS_LEFT")
    return in.right_x < -kStick;
  if (token == "RS_RIGHT")
    return in.right_x > kStick;
  return false;
}

// ---------------------------------------------------------------------------------------------
// Libretro core options, as the core declared them.

struct OptionValue
{
  std::string value;
  std::string label;
};

struct Option
{
  std::string key;
  std::string desc;
  std::string category;  // v2 category key
  std::vector<OptionValue> values;
  std::string fallback;
  bool visible = true;
};

struct OptionCategory
{
  std::string key;
  std::string desc;
};

// One row of ff_core_setting_at, with storage for its strings.
struct SettingRow
{
  std::string key;
  std::string label;
  int type = FF_SETTING_CHOICE;
  int restart = 0;
  std::string choices;
  int minimum = 0;
  int maximum = 0;
  std::string category;
  std::string group;
};

struct RetroApi
{
  HMODULE module = nullptr;
  void (*set_environment)(retro_environment_t) = nullptr;
  void (*set_video_refresh)(retro_video_refresh_t) = nullptr;
  void (*set_audio_sample)(retro_audio_sample_t) = nullptr;
  void (*set_audio_sample_batch)(retro_audio_sample_batch_t) = nullptr;
  void (*set_input_poll)(retro_input_poll_t) = nullptr;
  void (*set_input_state)(retro_input_state_t) = nullptr;
  void (*init)(void) = nullptr;
  void (*deinit)(void) = nullptr;
  unsigned (*api_version)(void) = nullptr;
  void (*get_system_info)(retro_system_info*) = nullptr;
  void (*get_system_av_info)(retro_system_av_info*) = nullptr;
  void (*set_controller_port_device)(unsigned, unsigned) = nullptr;
  void (*reset)(void) = nullptr;
  void (*run)(void) = nullptr;
  size_t (*serialize_size)(void) = nullptr;
  bool (*serialize)(void*, size_t) = nullptr;
  bool (*unserialize)(const void*, size_t) = nullptr;
  bool (*load_game)(const retro_game_info*) = nullptr;
  void (*unload_game)(void) = nullptr;
  void* (*get_memory_data)(unsigned) = nullptr;
  size_t (*get_memory_size)(unsigned) = nullptr;

  template <typename T>
  bool Resolve(T& out, const char* name)
  {
    out = reinterpret_cast<T>(GetProcAddress(module, name));
    return out != nullptr;
  }

  bool Load(std::string const& file, std::string* error)
  {
    const std::wstring relative = L"cores\\libretro\\" + Widen(file) + L".dll";
#if !defined(FF_TARGET_WIN32)
    module = LoadPackagedLibrary(relative.c_str(), 0);
#else
    (void)relative;
    module = nullptr;
#endif
    if (!module)
      module = LoadLibraryExW(Widen(CorePath(file)).c_str(), nullptr,
                              LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module)
    {
      *error = "The " + std::string(DisplayName(file)) + " emulator could not be loaded (error " +
               std::to_string(GetLastError()) + ")";
      return false;
    }
    const bool ok = Resolve(set_environment, "retro_set_environment") &&
                    Resolve(set_video_refresh, "retro_set_video_refresh") &&
                    Resolve(set_audio_sample, "retro_set_audio_sample") &&
                    Resolve(set_audio_sample_batch, "retro_set_audio_sample_batch") &&
                    Resolve(set_input_poll, "retro_set_input_poll") &&
                    Resolve(set_input_state, "retro_set_input_state") && Resolve(init, "retro_init") &&
                    Resolve(deinit, "retro_deinit") && Resolve(api_version, "retro_api_version") &&
                    Resolve(get_system_info, "retro_get_system_info") &&
                    Resolve(get_system_av_info, "retro_get_system_av_info") &&
                    Resolve(set_controller_port_device, "retro_set_controller_port_device") &&
                    Resolve(reset, "retro_reset") && Resolve(run, "retro_run") &&
                    Resolve(serialize_size, "retro_serialize_size") && Resolve(serialize, "retro_serialize") &&
                    Resolve(unserialize, "retro_unserialize") && Resolve(load_game, "retro_load_game") &&
                    Resolve(unload_game, "retro_unload_game") &&
                    Resolve(get_memory_data, "retro_get_memory_data") &&
                    Resolve(get_memory_size, "retro_get_memory_size");
    if (!ok)
    {
      *error = "The " + std::string(DisplayName(file)) + " emulator DLL is not a libretro core";
      Unload();
      return false;
    }
    return true;
  }

  void Unload()
  {
    if (module)
      FreeLibrary(module);
    *this = RetroApi{};
  }
};
}  // namespace

// -------------------------------------------------------------------------------------------------

struct ff_core
{
  // Host-facing state.
  std::atomic<int> state{FF_STATE_IDLE};
  std::string error = "";
  std::string user_dir;
  std::string system_dir;
  std::string save_dir;
  std::string font_path;
  void* window = nullptr;
  bool initialized = false;

  std::mutex events_mutex;
  std::deque<ff_event> events;

  // Persisted settings: frontend keys, bindings ("bind.<system>.<id>") and core options
  // ("<core file>.<option key>").
  std::mutex settings_mutex;
  std::map<std::string, std::string> store;
  std::vector<SettingRow> rows;
  bool rows_dirty = true;

  // The running game.
  const System* system = nullptr;
  std::string core_file;
  RetroApi api;
  retro_system_info info{};
  retro_system_av_info av{};
  retro_pixel_format pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;
  std::vector<std::uint8_t> content;
  std::string content_path;
  std::string game_path;

  std::vector<Option> options;
  std::vector<OptionCategory> option_categories;
  std::atomic<bool> options_updated{false};

  Video video;
  Audio audio;
  ff_overlay::Holder menu;
  std::vector<std::uint32_t> frame;
  std::atomic<double> aspect{4.0 / 3.0};

  std::thread thread;
  std::mutex run_mutex;
  std::atomic<bool> quit{false};
  std::atomic<bool> paused{false};
  std::atomic<bool> reset_requested{false};

  // Input, written by the host thread every frame.
  std::mutex input_mutex;
  std::uint32_t pad = 0;
  std::int16_t analog[2][2] = {};
  std::atomic<bool> fast_forward{false};
  int fast_forward_speed = 3;

  std::mutex toast_mutex;
  std::string toast;
  std::chrono::steady_clock::time_point toast_until{};

  std::vector<std::uint8_t> sram_copy;
  int log_lines = 0;
  bool audio_reported = false;
  bool raw_logged = false;

  // ------------------------------------------------------------------ events and settings

  void Push(int type, std::string const& text)
  {
    ff_event event{};
    event.type = type;
    strncpy_s(event.text, text.c_str(), _TRUNCATE);
    std::lock_guard lock(events_mutex);
    if (events.size() < 1024)
      events.push_back(event);
  }

  void Log(const char* format, ...)
  {
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    Push(FF_EVENT_LOG, buffer);
  }

  void Toast(std::string text, int ms = 2500)
  {
    std::lock_guard lock(toast_mutex);
    toast = std::move(text);
    toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  }

  std::string IniPath() const { return user_dir + "\\retro.ini"; }

  void LoadStore()
  {
    std::ifstream file(Widen(IniPath()));
    std::string line;
    while (std::getline(file, line))
    {
      const size_t eq = line.find('=');
      if (eq == std::string::npos || line.empty() || line[0] == '#')
        continue;
      store[line.substr(0, eq)] = line.substr(eq + 1);
    }
  }

  void SaveStore()
  {
    std::string text = "# FreeFlow Launchpad classic consoles settings\n";
    for (const auto& [key, value] : store)
      text += key + "=" + value + "\n";
    WriteFile(IniPath(), text.data(), text.size());
  }

  std::string Get(std::string const& key, std::string const& fallback) const
  {
    const auto found = store.find(key);
    return found == store.end() ? fallback : found->second;
  }

  std::string BindKey(int id) const { return std::string("bind.") + system->id + "." + std::to_string(id); }

  std::string Binding(const Button& button) const { return Get(BindKey(button.id), button.token); }

  const Option* FindOption(std::string const& key) const
  {
    for (const Option& option : options)
    {
      if (option.key == key)
        return &option;
    }
    return nullptr;
  }

  // Value of a core option, as the core expects it.
  std::string OptionValueOf(const Option& option) const
  {
    std::string value = Get(core_file + "." + option.key, option.fallback);
    for (const OptionValue& v : option.values)
    {
      if (v.value == value)
        return value;
    }
    return option.fallback.empty() && !option.values.empty() ? option.values.front().value : option.fallback;
  }

  static bool IsToggle(const Option& option)
  {
    if (option.values.size() != 2)
      return false;
    const auto has = [&](const char* v) {
      return option.values[0].value == v || option.values[1].value == v;
    };
    return (has("enabled") && has("disabled")) || (has("ON") && has("OFF")) || (has("on") && has("off")) ||
           (has("true") && has("false"));
  }

  static std::string ToggleOn(const Option& option)
  {
    for (const OptionValue& v : option.values)
    {
      if (v.value == "enabled" || v.value == "ON" || v.value == "on" || v.value == "true")
        return v.value;
    }
    return option.values.front().value;
  }

  void AddRow(std::string key, std::string label, int type, std::string category, std::string group,
              std::string choices = {}, int restart = 0, int minimum = 0, int maximum = 0)
  {
    SettingRow row;
    row.key = std::move(key);
    row.label = std::move(label);
    row.type = type;
    row.category = std::move(category);
    row.group = std::move(group);
    row.choices = std::move(choices);
    row.restart = restart;
    row.minimum = minimum;
    row.maximum = maximum;
    rows.push_back(std::move(row));
  }

  void BuildRows()
  {
    rows.clear();
    rows_dirty = false;
    if (!system)
      return;

    // General
    const std::vector<std::string> cores = AvailableCores(*system);
    if (cores.size() > 1)
    {
      std::string choices;
      for (std::string const& file : cores)
        choices += (choices.empty() ? "" : "|") + std::string(DisplayName(file));
      AddRow(std::string("retro.core.") + system->id, std::string("Emulator for ") + system->name,
             FF_SETTING_CHOICE, "General", "Emulator", choices, 1);
    }
    AddRow("retro.reset", "Reset the game", FF_SETTING_ACTION, "General", "Emulator");
    AddRow("retro.ffspeed", "Fast-forward speed", FF_SETTING_CHOICE, "General", "Fast-forward", "2x|3x|4x|6x|8x");

    // Graphics
    AddRow("retro.scale", "Scaling", FF_SETTING_CHOICE, "Graphics", "Picture", "Fit to screen|Integer (sharpest)|Stretch");
    AddRow("retro.aspect", "Aspect ratio", FF_SETTING_CHOICE, "Graphics", "Picture", "Console|4:3|Square pixels");
    AddRow("retro.smooth", "Smooth the picture (bilinear)", FF_SETTING_BOOL, "Graphics", "Picture");

    // Audio
    AddRow("retro.volume", "Volume", FF_SETTING_INT, "Audio", "Sound", {}, 0, 0, 100);

    // Controls
    const std::string pad_group = std::string(system->name) + " controller";
    for (const Button& button : system->buttons)
      AddRow(BindKey(button.id), button.label, FF_SETTING_BINDING, "Controls", pad_group);
    AddRow("retro.stickdpad", "Left stick also moves the D-pad", FF_SETTING_BOOL, "Controls", "Options");
    AddRow("bind.hotkey.ff", "Fast-forward (hold)", FF_SETTING_BINDING, "Controls", "Options");
    AddRow("retro.resetbinds", "Restore the default buttons", FF_SETTING_ACTION, "Controls", "Options");

    // The emulator's own options, on the console's tab, grouped like the emulator groups them.
    const std::string tab = system->name;
    const std::string core_group = std::string(DisplayName(core_file)) + " options";
    std::vector<std::string> order;
    order.push_back("");
    for (const OptionCategory& category : option_categories)
      order.push_back(category.key);
    for (std::string const& category_key : order)
    {
      std::string group = core_group;
      for (const OptionCategory& category : option_categories)
      {
        if (category.key == category_key)
          group = Clean(category.desc.c_str());
      }
      for (const Option& option : options)
      {
        if (option.category != category_key || !option.visible || option.values.empty())
          continue;
        if (!category_key.empty() &&
            std::none_of(option_categories.begin(), option_categories.end(),
                         [&](const OptionCategory& c) { return c.key == option.category; }))
          continue;
        if (IsToggle(option))
        {
          AddRow("opt." + option.key, Clean(option.desc.c_str()), FF_SETTING_BOOL, tab, group);
          continue;
        }
        std::string choices;
        for (const OptionValue& v : option.values)
          choices += (choices.empty() ? "" : "|") + Clean((v.label.empty() ? v.value : v.label).c_str());
        AddRow("opt." + option.key, Clean(option.desc.c_str()), FF_SETTING_CHOICE, tab, group, choices);
      }
    }
    // Options in a category the core never declared still need a home.
    for (const Option& option : options)
    {
      if (option.category.empty() || !option.visible || option.values.empty())
        continue;
      if (std::any_of(option_categories.begin(), option_categories.end(),
                      [&](const OptionCategory& c) { return c.key == option.category; }))
        continue;
      std::string choices;
      for (const OptionValue& v : option.values)
        choices += (choices.empty() ? "" : "|") + Clean((v.label.empty() ? v.value : v.label).c_str());
      AddRow("opt." + option.key, Clean(option.desc.c_str()), IsToggle(option) ? FF_SETTING_BOOL : FF_SETTING_CHOICE,
             tab, core_group, IsToggle(option) ? std::string() : choices);
    }
  }

  std::string ReadSetting(std::string const& key)
  {
    if (key == "retro.ffspeed")
      return Get(key, "3x");
    if (key == "retro.scale")
      return Get(key, "Fit to screen");
    if (key == "retro.aspect")
      return Get(key, "Console");
    if (key == "retro.smooth")
      return Get(key, "0");
    if (key == "retro.volume")
      return Get(key, "100");
    if (key == "retro.stickdpad")
      return Get(key, system && system->digital ? "1" : "0");
    if (key == "retro.reset" || key == "retro.resetbinds")
      return "";
    if (key == "bind.hotkey.ff")
      return Get(key, "LT");
    if (system && key.rfind("retro.core.", 0) == 0)
      return DisplayName(core_file);
    if (system && key.rfind("bind.", 0) == 0)
    {
      for (const Button& button : system->buttons)
      {
        if (BindKey(button.id) == key)
          return Binding(button);
      }
      return Get(key, "");
    }
    if (key.rfind("opt.", 0) == 0)
    {
      const Option* option = FindOption(key.substr(4));
      if (!option)
        return "";
      const std::string value = OptionValueOf(*option);
      if (IsToggle(*option))
        return value == ToggleOn(*option) ? "1" : "0";
      for (const OptionValue& v : option->values)
      {
        if (v.value == value)
          return Clean((v.label.empty() ? v.value : v.label).c_str());
      }
      return value;
    }
    return Get(key, "");
  }

  int WriteSetting(std::string const& key, std::string const& value)
  {
    if (key == "debug.capture")
    {
      std::vector<std::uint32_t> pixels;
      unsigned width = 0, height = 0;
      if (!video.CopyLastFrame(&pixels, &width, &height) || !SavePng(value, pixels, width, height))
      {
        error = "no frame to capture";
        return FF_ERROR;
      }
      Log("captured %ux%u frame to %s", width, height, value.c_str());
      return FF_OK;
    }    if (key == "retro.reset")
    {
      reset_requested = true;
      return FF_OK;
    }
    if (key == "retro.resetbinds")
    {
      for (auto it = store.begin(); it != store.end();)
      {
        const bool ours = system && (it->first.rfind(std::string("bind.") + system->id + ".", 0) == 0);
        it = ours || it->first == "bind.hotkey.ff" || it->first == "retro.stickdpad" ? store.erase(it) : std::next(it);
      }
      SaveStore();
      return FF_OK;
    }
    if (system && key.rfind("retro.core.", 0) == 0)
    {
      for (std::string const& file : AvailableCores(*system))
      {
        if (value == DisplayName(file))
        {
          store[key] = file;
          SaveStore();
          return FF_OK;
        }
      }
      error = "That emulator is not installed";
      return FF_BAD_ARGUMENT;
    }
    if (key.rfind("opt.", 0) == 0)
    {
      const Option* option = FindOption(key.substr(4));
      if (!option)
      {
        error = "Unknown option";
        return FF_BAD_ARGUMENT;
      }
      std::string chosen;
      if (IsToggle(*option))
      {
        const std::string on = ToggleOn(*option);
        const std::string off = option->values[0].value == on ? option->values[1].value : option->values[0].value;
        chosen = value == "1" ? on : off;
      }
      else
      {
        for (const OptionValue& v : option->values)
        {
          if (value == Clean((v.label.empty() ? v.value : v.label).c_str()) || value == v.value)
          {
            chosen = v.value;
            break;
          }
        }
      }
      if (chosen.empty())
      {
        error = "That value is not offered by the emulator";
        return FF_BAD_ARGUMENT;
      }
      store[core_file + "." + option->key] = chosen;
      SaveStore();
      options_updated = true;
      return FF_OK;
    }
    store[key] = value;
    SaveStore();
    ApplyFrontendSettings();
    return FF_OK;
  }

  void ApplyFrontendSettings()
  {
    const std::string scale = ReadSetting("retro.scale");
    video.scale = scale.rfind("Integer", 0) == 0 ? Scale::Integer : scale == "Stretch" ? Scale::Stretch : Scale::Fit;
    const std::string aspect_mode = ReadSetting("retro.aspect");
    video.aspect = aspect_mode == "4:3" ? Aspect::FourThree : aspect_mode == "Square pixels" ? Aspect::Square : Aspect::Core;
    video.smooth = ReadSetting("retro.smooth") == "1";
    audio.SetVolume(std::atoi(ReadSetting("retro.volume").c_str()) / 100.0f);
    fast_forward_speed = std::clamp(std::atoi(ReadSetting("retro.ffspeed").c_str()), 2, 8);
  }

  // ------------------------------------------------------------------ core options from the core

  void TakeOptionsV2(const retro_core_options_v2* v2)
  {
    std::lock_guard lock(settings_mutex);
    options.clear();
    option_categories.clear();
    if (!v2)
      return;
    for (const retro_core_option_v2_category* c = v2->categories; c && c->key; ++c)
      option_categories.push_back({c->key, c->desc ? c->desc : c->key});
    for (const retro_core_option_v2_definition* d = v2->definitions; d && d->key; ++d)
    {
      Option option;
      option.key = d->key;
      option.category = d->category_key ? d->category_key : "";
      option.desc = (!option.category.empty() && d->desc_categorized) ? d->desc_categorized : (d->desc ? d->desc : d->key);
      for (const retro_core_option_value* v = d->values; v->value && v < d->values + RETRO_NUM_CORE_OPTION_VALUES_MAX; ++v)
        option.values.push_back({v->value, v->label ? v->label : ""});
      option.fallback = d->default_value ? d->default_value : (option.values.empty() ? "" : option.values[0].value);
      options.push_back(std::move(option));
    }
    rows_dirty = true;
  }

  void TakeOptionsV1(const retro_core_option_definition* defs)
  {
    std::lock_guard lock(settings_mutex);
    options.clear();
    option_categories.clear();
    for (const retro_core_option_definition* d = defs; d && d->key; ++d)
    {
      Option option;
      option.key = d->key;
      option.desc = d->desc ? d->desc : d->key;
      for (const retro_core_option_value* v = d->values; v->value && v < d->values + RETRO_NUM_CORE_OPTION_VALUES_MAX; ++v)
        option.values.push_back({v->value, v->label ? v->label : ""});
      option.fallback = d->default_value ? d->default_value : (option.values.empty() ? "" : option.values[0].value);
      options.push_back(std::move(option));
    }
    rows_dirty = true;
  }

  // The oldest form: "Description; first|second|third", the first value is the default.
  void TakeVariables(const retro_variable* vars)
  {
    std::lock_guard lock(settings_mutex);
    options.clear();
    option_categories.clear();
    for (const retro_variable* v = vars; v && v->key; ++v)
    {
      Option option;
      option.key = v->key;
      const std::string text = v->value ? v->value : "";
      const size_t semi = text.find("; ");
      option.desc = semi == std::string::npos ? option.key : text.substr(0, semi);
      std::string list = semi == std::string::npos ? text : text.substr(semi + 2);
      size_t start = 0;
      while (start <= list.size())
      {
        const size_t bar = list.find('|', start);
        option.values.push_back({list.substr(start, bar == std::string::npos ? std::string::npos : bar - start), ""});
        if (bar == std::string::npos)
          break;
        start = bar + 1;
      }
      option.fallback = option.values.empty() ? "" : option.values[0].value;
      options.push_back(std::move(option));
    }
    rows_dirty = true;
  }

  // ------------------------------------------------------------------ SRAM

  std::string SramPath() const { return save_dir + "\\" + StemOf(game_path) + ".srm"; }

  void LoadSram()
  {
    void* data = api.get_memory_data(RETRO_MEMORY_SAVE_RAM);
    const size_t size = api.get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!data || size == 0)
      return;
    std::vector<std::uint8_t> file;
    if (ReadFile(SramPath(), &file) && !file.empty())
    {
      std::memcpy(data, file.data(), std::min(size, file.size()));
      Log("save RAM loaded (%zu bytes)", file.size());
    }
    sram_copy.assign(static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + size);
  }

  void SaveSramIfChanged()
  {
    if (!api.get_memory_data)
      return;
    void* data = api.get_memory_data(RETRO_MEMORY_SAVE_RAM);
    const size_t size = api.get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!data || size == 0)
      return;
    if (sram_copy.size() == size && std::memcmp(sram_copy.data(), data, size) == 0)
      return;
    if (WriteFile(SramPath(), data, size))
      sram_copy.assign(static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + size);
  }

  // ------------------------------------------------------------------ emulation thread

  void ThreadMain()
  {
    using clock = std::chrono::steady_clock;
    auto next = clock::now();
    auto last_sram = clock::now();
    while (!quit)
    {
      if (paused || menu.Visible())
      {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        next = clock::now();
        continue;
      }
      if (reset_requested.exchange(false))
      {
        std::lock_guard lock(run_mutex);
        api.reset();
        audio.Clear();
      }

      const bool ff = fast_forward;
      const int frames = ff ? fast_forward_speed : 1;
      audio.SetMuted(ff);
      for (int i = 0; i < frames && !quit; ++i)
      {
        std::lock_guard lock(run_mutex);
        api.run();
      }
      audio.Flush();

      const auto now = clock::now();
      if (now - last_sram > std::chrono::seconds(4))
      {
        std::lock_guard lock(run_mutex);
        SaveSramIfChanged();
        last_sram = now;
      }

      // The sound card sets the pace: emulate while less than ~70 ms is queued. Without sound,
      // or while fast-forwarding, a timer at the console's refresh rate does.
      const double fps = av.timing.fps > 1.0 ? av.timing.fps : 60.0;
      if (audio.Active() && !ff)
      {
        while (!quit && !paused && audio.QueuedMs() > 70.0)
          std::this_thread::sleep_for(std::chrono::microseconds(500));
        next = clock::now();
      }
      else
      {
        next += std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(1.0 / fps));
        const auto behind = clock::now() - next;
        if (behind > std::chrono::milliseconds(100))
          next = clock::now();
        else
          std::this_thread::sleep_until(next);
      }
    }
  }

  void StopGame()
  {
    quit = true;
    if (thread.joinable())
      thread.join();
    if (api.module)
    {
      SaveSramIfChanged();
      api.unload_game();
      api.deinit();
      api.Unload();
    }
    audio.Shutdown();
    system = nullptr;
    options.clear();
    option_categories.clear();
    rows.clear();
    content.clear();
  }
};

namespace
{
ff_core* g_core = nullptr;  // libretro callbacks carry no user pointer; one game runs at a time

void RETRO_CALLCONV LogCallback(enum retro_log_level level, const char* format, ...)
{
  if (!g_core || (level < RETRO_LOG_WARN && g_core->log_lines > 300))
    return;
  char buffer[480];
  va_list args;
  va_start(args, format);
  vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  size_t length = strlen(buffer);
  while (length > 0 && (buffer[length - 1] == '\n' || buffer[length - 1] == '\r'))
    buffer[--length] = '\0';
  ++g_core->log_lines;
  g_core->Log("%s: %s", DisplayName(g_core->core_file), buffer);
}

bool RETRO_CALLCONV Environment(unsigned cmd, void* data)
{
  ff_core* const core = g_core;
  if (!core)
    return false;
  switch (cmd)
  {
  case RETRO_ENVIRONMENT_GET_CAN_DUPE:
    if (data)
      *static_cast<bool*>(data) = true;
    return true;
  case RETRO_ENVIRONMENT_SET_MESSAGE:
    if (auto* message = static_cast<const retro_message*>(data); message && message->msg)
      core->Toast(message->msg, std::max(1500, static_cast<int>(message->frames * 1000 / 60)));
    return true;
  case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
    if (auto* message = static_cast<const retro_message_ext*>(data); message && message->msg)
    {
      if (message->target != RETRO_MESSAGE_TARGET_LOG)
        core->Toast(message->msg, std::max(1500, static_cast<int>(message->duration)));
      core->Log("%s: %s", DisplayName(core->core_file), message->msg);
    }
    return true;
  case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:
    if (data)
      *static_cast<unsigned*>(data) = 1;
    return true;
  case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
  case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
  case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
  case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
  case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
  case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
  case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
  case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
  case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE:
    return true;
  case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    if (data)
      *static_cast<const char**>(data) = core->system_dir.c_str();
    return true;
  case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    if (data)
      *static_cast<const char**>(data) = core->save_dir.c_str();
    return true;
  case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY:
    if (data)
      *static_cast<const char**>(data) = core->system_dir.c_str();
    return true;
  case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
  {
    const auto format = *static_cast<const retro_pixel_format*>(data);
    if (format != RETRO_PIXEL_FORMAT_0RGB1555 && format != RETRO_PIXEL_FORMAT_XRGB8888 &&
        format != RETRO_PIXEL_FORMAT_RGB565)
      return false;
    core->pixel_format = format;
    return true;
  }
  case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
    static_cast<retro_log_callback*>(data)->log = LogCallback;
    return true;
  case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
    return true;
  case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
    if (data)
      *static_cast<unsigned*>(data) = 2;
    return true;
  case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    core->TakeOptionsV2(static_cast<const retro_core_options_v2*>(data));
    return true;
  case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
    core->TakeOptionsV2(data ? static_cast<const retro_core_options_v2_intl*>(data)->us : nullptr);
    return true;
  case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
    core->TakeOptionsV1(static_cast<const retro_core_option_definition*>(data));
    return true;
  case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
    core->TakeOptionsV1(data ? static_cast<const retro_core_options_intl*>(data)->us : nullptr);
    return true;
  case RETRO_ENVIRONMENT_SET_VARIABLES:
    core->TakeVariables(static_cast<const retro_variable*>(data));
    return true;
  case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
  {
    const auto* display = static_cast<const retro_core_option_display*>(data);
    if (!display || !display->key)
      return false;
    std::lock_guard lock(core->settings_mutex);
    for (Option& option : core->options)
    {
      if (option.key == display->key && option.visible != display->visible)
      {
        option.visible = display->visible;
        core->rows_dirty = true;
      }
    }
    return true;
  }
  case RETRO_ENVIRONMENT_GET_VARIABLE:
  {
    auto* variable = static_cast<retro_variable*>(data);
    if (!variable || !variable->key)
      return false;
    std::lock_guard lock(core->settings_mutex);
    const Option* option = core->FindOption(variable->key);
    if (!option)
    {
      variable->value = nullptr;
      return false;
    }
    // The pointer must stay valid until the next call, so it points into a per-key cache.
    static std::map<std::string, std::string> cache;
    std::string& slot = cache[variable->key];
    slot = core->OptionValueOf(*option);
    variable->value = slot.c_str();
    return true;
  }
  case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
    if (data)
      *static_cast<bool*>(data) = core->options_updated.exchange(false);
    return true;
  case RETRO_ENVIRONMENT_SET_GEOMETRY:
    if (auto* geometry = static_cast<const retro_game_geometry*>(data))
    {
      core->av.geometry = *geometry;
      if (geometry->aspect_ratio > 0.0f)
        core->aspect = geometry->aspect_ratio;
      else if (geometry->base_height)
        core->aspect = static_cast<double>(geometry->base_width) / geometry->base_height;
    }
    return true;
  case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
    if (auto* av = static_cast<const retro_system_av_info*>(data))
    {
      const double old_rate = core->av.timing.sample_rate;
      core->av = *av;
      core->aspect = av->geometry.aspect_ratio > 0.0f ? av->geometry.aspect_ratio :
                     static_cast<double>(av->geometry.base_width) / std::max(1u, av->geometry.base_height);
      if (av->timing.sample_rate != old_rate && core->audio.Active())
        core->audio.Initialize(av->timing.sample_rate);
    }
    return true;
  case RETRO_ENVIRONMENT_GET_LANGUAGE:
    if (data)
      *static_cast<unsigned*>(data) = RETRO_LANGUAGE_ENGLISH;
    return true;
  case RETRO_ENVIRONMENT_GET_USERNAME:
    if (data)
      *static_cast<const char**>(data) = "Player";
    return true;
  case RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS:
    if (data)
      *static_cast<unsigned*>(data) = 1;
    return true;
  case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
    if (data)
      *static_cast<int*>(data) = 3;
    return true;
  case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
    if (data)
      *static_cast<bool*>(data) = core->fast_forward;
    return true;
  default:
    return false;
  }
}

void RETRO_CALLCONV VideoRefresh(const void* data, unsigned width, unsigned height, size_t pitch)
{
  ff_core* const core = g_core;
  if (!core || !data || width == 0 || height == 0)
    return;  // NULL data repeats the previous frame, which is still on screen
  if (!core->raw_logged && height > 10)
  {
    core->raw_logged = true;
    const auto* row = static_cast<const std::uint8_t*>(data) + 10 * pitch;
    char text[200];
    if (core->pixel_format == RETRO_PIXEL_FORMAT_XRGB8888)
    {
      const auto* p = reinterpret_cast<const std::uint32_t*>(row);
      snprintf(text, sizeof(text), "first frame %ux%u pitch %zu fmt %d: %08x %08x %08x %08x", width, height, pitch,
               static_cast<int>(core->pixel_format), p[0], p[1], p[2], p[3]);
    }
    else
    {
      const auto* p = reinterpret_cast<const std::uint16_t*>(row);
      snprintf(text, sizeof(text), "first frame %ux%u pitch %zu fmt %d: %04x %04x %04x %04x", width, height, pitch,
               static_cast<int>(core->pixel_format), p[0], p[1], p[2], p[3]);
    }
    core->Log("%s", text);
  }
  std::vector<std::uint32_t>& out = core->frame;
  out.resize(static_cast<size_t>(width) * height);
  const auto* src = static_cast<const std::uint8_t*>(data);
  switch (core->pixel_format)
  {
  case RETRO_PIXEL_FORMAT_XRGB8888:
    for (unsigned y = 0; y < height; ++y)
      std::memcpy(&out[static_cast<size_t>(y) * width], src + y * pitch, width * 4);
    break;
  case RETRO_PIXEL_FORMAT_RGB565:
    for (unsigned y = 0; y < height; ++y)
    {
      const auto* row = reinterpret_cast<const std::uint16_t*>(src + y * pitch);
      std::uint32_t* dst = &out[static_cast<size_t>(y) * width];
      for (unsigned x = 0; x < width; ++x)
      {
        const unsigned p = row[x];
        const unsigned r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        dst[x] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
      }
    }
    break;
  default:
    for (unsigned y = 0; y < height; ++y)
    {
      const auto* row = reinterpret_cast<const std::uint16_t*>(src + y * pitch);
      std::uint32_t* dst = &out[static_cast<size_t>(y) * width];
      for (unsigned x = 0; x < width; ++x)
      {
        const unsigned p = row[x];
        const unsigned r = (p >> 10) & 31, g = (p >> 5) & 31, b = p & 31;
        dst[x] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) | ((b << 3) | (b >> 2));
      }
    }
    break;
  }
  core->video.Submit(out.data(), width, height, core->aspect);
}

void RETRO_CALLCONV AudioSample(int16_t left, int16_t right)
{
  if (g_core)
  {
    const int16_t frame[2] = {left, right};
    g_core->audio.Push(frame, 1);
  }
}

size_t RETRO_CALLCONV AudioBatch(const int16_t* data, size_t frames)
{
  if (g_core)
    g_core->audio.Push(data, frames);
  return frames;
}

void RETRO_CALLCONV InputPoll() {}

int16_t RETRO_CALLCONV InputState(unsigned port, unsigned device, unsigned index, unsigned id)
{
  ff_core* const core = g_core;
  if (!core || port != 0)
    return 0;
  std::lock_guard lock(core->input_mutex);
  switch (device & RETRO_DEVICE_MASK)
  {
  case RETRO_DEVICE_JOYPAD:
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
      return static_cast<int16_t>(core->pad & 0xFFFF);
    return id < 32 && (core->pad & (1u << id)) ? 1 : 0;
  case RETRO_DEVICE_ANALOG:
    if (index <= RETRO_DEVICE_INDEX_ANALOG_RIGHT && id <= RETRO_DEVICE_ID_ANALOG_Y)
      return core->analog[index][id];
    return 0;
  default:
    return 0;
  }
}
}  // namespace

// -------------------------------------------------------------------------------------------------
// The FreeFlow core interface.

extern "C"
{
FF_CORE_API const ff_core_info* ff_core_get_info(void)
{
  static ff_core_info info = [] {
    ff_core_info out{};
    out.id = "retro";
    out.name = "Classic consoles";
    out.version = "1.0";
    for (const System& system : Systems())
    {
      if (!AvailableCores(system).empty())
        out.consoles |= system.bit;
    }
    return out;
  }();
  return &info;
}

FF_CORE_API unsigned ff_core_abi_version(void)
{
  return FF_CORE_ABI_VERSION;
}

FF_CORE_API ff_core* ff_core_create(void)
{
  return new (std::nothrow) ff_core();
}

FF_CORE_API void ff_core_destroy(ff_core* core)
{
  if (!core)
    return;
  ff_core_shutdown(core);
  delete core;
}

FF_CORE_API int ff_core_init(ff_core* core, const ff_init_desc* desc)
{
  if (!core || !desc || !desc->user_directory)
    return FF_BAD_ARGUMENT;
  if (desc->abi_version != FF_CORE_ABI_VERSION)
  {
    core->error = "This launcher and the classic consoles core are different versions";
    return FF_UNSUPPORTED;
  }
  core->user_dir = desc->user_directory;
  core->system_dir = core->user_dir + "\\system";
  core->save_dir = core->user_dir + "\\saves";
  MakeDirectories(core->system_dir);
  MakeDirectories(core->save_dir);
  core->font_path = desc->font_path ? desc->font_path : "";
  if (desc->log_directory && g_crash_path.empty())
  {
    g_crash_path = std::string(desc->log_directory) + "\\retro-crash.txt";
    // Not declared for apps, but exported by the system: found through a module the app already uses.
    using AddHandler = PVOID(WINAPI*)(ULONG, PVECTORED_EXCEPTION_HANDLER);
    for (void const* anchor : {reinterpret_cast<void const*>(&RtlVirtualUnwind), reinterpret_cast<void const*>(&GetProcAddress)})
    {
      HMODULE system = nullptr;
      if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              static_cast<LPCWSTR>(anchor), &system))
        continue;
      auto add = reinterpret_cast<AddHandler>(GetProcAddress(system, "AddVectoredExceptionHandler"));
      if (!add)
        add = reinterpret_cast<AddHandler>(GetProcAddress(system, "RtlAddVectoredExceptionHandler"));
      if (add)
      {
        add(1, CrashHandler);
        break;
      }
    }
  }
  core->window = desc->surface.window;
  core->LoadStore();
  if (!core->video.Initialize(desc->surface.window, static_cast<unsigned>(desc->surface.width),
                              static_cast<unsigned>(desc->surface.height), core->font_path))
  {
    core->error = "The graphics device could not be started";
    core->video.Shutdown();
    return FF_ERROR;
  }
  core->initialized = true;
  return FF_OK;
}

FF_CORE_API int ff_core_shutdown(ff_core* core)
{
  if (!core)
    return FF_BAD_ARGUMENT;
  core->StopGame();
  if (g_core == core)
    g_core = nullptr;
  core->video.Shutdown();
  core->initialized = false;
  core->state = FF_STATE_IDLE;
  return FF_OK;
}

FF_CORE_API int ff_core_load(ff_core* core, const char* path, int console)
{
  if (!core || !path || !core->initialized)
    return FF_BAD_ARGUMENT;
  if (core->state != FF_STATE_IDLE)
    return FF_BUSY;
  if (g_core && g_core != core)
  {
    core->error = "Another classic console game is still running";
    return FF_BUSY;
  }
  const System* system = FindSystem(static_cast<unsigned>(console));
  if (!system)
  {
    core->error = "This console is not handled by the classic consoles core";
    return FF_UNSUPPORTED;
  }
  const std::vector<std::string> available = AvailableCores(*system);
  if (available.empty())
  {
    core->error = std::string("No emulator for ") + system->name + " is installed";
    return FF_UNSUPPORTED;
  }
  std::string file = core->Get(std::string("retro.core.") + system->id, available.front());
  if (std::find(available.begin(), available.end(), file) == available.end())
    file = available.front();

  core->system = system;
  core->core_file = file;
  core->game_path = path;
  core->quit = false;
  core->paused = false;
  core->log_lines = 0;
  core->audio_reported = false;
  core->raw_logged = false;
  core->pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;
  core->av = {};
  core->info = {};
  g_core = core;

  const auto fail = [&](std::string message) {
    core->error = std::move(message);
    core->Log("%s", core->error.c_str());
    if (core->api.module)
    {
      core->api.deinit();
      core->api.Unload();
    }
    core->system = nullptr;
    g_core = nullptr;
    return FF_ERROR;
  };

  std::string error;
  if (!core->api.Load(file, &error))
    return fail(error);
  if (core->api.api_version() != RETRO_API_VERSION)
  {
    core->api.Unload();
    return fail(std::string(DisplayName(file)) + " was built for a different libretro version");
  }

  core->api.set_environment(Environment);
  core->api.set_video_refresh(VideoRefresh);
  core->api.set_audio_sample(AudioSample);
  core->api.set_audio_sample_batch(AudioBatch);
  core->api.set_input_poll(InputPoll);
  core->api.set_input_state(InputState);
  core->api.init();
  core->api.get_system_info(&core->info);
  core->Log("emulator: %s %s for %s", core->info.library_name ? core->info.library_name : file.c_str(),
            core->info.library_version ? core->info.library_version : "", system->name);

  retro_game_info game{};
  game.path = core->game_path.c_str();
  if (!core->info.need_fullpath)
  {
    if (!ReadFile(core->game_path, &core->content) || core->content.empty())
      return fail("The game file could not be read: " + core->game_path);
    game.data = core->content.data();
    game.size = core->content.size();
  }
  if (!core->api.load_game(&game))
  {
    return fail(std::string(DisplayName(file)) +
                " could not start this game. The file may be damaged, or be for a different console.");
  }

  core->api.get_system_av_info(&core->av);
  core->aspect = core->av.geometry.aspect_ratio > 0.0f ?
                     core->av.geometry.aspect_ratio :
                     static_cast<double>(core->av.geometry.base_width) / std::max(1u, core->av.geometry.base_height);
  core->api.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
  const bool sound = core->audio.Initialize(core->av.timing.sample_rate);
  core->ApplyFrontendSettings();
  core->Log("video: %ux%u (max %ux%u) at %.3f fps, aspect %.3f", core->av.geometry.base_width,
            core->av.geometry.base_height, core->av.geometry.max_width, core->av.geometry.max_height,
            core->av.timing.fps, core->aspect.load());
  core->Log("audio: %s, %.1f Hz", sound ? "XAudio2 started" : "no audio device, timer pacing",
            core->av.timing.sample_rate);
  core->LoadSram();
  core->rows_dirty = true;

  core->state = FF_STATE_RUNNING;
  core->thread = std::thread([core] { core->ThreadMain(); });
  core->Push(FF_EVENT_READY, path);
  return FF_OK;
}

FF_CORE_API int ff_core_run(ff_core* core)
{
  if (!core || !core->initialized)
    return FF_BAD_ARGUMENT;
  if (core->state == FF_STATE_IDLE)
    return FF_OK;

  ff_overlay::Model model;
  const bool menu = core->menu.Snapshot(&model);
  std::string toast;
  {
    std::lock_guard lock(core->toast_mutex);
    if (std::chrono::steady_clock::now() < core->toast_until)
      toast = core->toast;
  }
  if (core->fast_forward && toast.empty())
    toast = ">> Fast-forward " + std::to_string(core->fast_forward_speed) + "x";
  core->video.Present(menu ? &model : nullptr, toast);

  if (!core->audio_reported && core->audio.frames_pushed > 48000 * 3)
  {
    core->audio_reported = true;
    core->Log("audio: %llu frames pushed, peak %.2f", static_cast<unsigned long long>(core->audio.frames_pushed),
              core->audio.peak);
  }
  return FF_OK;
}

FF_CORE_API int ff_core_pause(ff_core* core)
{
  if (!core || core->state == FF_STATE_IDLE)
    return FF_BAD_ARGUMENT;
  core->paused = true;
  core->state = FF_STATE_PAUSED;
  {
    std::lock_guard lock(core->run_mutex);  // waits for the frame in progress
    core->SaveSramIfChanged();
  }
  core->audio.Clear();
  return FF_OK;
}

FF_CORE_API int ff_core_resume(ff_core* core)
{
  if (!core || core->state == FF_STATE_IDLE)
    return FF_BAD_ARGUMENT;
  core->paused = false;
  core->state = FF_STATE_RUNNING;
  return FF_OK;
}

FF_CORE_API int ff_core_stop(ff_core* core)
{
  if (!core)
    return FF_BAD_ARGUMENT;
  if (core->state == FF_STATE_IDLE)
    return FF_OK;
  core->state = FF_STATE_STOPPING;
  core->StopGame();
  g_core = nullptr;
  core->state = FF_STATE_IDLE;
  core->Push(FF_EVENT_FINISHED, "");
  return FF_OK;
}

FF_CORE_API int ff_core_get_state(ff_core* core)
{
  return core ? core->state.load() : FF_STATE_ERROR;
}

FF_CORE_API int ff_core_resize(ff_core* core, int width, int height, float)
{
  if (!core)
    return FF_BAD_ARGUMENT;
  core->video.Resize(static_cast<unsigned>(std::max(1, width)), static_cast<unsigned>(std::max(1, height)));
  return FF_OK;
}

FF_CORE_API int ff_core_set_input(ff_core* core, const ff_input* input)
{
  if (!core || !input || input->player != 0 || !core->system)
    return FF_OK;
  const System& system = *core->system;
  std::uint32_t pad = 0;
  std::map<std::string, std::string> bindings;
  bool stick_dpad = true;
  std::string ff_token;
  {
    std::lock_guard lock(core->settings_mutex);
    for (const Button& button : system.buttons)
    {
      if (TokenHeld(*input, core->Binding(button)))
        pad |= 1u << button.id;
    }
    stick_dpad = core->ReadSetting("retro.stickdpad") == "1";
    ff_token = core->ReadSetting("bind.hotkey.ff");
  }
  if (stick_dpad)
  {
    constexpr float kDead = 0.5f;
    if (input->left_y > kDead)
      pad |= 1u << PadUp;
    if (input->left_y < -kDead)
      pad |= 1u << PadDown;
    if (input->left_x < -kDead)
      pad |= 1u << PadLeft;
    if (input->left_x > kDead)
      pad |= 1u << PadRight;
  }
  // Opposite directions at once confuse some games; drop both.
  if ((pad & (1u << PadUp)) && (pad & (1u << PadDown)))
    pad &= ~((1u << PadUp) | (1u << PadDown));
  if ((pad & (1u << PadLeft)) && (pad & (1u << PadRight)))
    pad &= ~((1u << PadLeft) | (1u << PadRight));

  const auto axis = [](float v) { return static_cast<std::int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767.0f); };
  {
    std::lock_guard lock(core->input_mutex);
    core->pad = pad;
    core->analog[0][0] = axis(input->left_x);
    core->analog[0][1] = axis(-input->left_y);
    core->analog[1][0] = axis(input->right_x);
    core->analog[1][1] = axis(-input->right_y);
  }
  core->fast_forward = !ff_token.empty() && TokenHeld(*input, ff_token);
  return FF_OK;
}

FF_CORE_API int ff_core_save_state(ff_core* core, const char* path)
{
  if (!core || !core->api.module)
    return FF_BAD_ARGUMENT;
  if (!path)
    return core->api.serialize_size() > 0 ? FF_OK : FF_UNSUPPORTED;
  std::lock_guard lock(core->run_mutex);
  const size_t size = core->api.serialize_size();
  if (size == 0)
  {
    core->error = "This emulator has no save states";
    return FF_UNSUPPORTED;
  }
  std::vector<std::uint8_t> data(size);
  if (!core->api.serialize(data.data(), size))
  {
    core->error = "The emulator could not save its state";
    return FF_ERROR;
  }
  if (!WriteFile(path, data.data(), size))
  {
    core->error = "The state file could not be written";
    return FF_ERROR;
  }
  return FF_OK;
}

FF_CORE_API int ff_core_load_state(ff_core* core, const char* path)
{
  if (!core || !core->api.module)
    return FF_BAD_ARGUMENT;
  if (!path)
    return core->api.serialize_size() > 0 ? FF_OK : FF_UNSUPPORTED;
  std::vector<std::uint8_t> data;
  if (!ReadFile(path, &data) || data.empty())
  {
    core->error = "That slot is empty";
    return FF_ERROR;
  }
  std::lock_guard lock(core->run_mutex);
  if (!core->api.unserialize(data.data(), data.size()))
  {
    core->error = "The state could not be loaded (it may be from another emulator version)";
    return FF_ERROR;
  }
  core->audio.Clear();
  return FF_OK;
}

FF_CORE_API int ff_core_poll_event(ff_core* core, ff_event* out)
{
  if (!core || !out)
    return FF_BAD_ARGUMENT;
  std::lock_guard lock(core->events_mutex);
  if (core->events.empty())
    return FF_ERROR;
  *out = core->events.front();
  core->events.pop_front();
  return FF_OK;
}

FF_CORE_API unsigned ff_core_setting_count(ff_core* core)
{
  if (!core)
    return 0;
  std::lock_guard lock(core->settings_mutex);
  if (core->rows_dirty)
    core->BuildRows();
  return static_cast<unsigned>(core->rows.size());
}

FF_CORE_API int ff_core_setting_at(ff_core* core, unsigned index, ff_setting_info* out)
{
  if (!core || !out)
    return FF_BAD_ARGUMENT;
  std::lock_guard lock(core->settings_mutex);
  if (index >= core->rows.size())
    return FF_BAD_ARGUMENT;
  const SettingRow& row = core->rows[index];
  out->key = row.key.c_str();
  out->label = row.label.c_str();
  out->type = row.type;
  out->requires_restart = row.restart;
  out->choices = row.choices.c_str();
  out->minimum = row.minimum;
  out->maximum = row.maximum;
  out->category = row.category.c_str();
  out->group = row.group.c_str();
  return FF_OK;
}

FF_CORE_API int ff_core_get_setting(ff_core* core, const char* key, char* out, int capacity)
{
  if (!core || !key || !out || capacity <= 0)
    return FF_BAD_ARGUMENT;
  std::lock_guard lock(core->settings_mutex);
  const std::string value = core->ReadSetting(key);
  strncpy_s(out, static_cast<size_t>(capacity), value.c_str(), _TRUNCATE);
  return FF_OK;
}

FF_CORE_API int ff_core_set_setting(ff_core* core, const char* key, const char* value)
{
  if (!core || !key || !value)
    return FF_BAD_ARGUMENT;
  std::lock_guard lock(core->settings_mutex);
  return core->WriteSetting(key, value);
}

FF_CORE_API int ff_core_show_menu(ff_core* core, const ff_menu* menu)
{
  if (!core)
    return FF_BAD_ARGUMENT;
  core->menu.Show(menu);
  return FF_OK;
}

FF_CORE_API const char* ff_core_last_error(ff_core* core)
{
  return core ? core->error.c_str() : "no core";
}
}
