"""Halo 2's physics seam on Rukus, alone (port/common/halo2/physics).

The seam's units and a C harness are compiled with Rukus and nothing else
of the game: Rukus's objects come from a desktop build's tree when there is
one (build/macos or build/linux), else Rukus is compiled here.

Without maps:
- the collision filter is the game's table (physlib_world_create), and the
  layer rule is the game's (physlib_component_select_collision_layer);
- rays against a small level (a floor and a raised triangle) hit where the
  polygons are, with the surfaces' keys;
- a crate dropped on the floor comes to rest on it, asleep, and two runs
  from the same start hash the same, tick for tick;
- a sphere falling through a phantom is told entering and leaving it;
- a broken surface (the game's surface_active says so) is not touched;
- a pill query sees the crate, and not when the crate's object is left out;
- a limited hinge holds a body to the world.

With HALO_H2_XBOX_MAPS (a folder of Halo 2 Xbox maps, read only): the
first structure of each map in MAPS is read into the window (S1's reader,
source/cache/cache_files_halo2.c) and its collision BSP becomes the level:
vertical rays on a grid must hit where a plain polygon test over the same
surfaces says, and a crate dropped there hashes the same over two runs."""
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
SEAM = ROOT / "port/common/halo2/physics"
RUKUS = ROOT / "port/third_party/rukus"
SEAM_UNITS = sorted(SEAM.glob("*.cpp"))
MAPS = ["lockout", "cyclotron", "midship"]

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_engine_tags as tags  # noqa: E402  (S1's window harness: its stand-ins and rewrite)

