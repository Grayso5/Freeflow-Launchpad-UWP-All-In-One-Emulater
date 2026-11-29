// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Glue for the video plugin on UWP: the GL context, the output size, and stand-ins for the
// desktop configuration dialog and full screen switching.

#include "ff_uwp_gl.h"

#include <GL/gl.h>
#include <png/png.h>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#include <cstdint>

#include <cstdarg>
#include <cstdio>
#include <string>

namespace
{
std::string g_log_path;
}

// Developer log, written next to the launcher's logs (path set by ff_core_n64.dll).
void FFLog(const char * format, ...)
{
    if (g_log_path.empty())
        return;
    char line[512];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    std::wstring wide(g_log_path.begin(), g_log_path.end());
    FILE * file = nullptr;
    if (_wfopen_s(&file, wide.c_str(), L"ab") == 0 && file)
    {
        fprintf(file, "%s\n", line);
        fclose(file);
    }
}

extern "C" __declspec(dllexport) void FF_SetLogPath(const char * path)
{
    g_log_path = path ? path : "";
}

int g_ff_output_width = 1920;
int g_ff_output_height = 1080;

namespace
{
std::atomic<std::uintptr_t> g_next_token{0xB64B64};

bool SetOutputSize(int width, int height)
{
    static const auto set_size = [] {
        const HMODULE mesa = ::GetModuleHandleW(L"libgallium_wgl.dll");
        return mesa ? reinterpret_cast<void(__cdecl *)(int, int)>(::GetProcAddress(mesa, "uwp_set_output_size")) : nullptr;
    }();
    if (!set_size)
        return false;
    set_size(width, height);
    return true;
}
}  // namespace

