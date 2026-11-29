// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// melonds_libretro.dll: melonDS (Nintendo DS) as a libretro core for FreeFlow's classic consoles
// frontend, with melonDS's Platform layer implemented on the C++ standard library.
//
// The DS has two screens and a touch screen; on a controller:
//  - the two screens are drawn one above the other, side by side, or one at a time;
//  - the right stick moves a cursor over the touch screen and the "Touch" button (RT by default)
//    presses it;
//  - "Swap screens" (left stick click by default) swaps them (or picks the one shown).
//
// melonDS's own FreeBIOS and generated firmware are used unless the user puts real dumps
// (bios7.bin, bios9.bin, firmware.bin) in the system folder's melonDS subfolder.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

#include "Args.h"
#include "GPU.h"
#include "GPU_Soft.h"
#include "NDS.h"
#include "NDSCart.h"
#include "Platform.h"
#include "SPI_Firmware.h"
#include "SPU.h"
#include "Savestate.h"
#include "libretro.h"

using namespace melonDS;

namespace
{
retro_environment_t g_environ = nullptr;
retro_video_refresh_t g_video = nullptr;
retro_audio_sample_batch_t g_audio_batch = nullptr;
retro_input_poll_t g_input_poll = nullptr;
retro_input_state_t g_input_state = nullptr;
retro_log_printf_t g_log = nullptr;

std::string g_system_dir;
std::string g_save_dir;
std::string g_save_path;
std::unique_ptr<NDS> g_nds;

std::vector<u8> g_save;
bool g_save_dirty = false;
std::mutex g_save_mutex;

std::vector<uint32_t> g_frame;
unsigned g_frame_w = 256, g_frame_h = 384;
float g_cursor_x = 128.0f, g_cursor_y = 96.0f;
int g_cursor_visible = 0;  // frames left to draw the cursor
bool g_swapped = false;
bool g_swap_was_down = false;
bool g_touching = false;
uint32_t g_frames = 0;

enum class Layout
{
  Vertical,
  Horizontal,
  Single,
};
Layout g_layout = Layout::Vertical;
float g_cursor_speed = 3.0f;
bool g_show_cursor = true;

std::wstring Widen(const std::string& text)
{
  if (text.empty())
    return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(size, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

bool ReadWhole(const std::string& path, std::vector<u8>* out)
{
  FILE* file = nullptr;
  if (_wfopen_s(&file, Widen(path).c_str(), L"rb") != 0 || !file)
    return false;
  _fseeki64(file, 0, SEEK_END);
  const long long size = _ftelli64(file);
  _fseeki64(file, 0, SEEK_SET);
  out->resize(size > 0 ? static_cast<size_t>(size) : 0);
  const size_t read = out->empty() ? 0 : fread(out->data(), 1, out->size(), file);
  fclose(file);
  return read == out->size();
}

void WriteWhole(const std::string& path, const u8* data, size_t size)
{
  const std::string temp = path + ".tmp";
  FILE* file = nullptr;
  if (_wfopen_s(&file, Widen(temp).c_str(), L"wb") != 0 || !file)
    return;
  const bool ok = fwrite(data, 1, size, file) == size;
  fclose(file);
  if (ok)
    MoveFileExW(Widen(temp).c_str(), Widen(path).c_str(), MOVEFILE_REPLACE_EXISTING);
}

void FlushSave()
{
  std::vector<u8> copy;
  {
    std::lock_guard lock(g_save_mutex);
    if (!g_save_dirty || g_save.empty() || g_save_path.empty())
      return;
    copy = g_save;
    g_save_dirty = false;
  }
  WriteWhole(g_save_path, copy.data(), copy.size());
}

// ---------------------------------------------------------------------------------------------
// Options

retro_core_option_v2_category g_categories[] = {
    {"screens", "Screens", nullptr},
    {"touch", "Touch screen", nullptr},
    {"system", "System", nullptr},
    {nullptr, nullptr, nullptr},
};

retro_core_option_v2_definition g_definitions[] = {
    {"melonds_layout", "Screen layout", nullptr, nullptr, nullptr, "screens",
     {{"vertical", "Top and bottom"}, {"horizontal", "Side by side"}, {"single", "One at a time (Swap screens picks)"}, {nullptr, nullptr}},
     "vertical"},
    {"melonds_swap", "Start with the screens swapped", nullptr, nullptr, nullptr, "screens",
     {{"disabled", nullptr}, {"enabled", nullptr}, {nullptr, nullptr}}, "disabled"},
    {"melonds_cursor_speed", "Cursor speed (right stick)", nullptr, nullptr, nullptr, "touch",
     {{"slow", "Slow"}, {"normal", "Normal"}, {"fast", "Fast"}, {nullptr, nullptr}}, "normal"},
    {"melonds_show_cursor", "Show the cursor", nullptr, nullptr, nullptr, "touch",
     {{"enabled", nullptr}, {"disabled", nullptr}, {nullptr, nullptr}}, "enabled"},
    {"melonds_threaded", "Render 3D on its own thread (faster)", nullptr, nullptr, nullptr, "system",
     {{"enabled", nullptr}, {"disabled", nullptr}, {nullptr, nullptr}}, "enabled"},
    {"melonds_interpolation", "Audio interpolation", nullptr, nullptr, nullptr, "system",
     {{"none", "None (like the real DS)"}, {"linear", "Linear"}, {"cosine", "Cosine"}, {"cubic", "Cubic"}, {nullptr, nullptr}}, "none"},
    {"melonds_bios", "BIOS and firmware", nullptr, nullptr, nullptr, "system",
     {{"auto", "Your dumps if present, otherwise built-in"}, {"builtin", "Always built-in (FreeBIOS)"}, {nullptr, nullptr}}, "auto"},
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

void ReadOptions(bool at_start)
{
  const std::string layout = Var("melonds_layout", "vertical");
  g_layout = layout == "horizontal" ? Layout::Horizontal : layout == "single" ? Layout::Single : Layout::Vertical;
  if (at_start)
    g_swapped = Var("melonds_swap", "disabled") == "enabled";
  const std::string speed = Var("melonds_cursor_speed", "normal");
  g_cursor_speed = speed == "slow" ? 1.6f : speed == "fast" ? 5.0f : 3.0f;
  g_show_cursor = Var("melonds_show_cursor", "enabled") == "enabled";
  if (g_nds)
  {
    RendererSettings settings{};
    settings.ScaleFactor = 1;
    settings.Threaded = Var("melonds_threaded", "enabled") == "enabled";
    g_nds->GetRenderer().SetRenderSettings(settings);
    const std::string interpolation = Var("melonds_interpolation", "none");
    g_nds->SPU.SetInterpolation(interpolation == "linear" ? AudioInterpolation::Linear :
                                interpolation == "cosine" ? AudioInterpolation::Cosine :
                                interpolation == "cubic"  ? AudioInterpolation::Cubic :
                                                            AudioInterpolation::None);
  }
}

void FrameSize(unsigned* width, unsigned* height)
{
  switch (g_layout)
  {
  case Layout::Horizontal: *width = 512; *height = 192; break;
  case Layout::Single: *width = 256; *height = 192; break;
  default: *width = 256; *height = 384; break;
  }
}

void SendGeometry()
{
  unsigned width = 0, height = 0;
  FrameSize(&width, &height);
  if (width == g_frame_w && height == g_frame_h)
    return;
  g_frame_w = width;
  g_frame_h = height;
  retro_game_geometry geometry{width, height, 512, 384, static_cast<float>(width) / height};
  g_environ(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
}

void DrawCursor(uint32_t* frame, unsigned pitch, int origin_x, int origin_y)
{
  const int cx = origin_x + static_cast<int>(g_cursor_x);
  const int cy = origin_y + static_cast<int>(g_cursor_y);
  const uint32_t ring = g_touching ? 0xFFE5202Eu : 0xFFFFFFFFu;
  for (int dy = -4; dy <= 4; ++dy)
  {
    for (int dx = -4; dx <= 4; ++dx)
    {
      const int distance = dx * dx + dy * dy;
      const bool on_ring = distance >= 7 && distance <= 16;
      const bool on_edge = distance > 16 && distance <= 22;
      const bool dot = distance <= 1;
      if (!on_ring && !on_edge && !dot)
        continue;
      const int x = cx + dx, y = cy + dy;
      if (x < origin_x || x >= origin_x + 256 || y < origin_y || y >= origin_y + 192)
        continue;
      frame[y * pitch + x] = on_edge ? 0xFF000000u : ring;
    }
  }
}

void ComposeFrame()
{
  void* top = nullptr;
  void* bottom = nullptr;
  if (!g_nds->GPU.GetFramebuffers(&top, &bottom) || !top || !bottom)
  {
    g_video(nullptr, g_frame_w, g_frame_h, 0);
    return;
  }
  const uint32_t* first = static_cast<const uint32_t*>(g_swapped ? bottom : top);
  const uint32_t* second = static_cast<const uint32_t*>(g_swapped ? top : bottom);
  unsigned width = 0, height = 0;
  FrameSize(&width, &height);
  g_frame.resize(static_cast<size_t>(width) * height);
  // Where the touch screen (the DS bottom screen) ended up, for the cursor.
  int touch_x = 0, touch_y = 0;
  bool touch_shown = true;
  const auto blit = [&](const uint32_t* source, int x0, int y0) {
    for (int y = 0; y < 192; ++y)
      std::memcpy(&g_frame[(y0 + y) * width + x0], source + y * 256, 256 * 4);
  };
  switch (g_layout)
  {
  case Layout::Horizontal:
    blit(first, 0, 0);
    blit(second, 256, 0);
    touch_x = g_swapped ? 0 : 256;
    break;
  case Layout::Single:
    blit(first, 0, 0);
    touch_shown = g_swapped;  // the bottom screen is "first" when swapped
    break;
  default:
    blit(first, 0, 0);
    blit(second, 0, 192);
    touch_y = g_swapped ? 0 : 192;
    break;
  }
  if (g_show_cursor && touch_shown && (g_cursor_visible > 0 || g_touching))
    DrawCursor(g_frame.data(), width, touch_x, touch_y);
  g_video(g_frame.data(), width, height, width * 4);
}

std::string Join(const std::string& folder, const char* name)
{
  return folder + "\\" + name;
}
}  // namespace

// -------------------------------------------------------------------------------------------------
// melonDS Platform layer

namespace melonDS::Platform
{
struct FileHandle
{
  FILE* file;
};

struct Thread
{
  std::thread thread;
};

struct Semaphore
{
  std::mutex mutex;
  std::condition_variable cv;
  int count = 0;
};

struct Mutex
{
  std::recursive_mutex mutex;
};

void SignalStop(StopReason reason, void*)
{
  if (g_log)
    g_log(RETRO_LOG_WARN, "melonDS stopped the console (reason %d)\n", static_cast<int>(reason));
}

std::string GetLocalFilePath(const std::string& filename)
{
  return Join(g_system_dir + "\\melonDS", filename.c_str());
}

FileHandle* OpenFile(const std::string& path, FileMode mode)
{
  if ((mode & FileMode::ReadWrite) == FileMode::None)
    return nullptr;
  const bool exists = GetFileAttributesW(Widen(path).c_str()) != INVALID_FILE_ATTRIBUTES;
  if ((mode & FileMode::NoCreate) && !exists)
    return nullptr;
  std::wstring flags;
  if (mode & FileMode::Append)
    flags = (mode & FileMode::Read) ? L"a+" : L"a";
  else if ((mode & FileMode::Write) && (mode & FileMode::Preserve) && exists)
    flags = L"r+";
  else if (mode & FileMode::Write)
    flags = (mode & FileMode::Read) ? L"w+" : L"w";
  else
    flags = L"r";
  flags += (mode & FileMode::Text) ? L"t" : L"b";
  FILE* file = nullptr;
  if (_wfopen_s(&file, Widen(path).c_str(), flags.c_str()) != 0 || !file)
    return nullptr;
  return new FileHandle{file};
}

FileHandle* OpenLocalFile(const std::string& path, FileMode mode)
{
  return OpenFile(GetLocalFilePath(path), mode);
}

bool FileExists(const std::string& name)
{
  return GetFileAttributesW(Widen(name).c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool LocalFileExists(const std::string& name)
{
  return FileExists(GetLocalFilePath(name));
}

bool CheckFileWritable(const std::string& filepath)
{
  FileHandle* file = OpenFile(filepath, FileMode::Append);
  if (!file)
    return false;
  CloseFile(file);
  return true;
}

bool CheckLocalFileWritable(const std::string& filepath)
{
  return CheckFileWritable(GetLocalFilePath(filepath));
}

bool CloseFile(FileHandle* file)
{
  if (!file)
    return false;
  const bool ok = fclose(file->file) == 0;
  delete file;
  return ok;
}

bool IsEndOfFile(FileHandle* file) { return feof(file->file) != 0; }
bool FileReadLine(char* str, int count, FileHandle* file) { return fgets(str, count, file->file) != nullptr; }
u64 FilePosition(FileHandle* file) { return static_cast<u64>(_ftelli64(file->file)); }

bool FileSeek(FileHandle* file, s64 offset, FileSeekOrigin origin)
{
  const int whence = origin == FileSeekOrigin::Start ? SEEK_SET : origin == FileSeekOrigin::Current ? SEEK_CUR : SEEK_END;
  return _fseeki64(file->file, offset, whence) == 0;
}

void FileRewind(FileHandle* file) { rewind(file->file); }
u64 FileRead(void* data, u64 size, u64 count, FileHandle* file) { return fread(data, size, count, file->file); }
bool FileFlush(FileHandle* file) { return fflush(file->file) == 0; }
u64 FileWrite(const void* data, u64 size, u64 count, FileHandle* file) { return fwrite(data, size, count, file->file); }

u64 FileWriteFormatted(FileHandle* file, const char* fmt, ...)
{
  va_list args;
  va_start(args, fmt);
  const int written = vfprintf(file->file, fmt, args);
  va_end(args);
  return written < 0 ? 0 : static_cast<u64>(written);
}

u64 FileLength(FileHandle* file)
{
  const long long at = _ftelli64(file->file);
  _fseeki64(file->file, 0, SEEK_END);
  const long long length = _ftelli64(file->file);
  _fseeki64(file->file, at, SEEK_SET);
  return length < 0 ? 0 : static_cast<u64>(length);
}

void Log(LogLevel level, const char* fmt, ...)
{
  if (!g_log || level == LogLevel::Debug)
    return;
  char buffer[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  g_log(level == LogLevel::Error ? RETRO_LOG_ERROR : level == LogLevel::Warn ? RETRO_LOG_WARN : RETRO_LOG_INFO, "%s", buffer);
}

Thread* Thread_Create(std::function<void()> func)
{
  return new Thread{std::thread(std::move(func))};
}

void Thread_Free(Thread* thread)
{
  if (!thread)
    return;
  if (thread->thread.joinable())
    thread->thread.detach();
  delete thread;
}

void Thread_Wait(Thread* thread)
{
  if (thread && thread->thread.joinable())
    thread->thread.join();
}

Semaphore* Semaphore_Create() { return new Semaphore(); }
void Semaphore_Free(Semaphore* sema) { delete sema; }

void Semaphore_Reset(Semaphore* sema)
{
  std::lock_guard lock(sema->mutex);
  sema->count = 0;
}

void Semaphore_Wait(Semaphore* sema)
{
  std::unique_lock lock(sema->mutex);
  sema->cv.wait(lock, [sema] { return sema->count > 0; });
  --sema->count;
}

bool Semaphore_TryWait(Semaphore* sema, int timeout_ms)
{
  std::unique_lock lock(sema->mutex);
  if (timeout_ms <= 0)
  {
    if (sema->count <= 0)
      return false;
  }
  else if (!sema->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [sema] { return sema->count > 0; }))
  {
    return false;
  }
  --sema->count;
  return true;
}

void Semaphore_Post(Semaphore* sema, int count)
{
  {
    std::lock_guard lock(sema->mutex);
    sema->count += count;
  }
  sema->cv.notify_all();
}

Mutex* Mutex_Create() { return new Mutex(); }
void Mutex_Free(Mutex* mutex) { delete mutex; }
void Mutex_Lock(Mutex* mutex) { mutex->mutex.lock(); }
void Mutex_Unlock(Mutex* mutex) { mutex->mutex.unlock(); }
bool Mutex_TryLock(Mutex* mutex) { return mutex->mutex.try_lock(); }

void Sleep(u64 usecs) { std::this_thread::sleep_for(std::chrono::microseconds(usecs)); }

u64 GetMSCount()
{
  return static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now().time_since_epoch()).count());
}

u64 GetUSCount()
{
  return static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                              std::chrono::steady_clock::now().time_since_epoch()).count());
}

void WriteNDSSave(const u8* savedata, u32 savelen, u32, u32, void*)
{
  std::lock_guard lock(g_save_mutex);
  g_save.assign(savedata, savedata + savelen);
  g_save_dirty = true;
}

void WriteGBASave(const u8*, u32, u32, u32, void*) {}
void WriteFirmware(const Firmware&, u32, u32, void*) {}
void WriteDateTime(int, int, int, int, int, int, void*) {}

void MP_Begin(void*) {}
void MP_End(void*) {}
int MP_SendPacket(u8*, int, u64, void*) { return 0; }
int MP_RecvPacket(u8*, u64*, void*) { return 0; }
int MP_SendCmd(u8*, int, u64, void*) { return 0; }
int MP_SendReply(u8*, int, u64, u16, void*) { return 0; }
int MP_SendAck(u8*, int, u64, void*) { return 0; }
int MP_RecvHostPacket(u8*, u64*, void*) { return 0; }
u16 MP_RecvReplies(u8*, u64, u16, void*) { return 0; }
int Net_SendPacket(u8*, int, void*) { return 0; }
int Net_RecvPacket(u8*, void*) { return 0; }

void Camera_Start(int, void*) {}
void Camera_Stop(int, void*) {}
void Camera_CaptureFrame(int, u32* frame, int width, int height, bool, void*)
{
  std::memset(frame, 0, static_cast<size_t>(width) * height * 4);
}

void Mic_Start(void*) {}
void Mic_Stop(void*) {}
int Mic_ReadInput(s16*, int, void*) { return 0; }

AACDecoder* AAC_Init() { return nullptr; }
void AAC_DeInit(AACDecoder*) {}
bool AAC_Configure(AACDecoder*, int, int) { return false; }
bool AAC_DecodeFrame(AACDecoder*, const void*, int, void*, int) { return false; }

bool Addon_KeyDown(KeyType, void*) { return false; }
void Addon_RumbleStart(u32, void*) {}
void Addon_RumbleStop(void*) {}
float Addon_MotionQuery(MotionQueryType type, void*)
{
  return type == MotionAccelerationZ ? 9.80665f : 0.0f;
}

DynamicLibrary* DynamicLibrary_Load(const char*) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary*) {}
void* DynamicLibrary_LoadFunction(DynamicLibrary*, const char*) { return nullptr; }
}  // namespace melonDS::Platform

// -------------------------------------------------------------------------------------------------
// libretro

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
  const char* folder = nullptr;
  if (g_environ(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &folder) && folder)
    g_system_dir = folder;
  folder = nullptr;
  if (g_environ(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &folder) && folder)
    g_save_dir = folder;
  CreateDirectoryW(Widen(g_system_dir + "\\melonDS").c_str(), nullptr);
}