HARNESS = r"""
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "physics_halo2.h"

static int failures;
#define CHECK(ok, ...) do { if (!(ok)) { failures++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------- a small level: a 20 wu floor at z 0 (surface 0, four sides)
and a triangle at z 1 (surface 1) */
static struct halo2_collision_plane planes[] = { { 0, 0, 1, 0 }, { 0, 0, 1, 1 } };
static struct halo2_collision_surface surfaces[] = { { 0, 0, 0, 0, 0 }, { 1, 4, 0, 0, 1 } };
static struct halo2_collision_edge edges[] = {
	{ { 0, 1 }, { 1, 0 }, { 0, -1 } }, { { 1, 2 }, { 2, 0 }, { 0, -1 } },
	{ { 2, 3 }, { 3, 0 }, { 0, -1 } }, { { 3, 0 }, { 0, 0 }, { 0, -1 } },
	/* (the triangle's edges walked clockwise: the seam turns it to its plane) */
	{ { 4, 6 }, { 5, 0 }, { 1, -1 } }, { { 6, 5 }, { 6, 0 }, { 1, -1 } }, { { 5, 4 }, { 4, 0 }, { 1, -1 } },
};
static struct halo2_collision_vertex vertices[] = {
	{ { -10, -10, 0 } }, { { 10, -10, 0 } }, { { 10, 10, 0 } }, { { -10, 10, 0 } },
	{ { 4, 4, 1 } }, { { 8, 4, 1 } }, { { 4, 8, 1 } },
};

static struct halo2_physics_level level(void)
{
	struct halo2_physics_level l = { 2, planes, 2, surfaces, 7, edges, 7, vertices };
	return l;
}

/* events seen */
static int entered, left, level_contacts, broken_surface = -1;
static void on_enter(void *c, int phantom, int body) { (void)c; (void)phantom; (void)body; entered++; }
static void on_leave(void *c, int phantom, int body) { (void)c; (void)phantom; (void)body; left++; }
static void on_contact(void *c, int a, int b, unsigned sa, unsigned sb, float const p[3], float const n[3], float speed)
{
	(void)c; (void)p; (void)n; (void)speed;
	if ((a == halo2_physics_level_body() && (sa >> 29) == 1) || (b == halo2_physics_level_body() && (sb >> 29) == 1))
		level_contacts++;
}
static int surface_active(void *c, unsigned key) { (void)c; return (int)(key & 0xffff) != broken_surface; }
static void surface_material(void *c, unsigned key, float *f, float *r) { (void)c; (void)key; *f = 0.8f; *r = 0.f; }

static void world(void)
{
	struct halo2_physics_world_desc desc;
	struct halo2_physics_level l = level();
	halo2_physics_world_desc_init(&desc);
	desc.gravity = 4.1712594f;
	desc.events.phantom_enter = on_enter;
	desc.events.phantom_leave = on_leave;
	desc.events.contact_added = on_contact;
	desc.events.surface_active = surface_active;
	desc.events.surface_material = surface_material;
	CHECK(halo2_physics_world_create(&desc, &l), "the world");
}

static int crate(float x, float y, float z, int object)
{
	struct halo2_physics_part box;
	struct halo2_physics_body_desc desc;
	memset(&box, 0, sizeof(box));
	box.type = HALO2_PART_BOX;
	box.half[0] = box.half[1] = box.half[2] = 0.45f;
	box.radius = 0.05f;
	box.rotation[3] = 1;
	box.friction = 0.6f;
	box.key = 7;
	halo2_physics_body_desc_init(&desc);
	desc.parts = &box;
	desc.part_count = 1;
	desc.position[0] = x; desc.position[1] = y; desc.position[2] = z;
	/* (a small turn, so the fall is not a perfect one) */
	desc.rotation[0] = 0.05f; desc.rotation[3] = 1;
	desc.motion = HALO2_MOTION_MOVING;
	desc.layer = halo2_physics_select_layer(HALO2_OBJECT_CRATE, HALO2_MOTION_MOVING, 3, 0, 0);
	desc.object_index = object;
	desc.mass = 100;
	return halo2_physics_body_create(&desc);
}

static int sphere(float x, float y, float z, float radius, int object)
{
	struct halo2_physics_part part;
	struct halo2_physics_body_desc desc;
	memset(&part, 0, sizeof(part));
	part.type = HALO2_PART_SPHERE;
	part.radius = radius;
	part.friction = 0.5f;
	halo2_physics_body_desc_init(&desc);
	desc.parts = &part;
	desc.part_count = 1;
	desc.position[0] = x; desc.position[1] = y; desc.position[2] = z;
	desc.layer = HALO2_LAYER_CRATE_MID_LEVEL;
	desc.object_index = object;
	desc.mass = 10;
	return halo2_physics_body_create(&desc);
}

static int meets(int a, int b) { return (halo2_physics_layer_collides(a) >> b) & 1; }

static void filter_and_layers(void)
{
	int a, b;
	/* (physlib_world_create's pairs, each both ways) */
	CHECK(!meets(HALO2_LAYER_CRATE_LOW_LEVEL, HALO2_LAYER_BIPED), "small crates pass through bipeds");
	CHECK(meets(HALO2_LAYER_CRATE_MID_LEVEL, HALO2_LAYER_BIPED), "medium crates meet bipeds");
	CHECK(!meets(HALO2_LAYER_VEHICLE_NO_LEVEL, HALO2_LAYER_FIXED), "no-level vehicles pass through the level");
	CHECK(meets(HALO2_LAYER_VEHICLE, HALO2_LAYER_FIXED), "vehicles meet the level");
	CHECK(!meets(HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_BIPED_FALLEN), "the fallen pass through each other");
	CHECK(meets(HALO2_LAYER_BIPED_FALLEN, HALO2_LAYER_CRATE_HIGH_LEVEL), "the fallen meet huge crates");
	CHECK(meets(HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_FIXED) && meets(HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_DEFAULT) &&
		!meets(HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_OVERRIDE) && !meets(HALO2_LAYER_BIPED_DEPLETED, HALO2_LAYER_MACHINE),
		"the depleted meet the level and the default layer only");
	CHECK(!meets(HALO2_LAYER_MACHINE_KEYFRAMED, HALO2_LAYER_MACHINE_KEYFRAMED), "keyframed machines pass through each other");
	CHECK(!meets(HALO2_LAYER_UNASSIGNED, HALO2_LAYER_BIPED) && meets(HALO2_LAYER_UNASSIGNED, HALO2_LAYER_FIXED), "unassigned");
	CHECK(meets(HALO2_LAYER_OVERRIDE, HALO2_LAYER_FIXED) && meets(HALO2_LAYER_OVERRIDE, HALO2_LAYER_OVERRIDE), "override");
	CHECK(!meets(HALO2_LAYER_PHANTOM, HALO2_LAYER_FIXED) && meets(HALO2_LAYER_PHANTOM, HALO2_LAYER_BIPED), "phantoms");
	for (a = 0; a < 32; a++)
		for (b = 0; b < 32; b++)
			CHECK(meets(a, b) == meets(b, a), "the table is both ways (%d %d)", a, b);
	CHECK(halo2_physics_select_layer(HALO2_OBJECT_CRATE, HALO2_MOTION_MOVING, 0, 0, 0) == HALO2_LAYER_CRATE_LOW_LEVEL &&
		halo2_physics_select_layer(HALO2_OBJECT_CRATE, HALO2_MOTION_MOVING, 2, 0, 0) == HALO2_LAYER_CRATE_MID_LEVEL &&
		halo2_physics_select_layer(HALO2_OBJECT_CRATE, HALO2_MOTION_MOVING, 5, 0, 0) == HALO2_LAYER_CRATE_HIGH_LEVEL,
		"a crate's layer by its level");
	CHECK(halo2_physics_select_layer(HALO2_OBJECT_VEHICLE, HALO2_MOTION_FIXED, 0, 0, 0) == HALO2_LAYER_VEHICLE &&
		halo2_physics_select_layer(HALO2_OBJECT_MACHINE, HALO2_MOTION_FIXED, 0, 0, 0) == HALO2_LAYER_FIXED &&
		halo2_physics_select_layer(HALO2_OBJECT_MACHINE, HALO2_MOTION_KEYFRAMED, 0, HALO2_RIGID_BODY_NO_LEVEL_COLLISION, 0) == HALO2_LAYER_MACHINE_KEYFRAMED &&
		halo2_physics_select_layer(HALO2_OBJECT_MACHINE, HALO2_MOTION_MOVING, 0, HALO2_RIGID_BODY_NO_LEVEL_COLLISION, 0) == HALO2_LAYER_MACHINE_NO_LEVEL &&
		halo2_physics_select_layer(HALO2_OBJECT_BIPED, HALO2_MOTION_MOVING, 0, 0, 1) == HALO2_LAYER_BIPED_DEPLETED &&
		halo2_physics_select_layer(HALO2_OBJECT_VEHICLE, HALO2_MOTION_MOVING, 0, HALO2_RIGID_BODY_OVERRIDE_LAYER, 0) == HALO2_LAYER_OVERRIDE,
		"fixed, keyframed, no-level, depleted and override layers");
}

static void rays(void)
{
	struct halo2_physics_hit hit;
	float from[3] = { -2, 3, 5 }, to[3] = { -2, 3, -5 };
	CHECK(halo2_physics_level_triangles() == 3, "three triangles (%d)", halo2_physics_level_triangles());
	CHECK(halo2_physics_ray(from, to, -1, -1, &hit) && fabsf(hit.fraction - 0.5f) < 1e-3f && fabsf(hit.point[2]) < 1e-3f &&
		hit.body == halo2_physics_level_body() && hit.surface == 0x20000000u && hit.normal[2] > 0.99f,
		"down onto the floor: %f %08x", hit.fraction, hit.surface);
	from[0] = to[0] = 5; from[1] = to[1] = 5;
	CHECK(halo2_physics_ray(from, to, -1, -1, &hit) && fabsf(hit.point[2] - 1) < 1e-3f && hit.surface == 0x20000001u,
		"down onto the triangle: %f %08x", hit.point[2], hit.surface);
	from[0] = to[0] = 30;
	CHECK(!halo2_physics_ray(from, to, -1, -1, &hit), "off the level, nothing");
	/* (a no-level vehicle's ray passes the level) */
	from[0] = to[0] = -2;
	CHECK(!halo2_physics_ray(from, to, HALO2_LAYER_VEHICLE_NO_LEVEL, -1, &hit), "a layer that passes the level");
}

static unsigned drop(int ticks, float *z, int *asleep)
{
	int body, k;
	float at[3], turn[4];
	world();
	body = crate(0, 0, 3, 5);
	CHECK(body >= 0, "a crate");
	for (k = 0; k < ticks; k++)
		halo2_physics_world_step(1.f / 30.f);
	halo2_physics_body_get(body, at, turn);
	*z = at[2];
	*asleep = !halo2_physics_body_active(body);
	return halo2_physics_state_hash();
}

static void crate_drop(void)
{
	float z1, z2;
	int asleep1, asleep2;
	unsigned first, second;
	level_contacts = 0;
	first = drop(300, &z1, &asleep1);
	CHECK(level_contacts > 0, "the crate told touching the floor, with its surface's key");
	halo2_physics_world_dispose();
	second = drop(300, &z2, &asleep2);
	CHECK(first == second, "two drops hash the same: %08x %08x", first, second);
	CHECK(z1 > 0.45f && z1 < 0.56f, "at rest on the floor: z %f", z1);
	CHECK(asleep1, "asleep after ten seconds");
	printf("crate hash %08x z %.4f\n", first, z1);
	{
		float a[3] = { 0, 0, 0.3f }, b[3] = { 0, 0, 0.7f };
		CHECK(halo2_physics_pill_overlaps(a, b, 0.3f, HALO2_LAYER_BIPED, -1, NULL, 0) == 1, "a pill there meets the crate");
		CHECK(halo2_physics_pill_overlaps(a, b, 0.3f, HALO2_LAYER_BIPED, 5, NULL, 0) == 0, "not the crate's own object");
	}
	{
		float low[3] = { -1, -1, 0 }, high[3] = { 1, 1, 2 };
		CHECK(halo2_physics_wake_in_box(low, high) >= 1, "the crate found in its box and woken");
	}
	halo2_physics_world_dispose();
}

static void phantom(void)
{
	int p, s, k, inside = 0;
	float low[3] = { -1, -1, -0.5f }, high[3] = { 1, 1, 0.5f }, at[3] = { -5, -5, 3 }, turn[4] = { 0, 0, 0, 1 };
	world();
	entered = left = 0;
	p = halo2_physics_phantom_box(low, high, at, turn, -1, 99);
	s = sphere(-5, -5, 6, 0.25f, 1);
	CHECK(p >= 0 && s >= 0, "a phantom and a sphere");
	for (k = 0; k < 90; k++)
	{
		int bodies[4];
		halo2_physics_world_step(1.f / 30.f);
		if (halo2_physics_phantom_overlaps(p, bodies, 4) == 1 && bodies[0] == s)
			inside++;
	}
	CHECK(entered == 1 && left == 1 && inside > 0, "entered %d, left %d, seen inside %d ticks", entered, left, inside);
	halo2_physics_world_dispose();
}

static void broken(void)
{
	int s, k;
	float at[3], turn[4];
	broken_surface = 1;
	world();
	s = sphere(5, 5, 3, 0.25f, 2);
	for (k = 0; k < 120; k++)
		halo2_physics_world_step(1.f / 30.f);
	halo2_physics_body_get(s, at, turn);
	CHECK(at[2] < 0.5f, "through the broken triangle to the floor: z %f", at[2]);
	halo2_physics_world_dispose();
	broken_surface = -1;
	world();
	s = sphere(5, 5, 3, 0.25f, 2);
	for (k = 0; k < 120; k++)
		halo2_physics_world_step(1.f / 30.f);
	halo2_physics_body_get(s, at, turn);
	CHECK(at[2] > 1.1f, "on the whole triangle: z %f", at[2]);
	halo2_physics_world_dispose();
}

static void hinge(void)
{
	int s, j, k;
	float at[3], turn[4];
	struct halo2_physics_joint_desc desc;
	world();
	s = sphere(0, 0, 5, 0.25f, 3);
	halo2_physics_joint_desc_init(&desc);
	desc.kind = HALO2_JOINT_LIMITED_HINGE;
	desc.body_a = s;
	desc.body_b = -1;
	desc.pivot_a[2] = 1;
	desc.pivot_b[2] = 6;
	desc.axis_a[0] = desc.axis_b[0] = 1;
	desc.reference_a[1] = desc.reference_b[1] = 0;
	desc.reference_a[2] = desc.reference_b[2] = -1;
	desc.axis_a[1] = desc.axis_b[1] = 0;
	desc.values[0] = -45;
	desc.values[1] = 45;
	j = halo2_physics_joint_create(&desc);
	CHECK(j >= 0, "a limited hinge");
	for (k = 0; k < 60; k++)
		halo2_physics_world_step(1.f / 30.f);
	halo2_physics_body_get(s, at, turn);
	CHECK(fabsf(at[2] - 5) < 0.05f, "held where it hangs: z %f", at[2]);
	halo2_physics_world_dispose();
}

int main(void)
{
	filter_and_layers();
	world();
	rays();
	halo2_physics_world_dispose();
	crate_drop();
	phantom();
	broken();
	hinge();
	printf("physics seam failures %d\n", failures);
	return failures ? 1 : 0;
}
"""

