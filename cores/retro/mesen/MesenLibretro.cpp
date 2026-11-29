// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// mesen_libretro.dll: Mesen 2 (MesenCE) as a libretro core for FreeFlow's classic consoles
// frontend. Mesen normally runs its own emulation thread with its own frame limiter, renderer and
// sound output; here it is stepped one frame per retro_run (Emulator::RunSingleFrame, a small
// FreeFlow patch), and its renderer, sound device and key manager are replaced by the classes
// below, which hand frames, samples and button states to the frontend.
//
// Consoles: NES/Famicom (+FDS), PC Engine/TurboGrafx-16 (HuCard), Master System, Game Gear,
// WonderSwan/Color, and Mesen's SNES, Game Boy and GBA cores as alternatives.

#include "pch.h"

#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "Core/Shared/Audio/SoundMixer.h"
#include "Core/Shared/BaseControlManager.h"
#include "Core/Shared/EmuSettings.h"
#include "Core/Shared/Emulator.h"
#include "Core/Shared/Interfaces/IAudioDevice.h"
#include "Core/Shared/Interfaces/IConsole.h"
#include "Core/Shared/Interfaces/IKeyManager.h"
#include "Core/Shared/Interfaces/IMessageManager.h"
#include "Core/Shared/Interfaces/IRenderingDevice.h"
#include "Core/Shared/KeyManager.h"
#include "Core/Shared/MessageManager.h"
#include "Core/Shared/RenderedFrame.h"
#include "Core/Shared/SaveStateManager.h"
#include "Core/Shared/SettingTypes.h"
#include "Core/Shared/Video/VideoRenderer.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/VirtualFile.h"

#include "MesenDefaults.h"
#include "libretro.h"

namespace
{
retro_environment_t g_environ = nullptr;
retro_video_refresh_t g_video = nullptr;
retro_audio_sample_batch_t g_audio_batch = nullptr;
retro_input_poll_t g_input_poll = nullptr;
retro_input_state_t g_input_state = nullptr;
retro_log_printf_t g_log = nullptr;

// RetroPad ids (and FreeFlow's 16..19 for the WonderSwan's second pad) map to Mesen key codes
// id + 1; code 0 means "not bound" to Mesen.
constexpr uint16_t Key(unsigned id) { return static_cast<uint16_t>(id + 1); }
constexpr unsigned kExtra1 = 16, kExtra2 = 17, kExtra3 = 18, kExtra4 = 19;
uint32_t g_pad = 0;

void Log(retro_log_level level, const char* format, const std::string& text)
{
  if (g_log)
    g_log(level, format, text.c_str());
}

// ---------------------------------------------------------------------------------------------

class FrontendKeys final : public IKeyManager
{
public:
  void RefreshState() override {}
  void UpdateDevices() override {}
  bool IsMouseButtonPressed(MouseButton) override { return false; }
  bool IsKeyPressed(uint16_t code) override { return code > 0 && code <= 32 && (g_pad & (1u << (code - 1))) != 0; }
  vector<uint16_t> GetPressedKeys() override
  {
    vector<uint16_t> keys;
    for (unsigned id = 0; id < 32; ++id)
    {
      if (g_pad & (1u << id))
        keys.push_back(Key(id));
    }
    return keys;
  }
  string GetKeyName(uint16_t code) override { return "Pad" + std::to_string(code); }
  uint16_t GetKeyCode(string) override { return 0; }
  bool SetKeyState(uint16_t, bool) override { return false; }
  void ResetKeyState() override {}
  void SetDisabled(bool) override {}
};

class FrontendVideo final : public IRenderingDevice
{
public:
  explicit FrontendVideo(Emulator* emu) { emu->GetVideoRenderer()->RegisterRenderingDevice(this); }