RETRO_API void retro_deinit(void)
{
  FlushSave();
  g_nds.reset();
}

RETRO_API void retro_get_system_info(struct retro_system_info* info)
{
  std::memset(info, 0, sizeof(*info));
  info->library_name = "melonDS";
  info->library_version = "1.1";
  info->valid_extensions = "nds|dsi";
  info->need_fullpath = false;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info* info)
{
  std::memset(info, 0, sizeof(*info));
  unsigned width = 0, height = 0;
  FrameSize(&width, &height);
  g_frame_w = width;
  g_frame_h = height;
  info->geometry.base_width = width;
  info->geometry.base_height = height;
  info->geometry.max_width = 512;
  info->geometry.max_height = 384;
  info->geometry.aspect_ratio = static_cast<float>(width) / height;
  // 33.513982 MHz / (263 lines * 355 dots * 6 cycles)
  info->timing.fps = 33513982.0 / 560190.0;
  info->timing.sample_rate = 48000.0;
}

RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}

RETRO_API void retro_reset(void)
{
  if (!g_nds)
    return;
  g_nds->Reset();
  if (g_nds->NeedsDirectBoot())
    g_nds->SetupDirectBoot("game.nds");
  g_nds->Start();
}

RETRO_API void retro_run(void)
{
  if (!g_nds)
    return;
  bool updated = false;
  if (g_environ(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated)
  {
    ReadOptions(false);
    SendGeometry();
  }

  g_input_poll();
  const auto pressed = [](unsigned id) { return g_input_state(0, RETRO_DEVICE_JOYPAD, 0, id) != 0; };
  // DS key order (active low): A B Select Start Right Left Up Down R L X Y.
  static const unsigned kKeys[12] = {
      RETRO_DEVICE_ID_JOYPAD_A,     RETRO_DEVICE_ID_JOYPAD_B,    RETRO_DEVICE_ID_JOYPAD_SELECT,
      RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_LEFT,
      RETRO_DEVICE_ID_JOYPAD_UP,    RETRO_DEVICE_ID_JOYPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_R,
      RETRO_DEVICE_ID_JOYPAD_L,     RETRO_DEVICE_ID_JOYPAD_X,    RETRO_DEVICE_ID_JOYPAD_Y};
  u32 mask = 0xFFF;
  for (int i = 0; i < 12; ++i)
  {
    if (pressed(kKeys[i]))
      mask &= ~(1u << i);
  }
  g_nds->SetKeyMask(mask);

  // Swap screens on the press, not while held.
  const bool swap = pressed(RETRO_DEVICE_ID_JOYPAD_L3);
  if (swap && !g_swap_was_down)
    g_swapped = !g_swapped;
  g_swap_was_down = swap;

  // The right stick moves the touch cursor; the Touch button presses it.
  const float sx = g_input_state(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X) / 32767.0f;
  const float sy = g_input_state(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y) / 32767.0f;
  const auto curve = [](float v) {
    const float dead = 0.18f;
    if (std::fabs(v) < dead)
      return 0.0f;
    const float n = (std::fabs(v) - dead) / (1.0f - dead);
    return (v < 0 ? -1.0f : 1.0f) * n * n;
  };
  const float mx = curve(sx), my = curve(sy);
  if (mx != 0.0f || my != 0.0f)
  {
    g_cursor_x = std::clamp(g_cursor_x + mx * g_cursor_speed * 2.0f, 0.0f, 255.0f);
    g_cursor_y = std::clamp(g_cursor_y + my * g_cursor_speed * 2.0f, 0.0f, 191.0f);
    g_cursor_visible = 120;
  }
  else if (g_cursor_visible > 0)
  {
    --g_cursor_visible;
  }
  g_touching = pressed(RETRO_DEVICE_ID_JOYPAD_R3);
  if (g_touching)
    g_nds->TouchScreen(static_cast<u16>(g_cursor_x), static_cast<u16>(g_cursor_y));
  else
    g_nds->ReleaseScreen();

  g_nds->RunFrame();
  ComposeFrame();

  int16_t samples[2048 * 2];
  int frames = 0;
  while ((frames = g_nds->SPU.ReadOutput(samples, 2048)) > 0)
  {
    g_audio_batch(samples, static_cast<size_t>(frames));
    if (frames < 2048)
      break;
  }

  if (++g_frames % 120 == 0)
    FlushSave();
}

RETRO_API size_t retro_serialize_size(void)
{
  if (!g_nds)
    return 0;
  Savestate state;
  g_nds->DoSavestate(&state);
  return state.Error ? 0 : static_cast<size_t>(state.Length()) + 1024 * 1024;
}

RETRO_API bool retro_serialize(void* data, size_t size)
{
  if (!g_nds)
    return false;
  Savestate state;
  g_nds->DoSavestate(&state);
  if (state.Error || state.Length() + 8 > size)
    return false;
  const uint64_t length = state.Length();
  std::memcpy(data, &length, 8);
  std::memcpy(static_cast<u8*>(data) + 8, state.Buffer(), state.Length());
  return true;
}

RETRO_API bool retro_unserialize(const void* data, size_t size)
{
  if (!g_nds || size < 8)
    return false;
  uint64_t length = 0;
  std::memcpy(&length, data, 8);
  if (length > size - 8)
    return false;
  std::vector<u8> copy(static_cast<const u8*>(data) + 8, static_cast<const u8*>(data) + 8 + length);
  Savestate state(copy.data(), static_cast<u32>(copy.size()), false);
  return !state.Error && g_nds->DoSavestate(&state) && !state.Error;
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char*) {}

RETRO_API bool retro_load_game(const struct retro_game_info* game)
{
  if (!game || !game->data || game->size == 0)
    return false;

  retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
  if (!g_environ(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format))
    return false;

  NDSArgs args{};
  args.JIT = std::nullopt;
  args.OutputSampleRate = 48000.0;
  args.Interpolation = AudioInterpolation::None;
  args.Renderer = nullptr;

  // Real BIOS and firmware dumps when the user has supplied all three.
  if (Var("melonds_bios", "auto") == "auto")
  {
    const std::string folder = g_system_dir + "\\melonDS";
    std::vector<u8> bios7, bios9, firmware;
    if (ReadWhole(Join(folder, "bios7.bin"), &bios7) && bios7.size() == ARM7BIOSSize &&
        ReadWhole(Join(folder, "bios9.bin"), &bios9) && bios9.size() == ARM9BIOSSize &&
        ReadWhole(Join(folder, "firmware.bin"), &firmware) && firmware.size() >= 0x20000)
    {
      args.ARM7BIOS = std::make_unique<ARM7BIOSImage>();
      std::memcpy(args.ARM7BIOS->data(), bios7.data(), ARM7BIOSSize);
      args.ARM9BIOS = std::make_unique<ARM9BIOSImage>();
      std::memcpy(args.ARM9BIOS->data(), bios9.data(), ARM9BIOSSize);
      args.Firmware = Firmware(firmware.data(), static_cast<u32>(firmware.size()));
      if (g_log)
        g_log(RETRO_LOG_INFO, "using the BIOS and firmware dumps in %s\n", folder.c_str());
    }
  }

  g_nds = std::make_unique<NDS>(std::move(args), nullptr);
  g_nds->SetRenderer(std::make_unique<SoftRenderer>(*g_nds));
  ReadOptions(true);
  g_nds->Reset();

  // The game's save, next to the frontend's other saves.
  std::string stem = game->path ? game->path : "game";
  const size_t slash = stem.find_last_of("\\/");
  if (slash != std::string::npos)
    stem = stem.substr(slash + 1);
  const size_t dot = stem.find_last_of('.');
  if (dot != std::string::npos)
    stem.resize(dot);
  g_save_path = g_save_dir.empty() ? std::string() : Join(g_save_dir, (stem + ".sav").c_str());
  std::vector<u8> save;
  NDSCart::NDSCartArgs cart_args{};
  if (!g_save_path.empty() && ReadWhole(g_save_path, &save) && !save.empty())
  {
    cart_args.SRAM = std::make_unique<u8[]>(save.size());
    std::memcpy(cart_args.SRAM.get(), save.data(), save.size());
    cart_args.SRAMLength = static_cast<u32>(save.size());
  }
  {
    std::lock_guard lock(g_save_mutex);
    g_save = save;
    g_save_dirty = false;
  }

  auto cart = NDSCart::ParseROM(static_cast<const u8*>(game->data), static_cast<u32>(game->size), nullptr,
                                std::move(cart_args));
  if (!cart)
  {
    if (g_log)
      g_log(RETRO_LOG_ERROR, "melonDS could not read this DS game\n");
    g_nds.reset();
    return false;
  }
  g_nds->SetNDSCart(std::move(cart));
  g_nds->Reset();
  if (g_nds->NeedsDirectBoot())
    g_nds->SetupDirectBoot(stem + ".nds");

  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_s(&local, &now);
  g_nds->RTC.SetDateTime(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);

  g_nds->Start();
  g_frames = 0;
  g_cursor_x = 128.0f;
  g_cursor_y = 96.0f;
  g_swap_was_down = false;
  unsigned width = 0, height = 0;
  FrameSize(&width, &height);
  g_frame_w = width;
  g_frame_h = height;
  return true;
}

RETRO_API bool retro_load_game_special(unsigned, const struct retro_game_info*, size_t) { return false; }

RETRO_API void retro_unload_game(void)
{
  FlushSave();
  if (g_nds)
    g_nds->Stop();
  g_nds.reset();
}

RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void* retro_get_memory_data(unsigned) { return nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned) { return 0; }