# the real level: S1's window reader places a map; its first structure's
# collision BSP (sbsp +0x14) becomes the seam's level
MAP_HARNESS_MAIN = r"""
#include "physics_halo2.h"
#include <math.h>

static int failures;
#define CHECK(ok, ...) do { if (!(ok)) { failures++; if (failures < 20) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

struct block { long count; unsigned int address; };

/* the polygon's plane crossing under a vertical ray, the plain way: the
surface's vertices walked as the game walks them, the point inside the
polygon seen from above */
static int polygon_height(struct halo2_physics_level const *l, int s, float x, float y, float *z)
{
	float px[64], py[64], pz[64];
	int n = 0, edge = l->surfaces[s].first_edge_index, first = edge, k, inside = 0;
	do
	{
		struct halo2_collision_edge const *e = &l->edges[edge];
		int side = e->surfaces[1] == s;
		float const *p = l->vertices[e->vertices[side]].position;
		if (n == 64)
			return 0;
		px[n] = p[0]; py[n] = p[1]; pz[n] = p[2]; n++;
		edge = e->next[side];
	} while (edge != first && edge < l->edge_count);
	if (n < 3)
		return 0;
	for (k = 0; k < n; k++)
	{
		int m = (k + n - 1) % n;
		if ((py[k] > y) != (py[m] > y) && x < (px[m] - px[k]) * (y - py[k]) / (py[m] - py[k]) + px[k])
			inside = !inside;
	}
	if (!inside)
		return 0;
	{
		struct halo2_collision_plane const *p = &l->planes[l->surfaces[s].plane_index & 0x7fff];
		if (fabsf(p->k) < 1e-4f)
			return 0;
		*z = (p->d - p->i * x - p->j * y) / p->k;
	}
	return 1;
}

int main(int argc, char **argv)
{
	void *reserved;
	struct halo2_physics_level level;
	struct halo2_physics_world_desc desc;
	unsigned char const *scenario, *reference, *bsp, *collision;
	struct block b[8];
	long count, tag;
	unsigned int first;
	int k, rays = 0, agree = 0, misses = 0;
	float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };
	char path[1024];

	if (argc != 3)
		return 2;
	reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (reserved == MAP_FAILED)
		return 3;
	test_window_base = (unsigned long long)reserved;
	snprintf(path, sizeof(path), "%s%s.map", argv[1], argv[2]);
	/* (Halo 2 runs: its memory reserved, and the map's stage begun, as
	K program_run and main_map_resources do) */
	if (!physical_memory_halo2_reserve() || !physical_memory_halo2_begin_nested_heap())
	{
		printf("Halo 2's memory can't be reserved\n");
		return 6;
	}
	if (!cache_files_halo2_load_map(path))
	{
		printf("the window reader can't load it: %s\n", cache_files_halo2_error());
		return 4;
	}
	if (!cache_files_halo2_load_structure_bsp(0))
		return 5;
	scenario = cache_files_halo2_tag_get('scnr', cache_files_halo2_scenario_index());
	memcpy(&count, scenario + CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET, 4);
	memcpy(&first, scenario + CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET + 4, 4);
	reference = xbox_pointer(first);
	tag = ((struct cache_file_halo2_structure_reference const *)reference)->bsp_tag_index;
	bsp = cache_files_halo2_tag_get('sbsp', tag);
	if (!bsp)
		return 6;
	memcpy(&first, bsp + 0x18, 4);
	collision = xbox_pointer(first);
	for (k = 0; k < 8; k++)
	{
		memcpy(&b[k].count, collision + 8 * k, 4);
		memcpy(&b[k].address, collision + 8 * k + 4, 4);
	}
	/* (s_bsp3d: nodes, planes, leaves, 2D references, 2D nodes, surfaces,
	edges, vertices) */
	level.plane_count = (int)b[1].count;
	level.planes = xbox_pointer(b[1].address);
	level.surface_count = (int)b[5].count;
	level.surfaces = xbox_pointer(b[5].address);
	level.edge_count = (int)b[6].count;
	level.edges = xbox_pointer(b[6].address);
	level.vertex_count = (int)b[7].count;
	level.vertices = xbox_pointer(b[7].address);
	for (k = 0; k < level.vertex_count; k++)
	{
		int a;
		for (a = 0; a < 3; a++)
		{
			float v = level.vertices[k].position[a];
			low[a] = v < low[a] ? v : low[a];
			high[a] = v > high[a] ? v : high[a];
		}
	}
	halo2_physics_world_desc_init(&desc);
	desc.gravity = 4.1712594f;
	CHECK(halo2_physics_world_create(&desc, &level), "the world");

	/* vertical rays on a 24 x 24 grid: the first hit's height against the
	highest polygon under the ray's start */
	{
		int gx, gy;
		for (gx = 0; gx < 24; gx++)
			for (gy = 0; gy < 24; gy++)
			{
				float x = low[0] + (high[0] - low[0]) * (gx + 0.37f) / 24.f;
				float y = low[1] + (high[1] - low[1]) * (gy + 0.61f) / 24.f;
				float from[3] = { x, y, high[2] + 1.f }, to[3] = { x, y, low[2] - 1.f };
				float best = -1e9f, z;
				int s, found = 0, best_s = -1;
				struct halo2_physics_hit hit;
				int count = level.surface_count;
				if (count && (level.surfaces[count - 1].flags & HALO2_SURFACE_EXCLUDED_FLAG))
					count--;
				for (s = 0; s < count; s++)
					if (polygon_height(&level, s, x, y, &z) && z > best)
					{
						best = z;
						best_s = s;
						found = 1;
					}
				rays++;
				if (halo2_physics_ray(from, to, HALO2_LAYER_BIPED, -1, &hit))
				{
					if (found && fabsf(hit.point[2] - best) < 2e-3f)
						agree++;
					else if (found)
						CHECK(0, "ray %d %d: %f (surface %u) against %f (surface %d)", gx, gy, hit.point[2],
							hit.surface & 0xffff, best, best_s);
				}
				else if (found)
					misses++;
				else
					agree++;
			}
	}
	printf("level surfaces %d triangles %d rays %d agree %d misses %d\n", level.surface_count,
		halo2_physics_level_triangles(), rays, agree, misses);
	CHECK(agree * 100 >= rays * 98, "rays agree %d of %d", agree, rays);

	/* a crate dropped at the level's middle, twice */
	{
		unsigned hashes[2];
		int run;
		for (run = 0; run < 2; run++)
		{
			struct halo2_physics_part box;
			struct halo2_physics_body_desc body;
			struct halo2_physics_hit hit;
			float from[3] = { (low[0] + high[0]) / 2, (low[1] + high[1]) / 2, high[2] + 1 }, to[3];
			int id, t;
			if (run)
			{
				halo2_physics_world_dispose();
				halo2_physics_world_create(&desc, &level);
			}
			memcpy(to, from, sizeof(to));
			to[2] = low[2] - 1;
			if (!halo2_physics_ray(from, to, -1, -1, &hit))
				hit.point[2] = (low[2] + high[2]) / 2;
			memset(&box, 0, sizeof(box));
			box.type = HALO2_PART_BOX;
			box.half[0] = box.half[1] = box.half[2] = 0.4f;
			box.radius = 0.05f;
			box.rotation[3] = 1;
			box.friction = 0.6f;
			halo2_physics_body_desc_init(&body);
			body.parts = &box;
			body.part_count = 1;
			body.position[0] = from[0];
			body.position[1] = from[1];
			body.position[2] = hit.point[2] + 3;
			body.rotation[1] = 0.1f;
			body.rotation[3] = 1;
			body.layer = HALO2_LAYER_CRATE_MID_LEVEL;
			body.mass = 80;
			id = halo2_physics_body_create(&body);
			CHECK(id >= 0, "a crate");
			for (t = 0; t < 300; t++)
				halo2_physics_world_step(1.f / 30.f);
			hashes[run] = halo2_physics_state_hash();
		}
		CHECK(hashes[0] == hashes[1], "the drop hashes the same: %08x %08x", hashes[0], hashes[1]);
		printf("level crate hash %08x\n", hashes[0]);
	}
	halo2_physics_world_dispose();
	cache_files_halo2_unload_structure_bsp();
	cache_files_halo2_dispose_map();
	physical_memory_halo2_end_nested_heap();
	physical_memory_halo2_release();
	printf("physics level failures %d\n", failures);
	return failures ? 1 : 0;
}
"""