  void UpdateFrame(RenderedFrame& frame) override
  {
    if (!frame.FrameBuffer || frame.Width == 0 || frame.Height == 0)
      return;
    std::lock_guard lock(mutex);
    width = frame.Width;
    height = frame.Height;
    pixels.assign(static_cast<uint32_t*>(frame.FrameBuffer),
                  static_cast<uint32_t*>(frame.FrameBuffer) + static_cast<size_t>(width) * height);
    fresh = true;
  }
  void ClearFrame() override {}
  void Render(RenderSurfaceInfo&, RenderSurfaceInfo&) override {}
  void Reset() override {}
  void SetFullscreenMode(FullscreenSettings) override {}

  std::mutex mutex;
  std::vector<uint32_t> pixels;
  uint32_t width = 0;
  uint32_t height = 0;
  bool fresh = false;
};

class FrontendAudio final : public IAudioDevice
{
public:
  explicit FrontendAudio(Emulator* emu) { emu->GetSoundMixer()->RegisterAudioDevice(this); }

  void PlayBuffer(int16_t* buffer, uint32_t frames, uint32_t, bool stereo) override
  {
    std::lock_guard lock(mutex);
    if (stereo)
    {
      samples.insert(samples.end(), buffer, buffer + frames * 2);
    }
    else
    {
      for (uint32_t i = 0; i < frames; ++i)
      {
        samples.push_back(buffer[i]);
        samples.push_back(buffer[i]);
      }
    }
  }
  void Stop() override
  {
    std::lock_guard lock(mutex);
    samples.clear();
  }
  void Pause() override {}
  void ProcessEndOfFrame() override {}
  string GetAvailableDevices() override { return "FreeFlow"; }
  void SetAudioDevice(string) override {}
  AudioStatistics GetStatistics() override { return {}; }

