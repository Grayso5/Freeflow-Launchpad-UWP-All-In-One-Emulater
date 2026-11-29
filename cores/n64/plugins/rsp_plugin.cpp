// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-2.0-or-later
//
// FreeFlow RSP plugin: Project64's RSP core (Project64-rsp-core) behind the Project64 plugin
// interface, without the desktop debugger UI that Project64's own RSP plugin carries.

#include <string.h>

#include <Project64-plugin-spec/Base.h>
#include <Project64-plugin-spec/Rsp.h>
#include <Project64-rsp-core/RSPDebugger.h>
#include <Project64-rsp-core/RSPInfo.h>
#include <Project64-rsp-core/cpu/RspSystem.h>
#include <Project64-rsp-core/Settings/RspSettings.h>

RSPDebugger * g_RSPDebugger = nullptr;  // no debugger on a console
extern "C" void UseUnregisteredSetting(int) {}

EXPORT void CALL GetDllInfo(PLUGIN_INFO * PluginInfo)
{
    PluginInfo->Version = RSP_SPECS_VERSION;
    PluginInfo->Type = PLUGIN_TYPE_RSP;
    strncpy(PluginInfo->Name, "FreeFlow RSP", sizeof(PluginInfo->Name));
}

EXPORT void CALL InitiateRSP(RSP_INFO Rsp_Info, uint32_t * CycleCount)
{
    InitilizeRSP(Rsp_Info);
    *CycleCount = 0;
}

EXPORT void CALL InitiateRSPDebugger(DEBUG_INFO) {}
EXPORT void CALL GetRspDebugInfo(RSPDEBUG_INFO * Info)
{
    memset(Info, 0, sizeof(*Info));
}
EXPORT void CALL EnableDebugging(int) {}
EXPORT void CALL PluginLoaded(void)
{
    RspPluginLoaded();
}
EXPORT void CALL RomOpen(void)
{
    RspRomOpened();
}
EXPORT void CALL RomClosed(void)
{
    RspRomClosed();
}
EXPORT void CALL CloseDLL(void)
{
    FreeRSP();
}
EXPORT void CALL DllAbout(void *) {}
EXPORT void CALL DllConfig(void *) {}
