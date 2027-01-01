/*
PROJECTILES_HALO2.C

Halo 2's projectiles (projectiles_halo2.h). So far a barrel's shot is
counted as waiting: the projectile object and its flight come next.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "items/projectiles_halo2.h"

/* ---------- globals */

static struct
{
	long shots;
	long waiting;
} projectiles_halo2;

/* ---------- public code */

void projectile_halo2_create_from_barrel(
	long weapon_index,
	short barrel_index,
	real barrel_blend)
{
	(void)weapon_index;
	(void)barrel_index;
	(void)barrel_blend;
	projectiles_halo2.waiting++;
}

void projectiles_halo2_statistics(
	long *shots,
	long *waiting)
{
	*shots = projectiles_halo2.shots;
	*waiting = projectiles_halo2.waiting;
}

#endif