  std::mutex mutex;
  std::vector<int16_t> samples;
};

class FrontendMessages final : public IMessageManager
{
public:
  void DisplayMessage(string title, string message) override
  {
    Log(RETRO_LOG_INFO, "%s\n", title + ": " + message);
  }
};

std::unique_ptr<Emulator> g_emu;
FrontendKeys g_keys;
FrontendVideo* g_video_device = nullptr;
FrontendAudio* g_audio_device = nullptr;
FrontendMessages g_messages;
ConsoleType g_console = ConsoleType::Nes;
std::string g_system_dir;
unsigned g_geometry_w = 0;
unsigned g_geometry_h = 0;
uint32_t g_frames = 0;
size_t g_state_size = 0;

// ---------------------------------------------------------------------------------------------
// Options

struct Opt
{
  const char* key;
  const char* category;
};

retro_core_option_v2_category g_categories[] = {
    {"nes", "NES", nullptr},
    {nullptr, nullptr, nullptr},
};

retro_core_option_v2_definition g_definitions[] = {
    {"mesen_nes_region", "Region", nullptr, nullptr, nullptr, "nes",
     {{"auto", "Automatic"}, {"ntsc", "NTSC (60 Hz)"}, {"pal", "PAL (50 Hz)"}, {"dendy", "Dendy"}, {nullptr, nullptr}}, "auto"},
    {"mesen_nes_overscan", "Hide the top and bottom 8 lines (like a TV)", nullptr, nullptr, nullptr, "nes",
     {{"enabled", nullptr}, {"disabled", nullptr}, {nullptr, nullptr}}, "enabled"},
    {"mesen_nes_sprite_limit", "Remove the 8-sprites-per-line limit (less flicker)", nullptr, nullptr, nullptr, "nes",
     {{"disabled", nullptr}, {"enabled", nullptr}, {nullptr, nullptr}}, "disabled"},
    {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, {{nullptr, nullptr}}, nullptr},
};

retro_core_options_v2 g_options = {g_categories, g_definitions};

std::string Var(const char* key, const char* fallback)
{
  retro_variable variable{key, nullptr};
  if (g_environ && g_environ(RETRO_ENVIRONMENT_GET_VARIABLE, &variable) && variable.value)
    return variable.value;
  return fallback;
}

bool On(const char* key, bool fallback)
{
  return Var(key, fallback ? "enabled" : "disabled") == "enabled";
}

// Only the running console's options are shown.
void ShowOptionsFor(ConsoleType type)
{
  const char* category = type == ConsoleType::Nes        ? "nes" :
                         type == ConsoleType::PcEngine   ? "pce" :
                         type == ConsoleType::Sms        ? "sms" :
                         type == ConsoleType::Ws         ? "ws" :
                                                           "";
  for (retro_core_option_v2_definition* d = g_definitions; d->key; ++d)
  {
    retro_core_option_display display{d->key, std::strcmp(d->category_key, category) == 0};
    g_environ(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display);
  }
}

// ---------------------------------------------------------------------------------------------
// Settings

KeyMapping BaseMapping()
{
  KeyMapping m{};
  m.Up = Key(RETRO_DEVICE_ID_JOYPAD_UP);
  m.Down = Key(RETRO_DEVICE_ID_JOYPAD_DOWN);
  m.Left = Key(RETRO_DEVICE_ID_JOYPAD_LEFT);
  m.Right = Key(RETRO_DEVICE_ID_JOYPAD_RIGHT);
  m.Start = Key(RETRO_DEVICE_ID_JOYPAD_START);
  m.Select = Key(RETRO_DEVICE_ID_JOYPAD_SELECT);
  m.A = Key(RETRO_DEVICE_ID_JOYPAD_A);
  m.B = Key(RETRO_DEVICE_ID_JOYPAD_B);
  return m;
}

ControllerConfig Pad(ControllerType type, KeyMapping mapping, uint32_t turbo_speed = 2)
{
  ControllerConfig config{};
  config.Type = type;
  config.Keys.Mapping1 = mapping;
  config.Keys.TurboSpeed = turbo_speed;
  return config;
}

ConsoleRegion Region(const std::string& value)
{
  if (value == "ntsc")
    return ConsoleRegion::Ntsc;
  if (value == "pal")
    return ConsoleRegion::Pal;
  if (value == "dendy")
    return ConsoleRegion::Dendy;
  if (value == "ntscj")
    return ConsoleRegion::NtscJapan;
  return ConsoleRegion::Auto;
}

void ApplySettings()
{
  EmuSettings* settings = g_emu->GetSettings();

  AudioConfig audio = settings->GetAudioConfig();
  audio.EnableAudio = true;
  audio.SampleRate = 48000;
  audio.MasterVolume = 100;
  audio.MuteSoundInBackground = false;
  audio.ReduceSoundInBackground = false;
  audio.ReduceSoundInFastForward = false;
  audio.DisableDynamicSampleRate = true;
  settings->SetAudioConfig(audio);

  VideoConfig video = settings->GetVideoConfig();
  video.VideoFilter = VideoFilterType::None;
  video.AspectRatio = VideoAspectRatio::NoStretching;
  video.ScreenRotation = 0;
  settings->SetVideoConfig(video);

  PreferencesConfig& prefs = settings->GetPreferences();
  prefs.DisableOsd = true;
  prefs.ShowFps = false;
  prefs.AutoSaveStateDelay = 0;
  prefs.RewindBufferSize = 0;
  prefs.DisableGameSelectionScreen = true;

  EmulationConfig emulation = settings->GetEmulationConfig();
  emulation.EmulationSpeed = 100;
  emulation.RunAheadFrames = 0;
  settings->SetEmulationConfig(emulation);

  // NES: A, B, and X/Y as turbo A/B.
  NesConfig nes = settings->GetNesConfig();
  {
    KeyMapping m = BaseMapping();
    m.TurboA = Key(RETRO_DEVICE_ID_JOYPAD_X);
    m.TurboB = Key(RETRO_DEVICE_ID_JOYPAD_Y);
    nes.Port1 = Pad(ControllerType::NesController, m);
    nes.Port2 = Pad(ControllerType::None, KeyMapping{});
    nes.AutoConfigureInput = false;
  }
  for (int i = 0; i < 64; ++i)
    nes.UserPalette[i] = ffmesen::kNesPalette[i];
  nes.IsFullColorPalette = false;
  for (uint32_t& volume : nes.ChannelVolumes)
    volume = 100;
  nes.Region = Region(Var("mesen_nes_region", "auto"));
  nes.RemoveSpriteLimit = On("mesen_nes_sprite_limit", false);
  nes.AdaptiveSpriteLimit = nes.RemoveSpriteLimit;
  const uint32_t crop = On("mesen_nes_overscan", true) ? 8 : 0;
  nes.NtscOverscan = {0, 0, crop, crop};
  nes.PalOverscan = {0, 0, crop, crop};
  nes.RamPowerOnState = RamState::AllZeros;
  settings->SetNesConfig(nes);

  // PC Engine: I/II on B/A positions, III-VI for the Avenue Pad.
  PcEngineConfig pce = settings->GetPcEngineConfig();
  {
    KeyMapping m = BaseMapping();
    m.X = Key(RETRO_DEVICE_ID_JOYPAD_X);
    m.Y = Key(RETRO_DEVICE_ID_JOYPAD_Y);
    m.L = Key(RETRO_DEVICE_ID_JOYPAD_L);
    m.R = Key(RETRO_DEVICE_ID_JOYPAD_R);
    pce.Port1 = Pad(Var("mesen_pce_pad", "2") == "6" ? ControllerType::PceAvenuePad6 : ControllerType::PceController, m);
  }
  for (int i = 0; i < 512; ++i)
    pce.Palette[i] = ffmesen::kPcePalette[i];
  const std::string pce_console = Var("mesen_pce_console", "auto");
  pce.ConsoleType = pce_console == "pce"  ? PceConsoleType::PcEngine :
                    pce_console == "tg16" ? PceConsoleType::TurboGrafx :
                    pce_console == "sgx"  ? PceConsoleType::SuperGrafx :
                                            PceConsoleType::Auto;
  pce.RemoveSpriteLimit = On("mesen_pce_sprite_limit", false);
  pce.RamPowerOnState = RamState::AllZeros;
  pce.Overscan = {18, 18, 3, 0};  // Mesen UI default
  settings->SetPcEngineConfig(pce);

  // Master System / Game Gear: button 1 is Mesen's B, button 2 its A, Start is Pause/Start.
  SmsConfig sms = settings->GetSmsConfig();
  {
    KeyMapping m = BaseMapping();
    sms.Port1 = Pad(ControllerType::SmsController, m);
    sms.Port2 = Pad(ControllerType::None, KeyMapping{});
  }
  for (uint32_t& volume : sms.ChannelVolumes)
    volume = 100;
  sms.Region = Region(Var("mesen_sms_region", "auto"));
  sms.GameGearRegion = sms.Region == ConsoleRegion::Dendy ? ConsoleRegion::Auto : sms.Region;
  sms.EnableFmAudio = On("mesen_sms_fm", true);
  sms.FmAudioVolume = 100;
  sms.GgBlendFrames = On("mesen_gg_blend", true);
  sms.RemoveSpriteLimit = On("mesen_sms_sprite_limit", false);
  sms.RamPowerOnState = RamState::AllZeros;
  // Mesen UI defaults: the visible 192 lines, and the Game Gear's 160x144 window.
  sms.NtscOverscan = {0, 0, 24, 24};
  sms.PalOverscan = {0, 0, 24, 24};
  sms.GameGearOverscan = {48, 48, 48, 48};
  settings->SetSmsConfig(sms);

  // WonderSwan: X1-X4 on the D-pad, Y1-Y4 on FreeFlow's extra pad (the right stick by default).
  WsConfig ws = settings->GetWsConfig();
  {
    KeyMapping m{};
    m.A = Key(RETRO_DEVICE_ID_JOYPAD_A);
    m.B = Key(RETRO_DEVICE_ID_JOYPAD_B);
    m.Start = Key(RETRO_DEVICE_ID_JOYPAD_START);
    m.Up = Key(RETRO_DEVICE_ID_JOYPAD_UP);
    m.Right = Key(RETRO_DEVICE_ID_JOYPAD_RIGHT);
    m.Down = Key(RETRO_DEVICE_ID_JOYPAD_DOWN);
    m.Left = Key(RETRO_DEVICE_ID_JOYPAD_LEFT);
    m.U = Key(kExtra1);
    m.R = Key(kExtra2);
    m.D = Key(kExtra3);
    m.L = Key(kExtra4);
    ws.ControllerHorizontal = Pad(ControllerType::WsController, m);
    // Vertical games are played with the Y pad as the main pad: the D-pad drives it, and the
    // X pad moves to the extra pad.
    KeyMapping v = m;
    v.U = Key(RETRO_DEVICE_ID_JOYPAD_UP);
    v.R = Key(RETRO_DEVICE_ID_JOYPAD_RIGHT);
    v.D = Key(RETRO_DEVICE_ID_JOYPAD_DOWN);
    v.L = Key(RETRO_DEVICE_ID_JOYPAD_LEFT);
    v.Up = Key(kExtra1);
    v.Right = Key(kExtra2);
    v.Down = Key(kExtra3);
    v.Left = Key(kExtra4);
    ws.ControllerVertical = Pad(ControllerType::WsControllerVertical, v);
  }
  const std::string model = Var("mesen_ws_model", "auto");
  ws.Model = model == "mono" ? WsModel::Monochrome : model == "color" ? WsModel::Color :
             model == "crystal" ? WsModel::SwanCrystal : WsModel::Auto;
  ws.AutoRotate = On("mesen_ws_rotate", true);
  ws.BlendFrames = On("mesen_ws_blend", false);
  ws.AudioMode = Var("mesen_ws_audio", "headphones") == "speakers" ? WsAudioMode::Speakers : WsAudioMode::Headphones;
  settings->SetWsConfig(ws);

  // Mesen's other cores, when picked instead of Snes9x / mGBA.
  SnesConfig snes = settings->GetSnesConfig();
  {
    KeyMapping m = BaseMapping();
    m.X = Key(RETRO_DEVICE_ID_JOYPAD_X);
    m.Y = Key(RETRO_DEVICE_ID_JOYPAD_Y);
    m.L = Key(RETRO_DEVICE_ID_JOYPAD_L);
    m.R = Key(RETRO_DEVICE_ID_JOYPAD_R);
    snes.Port1 = Pad(ControllerType::SnesController, m);
    snes.Port2 = Pad(ControllerType::None, KeyMapping{});
  }
  settings->SetSnesConfig(snes);
  GameboyConfig gb = settings->GetGameboyConfig();
  gb.Controller = Pad(ControllerType::GameboyController, BaseMapping());
  settings->SetGameboyConfig(gb);
  GbaConfig gba = settings->GetGbaConfig();
  {
    KeyMapping m = BaseMapping();
    m.L = Key(RETRO_DEVICE_ID_JOYPAD_L);
    m.R = Key(RETRO_DEVICE_ID_JOYPAD_R);
    gba.Controller = Pad(ControllerType::GbaController, m);
  }
  settings->SetGbaConfig(gba);
}

// Television consoles are shown at 4:3; handhelds keep square pixels.
float AspectFor(unsigned width, unsigned height)
{
  switch (g_console)
  {
  case ConsoleType::Nes:
  case ConsoleType::Snes:
  case ConsoleType::PcEngine:
    return 4.0f / 3.0f;
  case ConsoleType::Sms:
    return width == 256 ? 4.0f / 3.0f : static_cast<float>(width) / height;  // Game Gear: 160x144
  default:
    return static_cast<float>(width) / std::max(1u, height);
  }
}
}  // namespace

