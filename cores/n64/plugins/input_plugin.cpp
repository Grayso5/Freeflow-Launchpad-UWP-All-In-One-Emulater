// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// FreeFlow controller plugin: one N64 controller whose state is pushed in by ff_core_n64.dll
// (FF_SetPad) every frame from the launcher's Xbox controller snapshot.

#include <string.h>

#include <algorithm>
#include <atomic>

#include <Project64-plugin-spec/Input.h>

namespace
{
CONTROL_INFO g_info = {};
std::atomic<uint32_t> g_buttons{0};
}  // namespace

EXPORT void CALL GetDllInfo(PLUGIN_INFO * PluginInfo)
{
    PluginInfo->Version = CONTROLLER_SPECS_VERSION;
    PluginInfo->Type = PLUGIN_TYPE_CONTROLLER;
    strncpy(PluginInfo->Name, "FreeFlow Controller", sizeof(PluginInfo->Name));
}

EXPORT void CALL InitiateControllers(CONTROL_INFO * ControlInfo)
{
    g_info = *ControlInfo;
    for (int i = 0; i < 4; ++i)
    {
        g_info.Controls[i].Present = i == 0 ? 1 : 0;
        g_info.Controls[i].RawData = 0;
        g_info.Controls[i].Plugin = i == 0 ? PLUGIN_MEMPAK : PLUGIN_NONE;
    }
}

EXPORT void CALL PluginLoaded(void) {}
EXPORT void CALL RomOpen(void) {}
EXPORT void CALL RomClosed(void) {}
EXPORT void CALL CloseDLL(void) {}
EXPORT void CALL DllAbout(void *) {}
EXPORT void CALL DllConfig(void *) {}

EXPORT void CALL GetKeys(int32_t Control, BUTTONS * Keys)
{
    Keys->Value = Control == 0 ? g_buttons.load() : 0;
}

EXPORT void CALL ControllerCommand(int32_t, uint8_t *) {}
EXPORT void CALL ReadController(int, uint8_t *) {}
EXPORT void CALL WM_KeyDown(uint32_t, uint32_t) {}
EXPORT void CALL WM_KeyUp(uint32_t, uint32_t) {}
EXPORT void CALL WM_KillFocus(uint32_t, uint32_t) {}

// FreeFlow extension. `digital` carries the 16 button bits of BUTTONS; x and y are -80..80.
EXPORT void CALL FF_SetPad(uint16_t digital, int x, int y)
{
    BUTTONS b;
    b.Value = digital;
    b.X_AXIS = (signed)std::max(-80, std::min(80, x));
    b.Y_AXIS = (signed)std::max(-80, std::min(80, y));
    g_buttons = b.Value;
}
