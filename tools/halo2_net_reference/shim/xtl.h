/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
typedef unsigned int DWORD; typedef unsigned short WORD; typedef unsigned char BYTE; typedef int BOOL; typedef int LONG;
typedef unsigned long long ULONGLONG; typedef void *HANDLE; typedef unsigned int UINT; typedef int INT;
typedef struct { unsigned int s_addr; } IN_ADDR;
typedef struct { IN_ADDR ina; IN_ADDR inaOnline; WORD wPortOnline; BYTE abEnet[6]; BYTE abOnline[20]; } XNADDR;
typedef struct { BYTE ab[8]; } XNKID;
typedef struct { BYTE ab[16]; } XNKEY;
#pragma pack(push, 4)
typedef struct { ULONGLONG qwUserID; DWORD dwUserFlags; } XUID;
#pragma pack(pop)
typedef unsigned int SOCKET;
typedef struct XNQOS XNQOS; /* (opaque: the streams never read it) */
DWORD GetTickCount(void);
