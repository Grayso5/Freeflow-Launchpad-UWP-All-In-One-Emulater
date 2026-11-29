// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mesen's netplay can open router ports through the desktop-only NAT UPnP COM API, which apps
// cannot use. FreeFlow has no netplay, so the mapping always reports failure.

#include "pch.h"
#include "Utilities/UPnPPortMapper.h"

bool UPnPPortMapper::AddNATPortMapping(uint16_t, uint16_t, IPProtocol)
{
  return false;
}

bool UPnPPortMapper::RemoveNATPortMapping(uint16_t, IPProtocol)
{
  return false;
}

vector<wstring> UPnPPortMapper::GetLocalIPs()
{
  return {};
}