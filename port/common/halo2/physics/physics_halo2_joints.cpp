/*
PHYSICS_HALO2_JOINTS.CPP

A physics model's six joint kinds, from the tag's values, as
joint_constraint_create in K/src/physics/physlib_component_constraints.cpp
reads them (kirklandsig/halo2-decompiled 3768648; the caller,
physlib_component_build_constraints, @retail 0x1d77d0), over Rukus's
joints. None is driven. The game destroys a joint when its part breaks.

SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-FileCopyrightText: Halo 2's game code as decompiled by kirklandsig (halo2-decompiled)
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <string.h>

#include "physics_halo2_internal.h"

#define RADIANS_PER_DEGREE 0.017453292f

static float least(float a, float b)
{
	return a > b ? b : a;
}

static float most(float a, float b)
{
	return a > b ? a : b;
}

extern "C" void halo2_physics_joint_desc_init(struct halo2_physics_joint_desc *desc)
{
	memset(desc, 0, sizeof(*desc));
	desc->kind = HALO2_JOINT_BALL;
	desc->body_a = desc->body_b = -1;
	desc->axis_a[0] = desc->axis_b[0] = 1.f;
	desc->reference_a[1] = desc->reference_b[1] = 1.f;
}

/* The two frames: the pivots; column 2 (axis) a hinge's axle, a ragdoll's
plane axis or a slider's axis; column 1 (reference) a hinge's zero, a
ragdoll's twist axis or a slider's square. Rukus's axis is the joint's
main direction and its normal the one a turn is measured from. */
extern "C" int halo2_physics_joint_create(struct halo2_physics_joint_desc const *desc)
{
	if (!halo2_physics.world || !desc || !halo2_physics_note_get(desc->body_a))
		return -1;
	struct rukus_joint_desc joint;
	rukus_joint_desc_init(&joint);
	joint.body_a = desc->body_a;
	joint.body_b = desc->body_b >= 0 && halo2_physics_note_get(desc->body_b) ? desc->body_b : -1;
	halo2_to_metres(desc->pivot_a, joint.pivot_a, 3);
	halo2_to_metres(desc->pivot_b, joint.pivot_b, 3);
	memcpy(joint.axis_a, desc->axis_a, sizeof(joint.axis_a));
	memcpy(joint.axis_b, desc->axis_b, sizeof(joint.axis_b));
	memcpy(joint.normal_a, desc->reference_a, sizeof(joint.normal_a));
	memcpy(joint.normal_b, desc->reference_b, sizeof(joint.normal_b));
	/* (an override's strength replaces the tag's friction: limited hinges
	and ragdolls; sliders always keep their own) */
	float strength = desc->override_strength != 0.f ? desc->override_strength : desc->strength;
	float const *v = desc->values;

	switch (desc->kind)
	{
	case HALO2_JOINT_HINGE:
		joint.kind = RUKUS_JOINT_HINGE;
		joint.limited = 0;
		break;
	case HALO2_JOINT_LIMITED_HINGE:
		/* the angles negated, then ordered, in radians */
		joint.kind = RUKUS_JOINT_LIMITED_HINGE;
		joint.limited = 1;
		joint.limits[0] = least(-v[0], -v[1]) * RADIANS_PER_DEGREE;
		joint.limits[1] = most(-v[0], -v[1]) * RADIANS_PER_DEGREE;
		joint.friction = strength;
		break;
	case HALO2_JOINT_RAGDOLL:
		/* twist about the reference, the cone its larger angle, the plane
		range about the axis: each ordered, in radians */
		joint.kind = RUKUS_JOINT_RAGDOLL;
		memcpy(joint.axis_a, desc->reference_a, sizeof(joint.axis_a));
		memcpy(joint.axis_b, desc->reference_b, sizeof(joint.axis_b));
		memcpy(joint.normal_a, desc->axis_a, sizeof(joint.normal_a));
		memcpy(joint.normal_b, desc->axis_b, sizeof(joint.normal_b));
		joint.limits[0] = least(v[0], v[1]) * RADIANS_PER_DEGREE;
		joint.limits[1] = most(v[0], v[1]) * RADIANS_PER_DEGREE;
		joint.limits[2] = most(v[2], v[3]) * RADIANS_PER_DEGREE;
		joint.limits[3] = least(v[4], v[5]) * RADIANS_PER_DEGREE;
		joint.limits[4] = most(v[4], v[5]) * RADIANS_PER_DEGREE;
		joint.friction = strength;
		break;
	case HALO2_JOINT_BALL:
		joint.kind = RUKUS_JOINT_BALL;
		break;
	case HALO2_JOINT_STIFF_SPRING:
		/* held at its rest length */
		joint.kind = RUKUS_JOINT_STIFF_SPRING;
		joint.limits[0] = joint.limits[1] = v[0] * halo2_physics.metres;
		break;
	case HALO2_JOINT_PRISMATIC:
		/* travel as given, its own friction */
		joint.kind = RUKUS_JOINT_PRISMATIC;
		joint.limited = 1;
		joint.limits[0] = v[0] * halo2_physics.metres;
		joint.limits[1] = v[1] * halo2_physics.metres;
		/* (the tags' strengths passed as they are, for every kind: their
		units against Rukus's are to measure) */
		joint.friction = desc->strength;
		break;
	default:
		return -1;
	}
	return rukus_joint_create(halo2_physics.world, &joint);
}

extern "C" void halo2_physics_joint_destroy(int joint)
{
	if (halo2_physics.world && joint >= 0)
		rukus_joint_destroy(halo2_physics.world, joint);
}

extern "C" void halo2_physics_joint_scale(int joint, float limit_scale, float friction_scale)
{
	if (halo2_physics.world && joint >= 0)
		rukus_joint_scale(halo2_physics.world, joint, limit_scale, friction_scale);
}
