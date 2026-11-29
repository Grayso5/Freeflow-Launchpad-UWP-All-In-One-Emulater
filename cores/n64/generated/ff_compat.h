#pragma once
// FreeFlow: UWP app-partition shims for desktop-only calls Project64 makes.
#ifdef FF_UWP
#define CoInitialize(p) (S_OK)
#define TerminateThread(h, c) (0)
#endif
