// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The in-game menu for the N64 video plugin: the shared FreeFlow menu (ff_menu_imgui.h) drawn with
// Dear ImGui over OpenGL, on top of the last game frame. Project64 pauses by blocking its emulation
// thread, so a patched pause loop calls DrawScreen (-> FFPresentPaused) every ~16 ms and this file
// keeps the menu alive without a running game.

#include "ff_uwp_gl.h"

#include <GL/gl.h>

#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <string>

#include "ff_menu_imgui.h"

namespace
{
ff_overlay::Holder g_menu;
ImGuiContext * g_imgui = nullptr;
ImFont * g_font = nullptr;
bool g_failed = false;
float g_scroll = 0.0f;
std::string g_font_path;
unsigned int g_last_texture = 0;
int g_last_w = 0, g_last_h = 0;

HGLRC g_context = nullptr;

// A new GL context (the game was reset or restarted) owns none of the old menu objects: start over.
void CheckContext()
{
    HGLRC current = wglGetCurrentContext();
    if (current == g_context)
        return;
    if (g_context)
    {
        FFLog("GL context changed: rebuilding the menu overlay");
        if (g_imgui)
        {
            ImGui::SetCurrentContext(g_imgui);
            ImGui_ImplOpenGL3_Shutdown();
            ImGui::DestroyContext(g_imgui);
            g_imgui = nullptr;
            g_font = nullptr;
        }
        g_failed = false;
        g_last_texture = 0;
        g_last_w = g_last_h = 0;
    }
    g_context = current;
}

bool EnsureImGui()
{
    CheckContext();
    if (g_imgui)
        return true;
    if (g_failed)
        return false;
    IMGUI_CHECKVERSION();
    g_imgui = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_imgui);
    ImGuiIO & io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    if (!g_font_path.empty())
        g_font = io.Fonts->AddFontFromFileTTF(g_font_path.c_str(), 26.0f);
    if (!g_font)
        g_font = io.Fonts->AddFontDefault();
    if (!ImGui_ImplOpenGL3_Init("#version 130"))
    {
        FFLog("ImGui OpenGL backend failed to start");
        ImGui::DestroyContext(g_imgui);
        g_imgui = nullptr;
        g_failed = true;
        return false;
    }
    FFLog("menu overlay ready");
    return true;
}

void DrawMenuFrame(bool with_last_frame)
{
    ff_overlay::Model model;
    if (!g_menu.Snapshot(&model) || !EnsureImGui())
        return;
    const int width = g_ff_output_width, height = g_ff_output_height;
    ImGui::SetCurrentContext(g_imgui);
    ImGuiIO & io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)width, (float)height);
    io.DeltaTime = 1.0f / 60.0f;
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    if (with_last_frame && g_last_texture)
        ImGui::GetBackgroundDrawList()->AddImage((ImTextureID)(intptr_t)g_last_texture, ImVec2(0, 0), ImVec2((float)width, (float)height), ImVec2(0, 1), ImVec2(1, 0));
    ff_overlay::Draw(model, g_font, &g_scroll);
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
}  // namespace

extern "C" __declspec(dllexport) int FF_ShowMenu(const ff_menu * menu)
{
    g_menu.Show(menu);
    FFLog("FF_ShowMenu %s", menu ? "show" : "hide");
    return FF_OK;
}

extern "C" __declspec(dllexport) void FF_SetFont(const char * path)
{
    g_font_path = path ? path : "";
}

// Called right before every presented game frame: keep a copy of it for the paused menu.
void FFRememberFrame()
{
    CheckContext();
    const int width = g_ff_output_width, height = g_ff_output_height;
    if (!g_last_texture)
    {
        glGenTextures(1, &g_last_texture);
        glBindTexture(GL_TEXTURE_2D, g_last_texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        g_last_w = g_last_h = 0;
    }
    glBindTexture(GL_TEXTURE_2D, g_last_texture);
    glReadBuffer(GL_BACK);
    if (g_last_w != width || g_last_h != height)
    {
        glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, width, height, 0);
        g_last_w = width;
        g_last_h = height;
    }
    else
    {
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
    }
}

// The paused game: last frame plus the menu, presented like any other frame.
void FFPresentPaused()
{
    CheckContext();
    static int calls = 0;
    if (++calls <= 3 || calls % 300 == 0)
        FFLog("paused present #%d (menu %s)", calls, g_menu.Visible() ? "visible" : "hidden");
    if (!g_menu.Visible())
        return;
    DrawMenuFrame(true);
    FFCaptureIfRequested(true);
    wglSwapBuffers(wglGetCurrentDC());
}
