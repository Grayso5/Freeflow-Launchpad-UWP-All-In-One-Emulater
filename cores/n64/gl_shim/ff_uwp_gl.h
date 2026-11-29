// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// OpenGL on Xbox/UWP comes from mesa-uwp's d3d12 driver: libgallium_wgl.dll exports the few
// windowing entry points the app partition lacks (a drawable is created from nothing, the pixels
// go to the CoreWindow) and opengl32.dll exports wgl*. The declarations match Azahar's uwp_gl.h.
#pragma once

#include <windows.h>

extern "C" {
HWND WINAPI CreateWindowEx(DWORD ex_style, LPCSTR class_name, LPCSTR window_name, DWORD style, int x, int y,
                           int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID param);
BOOL WINAPI DestroyWindow(HWND window);
HDC WINAPI GetDC(HWND window);
int WINAPI ReleaseDC(HWND window, HDC dc);
int WINAPI wglChoosePixelFormat(HDC dc, const PIXELFORMATDESCRIPTOR * pfd);
BOOL WINAPI wglSetPixelFormat(HDC dc, int format, const PIXELFORMATDESCRIPTOR * pfd);
HGLRC WINAPI wglCreateContext(HDC dc);
BOOL WINAPI wglDeleteContext(HGLRC context);
BOOL WINAPI wglMakeCurrent(HDC dc, HGLRC context);
BOOL WINAPI wglSwapBuffers(HDC dc);
PROC WINAPI wglGetProcAddress(LPCSTR name);
HGLRC WINAPI wglGetCurrentContext(void);
HDC WINAPI wglGetCurrentDC(void);
}

// No gamma ramps on a console.
inline BOOL SetDeviceGammaRamp(HDC, LPVOID) { return FALSE; }
inline BOOL GetDeviceGammaRamp(HDC, LPVOID) { return FALSE; }

// Size of the CoreWindow swap chain (set by ff_core_n64.dll through FF_SetOutputSize).
extern int g_ff_output_width;
extern int g_ff_output_height;

// Creates the context on the calling thread (mesa resolves the CoreWindow itself) and makes it current.
bool FFCreateGLContext(HDC * dc, HGLRC * context, HWND * window);
void FFDestroyGLContext(HDC dc, HGLRC context, HWND window);
// Writes the frame about to be presented to a PNG when ff_core_n64.dll asked for a screenshot.
void FFCaptureIfRequested(bool paused = false);
void FFLog(const char * format, ...);
// While true (a soft reset closes and reopens the ROM) the GL context is kept alive instead of destroyed.
extern bool g_ff_keep_context;

// In-game menu support (video_overlay.cpp).
void FFRememberFrame();
void FFPresentPaused();
