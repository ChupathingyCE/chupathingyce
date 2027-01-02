/*
PHYSLIB_HALO2.H

Halo 2's physics components: the game's side of its physics, one
component per object with bodies (units, machines, crates, creatures),
over the physics seam (port/common/halo2/physics/physics_halo2.h). The
world lives while a section of the level is loaded (row 59).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later), Bungie's physics layer only: K/src/physics/
physlib_world.cpp, physlib_bsp_lifecycle.cpp, physlib_world_step.cpp,
physlib_components.cpp, physlib_component_model_bodies.cpp,
physlib_component_insertion.cpp; K/src/objects/object_attachment.cpp
(object_copy_physics_motion). K/src/physics_library is never read.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PHYSLIB_HALO2_H
#define __PHYSLIB_HALO2_H
#pragma once

#ifdef HALO_HALO2

struct physics_model_rigid_body_halo2;

/* ---------- prototypes/PHYSLIB_HALO2.C */

/* K physlib_start_structure_simulation (physlib_bsp_lifecycle.cpp @retail
0x1c2690): the loaded section's world, its level, every object's
component; and K physlib_stop_structure_simulation (@retail 0x1c27a0) */
void physlib_halo2_start_structure_simulation(void);
void physlib_halo2_stop_structure_simulation(void);

/* K physlib_object_attach (physlib_world.cpp @retail 0x1c35f0) and the
detach: an object's component made, or taken away with its bodies */
void physlib_halo2_object_attach(long object_index);
void physlib_halo2_object_detach(long object_index);
/* K object_physics_remove_from_world (@retail 0xb8840) and
object_physics_add_to_world (@retail 0xb8890): the component kept out of
the world (its bodies released) and put back */
void physlib_halo2_object_remove_from_world(long object_index);
void physlib_halo2_object_add_to_world(long object_index);
/* K physlib_object_on_activation (@retail 0x1c3850) */
void physlib_halo2_object_on_activation(long object_index);

/* K physlib_world_step (physlib_world_step.cpp @retail 0x1c3d30) */
void physlib_halo2_world_step(void);
/* K object_copy_physics_motion (object_attachment.cpp @retail 0xbc5e0): an
object's pose, velocities and rest from its bodies */
void physlib_halo2_copy_physics_motion(long object_index);
/* K object_get_center_of_mass (unit_eye_position.cpp @retail 0xb9ef0) */
void physlib_halo2_object_center_of_mass(long object_index, real_point3d *center);
/* the physics model's record of an object's main rigid body (its mass,
inertia and center of mass) and its seam body; NULL and -1 for none */
struct physics_model_rigid_body_halo2 const *physlib_halo2_object_rigid_body(long object_index, int *body);
/* K physlib_component_find_clear_position (physlib_components.cpp @retail
0x1d48f0), over the seam's clear-position queries (ours, see
physlib_halo2.c): a place near target where the object's main body fits,
its origin in a cluster; TRUE and the place, its leaf and cluster */
boolean physlib_halo2_find_clear_position(long object_index, long collision_layer, real_point3d const *target,
	real_vector3d const *offset, real minimum_radius, real radius, boolean allow_downward,
	real_point3d const *root_point, long root_object_index, real_point3d *clear_position,
	long *leaf_index, short *cluster_index);
/* K physlib_object_sync_body_placement (@retail 0x1c4a80): the bodies
moved to the object's placement (a lone root body's, here) */
void physlib_halo2_object_sync_body_placement(long object_index, boolean position_omitted, boolean force);
/* the seam's body of an object's main rigid body, or -1 */
int physlib_halo2_object_main_body(long object_index);
/* (the machines', devices_halo2.c) K machine_keyframe_rigid_bodies
(machine_object_type.cpp @retail 0x115b10): TRUE when it moved bodies;
K machine_clear_keyframed_velocities (@retail 0x115c70) */
boolean physlib_halo2_machine_keyframe_bodies(long object_index, boolean snap_immediately);
void physlib_halo2_machine_clear_keyframed_velocities(long object_index);

/* (ours, for the headless log and tests) the bodies and the awake ones, and
the world's state hash (0 without a world) */
void physlib_halo2_statistics(long *components, long *bodies, long *moving, long *awake, unsigned long *hash);
/* (ours, a headless option) every moving body raised by lift (world units)
and woken */
/* K physlib_component_rigid_bodies_activate (@retail 0x1d1c60) */
void physlib_halo2_component_rigid_bodies_activate(long component_index);
/* K physlib_object_apply_impulse (physlib_world.cpp @retail 0x1c4c50): the
velocity change at point (NULL: at the centre) and the spin to the movable
bodies of the object's root, one body if a node on the root picks it;
TRUE if the main body took it, with its owner and velocities */
boolean physlib_halo2_object_apply_impulse(long object_index, long node_index, real_point3d const *point,
	real_vector3d const *velocity_change, real_vector3d const *spin, long *owner_index,
	real_vector3d *linear_velocity, real_vector3d *angular_velocity);
void physlib_halo2_wake_all(float lift);
/* the object of a hit body's user (struct halo2_physics_hit), NONE for the level */
long physlib_halo2_component_object(unsigned int user);

#endif

#endif
