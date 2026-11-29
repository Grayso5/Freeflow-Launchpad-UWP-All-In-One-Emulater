// Mesen calls the multimedia timer (timeBeginPeriod / timeEndPeriod) to make its frame pacing more
// precise. Including windows.h here would define OUT, which clashes with Mesen's CPU code, so the
// desktop build simply skips the timer change. Frame pacing falls back to the default timer
// resolution (about 15 ms); the emulator still runs at full speed.
#pragma once
#define timeBeginPeriod(period) (0u)
#define timeEndPeriod(period) (0u)
