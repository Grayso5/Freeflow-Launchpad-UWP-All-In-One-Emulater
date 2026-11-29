// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// ff_core_n64.dll: Nintendo 64 for FreeFlow Launchpad, built on Project64.
//
// Project64's core runs its own emulation thread and talks to four plugins (video, audio,
// controller, RSP) through the Project64 plugin interface. The plugins are FreeFlow's own DLLs in
// the "n64" folder next to this one: the video plugin is Project64-video (OpenGL, over mesa-uwp
// on Xbox), the audio plugin plays the AI through XAudio2, the controller plugin gets the Xbox pad
// from this file, and the RSP plugin wraps Project64's RSP core.

#define FF_CORE_BUILD
#include "ff_core.h"

#include <Project64-core/stdafx.h>

#include <Common/path.h>
#include <Common/Util.h>
#include <Project64-core/AppInit.h>
#include <Project64-core/N64System/N64Rom.h>
#include <Project64-core/N64System/N64System.h>
#include <Project64-core/N64System/SystemGlobals.h>
#include <Project64-core/Plugins/Plugin.h>
#include <Project64-core/Settings.h>
#include <Project64-core/Settings/GameSettings.h>
#include <Project64-plugin-spec/Input.h>
#include <Project64-video/SettingsID.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iterator>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// AppInit asks whether another copy of the app is running (desktop only); on a console there never is.
bool pjutil::TerminatedExistingExe() { return false; }

namespace
{
std::wstring Widen(const std::string & text)
{
    if (text.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), &out[0], size);
    return out;
}

std::string Narrow(const std::wstring & text)
{
    if (text.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), &out[0], size, nullptr, nullptr);
    return out;
}

std::string ModuleDirectory()
{
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&ModuleDirectory), &self);
    wchar_t buffer[MAX_PATH * 2] = {};
    GetModuleFileNameW(self, buffer, (DWORD)(sizeof(buffer) / sizeof(buffer[0])));
    std::wstring path = buffer;
    const size_t slash = path.find_last_of(L'\\');
    if (slash != std::wstring::npos)
        path.resize(slash);
    return Narrow(path);
}

void MakeDirectories(const std::string & path)
{
    const std::wstring wide = Widen(path);
    for (size_t at = wide.find(L'\\', 3); at != std::wstring::npos; at = wide.find(L'\\', at + 1))
        CreateDirectoryW(wide.substr(0, at).c_str(), nullptr);
    CreateDirectoryW(wide.c_str(), nullptr);
}

