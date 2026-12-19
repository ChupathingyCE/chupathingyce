/* h2d_prefix.h: Project Ark's prefix for libh2d's units (not upstream code), force-included
   ahead of the native stand-ins (platform/include/h2_native.h). The decompilation's
   wchar_t is a typedef of unsigned short (-fno-wchar, as VC7.1's); a C++ library that
   specialises its traits for a wchar_t of its own (the portable build's GCC 10
   libstdc++) would define them twice, so the library is told it has none. */
/* (clang leaves __GNUC__ out under -fms-compatibility, and an older glibc's
   sys/cdefs.h - the portable build's 2.31 - then drops every __attribute__,
   the stand-ins' vector types' too; the native-boot Vita target's same fix) */
#if defined(__clang__) && !defined(__GNUC__)
#define __GNUC__ 4
#define __GNUC_MINOR__ 2
#define __GNUC_PATCHLEVEL__ 1
#endif
/* (and __STDC__, which it also leaves out there, and which that glibc wants
   with __GNUC__) */
#if defined(__clang__) && !defined(__STDC__)
#define __STDC__ 1
#endif
#if defined(__cplusplus)
/* (h2_native.h's first rule, needed before any of glibc's headers) */
#if defined(__clang__) && !defined(__GNUC_STDC_INLINE__) && !defined(__GNUC_GNU_INLINE__)
#define __GNUC_STDC_INLINE__ 1
#endif
/* (an older glibc's string.h - the portable build's 2.31 - defines its C++
   overloads of memchr, strchr and the rest inline when optimising, two
   definitions under one assembler name, which this compiler refuses: its
   declarations only) */
#if defined(__OPTIMIZE__)
#undef __OPTIMIZE__
#endif
#include <bits/c++config.h>
#undef _GLIBCXX_USE_WCHAR_T
#endif
#include "h2_native.h"
