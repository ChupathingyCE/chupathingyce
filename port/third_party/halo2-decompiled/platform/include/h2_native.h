/* h2_native.h: force-included (-include) into every upstream source the
   native build compiles. Our own work; nothing here is from an SDK/XDK.

   On top of the portscan compat layer (spelling differences between MSVC
   and clang/GCC) it adds what a *linked* native build needs: the 16-bit
   wide-character runtime (platform/include/crt, from the Halo CE port), the
   x87 control-word functions, and our XDK declarations (xtl.h) in every
   unit, so the Winsock renames in h2xdk/xnet.h apply everywhere alike. */
#ifndef H2_NATIVE_H
#define H2_NATIVE_H

/* -fms-compatibility leaves out clang's GNU inline-model macros, without
   which glibc's <sys/cdefs.h> has no __extern_always_inline and its
   optimised <string.h> (C++ overloads) no longer parses */
#if defined(__clang__) && defined(__cplusplus) && !defined(__GNUC_STDC_INLINE__) && !defined(__GNUC_GNU_INLINE__)
#define __GNUC_STDC_INLINE__ 1
#endif

/* VC7.1 (without /Zc:wchar_t) has wchar_t as a typedef of unsigned short, and
   the sources mix the two freely; the build passes -Xclang -fno-wchar
   -fshort-wchar to clang, so wchar_t is that typedef here too */
#if defined(__cplusplus) && !defined(H2_WCHAR_T_DEFINED)
#define H2_WCHAR_T_DEFINED
#if !__is_identifier(wchar_t)
/* a C++ compiler with the builtin type (GCC): nothing to do */
#else
typedef unsigned short wchar_t;
/* and libstdc++ must not specialise its traits for a separate wchar_t */
#undef __WCHAR_TYPE__
#endif
#endif

#include "../compat/h2_portability.h"

/* the compat layer maps the MSVC wide names onto ISO ones; the native build
   has MSVC-semantics implementations instead (crt/wchar.h) */
/* Calling conventions: the retail build is /Gr (fastcall by default), so an
   explicit __fastcall in the sources means "the default", and the native
   build makes every convention the platform default. One convention
   everywhere means a declaration that disagrees with its definition (a
   function marked __stdcall in one unit and not in another, which Itanium
   mangling does not catch) can never unbalance the stack. The platform
   layer sees the same macros through these headers. */
#undef __stdcall
#undef __fastcall
#undef __cdecl
#undef __thiscall
#define __stdcall
#define __fastcall
#define __cdecl
#define __thiscall

#undef _vsnwprintf
#undef _snwprintf
#undef _wcsicmp
#undef _wcsnicmp
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

/* x87/MXCSR control (MSVC <float.h>). On x86 they set the real control
   word; on ARM they only record it (platform/src/msvc_float.c). */
unsigned int _control87(unsigned int new_value, unsigned int mask);
unsigned int _controlfp(unsigned int new_value, unsigned int mask);
unsigned int _clearfp(void);
unsigned int _statusfp(void);
#define _MCW_EM 0x0008001f
#define _MCW_IC 0x00040000
#define _MCW_RC 0x00000300
#define _MCW_PC 0x00030000
#define _PC_24 0x00020000
#define _PC_53 0x00010000
#define _PC_64 0x00000000
#define _RC_NEAR 0x00000000
#define _RC_CHOP 0x00000300

/* __debugbreak logs where it was hit (platform/src/boot_main.cpp) */
void h2_debugbreak(const char *file, int line);
#undef __debugbreak
#define __debugbreak() h2_debugbreak(__FILE__, __LINE__)

#ifdef __cplusplus
}
#endif

#ifndef _alloca
#define _alloca __builtin_alloca
#endif

#include "xtl.h"

#endif
