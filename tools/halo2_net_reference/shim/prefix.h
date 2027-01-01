/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#define __stdcall
#define __fastcall
#define __cdecl
#define __forceinline inline __attribute__((always_inline))
#define __assume(x) do { if (!(x)) __builtin_unreachable(); } while (0)
#define __declspec(x)
#define __int64 long long
#define GAME_BUILD 1
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <wchar.h>
static inline size_t kirk_wcslen16(const wchar_t *s) { size_t n = 0; while (s[n]) n++; return n; }
#define wcslen kirk_wcslen16
static inline void kirk_wcsncpy16(unsigned short *d, const unsigned short *s, size_t n)
{
	size_t i = 0;
	for (; i < n && s[i]; i++) d[i] = s[i];
	for (; i < n; i++) d[i] = 0;
}
#define wcsncpy(d, s, n) kirk_wcsncpy16((unsigned short *)(d), (const unsigned short *)(s), (n))