namespace
{
HDC g_dc = nullptr;
HGLRC g_rc = nullptr;
HWND g_wnd = nullptr;

// Creates the context and leaves it NOT current. mesa resolves the CoreWindow itself, so this must run on
// the thread that owns the window; the emulation thread only makes it current afterwards.
bool CreateContextNow()
{
    if (!SetOutputSize(g_ff_output_width, g_ff_output_height))
        return false;
    HWND hwnd = CreateWindowEx(0, nullptr, nullptr, 0, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    HDC hdc = nullptr;
    if (hwnd)
    {
        hdc = GetDC(hwnd);
    }
    else
    {
        // mesa only uses the value as a drawable key
        const std::uintptr_t token = g_next_token.fetch_add(1);
        hwnd = reinterpret_cast<HWND>(token);
        hdc = reinterpret_cast<HDC>(hwnd);
    }
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    const int format = wglChoosePixelFormat(hdc, &pfd);
    if (format == 0 || !wglSetPixelFormat(hdc, format, &pfd))
        return false;
    HGLRC rc = wglCreateContext(hdc);
    if (!rc)
        return false;
    FFLog("GL context created (pixel format %d)", format);
    g_dc = hdc;
    g_rc = rc;
    g_wnd = hwnd;
    return true;
}
}  // namespace

bool FFCreateGLContext(HDC * dc, HGLRC * context, HWND * window)
{
    if (!g_rc && !CreateContextNow())
        return false;
    if (!wglMakeCurrent(g_dc, g_rc))
    {
        FFLog("wglMakeCurrent failed on the emulation thread (%lu)", GetLastError());
        return false;
    }
    {
        const char * version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
        const char * renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        FFLog("GL on the emulation thread: %s / %s", renderer ? renderer : "?", version ? version : "?");
    }
    *dc = g_dc;
    *context = g_rc;
    *window = g_wnd;
    return true;
}

bool g_ff_keep_context = false;

void FFDestroyGLContext(HDC, HGLRC context, HWND)
{
    if (g_ff_keep_context)
    {
        FFLog("keeping the GL context across the ROM close");
        if (wglGetCurrentContext() == context)
            wglMakeCurrent(nullptr, nullptr);
        return;
    }
    if (context && context == g_rc)
    {
        if (wglGetCurrentContext() == context)
            wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(context);
        g_rc = nullptr;
        g_dc = nullptr;
        g_wnd = nullptr;
    }
}

// Called by ff_core_n64.dll on the launcher thread before the game starts.
extern "C" __declspec(dllexport) int FF_PreCreateContext(int width, int height)
{
    g_ff_output_width = width;
    g_ff_output_height = height;
    if (g_rc)
        return 1;
    if (!CreateContextNow())
        return 0;
    wglMakeCurrent(nullptr, nullptr);
    return 1;
}
// Not part of the plugin interface: ff_core_n64.dll sets the swap chain size before RomOpen.
extern "C" __declspec(dllexport) void FF_SetOutputSize(int width, int height)
{
    g_ff_output_width = width;
    g_ff_output_height = height;
}

// Project64-video's desktop configuration window has no place on a console.
void ConfigInit(void *) {}
void ConfigCleanup(void) {}
// ScreenResolution.cpp enumerates desktop display modes; the CoreWindow has exactly one size.
#include <stdint.h>
uint32_t GetScreenResolutionCount() { return 1; }
uint32_t GetDefaultScreenRes() { return 0; }
uint32_t GetScreenResWidth(uint32_t) { return (uint32_t)g_ff_output_width; }
uint32_t GetScreenResHeight(uint32_t) { return (uint32_t)g_ff_output_height; }
const char * GetScreenResolutionName(uint32_t) { return "CoreWindow"; }
int GetCurrentResIndex(void) { return 0; }
uint32_t GetFullScreenResWidth(uint32_t) { return (uint32_t)g_ff_output_width; }
uint32_t GetFullScreenResHeight(uint32_t) { return (uint32_t)g_ff_output_height; }
// ---------------------------------------------------------------------------------------------
// Screenshots (developer self-test and the in-game menu)

namespace
{
std::mutex g_capture_mutex;
std::string g_capture_path;
}  // namespace

extern "C" __declspec(dllexport) void FF_CaptureFrame(const char * path)
{
    std::lock_guard<std::mutex> lock(g_capture_mutex);
    g_capture_path = path ? path : "";
}

void FFCaptureIfRequested(bool paused)
{
    static int swaps = 0;
    if (++swaps <= 3 || swaps % 600 == 0)
        FFLog("swap #%d", swaps);
    std::string path;
    {
        std::lock_guard<std::mutex> lock(g_capture_mutex);
        // A paused menu frame waits ~1 s so a screenshot asked for just before pausing shows the game itself.
        static int paused_waits = 0;
        if (paused && !g_capture_path.empty() && ++paused_waits < 60)
            return;
        if (!paused || g_capture_path.empty())
            paused_waits = 0;
        path.swap(g_capture_path);
    }
    if (path.empty())
        return;
    GLint viewport[4] = {};
    glGetIntegerv(GL_VIEWPORT, viewport);
    const int width = g_ff_output_width, height = g_ff_output_height;
    std::vector<unsigned char> pixels((size_t)width * height * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    std::wstring wide;
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        wide.resize(n);
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wide[0], n);
    }
    FILE * file = nullptr;
    if (_wfopen_s(&file, wide.c_str(), L"wb") != 0 || !file)
        return;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (png && info && !setjmp(png_jmpbuf(png)))
    {
        png_init_io(png, file);
        png_set_IHDR(png, info, width, height, 8, PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
        png_write_info(png, info);
        for (int y = height - 1; y >= 0; --y)  // GL's origin is the bottom-left corner
        {
            unsigned char * row = &pixels[(size_t)y * width * 4];
            for (int x = 0; x < width; ++x)
                row[x * 4 + 3] = 255;
            png_write_row(png, row);
        }
        png_write_end(png, nullptr);
    }
    if (png)
        png_destroy_write_struct(&png, info ? &info : nullptr);
    fclose(file);
}