// -------------------------------------------------------------------------------------------------

RETRO_API unsigned retro_api_version(void)
{
  return RETRO_API_VERSION;
}

RETRO_API void retro_set_environment(retro_environment_t cb)
{
  g_environ = cb;
  unsigned version = 0;
  if (cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && version >= 2)
    cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &g_options);
  bool no_game = false;
  cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { g_video = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { g_audio_batch = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { g_input_poll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { g_input_state = cb; }

RETRO_API void retro_init(void)
{
  retro_log_callback log{};
  if (g_environ && g_environ(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log))
    g_log = log.log;
  const char* system = nullptr;
  if (g_environ && g_environ(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system) && system)
    g_system_dir = system;

  // Mesen keeps its saves (Saves\), firmware (Firmware\ for the FDS BIOS) and the game
  // database under its home folder.
  FolderUtilities::SetHomeFolder(g_system_dir + "\\Mesen");

  g_emu.reset(new Emulator());
  g_emu->SetExternalLoop(true);
  g_emu->Initialize(false);
  KeyManager::SetSettings(g_emu->GetSettings());
  KeyManager::RegisterKeyManager(&g_keys);
  MessageManager::RegisterMessageManager(&g_messages);
  g_emu->SetAudioVideoInitCallback(
      [] { return static_cast<IAudioDevice*>(g_audio_device = new FrontendAudio(g_emu.get())); },
      [] { return static_cast<IRenderingDevice*>(g_video_device = new FrontendVideo(g_emu.get())); });
}

RETRO_API void retro_deinit(void)
{
  if (g_emu)
  {
    g_emu->Stop(false, true, true);
    g_emu->Release();
    g_emu.reset();
  }
  MessageManager::UnregisterMessageManager(&g_messages);
  KeyManager::RegisterKeyManager(nullptr);
  g_video_device = nullptr;
  g_audio_device = nullptr;
}

RETRO_API void retro_get_system_info(struct retro_system_info* info)
{
  std::memset(info, 0, sizeof(*info));
  info->library_name = "Mesen";
  info->library_version = "2 (MesenCE)";
  info->valid_extensions = "nes|fds|unf|unif|pce|sgx|sms|gg|sg|ws|wsc|sfc|smc|gb|gbc|gba|zip|7z";
  info->need_fullpath = true;
  info->block_extract = true;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info* info)
{
  std::memset(info, 0, sizeof(*info));
  unsigned width = 256, height = 240;
  switch (g_console)
  {
  case ConsoleType::Nes: height = On("mesen_nes_overscan", true) ? 224 : 240; break;
  case ConsoleType::Sms: height = 192; break;
  case ConsoleType::Ws: width = 224; height = 144; break;
  case ConsoleType::Gameboy: width = 160; height = 144; break;
  case ConsoleType::Gba: width = 240; height = 160; break;
  case ConsoleType::PcEngine: height = 242; break;
  default: height = 224; break;
  }
  if (g_video_device && g_video_device->width)
  {
    width = g_video_device->width;
    height = g_video_device->height;
  }
  g_geometry_w = width;
  g_geometry_h = height;
  info->geometry.base_width = width;
  info->geometry.base_height = height;
  info->geometry.max_width = 1024;
  info->geometry.max_height = 1024;
  info->geometry.aspect_ratio = AspectFor(width, height);
  info->timing.fps = g_emu && g_emu->IsRunning() ? g_emu->GetFps() : 60.0;
  info->timing.sample_rate = 48000.0;
}

RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}

RETRO_API void retro_reset(void)
{
  if (g_emu && g_emu->IsRunning())
    g_emu->Reset();
}

RETRO_API void retro_run(void)
{
  if (!g_emu || !g_emu->IsRunning())
    return;

  bool updated = false;
  if (g_environ(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated)
    ApplySettings();

  g_input_poll();
  uint32_t pad = 0;
  for (unsigned id = 0; id < 20; ++id)
  {
    if (g_input_state(0, RETRO_DEVICE_JOYPAD, 0, id))
      pad |= 1u << id;
  }
  g_pad = pad;

  g_emu->RunSingleFrame();

  {
    std::lock_guard lock(g_video_device->mutex);
    if (g_video_device->fresh && !g_video_device->pixels.empty())
    {
      g_video_device->fresh = false;
      const unsigned width = g_video_device->width;
      const unsigned height = g_video_device->height;
      if (width != g_geometry_w || height != g_geometry_h)
      {
        g_geometry_w = width;
        g_geometry_h = height;
        retro_game_geometry geometry{width, height, 1024, 1024, AspectFor(width, height)};
        g_environ(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
      }
      g_video(g_video_device->pixels.data(), width, height, width * sizeof(uint32_t));
    }
    else
    {
      g_video(nullptr, g_geometry_w, g_geometry_h, 0);
    }
  }

  std::vector<int16_t> samples;
  {
    std::lock_guard lock(g_audio_device->mutex);
    samples.swap(g_audio_device->samples);
  }
  size_t offset = 0;
  while (offset < samples.size())
  {
    const size_t frames = (samples.size() - offset) / 2;
    const size_t sent = g_audio_batch(samples.data() + offset, frames);
    if (sent == 0)
      break;
    offset += sent * 2;
  }

  // Mesen writes battery saves when a game stops; this also keeps them current if the console
  // is turned off mid-game.
  if (++g_frames % 1800 == 0)
  {
    if (auto console = g_emu->GetConsole())
      console->SaveBattery();
  }
}

RETRO_API size_t retro_serialize_size(void)
{
  if (!g_emu || !g_emu->IsRunning())
    return 0;
  if (g_state_size == 0)
  {
    std::stringstream state;
    g_emu->Serialize(state, false, 0);
    // Room for the state to grow (a mapper switching banks, a bigger SRAM in use, ...).
    g_state_size = state.str().size() * 2 + 256 * 1024;
  }
  return g_state_size;
}

RETRO_API bool retro_serialize(void* data, size_t size)
{
  if (!g_emu || !g_emu->IsRunning())
    return false;
  std::stringstream state;
  g_emu->Serialize(state, false, 0);
  const std::string bytes = state.str();
  if (bytes.size() + 8 > size)
    return false;
  const uint64_t length = bytes.size();
  std::memcpy(data, &length, 8);
  std::memcpy(static_cast<uint8_t*>(data) + 8, bytes.data(), bytes.size());
  return true;
}

RETRO_API bool retro_unserialize(const void* data, size_t size)
{
  if (!g_emu || !g_emu->IsRunning() || size < 8)
    return false;
  uint64_t length = 0;
  std::memcpy(&length, data, 8);
  if (length > size - 8)
    return false;
  std::stringstream state(std::string(static_cast<const char*>(data) + 8, static_cast<size_t>(length)));
  return g_emu->Deserialize(state, SaveStateManager::FileFormatVersion, false, std::nullopt, false) ==
         DeserializeResult::Success;
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char*) {}

RETRO_API bool retro_load_game(const struct retro_game_info* game)
{
  if (!game || !game->path || !g_emu)
    return false;
  ApplySettings();
  if (!g_emu->LoadRom(VirtualFile(std::string(game->path)), VirtualFile()))
  {
    Log(RETRO_LOG_ERROR, "%s\n", std::string("Mesen could not load ") + game->path);
    return false;
  }
  g_console = g_emu->GetConsoleType();
  g_frames = 0;
  g_state_size = 0;
  ShowOptionsFor(g_console);
  retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
  g_environ(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);
  // One frame so the real picture size is known before the frontend asks for it.
  g_pad = 0;
  g_emu->RunSingleFrame();
  {
    std::lock_guard lock(g_audio_device->mutex);
    g_audio_device->samples.clear();
  }
  return true;
}

RETRO_API bool retro_load_game_special(unsigned, const struct retro_game_info*, size_t) { return false; }

RETRO_API void retro_unload_game(void)
{
  if (g_emu)
    g_emu->Stop(false, true, true);
}

RETRO_API unsigned retro_get_region(void)
{
  return g_emu && g_emu->IsRunning() && g_emu->GetRegion() == ConsoleRegion::Pal ? RETRO_REGION_PAL : RETRO_REGION_NTSC;
}

RETRO_API void* retro_get_memory_data(unsigned) { return nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned) { return 0; }