def rukus_objects(work: Path) -> list:
    """Rukus's objects: a desktop build's, else compiled here"""
    for tree in ("build/macos/obj", "build/linux/obj"):
        found = sorted((ROOT / tree / "port/third_party/rukus").rglob("*.o"))
        if found:
            return found
    sys.path.insert(0, str(ROOT / "tools"))
    import linux_build  # noqa: E402
    sources = [s for s in linux_build.jolt_sources() if "third_party/rukus" in s.as_posix()]
    cxx = shutil.which("clang++") or shutil.which("c++")
    flags = ["-std=c++17", "-O2", "-fno-rtti", "-fno-exceptions", "-ffp-contract=off", "-w", "-DNDEBUG",
             *linux_build.JOLT_INCLUDES]
    objects = []

    def one(source):
        obj = work / "rukus" / source.with_suffix(".o")
        obj.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([cxx, *flags, "-c", str(ROOT / source), "-o", str(obj)], check=True, cwd=ROOT)
        return obj

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        objects = list(pool.map(one, sources))
    return objects


def seam_objects(work: Path) -> list:
    cxx = shutil.which("clang++") or shutil.which("c++")
    out = []
    for unit in SEAM_UNITS:
        obj = work / unit.with_suffix(".o").name
        subprocess.run([cxx, "-std=c++17", "-O2", "-fno-rtti", "-fno-exceptions", "-ffp-contract=off", "-Wall",
                        "-Werror", "-I", str(SEAM), "-I", str(RUKUS / "include"), "-c", str(unit), "-o", str(obj)],
                       check=True)
        out.append(obj)
    return out