bool FileExists(const std::string & path)
{
    const DWORD a = GetFileAttributesW(Widen(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// Copies a folder tree, skipping files that already exist (the user's own config wins).
void CopyTree(const std::string & from, const std::string & to)
{
    MakeDirectories(to);
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileExW(Widen(from + "\\*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        const std::string name = Narrow(data.cFileName);
        if (name == "." || name == "..")
            continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            CopyTree(from + "\\" + name, to + "\\" + name);
        else if (!FileExists(to + "\\" + name))
            CopyFile2(Widen(from + "\\" + name).c_str(), Widen(to + "\\" + name).c_str(), nullptr);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

// ---------------------------------------------------------------------------------------------
// Controller tokens (see ff_core.h)

bool TokenHeld(const ff_input & in, const std::string & token)
{
    constexpr float kStick = 0.5f;
    struct Bit
    {
        const char * token;
        unsigned bit;
    };
    static const Bit bits[] = {{"A", FF_BUTTON_A}, {"B", FF_BUTTON_B}, {"X", FF_BUTTON_X}, {"Y", FF_BUTTON_Y},
                               {"LB", FF_BUTTON_LEFT_SHOULDER}, {"RB", FF_BUTTON_RIGHT_SHOULDER},
                               {"LS", FF_BUTTON_LEFT_STICK}, {"RS", FF_BUTTON_RIGHT_STICK}, {"VIEW", FF_BUTTON_BACK},
                               {"MENU", FF_BUTTON_START}, {"DPAD_UP", FF_BUTTON_DPAD_UP}, {"DPAD_DOWN", FF_BUTTON_DPAD_DOWN},
                               {"DPAD_LEFT", FF_BUTTON_DPAD_LEFT}, {"DPAD_RIGHT", FF_BUTTON_DPAD_RIGHT}};
    for (const Bit & e : bits)
        if (token == e.token)
            return (in.buttons & e.bit) != 0;
    if (token == "LT") return in.left_trigger > kStick;
    if (token == "RT") return in.right_trigger > kStick;
    if (token == "LS_UP") return in.left_y > kStick;
    if (token == "LS_DOWN") return in.left_y < -kStick;
    if (token == "LS_LEFT") return in.left_x < -kStick;
    if (token == "LS_RIGHT") return in.left_x > kStick;
    if (token == "RS_UP") return in.right_y > kStick;
    if (token == "RS_DOWN") return in.right_y < -kStick;
    if (token == "RS_LEFT") return in.right_x < -kStick;
    if (token == "RS_RIGHT") return in.right_x > kStick;
    return false;
}

struct PadButton
{
    const char * id;
    const char * label;
    const char * token;  // default Xbox control
    unsigned mask;       // bit in N64 BUTTONS
};

// BUTTONS bit order: R_DPAD L_DPAD D_DPAD U_DPAD START Z B A | R_C L_C D_C U_C R L
constexpr PadButton kButtons[] = {
    {"a", "A", "A", 1u << 7},        {"b", "B", "X", 1u << 6},          {"z", "Z", "LT", 1u << 5},
    {"start", "Start", "MENU", 1u << 4}, {"l", "L", "LB", 1u << 13},     {"r", "R", "RB", 1u << 12},
    {"du", "D-Pad Up", "DPAD_UP", 1u << 3},     {"dd", "D-Pad Down", "DPAD_DOWN", 1u << 2},
    {"dl", "D-Pad Left", "DPAD_LEFT", 1u << 1}, {"dr", "D-Pad Right", "DPAD_RIGHT", 1u},
    {"cu", "C-Up", "RS_UP", 1u << 11},          {"cd", "C-Down", "RS_DOWN", 1u << 10},
    {"cl", "C-Left", "RS_LEFT", 1u << 9},       {"cr", "C-Right", "RS_RIGHT", 1u << 8},
};

// ---------------------------------------------------------------------------------------------
// Plugin extension entry points (called through GetProcAddress)

struct Plugins
{
    HMODULE video = nullptr;
    HMODULE audio = nullptr;
    HMODULE input = nullptr;
    int (*pre_create_context)(int, int) = nullptr;
    void (*set_pad)(uint16_t, int, int) = nullptr;
    void (*set_volume)(float) = nullptr;
    void (*set_sync)(int) = nullptr;
    void (*audio_stats)(uint64_t *, float *, uint32_t *) = nullptr;
};
}  // namespace

// -------------------------------------------------------------------------------------------------

struct ff_core;
static ff_core * g_core = nullptr;

class FFNotify;

struct ff_core
{
    std::atomic<int> state{FF_STATE_IDLE};
    std::string error;
    std::string base_dir;      // Project64's home: Config, Save, Logs ...
    std::string user_dir;
    std::string plugin_dir;
    std::string font_path;
    bool initialized = false;
    bool app_ready = false;
    int surface_w = 1920, surface_h = 1080;

    std::mutex events_mutex;
    std::deque<ff_event> events;

    std::mutex settings_mutex;
    std::map<std::string, std::string> store;

    Plugins plugins;
    std::atomic<bool> running{false};
    std::atomic<bool> menu_visible{false};
    std::string game_path;

    void Push(int type, const std::string & text)
    {
        ff_event e{};
        e.type = type;
        strncpy_s(e.text, text.c_str(), _TRUNCATE);
        std::lock_guard<std::mutex> lock(events_mutex);
        if (events.size() < 1024)
            events.push_back(e);
    }
    void Log(const char * format, ...)
    {
        char buffer[512];
        va_list args;
        va_start(args, format);
        vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        Push(FF_EVENT_LOG, buffer);
    }
    std::string IniPath() const { return user_dir + "\\n64.ini"; }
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
        std::string text = "# FreeFlow Launchpad Nintendo 64 settings\n";
        for (const auto & kv : store)
            text += kv.first + "=" + kv.second + "\n";
        std::ofstream file(Widen(IniPath()), std::ios::binary | std::ios::trunc);
        file.write(text.data(), (std::streamsize)text.size());
    }
    std::string Get(const std::string & key, const std::string & fallback) const
    {
        const auto it = store.find(key);
        return it == store.end() ? fallback : it->second;
    }
};

namespace
{
// Project64 reports through this; messages become launcher log lines, fatal ones end the game.
class FFNotify final : public CNotification
{
public:
    void DisplayError(const char * Message) const override { Report("error", Message); }
    void DisplayError(LanguageStringID id) const override { Report("error", Lang(id).c_str()); }
    void FatalError(const char * Message) const override
    {
        Report("fatal", Message);
        if (g_core)
            g_core->Push(FF_EVENT_ERROR, Message ? Message : "The N64 core stopped");
    }
    void FatalError(LanguageStringID) const override
    {
        if (g_core)
            g_core->Push(FF_EVENT_ERROR, "The N64 core stopped");
    }
    void DisplayWarning(const char * Message) const override { Report("warning", Message); }
    void DisplayWarning(LanguageStringID id) const override { Report("warning", Lang(id).c_str()); }
    void DisplayMessage(int, const char * Message) const override { Report("info", Message); }
    void DisplayMessage(int, LanguageStringID id) const override { Report("info", Lang(id).c_str()); }
    void DisplayMessage2(const char * Message) const override { Report("info", Message); }
    bool AskYesNoQuestion(const char * Question) const override
    {
        Report("question", Question);
        return false;
    }
    void BreakPoint(const char * FileName, int32_t LineNumber) override
    {
        if (g_core)
            g_core->Log("n64: breakpoint %s:%d", FileName ? FileName : "?", LineNumber);
    }
    void AppInitDone(void) override {}
    bool ProcessGuiMessages(void) const override { return true; }
    void ChangeFullScreen(void) const override {}

private:
    static std::string Lang(LanguageStringID id) { return g_Lang ? g_Lang->GetString(id) : std::string("(language string)"); }
    static void Report(const char * kind, const char * message)
    {
        if (g_core && message)
            g_core->Log("n64 %s: %s", kind, message);
    }
};

// Project64 asks the "window" for a handle to hand its plugins. The CoreWindow is owned by the launcher
// and mesa finds it by itself, so there is nothing real to give.
class FFRenderWindow final : public RenderWindow
{
public:
    bool ResetPluginsInUiThread(CPlugins * plugins, CN64System * System) override
    {
        // The launcher thread is not pumping this window; do the work on the calling thread.
        plugins->Reset(System);
        return true;
    }
    void * GetWindowHandle(void) const override { return nullptr; }
    void * GetStatusBar(void) const override { return nullptr; }
    void * GetModuleInstance(void) const override { return nullptr; }
};

FFNotify g_notify;
FFRenderWindow g_window;

void SetSetting(SettingID id, const std::string & value)
{
    g_Settings->SaveString(id, value.c_str());
}

template <typename T>
T LoadProc(HMODULE module, const char * name)
{
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

HMODULE LoadPlugin(const std::string & dir, const char * file)
{
    const std::wstring full = Widen(dir + "\\" + file);
    HMODULE module = LoadLibraryExW(full.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    return module;
}

// Pushes the controller snapshot into the N64 pad: digital buttons through the bindings, the stick
// from the left stick (or the D-pad when asked), scaled to the N64's +-80 range.
void SendPad(ff_core & core, const ff_input & in)
{
    if (!core.plugins.set_pad)
        return;
    unsigned digital = 0;
    float stick_x = 0, stick_y = 0;
    float dead = 0.15f;
    float range = 1.0f;
    bool stick_on = true;
    {
        std::lock_guard<std::mutex> lock(core.settings_mutex);
        for (const PadButton & b : kButtons)
            if (TokenHeld(in, core.Get(std::string("bind.") + b.id, b.token)))
                digital |= b.mask;
        stick_on = core.Get("n64.stick", "1") == "1";
        dead = std::atoi(core.Get("n64.deadzone", "15").c_str()) / 100.0f;
        range = std::atoi(core.Get("n64.range", "100").c_str()) / 100.0f;
    }
    if (stick_on)
    {
        float x = in.left_x, y = in.left_y;
        const float mag = std::sqrt(x * x + y * y);
        if (mag > dead)
        {
            const float scaled = std::min((mag - dead) / (1.0f - dead), 1.0f) * range;
            x = x / mag * scaled;
            y = y / mag * scaled;
            stick_x = x * 80.0f;
            stick_y = y * 80.0f;
        }
    }
    core.plugins.set_pad((uint16_t)digital, (int)std::lround(stick_x), (int)std::lround(stick_y));
}
}  // namespace

// -------------------------------------------------------------------------------------------------
// Settings shown in the in-game menu

namespace
{
struct Row
{
    std::string key, label, choices, category, group;
    int type, restart, minimum, maximum;
};

std::vector<Row> Rows()
{
    std::vector<Row> r;
    const auto add = [&](const char * key, const char * label, int type, const char * category, const char * group,
                         const char * choices = "", int restart = 0, int mn = 0, int mx = 0) {
        r.push_back({key, label, choices, category, group, type, restart, mn, mx});
    };
    add("n64.reset", "Reset the game", FF_SETTING_ACTION, "General", "Emulator");
    add("n64.cpu", "CPU core", FF_SETTING_CHOICE, "General", "Emulator", "Interpreter (safe)|Recompiler (fast)", 1);
    add("n64.limit", "Limit the frame rate", FF_SETTING_BOOL, "General", "Speed");
    add("n64.audiosync", "Sync the game speed to the sound", FF_SETTING_BOOL, "General", "Speed", "", 1);
    add("n64.res", "Output resolution", FF_SETTING_CHOICE, "Graphics", "Picture", "1280x720|1920x1080|2560x1440|3840x2160", 1);
    add("n64.aspect", "Aspect ratio", FF_SETTING_CHOICE, "Graphics", "Picture", "4:3 (original)|16:9 (widescreen)|Stretch to the screen|Original size", 1);
    add("n64.filter", "Texture filtering", FF_SETTING_CHOICE, "Graphics", "Picture", "Automatic|Bilinear|Point sampled", 1);
    add("n64.aniso", "Anisotropic filtering", FF_SETTING_BOOL, "Graphics", "Picture", "", 1);
    add("n64.fbsmart", "Frame buffer effects (smart)", FF_SETTING_BOOL, "Graphics", "Accuracy", "", 1);
    add("n64.fbhires", "High resolution frame buffer", FF_SETTING_BOOL, "Graphics", "Accuracy", "", 1);
    add("n64.volume", "Volume", FF_SETTING_INT, "Audio", "Sound", "", 0, 0, 100);
    for (const PadButton & b : kButtons)
        add((std::string("bind.") + b.id).c_str(), b.label, FF_SETTING_BINDING, "Controls", "Nintendo 64 controller");
    add("n64.stick", "Left stick drives the analog stick", FF_SETTING_BOOL, "Controls", "Options");
    add("n64.deadzone", "Stick dead zone (%)", FF_SETTING_INT, "Controls", "Options", "", 0, 0, 40);
    add("n64.range", "Stick range (%)", FF_SETTING_INT, "Controls", "Options", "", 0, 50, 100);
    add("n64.resetbinds", "Restore the default buttons", FF_SETTING_ACTION, "Controls", "Options");
    return r;
}
}  // namespace

// -------------------------------------------------------------------------------------------------
// FreeFlow core interface

extern "C"
{
FF_CORE_API const ff_core_info * ff_core_get_info(void)
{
    static ff_core_info info{"n64", "Project64", "4.0 (FreeFlow)", FF_CONSOLE_N64};
    return &info;
}

FF_CORE_API unsigned ff_core_abi_version(void)
{
    return FF_CORE_ABI_VERSION;
}

FF_CORE_API ff_core * ff_core_create(void)
{
    return new (std::nothrow) ff_core();
}

FF_CORE_API int ff_core_shutdown(ff_core * core);

FF_CORE_API void ff_core_destroy(ff_core * core)
{
    if (!core)
        return;
    ff_core_shutdown(core);
    delete core;
}

// Crash reports: an access violation anywhere in the process writes the faulting call stack as module+offset
// lines to Logs\n64-crash.txt, so a crash on a console can be looked up in the build's .map files.
static std::string g_crash_path;

static LONG CALLBACK N64CrashHandler(EXCEPTION_POINTERS * info)
{
    if (!info || !info->ExceptionRecord || g_crash_path.empty())
        return EXCEPTION_CONTINUE_SEARCH;
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != 0xC0000374 /* heap corruption */ && code != 0xC0000409 /* fast fail */)
        return EXCEPTION_CONTINUE_SEARCH;
    FILE * file = nullptr;
    if (_wfopen_s(&file, Widen(g_crash_path).c_str(), L"a") != 0 || !file)
        return EXCEPTION_CONTINUE_SEARCH;
    fprintf(file, "exception %08lx at %p, access %p\n", code, info->ExceptionRecord->ExceptionAddress,
            info->ExceptionRecord->NumberParameters > 1 ? reinterpret_cast<void *>(info->ExceptionRecord->ExceptionInformation[1]) : nullptr);
    CONTEXT context = *info->ContextRecord;
    for (int frame = 0; frame < 24 && context.Rip; ++frame)
    {
        HMODULE module = nullptr;
        wchar_t name[MAX_PATH] = L"?";
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(context.Rip), &module))
            GetModuleFileNameW(module, name, MAX_PATH);
        const wchar_t * base = wcsrchr(name, L'\\');
        fprintf(file, "  %ls+0x%llx\n", base ? base + 1 : name, static_cast<unsigned long long>(context.Rip - reinterpret_cast<DWORD64>(module)));
        DWORD64 image = 0;
        RUNTIME_FUNCTION * function = RtlLookupFunctionEntry(context.Rip, &image, nullptr);
        if (!function)
        {
            context.Rip = *reinterpret_cast<DWORD64 *>(context.Rsp);
            context.Rsp += 8;
            continue;
        }
        void * handler_data = nullptr;
        DWORD64 frame_pointer = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context, &handler_data, &frame_pointer, nullptr);
    }
    fclose(file);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void InstallCrashHandler(const char * log_directory)
{
    if (!log_directory || !g_crash_path.empty())
        return;
    g_crash_path = std::string(log_directory) + "\\n64-crash.txt";
    // Not declared for apps, but exported by the system: found through a module the app already uses.
    using AddHandler = PVOID(WINAPI *)(ULONG, PVECTORED_EXCEPTION_HANDLER);
    for (void const * anchor : {reinterpret_cast<void const *>(&RtlVirtualUnwind), reinterpret_cast<void const *>(&GetProcAddress)})
    {
        HMODULE system = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(anchor), &system))
            continue;
        auto add = reinterpret_cast<AddHandler>(GetProcAddress(system, "AddVectoredExceptionHandler"));
        if (!add)
            add = reinterpret_cast<AddHandler>(GetProcAddress(system, "RtlAddVectoredExceptionHandler"));
        if (add)
        {
            add(1, N64CrashHandler);
            break;
        }
    }
}
FF_CORE_API int ff_core_init(ff_core * core, const ff_init_desc * desc)
{
    if (!core || !desc || !desc->user_directory)
        return FF_BAD_ARGUMENT;
    if (desc->abi_version != FF_CORE_ABI_VERSION)
    {
        core->error = "This launcher and the N64 core are different versions";
        return FF_UNSUPPORTED;
    }
    g_core = core;
    core->user_dir = desc->user_directory;
    core->base_dir = core->user_dir + "\\Project64";
    core->plugin_dir = ModuleDirectory() + "\\n64";
    core->font_path = desc->font_path ? desc->font_path : "";
    core->surface_w = std::max(320, desc->surface.width);
    core->surface_h = std::max(240, desc->surface.height);
    MakeDirectories(core->base_dir);
    CopyTree(core->plugin_dir + "\\Config", core->base_dir + "\\Config");
    core->LoadStore();
    InstallCrashHandler(desc->log_directory);

    // The plugin DLLs, loaded here so their FreeFlow entry points can be reached.
    core->plugins.video = LoadPlugin(core->plugin_dir, "ff_n64_video.dll");
    core->plugins.audio = LoadPlugin(core->plugin_dir, "ff_n64_audio.dll");
    core->plugins.input = LoadPlugin(core->plugin_dir, "ff_n64_input.dll");
    if (!core->plugins.video || !core->plugins.audio || !core->plugins.input)
    {
        core->error = "The N64 plugins could not be loaded (error " + std::to_string(GetLastError()) + ")";
        return FF_ERROR;
    }
    core->plugins.pre_create_context = LoadProc<int (*)(int, int)>(core->plugins.video, "FF_PreCreateContext");
    core->plugins.set_pad = LoadProc<void (*)(uint16_t, int, int)>(core->plugins.input, "FF_SetPad");
    core->plugins.set_volume = LoadProc<void (*)(float)>(core->plugins.audio, "FF_SetVolume");
    core->plugins.set_sync = LoadProc<void (*)(int)>(core->plugins.audio, "FF_SetSync");
    core->plugins.audio_stats = LoadProc<void (*)(uint64_t *, float *, uint32_t *)>(core->plugins.audio, "FF_GetStats");

    if (auto set_log = LoadProc<void (*)(const char *)>(core->plugins.video, "FF_SetLogPath"))
    {
        const std::string logs = core->base_dir + "\\Logs";
        MakeDirectories(logs);
        set_log((logs + "\\n64-video.log").c_str());
    }
    if (auto set_font = LoadProc<void (*)(const char *)>(core->plugins.video, "FF_SetFont"))
        set_font(core->font_path.c_str());
    // Project64 loads its plugins inside AppInit, before FreeFlow can change a setting. So the plugin choice must
    // already be in Project64.cfg: a missing or damaged file (first start, or a crash while it was written) would
    // otherwise start the game with no plugins, and saving then fails or crashes.
    {
        const std::string cfg_path = core->base_dir + "\\Config\\Project64.cfg";
        const std::string wanted_dir = "Directory-x64=" + core->plugin_dir;
        std::string current;
        {
            std::ifstream in(Widen(cfg_path), std::ios::binary);
            current.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        if (current.find(wanted_dir) == std::string::npos || current.find("Graphics Dll=ff_n64_video.dll") == std::string::npos ||
            current.find("Audio Dll=ff_n64_audio.dll") == std::string::npos || current.find("Controller Dll=ff_n64_input.dll") == std::string::npos ||
            current.find("RSP Dll=ff_n64_rsp.dll") == std::string::npos)
        {
            std::ofstream out(Widen(cfg_path), std::ios::binary | std::ios::trunc);
            out << "[Plugin Directory]\r\n" << wanted_dir << "\r\nUse Selected=1\r\n\r\n"
                << "[Plugin]\r\nAudio Dll=ff_n64_audio.dll\r\nController Dll=ff_n64_input.dll\r\nGraphics Dll=ff_n64_video.dll\r\nRSP Dll=ff_n64_rsp.dll\r\n";
            core->Log("n64: Project64.cfg was missing its plugin choice; rewritten");
        }
    }
    if (!AppInit(&g_notify, core->base_dir.c_str(), 0, nullptr))
    {
        core->error = "Project64 could not start";
        return FF_ERROR;
    }
    core->app_ready = true;
    g_Plugins->SetRenderWindows(&g_window, &g_window);

    // Plugins come from the n64 folder; the interpreter is the safe default on a console.
    g_Settings->SaveString(Directory_PluginSelected, core->plugin_dir.c_str());
    g_Settings->SaveBool(Directory_PluginUseSelected, true);
    SetSetting(Plugin_GFX_Current, "ff_n64_video.dll");
    SetSetting(Plugin_AUDIO_Current, "ff_n64_audio.dll");
    SetSetting(Plugin_CONT_Current, "ff_n64_input.dll");
    SetSetting(Plugin_RSP_Current, "ff_n64_rsp.dll");
    g_Settings->SaveBool(Setting_ForceInterpreterCPU, core->Get("n64.cpu", "Interpreter (safe)").rfind("Recompiler", 0) != 0);
    if (core->Get("n64.trace", "0") == "1")
    {
        // Developer switch: put "n64.trace=1" in n64.ini for a detailed Project64.log.
        for (SettingID id : {Debugger_TraceN64System, Debugger_TracePlugins, Debugger_TraceVideoPlugin, Debugger_TraceAudioPlugin,
                             Debugger_TraceControllerPlugin, Debugger_TraceRSPPlugin, Debugger_TraceRecompiler, Debugger_TraceAppInit})
            g_Settings->SaveDword(id, 6);
        g_Settings->SaveDword(Debugger_AppLogFlush, 1);
    }
    g_Settings->SaveBool(Setting_AutoStart, true);
    g_Settings->SaveBool(Setting_CheckEmuRunning, false);
    core->initialized = true;
    return FF_OK;
}

FF_CORE_API int ff_core_shutdown(ff_core * core)
{
    if (!core)
        return FF_BAD_ARGUMENT;
    if (core->running && g_BaseSystem)
    {
        g_BaseSystem->CloseCpu();
        for (int i = 0; i < 300 && g_Settings && g_Settings->LoadBool(GameRunning_CPU_Running); ++i)
            Sleep(10);
        CN64System::CloseSystem();
        core->running = false;
    }
    if (core->app_ready)
    {
        AppCleanup();
        core->app_ready = false;
    }
    core->state = FF_STATE_IDLE;
    core->initialized = false;
    if (g_core == core)
        g_core = nullptr;
    return FF_OK;
}

static void CpuRunningChanged(void *)
{
    if (!g_core || !g_Settings)
        return;
    const bool running = g_Settings->LoadBool(GameRunning_CPU_Running);
    if (running)
    {
        g_core->running = true;
        g_core->state = FF_STATE_RUNNING;
        g_core->Push(FF_EVENT_READY, g_core->game_path);
    }
    else if (g_core->running)
    {
        g_core->running = false;
        g_core->state = FF_STATE_IDLE;
        g_core->Push(FF_EVENT_FINISHED, "");
    }
}

// The video plugin's own options (Project64-video), stored through Project64's settings.
static void ApplyVideoOptions(ff_core * core)
{
    const std::string aspect = core->Get("n64.aspect", "4:3 (original)");
    const std::string filter = core->Get("n64.filter", "Automatic");
    const uint32_t aspect_value = aspect.rfind("16:9", 0) == 0 ? 1 : aspect.rfind("Stretch", 0) == 0 ? 2 : aspect.rfind("Original", 0) == 0 ? 3 : 0;
    const uint32_t filter_value = filter == "Bilinear" ? 1 : filter == "Point sampled" ? 2 : 0;
    const auto set_default = [](uint16_t id, uint32_t value) { g_Settings->SaveDword((SettingID)(FirstGfxSettings + id), value); };
    set_default(Set_aspect_default, aspect_value);
    set_default(Set_filtering_default, filter_value);
    set_default(Set_fb_smart_default, core->Get("n64.fbsmart", "1") == "1" ? 1 : 0);
    set_default(Set_fb_hires_default, core->Get("n64.fbhires", "1") == "1" ? 1 : 0);
    g_Settings->SaveDword((SettingID)(FirstGfxSettings + Set_wrpAnisotropic), core->Get("n64.aniso", "0") == "1" ? 1 : 0);
    g_Settings->SaveDword((SettingID)(FirstGfxSettings + Set_vsync), 0);  // the core's frame limiter paces the game
}

FF_CORE_API int ff_core_load(ff_core * core, const char * path, int console)
{
    if (!core || !path || !core->initialized)
        return FF_BAD_ARGUMENT;
    if (console != FF_CONSOLE_N64)
    {
        core->error = "The N64 core runs Nintendo 64 games only";
        return FF_UNSUPPORTED;
    }
    if (core->state != FF_STATE_IDLE)
        return FF_BUSY;
    core->game_path = path;

    // mesa creates the CoreWindow swap chain; that has to happen on this (the launcher's) thread.
    int width = 1920, height = 1080;
    sscanf_s(core->Get("n64.res", "1920x1080").c_str(), "%dx%d", &width, &height);
    if (!core->plugins.pre_create_context || !core->plugins.pre_create_context(width, height))
    {
        core->error = "OpenGL could not be started for the N64 video plugin";
        return FF_ERROR;
    }
    g_Settings->RegisterChangeCB(GameRunning_CPU_Running, nullptr, (CSettings::SettingChangedFunc)CpuRunningChanged);
    g_Settings->SaveBool(Setting_ForceInterpreterCPU, core->Get("n64.cpu", "Interpreter (safe)").rfind("Recompiler", 0) != 0);
    g_Settings->SaveBool(GameRunning_LimitFPS, core->Get("n64.limit", "1") == "1");
    g_Settings->SaveBool(Setting_SyncViaAudioEnabled, core->Get("n64.audiosync", "1") == "1");

    ApplyVideoOptions(core);
    if (!CN64System::LoadFileImage(path))
    {
        core->error = "This file is not a Nintendo 64 game, or it could not be read";
        return FF_ERROR;
    }
    if (core->plugins.set_sync)
        core->plugins.set_sync(core->Get("n64.audiosync", "1") == "1");
    if (core->plugins.set_volume)
        core->plugins.set_volume(std::atoi(core->Get("n64.volume", "100").c_str()) / 100.0f);
    CN64System::RunLoadedImage();
    core->state = FF_STATE_RUNNING;
    return FF_OK;
}

FF_CORE_API int ff_core_run(ff_core * core)
{
    // The plugins present from the emulation thread; nothing to do on the launcher's frame.
    if (core && core->running && g_Reg && (core->Get("n64.trace", "0") == "1" || core->Get("n64.stats", "0") == "1"))
    {
        static int calls = 0;
        if (++calls % 120 == 1)
            core->Log("n64: cpu pc=%08X count=%u", (unsigned)g_Reg->m_PROGRAM_COUNTER, (unsigned)g_Reg->COUNT_REGISTER);
        if (auto stats = LoadProc<void (*)(uint64_t *, float *, uint32_t *)>(core->plugins.audio, "FF_GetStats"))
        {
            uint64_t frames = 0; float peak = 0; uint32_t rate = 0;
            stats(&frames, &peak, &rate);
            core->Log("n64: audio frames=%llu peak=%.2f rate=%u", (unsigned long long)frames, peak, rate);
        }
        // Developer: n64.shots=a,b,c saves a screenshot of the running game after each of those seconds (shot_game<N>.png).
        static std::vector<int> shots;
        static bool parsed = false;
        if (!parsed)
        {
            parsed = true;
            std::string list = core->Get("n64.shots", "");
            for (size_t p = 0; p < list.size();)
            {
                shots.push_back(std::atoi(list.c_str() + p));
                p = list.find(',', p) == std::string::npos ? list.size() : list.find(',', p) + 1;
            }
        }
        static auto start = std::chrono::steady_clock::now();
        const int seconds = (int)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
        static bool reset_done = false;
        const int reset_at = std::atoi(core->Get("n64.testreset", "0").c_str());
        if (reset_at > 0 && !reset_done && seconds >= reset_at && g_BaseSystem)
        {
            reset_done = true;
            g_BaseSystem->ExternalEvent(SysEvent_ResetCPU_Soft);
        }
        for (int & s : shots)
            if (s > 0 && seconds >= s)
            {
                auto capture = LoadProc<void (*)(const char *)>(core->plugins.video, "FF_CaptureFrame");
                if (capture)
                    capture(core->Get("n64.shotdir", "").append("shot_game").append(std::to_string(s)).append(".png").c_str());
                s = -1;
            }
    }
    return core && core->initialized ? FF_OK : FF_BAD_ARGUMENT;
}

FF_CORE_API int ff_core_pause(ff_core * core)
{
    if (!core || !g_BaseSystem)
        return FF_BAD_ARGUMENT;
    g_BaseSystem->ExternalEvent(SysEvent_PauseCPU_FromMenu);
    core->state = FF_STATE_PAUSED;
    return FF_OK;
}

FF_CORE_API int ff_core_resume(ff_core * core)
{
    if (!core || !g_BaseSystem)
        return FF_BAD_ARGUMENT;
    g_BaseSystem->ExternalEvent(SysEvent_ResumeCPU_FromMenu);
    core->state = FF_STATE_RUNNING;
    return FF_OK;
}

FF_CORE_API int ff_core_stop(ff_core * core)
{
    if (!core)
        return FF_BAD_ARGUMENT;
    if (g_BaseSystem)
        g_BaseSystem->CloseCpu();
    core->state = FF_STATE_STOPPING;
    return FF_OK;
}

FF_CORE_API int ff_core_get_state(ff_core * core)
{
    return core ? core->state.load() : FF_STATE_ERROR;
}

FF_CORE_API int ff_core_resize(ff_core *, int, int, float)
{
    return FF_OK;
}

FF_CORE_API int ff_core_set_input(ff_core * core, const ff_input * input)
{
    if (!core || !input || input->player != 0)
        return FF_OK;
    SendPad(*core, *input);
    return FF_OK;
}

static bool WaitForRequest(ff_core * core, int tenths_of_seconds = 60, bool quiet = false)
{
    // The emulation thread clears the setting once it has handled the request.
    for (int i = 0; i < tenths_of_seconds * 10; ++i)
    {
        if (g_Settings->LoadStringVal(GameRunning_InstantSaveFile).empty())
            return true;
        Sleep(10);
    }
    if (!quiet)
        core->error = "The emulator did not answer in time";
    return false;
}

// Project64 names its states <file>.pj and zips them to <file>.pj.zip; FreeFlow wants exactly the path it chose.
static bool SaveOrLoadState(ff_core * core, const char * path, bool save)
{
    if (!g_BaseSystem)
        return false;
    const std::string target = path;
    const std::string pj = target + ".pj";
    core->Log("n64: %s state requested (%s)", save ? "save" : "load", path);
    if (save)
    {
        DeleteFileW(Widen(pj).c_str());
        DeleteFileW(Widen(pj + ".zip").c_str());
        SetSetting(GameRunning_InstantSaveFile, pj);
        g_BaseSystem->ExternalEvent(SysEvent_SaveMachineState);
        // Project64 can only save while the CPU is outside an interrupt/exception (STATUS.EXL = 0). A game paused in
        // the middle of one never leaves it, because a paused CPU does not run. So if the save is not done at once,
        // let the game run on until it reaches a point where saving works, then pause it again.
        if (!WaitForRequest(core, 3, true))
        {
            core->Log("n64: the game is paused inside an interrupt; running it briefly so the state can be saved");
            g_BaseSystem->ExternalEvent(SysEvent_ResumeCPU_FromMenu);
            const bool done = WaitForRequest(core, 50, false);
            g_BaseSystem->ExternalEvent(SysEvent_PauseCPU_FromMenu);
            if (!done)
            {
                SetSetting(GameRunning_InstantSaveFile, std::string());
                return false;
            }
        }
        const std::string made = FileExists(pj + ".zip") ? pj + ".zip" : pj;
        if (!FileExists(made))
        {
            core->error = "The emulator could not save its state right now";
            return false;
        }
        const bool moved = MoveFileExW(Widen(made).c_str(), Widen(target).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
        core->Log("n64: state saved, moved=%d", moved ? 1 : 0);
        return moved;
    }
    const std::string zip = pj + ".zip";
    if (!CopyFile2(Widen(target).c_str(), Widen(zip).c_str(), nullptr) && !FileExists(zip))
    {
        core->error = "The state file could not be read";
        return false;
    }
    SetSetting(GameRunning_InstantSaveFile, zip);
    g_BaseSystem->ExternalEvent(SysEvent_LoadMachineState);
    const bool ok = WaitForRequest(core);
    DeleteFileW(Widen(zip).c_str());
    return ok;
}
FF_CORE_API int ff_core_save_state(ff_core * core, const char * path)
{
    if (!core || !g_BaseSystem)
        return FF_BAD_ARGUMENT;
    if (!path)
        return FF_OK;
    return SaveOrLoadState(core, path, true) ? FF_OK : FF_ERROR;
}

FF_CORE_API int ff_core_load_state(ff_core * core, const char * path)
{
    if (!core || !g_BaseSystem)
        return FF_BAD_ARGUMENT;
    if (!path)
        return FF_OK;
    if (!FileExists(path))
    {
        core->error = "That slot is empty";
        return FF_ERROR;
    }
    return SaveOrLoadState(core, path, false) ? FF_OK : FF_ERROR;
}

FF_CORE_API int ff_core_poll_event(ff_core * core, ff_event * out)
{
    if (!core || !out)
        return FF_BAD_ARGUMENT;
    std::lock_guard<std::mutex> lock(core->events_mutex);
    if (core->events.empty())
        return FF_ERROR;
    *out = core->events.front();
    core->events.pop_front();
    return FF_OK;
}

static std::vector<Row> & RowCache()
{
    static std::vector<Row> rows = Rows();
    return rows;
}

FF_CORE_API unsigned ff_core_setting_count(ff_core *)
{
    return (unsigned)RowCache().size();
}

FF_CORE_API int ff_core_setting_at(ff_core *, unsigned index, ff_setting_info * out)
{
    const auto & rows = RowCache();
    if (!out || index >= rows.size())
        return FF_BAD_ARGUMENT;
    const Row & r = rows[index];
    out->key = r.key.c_str();
    out->label = r.label.c_str();
    out->type = r.type;
    out->requires_restart = r.restart;
    out->choices = r.choices.c_str();
    out->minimum = r.minimum;
    out->maximum = r.maximum;
    out->category = r.category.c_str();
    out->group = r.group.c_str();
    return FF_OK;
}

static std::string ReadValue(ff_core * core, const std::string & key)
{
    if (key == "n64.cpu") return core->Get(key, "Interpreter (safe)");
    if (key == "n64.limit" || key == "n64.audiosync" || key == "n64.stick") return core->Get(key, "1");
    if (key == "n64.res") return core->Get(key, "1920x1080");
    if (key == "n64.aspect") return core->Get(key, "4:3 (original)");
    if (key == "n64.filter") return core->Get(key, "Automatic");
    if (key == "n64.aniso") return core->Get(key, "0");
    if (key == "n64.fbsmart" || key == "n64.fbhires") return core->Get(key, "1");
    if (key == "n64.volume") return core->Get(key, "100");
    if (key == "n64.deadzone") return core->Get(key, "15");
    if (key == "n64.range") return core->Get(key, "100");
    if (key == "n64.reset" || key == "n64.resetbinds") return "";
    if (key.rfind("bind.", 0) == 0)
        for (const PadButton & b : kButtons)
            if (key == std::string("bind.") + b.id)
                return core->Get(key, b.token);
    return core->Get(key, "");
}

FF_CORE_API int ff_core_get_setting(ff_core * core, const char * key, char * out, int capacity)
{
    if (!core || !key || !out || capacity <= 0)
        return FF_BAD_ARGUMENT;
    std::lock_guard<std::mutex> lock(core->settings_mutex);
    strncpy_s(out, (size_t)capacity, ReadValue(core, key).c_str(), _TRUNCATE);
    return FF_OK;
}

FF_CORE_API int ff_core_set_setting(ff_core * core, const char * key, const char * value)
{
    if (!core || !key || !value)
        return FF_BAD_ARGUMENT;
    std::lock_guard<std::mutex> lock(core->settings_mutex);
    const std::string k = key;
    if (k == "n64.reset")
    {
        if (g_BaseSystem)
            g_BaseSystem->ExternalEvent(SysEvent_ResetCPU_Soft);
        return FF_OK;
    }
    if (k == "n64.resetbinds")
    {
        for (auto it = core->store.begin(); it != core->store.end();)
            it = (it->first.rfind("bind.", 0) == 0 || it->first == "n64.stick" || it->first == "n64.deadzone" || it->first == "n64.range") ? core->store.erase(it) : std::next(it);
        core->SaveStore();
        return FF_OK;
    }
    if (k == "debug.capture")
    {
        auto capture = LoadProc<void (*)(const char *)>(core->plugins.video, "FF_CaptureFrame");
        if (!capture)
            return FF_UNSUPPORTED;
        capture(value);
        core->Log("n64: screenshot requested: %s", value);
        return FF_OK;
    }
    core->store[k] = value;
    core->SaveStore();
    if (k == "n64.audiosync" && core->plugins.set_sync)
        core->plugins.set_sync(std::atoi(value));
    if (k == "n64.volume" && core->plugins.set_volume)
        core->plugins.set_volume(std::atoi(value) / 100.0f);
    if (k == "n64.limit" && g_Settings)
        g_Settings->SaveBool(GameRunning_LimitFPS, std::string(value) == "1");
    return FF_OK;
}

FF_CORE_API int ff_core_show_menu(ff_core * core, const ff_menu * menu)
{
    if (!core)
        return FF_BAD_ARGUMENT;
    using ShowMenu = int (*)(const ff_menu *);
    static ShowMenu show = nullptr;
    if (!show)
        show = LoadProc<ShowMenu>(core->plugins.video, "FF_ShowMenu");
    core->menu_visible = menu != nullptr;
    return show ? show(menu) : FF_UNSUPPORTED;
}

FF_CORE_API const char * ff_core_last_error(ff_core * core)
{
    return core ? core->error.c_str() : "no core";
}
}
