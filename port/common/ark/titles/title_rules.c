/*
TITLE_RULES.C

The loaded level's title's rules (title_rules.h).

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "title_rules.h"

#include <stddef.h>

static struct title_rules const title_rules_base = { "base" };
static struct title_rules const *title_rules_loaded = &title_rules_base;

struct title_rules const *title_rules(void)
{
	return title_rules_loaded;
}

void title_rules_set(struct title_rules const *rules)
{
	title_rules_loaded = rules ? rules : &title_rules_base;
}

unsigned char title_rules_weapon_heat_held(long weapon_index)
{
	return title_rules_loaded->weapon_heat_held ? title_rules_loaded->weapon_heat_held(weapon_index) : 0;
}