@pytest.fixture(scope="module")
def built(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    cxx = shutil.which("clang++") or shutil.which("c++")
    if not cc or not cxx:
        pytest.skip("no C and C++ compiler")
    work = tmp_path_factory.mktemp("halo2_physics")
    linked = [*seam_objects(work), *rukus_objects(work)]
    harness = work / "harness.c"
    harness.write_text(HARNESS)
    obj = work / "harness.o"
    subprocess.run([cc, "-std=gnu11", "-O1", "-Wall", "-I", str(SEAM), "-c", str(harness), "-o", str(obj)], check=True)
    out = work / "physics"
    subprocess.run([cxx, "-o", str(out), str(obj), *(str(o) for o in linked), "-lpthread"], check=True)
    return work, linked, out


def test_the_seam_alone(built):
    result = subprocess.run([str(built[2])], capture_output=True, text=True, timeout=300)
    print(result.stdout)
    assert result.returncode == 0, result.stdout + result.stderr
    assert "physics seam failures 0" in result.stdout


@pytest.fixture(scope="module")
def level_binary(built):
    work, linked, _ = built
    cc = shutil.which("clang") or shutil.which("cc")
    directory = work / "level"
    copy = directory / "lp64"
    for path in sorted(tags.HALO2.iterdir()):
        if path.name in tags.HALO2_FILES:
            tags.rewrite(path, copy / path.relative_to(ROOT))
    for folder in (tags.NATIVE, tags.AREA):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                tags.rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.c", "cache_files_halo2.h", "physical_memory_map_halo2.c", "physical_memory_map_halo2.h"):
        tags.rewrite(tags.CACHE / name, copy / "source/cache" / name)
    (copy / "port/third_party").symlink_to(ROOT / "port/third_party", target_is_directory=True)
    (directory / "cseries.h").write_text(tags.CSERIES)
    (directory / "cseries_windows.h").write_text(tags.CSERIES_WINDOWS)
    prefix = tags.HARNESS.split("static int failures;")[0]
    harness = copy / "level.c"
    tags.rewrite(Path("/dev/stdin"), harness, prefix + MAP_HARNESS_MAIN)
    sources = [harness, copy / "source/cache/cache_files_halo2.c", copy / "source/cache/physical_memory_map_halo2.c",
               copy / "port/linux/game/halo2/h2_tags.c",
               copy / "port/common/native/game/native_tags.c", copy / "port/common/native/game/native_pages.c",
               copy / "port/common/halo2/mcc/halo2_mcc_map.c", copy / "port/common/halo2/mcc/halo2_mcc_layouts.c",
               *sorted(tags.ZLIB.glob("*.c"))]
    objects = []
    for source in sources:
        obj = directory / (source.stem + ".o")
        subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DZ_PREFIX", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                        "-I", str(copy / "source"), "-I", str(copy / "port/linux/game/halo2"),
                        "-I", str(copy / "port/common/native/game"), "-I", str(tags.ZLIB), "-I", str(SEAM),
                        "-c", str(source), "-o", str(obj)], check=True)
        objects.append(obj)
    out = directory / "level"
    cxx = shutil.which("clang++") or shutil.which("c++")
    subprocess.run([cxx, "-o", str(out), *(str(o) for o in objects), *(str(o) for o in linked), "-lpthread"],
                   check=True)
    return out


@pytest.mark.parametrize("name", MAPS)
def test_a_shipped_level(level_binary, name):
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    maps = str(Path(maps)) + "/"
    if not os.path.exists(maps + name + ".map"):
        pytest.skip(f"no {name}.map")
    result = subprocess.run([str(level_binary), maps, name], capture_output=True, text=True, timeout=600)
    print(result.stdout)
    assert result.returncode == 0, result.stdout + result.stderr
    assert "physics level failures 0" in result.stdout
