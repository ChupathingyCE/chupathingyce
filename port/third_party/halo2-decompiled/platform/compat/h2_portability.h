/* h2_portability.h: a minimal compatibility header for compiling the Halo 2
   decompilation (written for MSVC 7.1) with clang or GCC on armv7 (PS Vita)
   and x86 Linux. Force-included by tools/portscan/portscan.py in its
   "compat" layer (-include). Our own work; nothing here is from an SDK/XDK.

   It only absorbs spelling differences between compilers. It does not, and
   cannot, absorb __asm blocks, x87/MXCSR float behaviour, XDK API calls or
   pointer-size assumptions: those need code changes or a platform layer and
   are counted separately in the report. */
#ifndef H2_PORTABILITY_H
#define H2_PORTABILITY_H

#if defined(_MSC_VER) && !defined(__clang__)
/* the real MSVC: nothing to do */
#else

#ifndef __has_builtin
#define __has_builtin(x) 0
#endif

/* clang with -fms-extensions knows the MSVC keywords; __is_identifier()
   is 0 for a name that is a keyword. GCC has none of them. */
#if defined(__is_identifier)
#define H2_KEYWORD(name) (!__is_identifier(name))
#else
#define H2_KEYWORD(name) 0
#endif

/* calling conventions: meaningful only on 32-bit x86. On ARM clang warns
   and ignores them; GCC does not know the spelling at all. */
#if defined(__i386__)
#if !defined(__clang__)
#define __stdcall __attribute__((stdcall))
#define __cdecl __attribute__((cdecl))
#define __fastcall __attribute__((fastcall))
#define __thiscall __attribute__((thiscall))
#endif
#else
/* newlib's <sys/cdefs.h> defines __fastcall as an attribute ARM ignores
   (with a warning); include it first so the empty spellings win */
#include <stdlib.h>
#undef __stdcall
#undef __cdecl
#undef __fastcall
#undef __thiscall
#define __stdcall
#define __cdecl
#define __fastcall
#define __thiscall
#endif

/* __forceinline, __inline */
#if defined(__clang__)
#if !H2_KEYWORD(__forceinline)
#define __forceinline inline
#endif
#else
#define __forceinline inline
#endif

/* __int64 and friends (clang has them as keywords with -fms-extensions) */
#if !defined(__clang__) || !H2_KEYWORD(__int64)
#define __int64 long long
#define __int32 int
#define __int16 short
#define __int8 char
#endif

/* pointer-to-member inheritance models (class __single_inheritance c;) */
#if !defined(__clang__) || !H2_KEYWORD(__single_inheritance)
#define __single_inheritance
#define __multiple_inheritance
#define __virtual_inheritance
#endif

/* __assume */
#if !defined(__clang__) || !H2_KEYWORD(__assume)
#if __has_builtin(__builtin_assume)
#define __assume(e) __builtin_assume(e)
#else
#define __assume(e) ((e) ? (void)0 : __builtin_unreachable())
#endif
#endif

/* __declspec(x) -> GNU attributes, unless declspec support is on */
#if defined(__has_declspec_attribute)
#if __has_declspec_attribute(noinline)
#define H2_HAVE_DECLSPEC 1
#endif
#endif
#ifndef H2_HAVE_DECLSPEC
#define __declspec(x) H2_DECLSPEC_##x
#define H2_DECLSPEC_noinline __attribute__((noinline))
#define H2_DECLSPEC_noreturn __attribute__((noreturn))
#define H2_DECLSPEC_nothrow __attribute__((nothrow))
#define H2_DECLSPEC_align(n) __attribute__((aligned(n)))
#define H2_DECLSPEC_selectany __attribute__((weak))
#define H2_DECLSPEC_naked __attribute__((naked))
#define H2_DECLSPEC_thread __thread
#define H2_DECLSPEC_novtable
#define H2_DECLSPEC_dllimport
#define H2_DECLSPEC_dllexport
#endif

/* MSVC intrinsics. A function, not a macro: upstream declares
   extern "C" void _ReadWriteBarrier(void) itself. */
#if !__has_builtin(_ReadWriteBarrier) && defined(__cplusplus)
extern "C" inline __attribute__((always_inline)) void _ReadWriteBarrier(void)
{
	__asm__ __volatile__("" ::: "memory");
}
#endif
#if !__has_builtin(__debugbreak)
#define __debugbreak() __builtin_trap()
#endif

/* MSVC CRT spellings of standard functions (declared by the standard
   headers the xtl.h stand-in includes). x87 status/control functions
   (_clearfp, _control87) are left out on purpose: they need code changes. */
#define _vsnprintf vsnprintf
#define _snprintf snprintf
#define _vsnwprintf vswprintf
#define _snwprintf swprintf
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define stricmp strcasecmp
#define strnicmp strncasecmp
#define _wcsicmp wcscasecmp
#define _wcsnicmp wcsncasecmp

/* MSVC pragmas the byte-matching build uses (inline_depth, optimize,
   intrinsic, function) only steer code generation; they are safe to ignore
   on another compiler. #pragma pack is understood by clang and GCC. */
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wunknown-pragmas"
#pragma clang diagnostic ignored "-Wignored-pragmas"
#pragma clang diagnostic ignored "-Wignored-pragma-intrinsic"
#pragma clang diagnostic ignored "-Wignored-pragma-optimize"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#endif

#endif /* not MSVC */
#endif /* H2_PORTABILITY_H */
