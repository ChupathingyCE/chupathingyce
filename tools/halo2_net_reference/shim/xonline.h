/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* (stand-ins that session_states.h names in records the compared codecs
never touch: their sizes don't matter here) */
typedef struct { unsigned char opaque[4]; } XONLINE_FRIEND;
typedef struct { unsigned char opaque[4]; } XONLINE_MUTELISTUSER;
#define MAX_MUTELISTUSERS 1
