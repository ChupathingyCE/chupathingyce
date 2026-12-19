/* h2d_api.cpp: Project Ark's glue (not upstream code): the tag window given to the
   decompilation (h2d_attach), the traps' landing (h2d_trap), and the scratch world the
   leaf calls run in. port/linux/game/halo2/h2d_api.h says what each call is. */

#include "globals.h"
#include "data_array.h"
#include "h2d_glue.h"

#include <stdlib.h>

extern "C" void platform_log(char const *format, ...);
extern "C" unsigned long const h2d_trap_addresses[];
extern "C" long const h2d_trap_count;

jmp_buf *h2d_trap_return;
bool h2d_attached;
long h2d_instance_count;
struct h2d_tag_instance const *h2d_instances;
static unsigned long h2d_trap_last;

/* the scratch world */
static s_record_pool h2d_object_pool, h2d_actor_pool;
static unsigned char h2d_object_header[16] __attribute__((aligned(16)));
static unsigned char h2d_object[0x2000] __attribute__((aligned(16)));
static unsigned char h2d_actor[0x1000] __attribute__((aligned(16)));
static s_game_time_globals h2d_time;

static struct
{
	s_record_pool *objects, *actors;
	s_game_time_globals *time;
} h2d_saved;

/* (h2d_traps.S: each trap pushes its index and calls here) */
extern "C" void h2d_trap(long index)
{
	unsigned long address = index >= 0 && index < h2d_trap_count ? h2d_trap_addresses[index] : 0;

	h2d_trap_last = address ? address : 0xFFFFFFFFUL;
	if (h2d_trap_return)
		longjmp(*h2d_trap_return, 1);
	platform_log("libh2d: trap %ld (retail 0x%lx) reached outside a call: stopping", index, address);
	abort();
}

extern "C" unsigned long h2d_last_trap(void)
{
	return h2d_trap_last;
}

extern "C" int h2d_attach(struct h2d_tag_instance const *instances, long count, unsigned long globals_address,
	unsigned long scenario_address)
{
	if (!instances || count <= 0 || count > 0x10000)
		return H2D_BAD_ARGUMENT;
	h2d_instances = instances;
	h2d_instance_count = count;
	g_4e3b44 = (s_tag_instance *)instances;
	g_4e034c = (s_tag_header_globals *)globals_address;
	g_4e0350 = (s_palette_source_globals *)scenario_address;
	h2d_attached = true;
	return H2D_OK;
}

extern "C" void h2d_detach(void)
{
	h2d_attached = false;
	h2d_instances = NULL;
	h2d_instance_count = 0;
	g_4e3b44 = NULL;
	g_4e034c = NULL;
	g_4e0350 = NULL;
}

unsigned char *h2d_tag_data(long index, unsigned long group_tag)
{
	long i = index & 0xFFFF;

	if (!h2d_attached || index == -1 || i >= h2d_instance_count)
		return NULL;
	if (group_tag && h2d_instances[i].group_tag != group_tag)
		return NULL;
	if ((unsigned long)index > 0xFFFF && h2d_instances[i].handle != (unsigned long)index)
		return NULL;
	return (unsigned char *)h2d_instances[i].address;
}

void h2d_world_save(void)
{
	h2d_saved.objects = g_4e0300;
	h2d_saved.actors = g_4f55f0;
	h2d_saved.time = g_510c54;
	h2d_trap_last = 0;
}

void h2d_world_restore(void)
{
	g_4e0300 = h2d_saved.objects;
	g_4f55f0 = h2d_saved.actors;
	g_510c54 = h2d_saved.time;
}

void *h2d_scratch_object(unsigned long size)
{
	if (size > sizeof(h2d_object))
		abort();
	memset(h2d_object, 0, sizeof(h2d_object));
	memset(h2d_object_header, 0, sizeof(h2d_object_header));
	*(void **)(h2d_object_header + 8) = h2d_object;
	memset(&h2d_object_pool, 0, sizeof(h2d_object_pool));
	h2d_object_pool.maximum_count = 1;
	h2d_object_pool.size = 12;
	h2d_object_pool.valid = 1;
	h2d_object_pool.data = h2d_object_header;
	g_4e0300 = &h2d_object_pool;
	return h2d_object;
}

void *h2d_scratch_actor(unsigned long size)
{
	if (size > sizeof(h2d_actor))
		abort();
	memset(h2d_actor, 0, sizeof(h2d_actor));
	memset(&h2d_actor_pool, 0, sizeof(h2d_actor_pool));
	h2d_actor_pool.maximum_count = 1;
	h2d_actor_pool.size = (long)size;
	h2d_actor_pool.valid = 1;
	h2d_actor_pool.data = h2d_actor;
	g_4f55f0 = &h2d_actor_pool;
	return h2d_actor;
}

void h2d_scratch_time(short ticks_per_second)
{
	memset(&h2d_time, 0, sizeof(h2d_time));
	h2d_time.active = true;
	h2d_time.field_2_3 = ticks_per_second;
	h2d_time.rate = ticks_per_second > 0 ? 1.0f / ticks_per_second : 0.0f;
	h2d_time.scale = 1.0f;
	g_510c54 = &h2d_time;
}
