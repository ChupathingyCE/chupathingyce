/* win32_base.h: Win32 base types for the native build. The portscan compat
   layer's win32_types.h (our own, from the public Win32 documentation) plus
   the COM spelling macros. Not an SDK file. */
#ifndef H2_WIN32_BASE_H
#define H2_WIN32_BASE_H

#include "../compat/xdk_shim/win32_types.h"

typedef unsigned short ATOM;
typedef DWORD *PDWORD_PTR;
typedef void *HGLOBAL, *HLOCAL;
typedef long *LPLONG_;
typedef unsigned long long QWORD;

#define MAKEWORD(a, b) ((WORD)(((BYTE)((DWORD_PTR)(a) & 0xff)) | ((WORD)((BYTE)((DWORD_PTR)(b) & 0xff))) << 8))
#define LOBYTE(w) ((BYTE)((DWORD_PTR)(w) & 0xff))
#define HIBYTE(w) ((BYTE)((DWORD_PTR)(w) >> 8))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define min(a, b) (((a) < (b)) ? (a) : (b))

/* COM spellings (public COM documentation) */
#ifdef __cplusplus
#define STDMETHODCALLTYPE __stdcall
#define STDMETHOD(method) virtual HRESULT STDMETHODCALLTYPE method
#define STDMETHOD_(type, method) virtual type STDMETHODCALLTYPE method
#define PURE = 0
#define THIS_
#define THIS void
#define DECLARE_INTERFACE(iface) struct iface
#define DECLARE_INTERFACE_(iface, base) struct iface : public base
#endif
typedef struct _GUID { DWORD Data1; WORD Data2; WORD Data3; BYTE Data4[8]; } GUID, IID;
#ifdef __cplusplus
#define REFIID const IID &
#define REFGUID const GUID &
#else
#define REFIID const IID *
#define REFGUID const GUID *
#endif
typedef LONG SCODE;
#define C_ASSERT(e) typedef char __C_ASSERT__[(e) ? 1 : -1]

#endif
