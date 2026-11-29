// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// melonDS is written for GCC and Clang; these are the few built-ins its core (without the JIT)
// uses, mapped to MSVC intrinsics. Force-included into every melonDS source file.

#pragma once

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#include <stdlib.h>

#define __attribute__(x)
#define __attribute(x)

static __forceinline int __builtin_popcount(unsigned int v) { return (int)__popcnt(v); }
static __forceinline int __builtin_popcountll(unsigned long long v) { return (int)__popcnt64(v); }
static __forceinline int __builtin_ctz(unsigned int v) { unsigned long i; _BitScanForward(&i, v); return (int)i; }
static __forceinline int __builtin_ctzll(unsigned long long v) { unsigned long i; _BitScanForward64(&i, v); return (int)i; }
static __forceinline int __builtin_clz(unsigned int v) { unsigned long i; _BitScanReverse(&i, v); return 31 - (int)i; }
static __forceinline int __builtin_clzll(unsigned long long v) { unsigned long i; _BitScanReverse64(&i, v); return 63 - (int)i; }
#define __builtin_bswap16 _byteswap_ushort
#define __builtin_bswap32 _byteswap_ulong
#define __builtin_bswap64 _byteswap_uint64
#define __builtin_expect(x, y) (x)
#define __builtin_unreachable() __assume(0)
#define __builtin_trap() __debugbreak()
#endif