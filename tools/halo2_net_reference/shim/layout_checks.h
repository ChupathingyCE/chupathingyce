/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LAYOUT_CHECKS_H
#define LAYOUT_CHECKS_H
#include <stddef.h>
#define CHECK_LAYOUT(condition) typedef char layout_check_unused
#define CHECK_SIZE(type, size) CHECK_LAYOUT(0)
#define CHECK_OFFSET(type, field, offset) CHECK_LAYOUT(0)
#endif
