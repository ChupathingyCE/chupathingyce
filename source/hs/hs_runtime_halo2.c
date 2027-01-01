/*
HS_RUNTIME_HALO2.C

Halo 2's script runtime (hs_runtime_halo2.h; docs/halo2-engine.md
"Scripts"). In Kirk's order: the pools (K hs_init), the map's start (the
globals' first values on one thread, then a thread per startup, dormant and
continuous script), the scheduler's tick, the thread loop, the evaluators
of the special forms and the built-ins whose systems are here, the casts,
the globals and the object lists. Every other slot of the function table
(hs_tables_halo2.c) runs the counted "not yet" stub.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors). Each function cites its
K file and retail address. Ours on top, marked "(ours)": the node, frame
and index bounds checks (a bad index finds nothing instead of reading past
a block), a stack that would overflow its thread ends the thread, a cast
the Xbox has no entry for keeps the value (the Xbox calls address 0), and
the upper bytes of a short or boolean result are filled (as Kirk's PC port
does: K hs_returned_value.h).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "structures/cluster_partitions_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "hs/hs_runtime_halo2.h"
#include "hs/cinematics_halo2.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K hs_script_execution.cpp: the functions' slots the evaluators test */
	_hs_halo2_function_and = 5,
	_hs_halo2_function_add = 7,
	_hs_halo2_function_subtract = 8,
	_hs_halo2_function_multiply = 9,
	_hs_halo2_function_divide = 10,
	_hs_halo2_function_minimum = 11,
	_hs_halo2_function_maximum = 12,
	_hs_halo2_function_not_equal = 14,
	_hs_halo2_function_greater = 15,
	_hs_halo2_function_less = 16,
	_hs_halo2_function_greater_or_equal = 17,
	_hs_halo2_function_less_or_equal = 18,
	_hs_halo2_function_sleep_until_condition = 21,
	_hs_halo2_function_unit_filter = 24,
	/* K k_hs_filter_function_base: the unit filter is the table's entry 1 */
	HS_HALO2_FILTER_FUNCTION_BASE = _hs_halo2_function_unit_filter - 1,
	/* K k_hs_default_poll_interval_in_thirtieths */
	HS_HALO2_DEFAULT_POLL_INTERVAL = 30,
	/* K the steps of the delay and the wait, kept in their frames */
	_hs_halo2_delay_read_script = 0,
	_hs_halo2_delay_apply = 1,
	_hs_halo2_wait_read_timeout = 0,
	_hs_halo2_wait_test_condition = 1,
	/* K globals.h: the deterministic seed's step */
	HS_HALO2_RANDOM_MULTIPLIER = 1664525,
	HS_HALO2_RANDOM_INCREMENT = 1013904223,
	HS_HALO2_RANDOM_RESULT_SHIFT = 16,
	/* K game_loop.h */
	_hs_halo2_simulation_distributed_client = 4,
	_hs_halo2_game_difficulty_normal = 1,
	HS_HALO2_INDEX_MASK = 0xFFFF,
};

/* K k_hs_seconds_per_delay_unit: scripts count time in thirtieths of a
second, whatever the tick rate */
#define HS_HALO2_SECONDS_PER_DELAY_UNIT 0.033333335f

/* K g_hs_type_size_table: the bytes an equality test compares, by type */
static short const hs_halo2_type_sizes[HS_HALO2_TYPE_COUNT] =
{
	0, 0, 0, 0, 0, 1, 4, 2, 4, 4, 2, 4, 4, 2, 2, 2,
	2, 2, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 2, 4,
	4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2,
	2, 2, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2
};

/* ---------- structures */

/* an engine global with storage of ours: the ones only scripts read and
write (K hs_script_execution.cpp's g_hs_external_* and
g_hs_integer_sequence_storage, with K's first values). The rest of K's 49
bindings are other systems' variables: they read as their type's empty
value until their system comes over */
struct hs_halo2_engine_variable
{
	short index;
	short type;
	union hs_halo2_value first_value;
};

struct hs_halo2_globals
{
	struct data_halo2_array *threads;
	struct data_halo2_array *global_values;
	struct data_halo2_array *object_lists;
	struct data_halo2_array *list_references;
	/* K g_hs_expression_nodes: the scenario's block, in the window (the
	Xbox adopts it into a record pool in virtual memory; ours reads it in
	place) */
	struct hs_expression_node_halo2 *nodes;
	long node_count;
	boolean scheduler_active;
	long running_thread_index;
	hs_halo2_evaluate evaluators[HS_HALO2_FUNCTION_COUNT];
	boolean stub_logged[HS_HALO2_FUNCTION_COUNT];
	union hs_halo2_value *engine_storage[HS_HALO2_ENGINE_GLOBAL_COUNT];
	struct hs_halo2_statistics statistics;
	boolean bad_node_logged;
	boolean overflow_logged;
};

/* ---------- prototypes */

static void hs_halo2_thread_run(long thread_index);
static void hs_halo2_global_refresh_external(short global_index);
static void hs_halo2_global_commit_value(short global_index);

/* ---------- globals */

static struct hs_halo2_engine_variable const hs_halo2_engine_variables[] =
{
	{ 13, _hs_halo2_type_boolean, { 0 } },
	{ 333, _hs_halo2_type_boolean, { 0 } },
	{ 340, _hs_halo2_type_boolean, { 0 } },
	{ 343, _hs_halo2_type_real, { .real = 0.03f } },
	{ 344, _hs_halo2_type_real, { .real = 0.8f } },
	{ 345, _hs_halo2_type_real, { .real = 2.0f } },
	{ 346, _hs_halo2_type_real, { .real = 0.5f } },
	{ 348, _hs_halo2_type_real, { .real = 0.05f } },
	{ 349, _hs_halo2_type_real, { .real = 0.95f } },
	{ 350, _hs_halo2_type_real, { .real = 0.5f } },
	{ 351, _hs_halo2_type_boolean, { .bits = 1 } },
	{ 352, _hs_halo2_type_real, { .real = 0.4f } },
	{ 353, _hs_halo2_type_real, { .real = 0.8f } },
	{ 354, _hs_halo2_type_real, { .real = 0.8f } },
	{ 356, _hs_halo2_type_real, { .real = 30.0f } },
	{ 357, _hs_halo2_type_real, { .real = 15.0f } },
	{ 358, _hs_halo2_type_real, { .real = 80.0f } },
	/* 805 to 821: the shorts 0 to 9, then 0 to 6 */
	{ 805, _hs_halo2_type_short_integer, { .bits = 0 } },
	{ 806, _hs_halo2_type_short_integer, { .bits = 1 } },
	{ 807, _hs_halo2_type_short_integer, { .bits = 2 } },
	{ 808, _hs_halo2_type_short_integer, { .bits = 3 } },
	{ 809, _hs_halo2_type_short_integer, { .bits = 4 } },
	{ 810, _hs_halo2_type_short_integer, { .bits = 5 } },
	{ 811, _hs_halo2_type_short_integer, { .bits = 6 } },
	{ 812, _hs_halo2_type_short_integer, { .bits = 7 } },
	{ 813, _hs_halo2_type_short_integer, { .bits = 8 } },
	{ 814, _hs_halo2_type_short_integer, { .bits = 9 } },
	{ 815, _hs_halo2_type_short_integer, { .bits = 0 } },
	{ 816, _hs_halo2_type_short_integer, { .bits = 1 } },
	{ 817, _hs_halo2_type_short_integer, { .bits = 2 } },
	{ 818, _hs_halo2_type_short_integer, { .bits = 3 } },
	{ 819, _hs_halo2_type_short_integer, { .bits = 4 } },
	{ 820, _hs_halo2_type_short_integer, { .bits = 5 } },
	{ 821, _hs_halo2_type_short_integer, { .bits = 6 } },
	{ 992, _hs_halo2_type_boolean, { 0 } },
	{ 1019, _hs_halo2_type_boolean, { 0 } },
	{ 1047, _hs_halo2_type_boolean, { .bits = 1 } },
};

static union hs_halo2_value hs_halo2_engine_values[NUMBEROF(hs_halo2_engine_variables)];
static struct hs_halo2_globals hs_halo2_globals;

/* ---------- private code: records */

struct hs_halo2_thread *hs_halo2_thread_get(
	long thread_index)
{
	struct data_halo2_array *threads = hs_halo2_globals.threads;
	long index = thread_index & HS_HALO2_INDEX_MASK;

	if (!threads || thread_index == NONE || index >= threads->maximum_count)
		return NULL;
	return (struct hs_halo2_thread *)((unsigned char *)xbox_pointer(threads->data) + index * HS_HALO2_THREAD_SIZE);
}

/* K hs_expression_get: a node by its slot (the salt ignored). (ours) A
slot past the scenario's block reads as an empty void constant */
static struct hs_expression_node_halo2 *hs_halo2_node_get(
	long node_index)
{
	static struct hs_expression_node_halo2 empty;
	long index = node_index & HS_HALO2_INDEX_MASK;

	if (hs_halo2_globals.nodes && node_index != NONE && index < hs_halo2_globals.node_count)
		return hs_halo2_globals.nodes + index;
	if (!hs_halo2_globals.bad_node_logged)
	{
		platform_log("halo2 scripts: node %08lx is outside the scenario's %ld nodes", (unsigned long)node_index,
			hs_halo2_globals.node_count);
		hs_halo2_globals.bad_node_logged = TRUE;
	}
	memset(&empty, 0, sizeof(empty));
	empty.flags = _hs_halo2_node_primitive_bit;
	empty.function_index = _hs_halo2_type_void;
	empty.type = _hs_halo2_type_void;
	empty.next_node_index = NONE;
	return &empty;
}

static struct hs_script_halo2 *hs_halo2_script_get(
	long script_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	return scenario ? TAG_BLOCK_HALO2_GET(&scenario->scripts, script_index, struct hs_script_halo2) : NULL;
}

static struct hs_global_halo2 *hs_halo2_scenario_global_get(
	long global_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	return scenario ? TAG_BLOCK_HALO2_GET(&scenario->globals, global_index, struct hs_global_halo2) : NULL;
}

static struct hs_halo2_global_value *hs_halo2_global_slot(
	short global_index)
{
	struct data_halo2_array *values = hs_halo2_globals.global_values;
	long index = (unsigned short)global_index;
	/* K HS_GLOBAL_SLOT */
	long slot = (index & HS_HALO2_EXTERNAL_GLOBAL_BIT) ? (index & HS_HALO2_GLOBAL_INDEX_MASK) :
		(index & HS_HALO2_GLOBAL_INDEX_MASK) + HS_HALO2_ENGINE_GLOBAL_COUNT;

	if (!values || slot >= values->maximum_count)
		return NULL;
	return (struct hs_halo2_global_value *)((unsigned char *)xbox_pointer(values->data) + slot * HS_HALO2_GLOBAL_VALUE_SIZE);
}

static short hs_halo2_global_type(
	short global_index)
{
	unsigned short index = (unsigned short)global_index;
	struct hs_global_halo2 *global;

	if (index & HS_HALO2_EXTERNAL_GLOBAL_BIT)
	{
		index &= HS_HALO2_GLOBAL_INDEX_MASK;
		return index < HS_HALO2_ENGINE_GLOBAL_COUNT ? hs_halo2_external_global_types[index] : _hs_halo2_type_void;
	}
	global = hs_halo2_scenario_global_get(index & HS_HALO2_GLOBAL_INDEX_MASK);
	return global ? global->type : _hs_halo2_type_void;
}

static struct hs_halo2_object_list *hs_halo2_object_list_get(
	long list_index)
{
	struct data_halo2_array *lists = hs_halo2_globals.object_lists;
	long index = list_index & HS_HALO2_INDEX_MASK;

	if (!lists || list_index == NONE || index >= lists->maximum_count)
		return NULL;
	return (struct hs_halo2_object_list *)((unsigned char *)xbox_pointer(lists->data) + index * HS_HALO2_OBJECT_LIST_SIZE);
}

static struct cluster_partition_halo2_reference *hs_halo2_list_reference_get(
	long reference_index)
{
	struct data_halo2_array *references = hs_halo2_globals.list_references;
	long index = reference_index & HS_HALO2_INDEX_MASK;

	if (!references || reference_index == NONE || index >= references->maximum_count)
		return NULL;
	return (struct cluster_partition_halo2_reference *)((unsigned char *)xbox_pointer(references->data) +
		index * references->size);
}

/* K hs_frame_allocate_value: the frame's next 4 bytes. Each visit takes the
same slots in the same order, so a slot keeps its value across visits */
static void *hs_halo2_frame_reserve(
	long thread_index,
	short size)
{
	struct hs_halo2_frame *frame = xbox_pointer(hs_halo2_thread_get(thread_index)->frame);
	void *block = frame->data + frame->size;

	frame->size += size;
	return block;
}

static long *hs_halo2_frame_allocate_value(
	long thread_index)
{
	return hs_halo2_frame_reserve(thread_index, sizeof(long));
}

/* the current call's node and its first argument's index */
static struct hs_expression_node_halo2 *hs_halo2_current_call(
	long thread_index)
{
	struct hs_halo2_frame *frame = xbox_pointer(hs_halo2_thread_get(thread_index)->frame);

	return hs_halo2_node_get(frame->expression_node_index);
}

static long hs_halo2_first_argument(
	long thread_index)
{
	return hs_halo2_node_get(hs_halo2_current_call(thread_index)->value)->next_node_index;
}

static long hs_halo2_game_ticks(
	void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

/* K hs_delay_ticks: thirtieths of a second as whole ticks (K real_to_long
rounds to nearest) */
static long hs_halo2_delay_ticks(
	long delay)
{
	struct main_halo2_game_time *time = main_halo2_game_time();
	float seconds = (float)delay * HS_HALO2_SECONDS_PER_DELAY_UNIT;
	float ticks = seconds * (float)(time ? time->ticks_per_second : 30);

	return (long)(ticks < 0.0f ? ticks - 0.5f : ticks + 0.5f);
}

/* the empty value of a type (K hs_global_refresh_external's for an unbound
engine global): the numbers 0, the indices NONE. (ours) an empty string is
address 0, read as "" */
static long hs_halo2_empty_value(
	short type)
{
	switch (type)
	{
	case _hs_halo2_type_unparsed:
	case _hs_halo2_type_special_form:
	case _hs_halo2_type_function_name:
	case _hs_halo2_type_passthrough:
	case _hs_halo2_type_void:
	case _hs_halo2_type_boolean:
	case _hs_halo2_type_real:
	case _hs_halo2_type_short_integer:
	case _hs_halo2_type_long_integer:
	case _hs_halo2_type_string:
	case _hs_halo2_type_string_id:
		return 0;
	default:
		if (hs_halo2_type_sizes[type < HS_HALO2_TYPE_COUNT ? type : 0] == 2)
			return (unsigned short)NONE;
		return NONE;
	}
}

/* ---------- private code: casts (K hs_cast_table.cpp, hs_scalar_casts.cpp) */

/* K object_from_scenario_name (object_base_type.cpp @retail 0xbb760) */
static long hs_halo2_object_from_name(
	short name_index)
{
	if (name_index >= 0 && name_index < OBJECTS_HALO2_SCENARIO_NAME_COUNT && objects_halo2_globals.indices_by_name)
		return objects_halo2_globals.indices_by_name[name_index];
	return NONE;
}

/* K hs_cast_table_initialize (@retail 0x20a1a0), one conversion per filled
entry of the Xbox's table */
static long hs_halo2_cast(
	short wanted,
	short source,
	long value)
{
	union hs_halo2_value result;

	result.bits = (unsigned long)value;
	if (wanted == _hs_halo2_type_void && source >= _hs_halo2_type_boolean)
		return 0;
	switch (wanted)
	{
	case _hs_halo2_type_boolean:
		switch (source)
		{
		case _hs_halo2_type_real:
		case _hs_halo2_type_long_integer:
			/* K hs_cast_dword_is_zero @0x20a000: true only for all 32 bits 0 */
			result.byte = result.bits == 0;
			return (long)result.bits;
		case _hs_halo2_type_short_integer:
			/* K hs_cast_short_is_zero @0x20a020 */
			result.byte = result.short_integer == 0;
			return (long)result.bits;
		case _hs_halo2_type_string:
		{
			/* K hs_cast_string_is_empty @0x20a040: the low byte set if empty,
			the other bytes the length's */
			char const *string = xbox_pointer((unsigned int)result.bits);
			unsigned long length = string ? (unsigned long)strlen(string) : 0;

			result.bits = length;
			result.byte = length == 0;
			return (long)result.bits;
		}
		}
		break;
	case _hs_halo2_type_real:
		switch (source)
		{
		case _hs_halo2_type_game_difficulty:
		case _hs_halo2_type_team:
		case _hs_halo2_type_actor_type:
		case _hs_halo2_type_hud_corner:
		case _hs_halo2_type_model_state:
		case _hs_halo2_type_network_event:
			/* K hs_cast_one_based_enum_value @0x20a0b0 */
			result.real = (float)(result.short_integer + 1);
			return (long)result.bits;
		case _hs_halo2_type_short_integer:
			/* K hs_cast_float_from_int16 @0x20a070 */
			result.real = (float)result.short_integer;
			return (long)result.bits;
		case _hs_halo2_type_long_integer:
			/* K hs_cast_float_from_int32 @0x20a090 */
			result.real = (float)(int)result.bits;
			return (long)result.bits;
		}
		break;
	case _hs_halo2_type_short_integer:
		if (source == _hs_halo2_type_real)
		{
			/* K hs_cast_truncate_float_to_int16 @0x20a0d0 */
			result.short_integer = (short)(int)result.real;
			return (long)result.bits;
		}
		if (source == _hs_halo2_type_long_integer)
			/* K hs_cast_narrow_integer @0x20a110: the low half, the rest kept */
			return (long)result.bits;
		break;
	case _hs_halo2_type_long_integer:
		if (source == _hs_halo2_type_real)
			/* K hs_cast_truncate_float_to_int32 @0x20a0f0 */
			return (long)(int)result.real;
		if (source == _hs_halo2_type_short_integer)
			/* K hs_cast_sign_extend_integer @0x20a100 */
			return result.short_integer;
		break;
	case _hs_halo2_type_object_list:
		if (source >= _hs_halo2_type_object && source <= _hs_halo2_type_scenery)
		{
			/* K hs_cast_create_singleton_list @0x20a170 */
			long list_index = NONE;

			if (value != NONE)
			{
				list_index = hs_halo2_object_list_create();
				hs_halo2_object_list_prepend(list_index, value);
			}
			return list_index;
		}
		if (source >= _hs_halo2_type_object_name && source <= _hs_halo2_type_scenery_name)
		{
			/* K hs_cast_name_to_list @0x20a130 */
			long object_index = hs_halo2_object_from_name(result.short_integer);
			long list_index = NONE;

			if (object_index != NONE)
			{
				list_index = hs_halo2_object_list_create();
				hs_halo2_object_list_prepend(list_index, object_index);
			}
			return list_index;
		}
		if (source == _hs_halo2_type_ai)
			/* (K ai_build_object_list: comes with the AI; no actors, no list) */
			return NONE;
		break;
	}
	/* (ours) the Xbox has no entry here and calls address 0 */
	hs_halo2_globals.statistics.missing_casts++;
	return value;
}

/* K hs_cast_primitive_value (@retail 0x20a290) */
static long hs_halo2_cast_primitive(
	short value_type,
	short type,
	long value)
{
	if (value_type == type || value_type == _hs_halo2_type_passthrough)
		return value;
	if (type >= _hs_halo2_type_object_name && type <= _hs_halo2_type_scenery_name)
		return value;
	if (type >= _hs_halo2_type_object && type <= _hs_halo2_type_scenery)
	{
		if (value_type >= _hs_halo2_type_object_name && value_type <= _hs_halo2_type_scenery_name)
			return hs_halo2_object_from_name((short)value);
		return value;
	}
	return hs_halo2_cast(type, value_type, value);
}

/* ---------- private code: object lists (K object_list_storage.cpp,
object_list_creation.cpp) */

/* K object_lists_garbage_collect (@retail 0x1deed0): the lists no variable
holds, with their references */
static void hs_halo2_object_lists_garbage_collect(
	void)
{
	struct data_halo2_array *lists = hs_halo2_globals.object_lists;
	long list_index;

	if (!lists || !lists->valid)
		return;
	for (list_index = data_halo2_next_index(lists, NONE); list_index != NONE; list_index = data_halo2_next_index(lists, list_index))
	{
		struct hs_halo2_object_list *list = hs_halo2_object_list_get(list_index);

		if (list->reference_count == 0)
		{
			long reference_index = list->first_reference_index;

			/* K reference_list_free */
			while (reference_index != NONE)
			{
				struct cluster_partition_halo2_reference *reference = hs_halo2_list_reference_get(reference_index);
				long next = reference ? reference->next_reference_index : NONE;

				data_halo2_datum_delete(hs_halo2_globals.list_references, reference_index);
				reference_index = next;
			}
			data_halo2_datum_delete(lists, list_index);
		}
	}
}

/* K object_list_create (@retail 0x1ded40 area, object_list_creation.cpp) */
long hs_halo2_object_list_create(
	void)
{
	struct data_halo2_array *lists = hs_halo2_globals.object_lists;
	long list_index;
	struct hs_halo2_object_list *list;

	if (!lists || !lists->valid)
		return NONE;
	list_index = data_halo2_datum_new(lists);
	if (list_index == NONE)
	{
		hs_halo2_object_lists_garbage_collect();
		list_index = data_halo2_datum_new(lists);
	}
	list = hs_halo2_object_list_get(list_index);
	if (list)
	{
		list->count = 0;
		list->first_reference_index = NONE;
	}
	return list_index;
}

/* K object_list_prepend (@retail 0x1dedb0): the count grows even with no
reference left. (K's port, and ours: a NONE list is left alone) */
void hs_halo2_object_list_prepend(
	long list_index,
	long object_index)
{
	struct hs_halo2_object_list *list = hs_halo2_object_list_get(list_index);
	long reference_index;
	struct cluster_partition_halo2_reference *reference;

	if (!list)
		return;
	reference_index = data_halo2_datum_new(hs_halo2_globals.list_references);
	reference = hs_halo2_list_reference_get(reference_index);
	if (reference)
	{
		reference->data_index = object_index;
		reference->next_reference_index = list->first_reference_index;
		list->first_reference_index = reference_index;
	}
	list->count++;
}

/* K object_list_begin_walk (script_object_list.cpp): the list's first
object, and where the walk is */
long hs_halo2_object_list_first(
	long list_index,
	long *reference_index)
{
	struct hs_halo2_object_list *list = list_index != NONE ? hs_halo2_object_list_get(list_index) : NULL;

	*reference_index = list ? list->first_reference_index : NONE;
	return hs_halo2_object_list_next(reference_index);
}

/* K object_list_advance_reference: the walk's next object, or NONE at the
end */
long hs_halo2_object_list_next(
	long *reference_index)
{
	struct cluster_partition_halo2_reference *reference = *reference_index != NONE ?
		hs_halo2_list_reference_get(*reference_index) : NULL;

	if (!reference)
	{
		*reference_index = NONE;
		return NONE;
	}
	*reference_index = reference->next_reference_index;
	return reference->data_index;
}

/* K object_list_get_element (script_object_list.cpp): the index-th object
from the head, or NONE */
static long hs_halo2_object_list_element(
	long list_index,
	short element)
{
	struct hs_halo2_object_list *list = hs_halo2_object_list_get(list_index);
	long reference_index = list ? list->first_reference_index : NONE;
	short i;

	if (element < 0)
		return NONE;
	for (i = 0; reference_index != NONE; i++)
	{
		struct cluster_partition_halo2_reference *reference = hs_halo2_list_reference_get(reference_index);

		if (!reference)
			break;
		if (i == element)
			return reference->data_index;
		reference_index = reference->next_reference_index;
	}
	return NONE;
}

/* ---------- private code: globals (K hs_global_values.cpp) */

/* K hs_global_refresh_external (@retail 0x20a2e0): an engine global's slot
from its variable, only the bytes its type uses; an unbound one reads its
type's empty value */
static void hs_halo2_global_refresh_external(
	short global_index)
{
	unsigned short index = (unsigned short)global_index;
	struct hs_halo2_global_value *slot;
	union hs_halo2_value *variable;
	short type;
	long empty;

	if (!(index & HS_HALO2_EXTERNAL_GLOBAL_BIT))
		return;
	index &= HS_HALO2_GLOBAL_INDEX_MASK;
	slot = hs_halo2_global_slot(global_index);
	if (!slot || index >= HS_HALO2_ENGINE_GLOBAL_COUNT)
		return;
	type = hs_halo2_external_global_types[index];
	variable = hs_halo2_globals.engine_storage[index];
	empty = hs_halo2_empty_value(type);
	switch (hs_halo2_type_sizes[type])
	{
	case 1:
		slot->value.byte = variable ? variable->byte : (unsigned char)empty;
		break;
	case 2:
		slot->value.short_integer = variable ? variable->short_integer : (short)empty;
		break;
	case 4:
		slot->value.bits = variable ? variable->bits : (unsigned long)empty;
		break;
	}
}

/* K hs_global_get_value (@retail 0x209bc0) */
long hs_halo2_global_get_value(
	short global_index)
{
	struct hs_halo2_global_value *slot;

	hs_halo2_global_refresh_external(global_index);
	slot = hs_halo2_global_slot(global_index);
	return slot ? (long)slot->value.bits : 0;
}

/* K hs_global_commit_value (@retail 0x20a490): the slot to the engine's
variable (its type's bytes), and the objects it holds marked so a deletion
can clear them */
static void hs_halo2_global_commit_value(
	short global_index)
{
	unsigned short index = (unsigned short)global_index;
	struct hs_halo2_global_value *slot = hs_halo2_global_slot(global_index);
	short type = hs_halo2_global_type(global_index);

	if (!slot)
		return;
	if (index & HS_HALO2_EXTERNAL_GLOBAL_BIT)
	{
		union hs_halo2_value *variable = hs_halo2_globals.engine_storage[index & HS_HALO2_GLOBAL_INDEX_MASK];

		if (variable)
		{
			switch (hs_halo2_type_sizes[type])
			{
			case 1:
				variable->byte = slot->value.byte;
				break;
			case 2:
				variable->word = slot->value.word;
				break;
			case 4:
				variable->bits = slot->value.bits;
				break;
			}
		}
	}
	if (type >= _hs_halo2_type_object && type <= _hs_halo2_type_scenery)
	{
		struct object_halo2 *object = slot->value.long_integer != NONE ? object_halo2_get(slot->value.long_integer) : NULL;

		if (object)
			object->object_flags |= 1UL << HS_HALO2_OBJECT_REFERENCED_BIT;
	}
	else if (type == _hs_halo2_type_object_list)
	{
		struct hs_halo2_object_list *list = slot->value.long_integer != NONE ? hs_halo2_object_list_get(slot->value.long_integer) : NULL;
		long reference_index = list ? list->first_reference_index : NONE;

		while (reference_index != NONE)
		{
			struct cluster_partition_halo2_reference *reference = hs_halo2_list_reference_get(reference_index);
			struct object_halo2 *object;

			if (!reference)
				break;
			object = reference->data_index != NONE ? object_halo2_get(reference->data_index) : NULL;
			if (object)
				object->object_flags |= 1UL << HS_HALO2_OBJECT_REFERENCED_BIT;
			reference_index = reference->next_reference_index;
		}
	}
}

/* ---------- private code: threads (K hs_script_execution.cpp) */

/* K hs_thread_allocate (@retail 0x2097c0): an empty stack; a dormant
script starts asleep */
static long hs_halo2_thread_allocate(
	long script_index,
	unsigned char type)
{
	long thread_index = data_halo2_datum_new(hs_halo2_globals.threads);
	struct hs_halo2_thread *thread;
	struct hs_script_halo2 *script;

	if (thread_index == NONE)
		return NONE;
	thread = hs_halo2_thread_get(thread_index);
	thread->frame = xbox_address(&thread->stack);
	thread->stack.next = XBOX_NULL;
	thread->stack.size = 0;
	thread->stack.expression_node_index = NONE;
	thread->type = type;
	thread->script_index = script_index;
	thread->flags = 0;
	script = script_index != NONE ? hs_halo2_script_get(script_index) : NULL;
	thread->sleep_until = script && script->type == _hs_halo2_script_dormant ? HS_HALO2_THREAD_DORMANT : HS_HALO2_RUN_IMMEDIATELY;
	hs_halo2_globals.statistics.threads_started++;
	return thread_index;
}

/* K hs_thread_frame_push: a frame for a call past the caller's slots.
(ours) a frame past the thread's stack ends the thread */
static boolean hs_halo2_thread_frame_push(
	long thread_index)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	struct hs_halo2_frame *frame = xbox_pointer(thread->frame);
	struct hs_halo2_frame *pushed = (struct hs_halo2_frame *)((unsigned char *)frame + HS_HALO2_FRAME_SIZE + frame->size);

	if ((unsigned char *)pushed + HS_HALO2_FRAME_SIZE + 0x40 > (unsigned char *)thread + HS_HALO2_THREAD_SIZE)
	{
		if (!hs_halo2_globals.overflow_logged)
		{
			platform_log("halo2 scripts: a thread's stack is full (script %ld): it ends", thread->script_index);
			hs_halo2_globals.overflow_logged = TRUE;
		}
		return FALSE;
	}
	pushed->next = thread->frame;
	thread->frame = xbox_address(pushed);
	pushed->size = 0;
	return TRUE;
}

/* K hs_thread_evaluate_expression (@retail 0x2099f0): a constant or a
global now, or a frame for a call (its result written when it returns) */
void hs_halo2_thread_evaluate_expression(
	long thread_index,
	long *result,
	long expression_index)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	struct hs_expression_node_halo2 *expression = hs_halo2_node_get(expression_index);
	struct hs_halo2_frame *frame;

	hs_halo2_globals.statistics.evaluations++;
	if (expression->flags & _hs_halo2_node_primitive_bit)
	{
		if (expression->flags & _hs_halo2_node_global_reference_bit)
		{
			short global_index = (short)expression->value;

			*result = hs_halo2_cast_primitive(hs_halo2_global_type(global_index), expression->type,
				hs_halo2_global_get_value(global_index));
		}
		else
		{
			*result = hs_halo2_cast_primitive(expression->function_index, expression->type, expression->value);
		}
		return;
	}
	frame = xbox_pointer(thread->frame);
	frame->result = xbox_address(result);
	if (!hs_halo2_thread_frame_push(thread_index))
	{
		/* (ours) unwound to the bottom and finished */
		thread->frame = xbox_address(&thread->stack);
		thread->sleep_until = HS_HALO2_THREAD_FINISHED;
		return;
	}
	thread->flags |= _hs_halo2_thread_initialize_bit;
	((struct hs_halo2_frame *)xbox_pointer(thread->frame))->expression_node_index = expression_index;
}

/* K hs_thread_return_value (@retail 0x209ae0, hs_evaluation.cpp): the
result in the type the caller wants, into the caller's slot; the frame
popped */
void hs_halo2_thread_return_value(
	long thread_index,
	long value)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	struct hs_halo2_frame *frame = xbox_pointer(thread->frame);
	struct hs_expression_node_halo2 *node = hs_halo2_node_get(frame->expression_node_index);
	struct hs_halo2_frame *caller;
	short returned_type;
	short wanted_type = node->type;

	if (node->flags & _hs_halo2_node_script_call_bit)
	{
		struct hs_script_halo2 *script = hs_halo2_script_get(node->function_index);

		returned_type = script ? script->return_type : _hs_halo2_type_void;
	}
	else
	{
		returned_type = (unsigned short)node->function_index < HS_HALO2_FUNCTION_COUNT ?
			hs_halo2_function_definitions[node->function_index].return_type : _hs_halo2_type_void;
		/* (K's port, and ours) a short or a boolean's upper bytes filled */
		if (returned_type < HS_HALO2_TYPE_COUNT && hs_halo2_type_sizes[returned_type] == 1)
			value = (unsigned char)value;
		else if (returned_type < HS_HALO2_TYPE_COUNT && hs_halo2_type_sizes[returned_type] == 2)
			value = (short)value;
	}
	if (returned_type != wanted_type && returned_type != _hs_halo2_type_passthrough &&
		(wanted_type < _hs_halo2_type_object_name || wanted_type > _hs_halo2_type_scenery_name))
	{
		/* a name stays a scenario index until an object is wanted */
		if (wanted_type >= _hs_halo2_type_object && wanted_type <= _hs_halo2_type_scenery)
		{
			if (returned_type >= _hs_halo2_type_object_name && returned_type <= _hs_halo2_type_scenery_name)
				value = hs_halo2_object_from_name((short)value);
		}
		else
		{
			value = hs_halo2_cast(wanted_type, returned_type, value);
		}
	}
	caller = xbox_pointer(frame->next);
	if (caller)
	{
		long *result = xbox_pointer(caller->result);

		if (result)
			*result = value;
		thread->frame = frame->next;
	}
}

/* K hs_thread_frame_pop (@retail 0x209c60) */
static void hs_halo2_thread_frame_pop(
	long thread_index)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	struct hs_halo2_frame *frame = xbox_pointer(thread->frame);

	if (frame->next)
		thread->frame = frame->next;
}

/* K hs_thread_wake (@retail 0x209c80): an overridden wait restored, or
the thread woken; without an override a condition wait in the top two
frames ends */
static void hs_halo2_thread_wake(
	long thread_index)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	struct hs_halo2_frame *frame;

	if (!thread || thread->sleep_until == HS_HALO2_THREAD_FINISHED)
		return;
	thread->sleep_until = HS_HALO2_RUN_IMMEDIATELY;
	if (thread->flags & _hs_halo2_thread_sleep_overridden_bit)
	{
		thread->sleep_until = thread->saved_sleep_until;
		thread->flags &= ~_hs_halo2_thread_sleep_overridden_bit;
		return;
	}
	frame = xbox_pointer(thread->frame);
	if (frame->expression_node_index != NONE &&
		hs_halo2_node_get(frame->expression_node_index)->function_index == _hs_halo2_function_sleep_until_condition)
	{
		hs_halo2_thread_frame_pop(thread_index);
		return;
	}
	frame = xbox_pointer(frame->next);
	if (frame && frame->expression_node_index != NONE &&
		hs_halo2_node_get(frame->expression_node_index)->function_index == _hs_halo2_function_sleep_until_condition)
	{
		hs_halo2_thread_frame_pop(thread_index);
		hs_halo2_thread_frame_pop(thread_index);
		thread->flags &= ~_hs_halo2_thread_initialize_bit;
	}
}

/* K hs_thread_for_script (hs_scheduler.cpp @retail 0x209e70) */
long hs_halo2_thread_for_script(
	short script_index)
{
	struct data_halo2_array *threads = hs_halo2_globals.threads;
	long thread_index;

	if (!threads)
		return NONE;
	for (thread_index = data_halo2_next_index(threads, NONE); thread_index != NONE;
		thread_index = data_halo2_next_index(threads, thread_index))
	{
		if (hs_halo2_thread_get(thread_index)->script_index == script_index)
			return thread_index;
	}
	return NONE;
}

/* K hs_evaluate_frame_collect_parameters (hs_function_arguments.cpp
@retail 0x209d50): one argument started per visit; the array on the visit
after the last (or early, at the first of the wrong type) */
union hs_halo2_value *hs_halo2_collect_parameters(
	long thread_index,
	short parameter_count,
	short const *parameter_types,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_frame_reserve(thread_index, (short)(parameter_count * sizeof(union hs_halo2_value)));
	short *argument_index = hs_halo2_frame_reserve(thread_index, sizeof(short));
	long *argument_node_index = hs_halo2_frame_reserve(thread_index, sizeof(long));

	if (initialize)
	{
		*argument_index = 0;
		*argument_node_index = hs_halo2_first_argument(thread_index);
	}
	if (*argument_index < parameter_count && *argument_node_index != NONE &&
		hs_halo2_node_get(*argument_node_index)->type == parameter_types[*argument_index])
	{
		long node_index = *argument_node_index;

		*argument_node_index = hs_halo2_node_get(node_index)->next_node_index;
		(*argument_index)++;
		hs_halo2_thread_evaluate_expression(thread_index, &arguments[*argument_index - 1].long_integer, node_index);
		return NULL;
	}
	return arguments;
}

/* ---------- private code: the special forms (K hs_script_execution.cpp) */

/* K hs_evaluate_sequence (@retail 0x207c20): begin */
static void hs_halo2_evaluate_sequence(
	short function_index,
	long thread_index,
	boolean initialize)
{
	long *next = hs_halo2_frame_allocate_value(thread_index);
	long *result = hs_halo2_frame_allocate_value(thread_index);

	(void)function_index;
	if (initialize)
	{
		*next = hs_halo2_first_argument(thread_index);
		*result = 0;
	}
	if (*next != NONE)
	{
		long node_index = *next;

		*next = hs_halo2_node_get(node_index)->next_node_index;
		hs_halo2_thread_evaluate_expression(thread_index, result, node_index);
	}
	else
	{
		hs_halo2_thread_return_value(thread_index, *result);
	}
}

/* K hs_evaluate_random_sequence (@retail 0x207cf0): begin_random, on the
deterministic seed */
static void hs_halo2_evaluate_random_sequence(
	short function_index,
	long thread_index,
	boolean initialize)
{
	short *count = hs_halo2_frame_reserve(thread_index, sizeof(short));
	unsigned long *used = (unsigned long *)hs_halo2_frame_allocate_value(thread_index);
	long *result = hs_halo2_frame_allocate_value(thread_index);
	unsigned int *seed = main_halo2_storage.random;
	short first = 0, offset;

	(void)function_index;
	if (initialize)
	{
		long next = hs_halo2_first_argument(thread_index);

		*count = 0;
		while (next != NONE)
		{
			next = hs_halo2_node_get(next)->next_node_index;
			(*count)++;
		}
		/* (ours) the mask is one word: past 32 arguments the Xbox's overlaps
		the result; ours clears only its own word */
		*used = 0;
	}
	if (seed)
	{
		*seed = *seed * HS_HALO2_RANDOM_MULTIPLIER + HS_HALO2_RANDOM_INCREMENT;
		first = (short)(((*seed >> HS_HALO2_RANDOM_RESULT_SHIFT) * (unsigned int)*count) >> HS_HALO2_RANDOM_RESULT_SHIFT);
	}
	for (offset = 0; offset < *count; offset++)
	{
		short selected = (short)((first + offset) % *count);

		if (selected < 32 && !(*used & (1UL << selected)))
		{
			long next = hs_halo2_first_argument(thread_index);
			short i;

			for (i = 0; i < selected; i++)
				next = hs_halo2_node_get(next)->next_node_index;
			*used |= 1UL << selected;
			hs_halo2_thread_evaluate_expression(thread_index, result, next);
			break;
		}
	}
	if (offset == *count)
		hs_halo2_thread_return_value(thread_index, *result);
}

/* K hs_evaluate_select_conditional_branch (@retail 0x207ef0): if */
static void hs_halo2_evaluate_if(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *condition = (union hs_halo2_value *)hs_halo2_frame_allocate_value(thread_index);
	long *branch = hs_halo2_frame_allocate_value(thread_index);
	long *value = hs_halo2_frame_allocate_value(thread_index);

	(void)function_index;
	if (initialize)
	{
		condition->long_integer = 0;
		*branch = NONE;
		hs_halo2_thread_evaluate_expression(thread_index, &condition->long_integer, hs_halo2_first_argument(thread_index));
	}
	else if (*branch == NONE)
	{
		struct hs_expression_node_halo2 *test = hs_halo2_node_get(hs_halo2_first_argument(thread_index));

		if (condition->boolean)
		{
			*branch = test->next_node_index;
		}
		else
		{
			*branch = hs_halo2_node_get(test->next_node_index)->next_node_index;
			if (*branch == NONE)
			{
				hs_halo2_thread_return_value(thread_index, 0);
				return;
			}
		}
		hs_halo2_thread_evaluate_expression(thread_index, value, *branch);
	}
	else
	{
		hs_halo2_thread_return_value(thread_index, *value);
	}
}

/* K hs_evaluate_set_variable_from_expression (@retail 0x208070): set. The
expression writes straight into the global's slot; an object list's
holder count moves from the old list to the new */
static void hs_halo2_evaluate_set(
	short function_index,
	long thread_index,
	boolean initialize)
{
	long variable_index = hs_halo2_first_argument(thread_index);
	struct hs_expression_node_halo2 *variable = hs_halo2_node_get(variable_index);
	short global_index = (short)variable->value;
	short type = hs_halo2_global_type(global_index);
	struct hs_halo2_global_value *slot = hs_halo2_global_slot(global_index);
	struct hs_halo2_object_list *list;

	(void)function_index;
	/* (K: a slot the frame reserves and nothing uses) */
	hs_halo2_frame_allocate_value(thread_index);
	if (!slot)
	{
		hs_halo2_thread_return_value(thread_index, 0);
		return;
	}
	if (initialize)
	{
		if (type == _hs_halo2_type_object_list)
		{
			list = hs_halo2_object_list_get(hs_halo2_global_get_value(global_index));
			if (list)
				list->reference_count--;
		}
		hs_halo2_thread_evaluate_expression(thread_index, &slot->value.long_integer, variable->next_node_index);
	}
	else
	{
		hs_halo2_global_commit_value(global_index);
		if (type == _hs_halo2_type_object_list)
		{
			list = hs_halo2_object_list_get(hs_halo2_global_get_value(global_index));
			if (list)
				list->reference_count++;
		}
		hs_halo2_global_refresh_external(global_index);
		hs_halo2_globals.statistics.global_assignments++;
		hs_halo2_thread_return_value(thread_index, (long)slot->value.bits);
	}
}

/* K hs_evaluate_and_or (@retail 0x2081e0): and stops at the first false,
or at the first true */
static void hs_halo2_evaluate_and_or(
	short function_index,
	long thread_index,
	boolean initialize)
{
	long *next = hs_halo2_frame_allocate_value(thread_index);
	union hs_halo2_value *value = (union hs_halo2_value *)hs_halo2_frame_allocate_value(thread_index);
	unsigned char *result = hs_halo2_frame_reserve(thread_index, 1);
	boolean conjunction = function_index == _hs_halo2_function_and;

	if (initialize)
	{
		*next = hs_halo2_first_argument(thread_index);
		*result = conjunction;
	}
	else
	{
		boolean operand = value->boolean != 0;

		*result = conjunction ? (*result && operand) : (*result || operand);
	}
	if (*next != NONE && *result == conjunction)
	{
		long node_index = *next;

		*next = hs_halo2_node_get(node_index)->next_node_index;
		hs_halo2_thread_evaluate_expression(thread_index, &value->long_integer, node_index);
	}
	else
	{
		hs_halo2_thread_return_value(thread_index, *result);
	}
}

/* K hs_evaluate_combine_numeric_operands (@retail 0x208310): + - * / min
max over reals, left to right */
static void hs_halo2_evaluate_arithmetic(
	short function_index,
	long thread_index,
	boolean initialize)
{
	short *count = hs_halo2_frame_reserve(thread_index, sizeof(short));
	long *next = hs_halo2_frame_allocate_value(thread_index);
	float *value = (float *)hs_halo2_frame_allocate_value(thread_index);
	float *result = (float *)hs_halo2_frame_allocate_value(thread_index);

	if (initialize)
	{
		*count = 0;
		*next = hs_halo2_first_argument(thread_index);
	}
	else
	{
		float operand = *value;

		if (*count == 0)
		{
			*result = operand;
		}
		else
		{
			switch (function_index)
			{
			case _hs_halo2_function_add:
				*result += operand;
				break;
			case _hs_halo2_function_subtract:
				*result -= operand;
				break;
			case _hs_halo2_function_multiply:
				*result *= operand;
				break;
			case _hs_halo2_function_divide:
				*result /= operand;
				break;
			case _hs_halo2_function_minimum:
				*result = *result > operand ? operand : *result;
				break;
			case _hs_halo2_function_maximum:
				*result = *result > operand ? *result : operand;
				break;
			}
		}
		(*count)++;
	}
	if (*next != NONE)
	{
		long node_index = *next;

		*next = hs_halo2_node_get(node_index)->next_node_index;
		hs_halo2_thread_evaluate_expression(thread_index, (long *)value, node_index);
	}
	else
	{
		union hs_halo2_value returned;

		returned.real = *result;
		hs_halo2_thread_return_value(thread_index, (long)returned.bits);
	}
}

/* K hs_evaluate_compare_typed_values (@retail 0x2084c0): = and !=, the
first operand's type's bytes */
static void hs_halo2_evaluate_equality(
	short function_index,
	long thread_index,
	boolean initialize)
{
	short types[2];
	union hs_halo2_value *arguments;

	types[0] = types[1] = hs_halo2_node_get(hs_halo2_first_argument(thread_index))->type;
	arguments = hs_halo2_collect_parameters(thread_index, 2, types, initialize);
	if (arguments)
	{
		short size = types[0] >= 0 && types[0] < HS_HALO2_TYPE_COUNT ? hs_halo2_type_sizes[types[0]] : 0;
		boolean equal = memcmp(arguments, arguments + 1, (size_t)size) == 0;

		if (function_index == _hs_halo2_function_not_equal)
			equal = !equal;
		hs_halo2_thread_return_value(thread_index, equal);
	}
}

/* K hs_evaluate_numeric_comparison (@retail 0x208570): > < >= <=, as reals
even for integers */
static void hs_halo2_evaluate_comparison(
	short function_index,
	long thread_index,
	boolean initialize)
{
	short type = hs_halo2_node_get(hs_halo2_first_argument(thread_index))->type;
	short types[2];
	union hs_halo2_value *values;

	types[0] = types[1] = type;
	values = hs_halo2_collect_parameters(thread_index, 2, types, initialize);
	if (values)
	{
		float left, right;
		boolean comparison;

		if (type == _hs_halo2_type_real)
		{
			left = values[0].real;
			right = values[1].real;
		}
		else if (type == _hs_halo2_type_long_integer)
		{
			left = (float)values[0].long_integer;
			right = (float)values[1].long_integer;
		}
		else
		{
			left = (float)values[0].short_integer;
			right = (float)values[1].short_integer;
		}
		switch (function_index)
		{
		case _hs_halo2_function_greater:
			comparison = left > right;
			break;
		case _hs_halo2_function_less:
			comparison = left < right;
			break;
		case _hs_halo2_function_greater_or_equal:
			comparison = left >= right;
			break;
		case _hs_halo2_function_less_or_equal:
			comparison = left <= right;
			break;
		default:
			comparison = FALSE;
			break;
		}
		hs_halo2_thread_return_value(thread_index, comparison);
	}
}

/* K hs_evaluate_delay_script_thread (@retail 0x2087e0): sleep, in
thirtieths of a second, this thread or a named script's */
static void hs_halo2_evaluate_sleep(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *delay = (union hs_halo2_value *)hs_halo2_frame_allocate_value(thread_index);
	union hs_halo2_value *script = (union hs_halo2_value *)hs_halo2_frame_allocate_value(thread_index);
	short *state = hs_halo2_frame_reserve(thread_index, sizeof(short));
	long target_thread_index = thread_index;

	(void)function_index;
	if (initialize)
	{
		hs_halo2_thread_evaluate_expression(thread_index, &delay->long_integer, hs_halo2_first_argument(thread_index));
		*state = _hs_halo2_delay_read_script;
		return;
	}
	if (*state == _hs_halo2_delay_read_script)
	{
		long script_expression = hs_halo2_node_get(hs_halo2_first_argument(thread_index))->next_node_index;

		*state = _hs_halo2_delay_apply;
		if (script_expression != NONE)
		{
			hs_halo2_thread_evaluate_expression(thread_index, &script->long_integer, script_expression);
			return;
		}
		script->long_integer = NONE;
	}
	if (script->short_integer != NONE)
		target_thread_index = hs_halo2_thread_for_script(script->short_integer);
	if (target_thread_index != NONE && delay->short_integer >= 0)
	{
		long ticks = hs_halo2_delay_ticks(delay->short_integer);

		if (ticks > 0)
		{
			struct hs_halo2_thread *thread = hs_halo2_thread_get(target_thread_index);

			if (thread->sleep_until != HS_HALO2_THREAD_FINISHED)
			{
				if (target_thread_index != thread_index && !(thread->flags & _hs_halo2_thread_sleep_overridden_bit))
				{
					thread->flags |= _hs_halo2_thread_sleep_overridden_bit;
					thread->saved_sleep_until = thread->sleep_until;
				}
				thread->sleep_until = hs_halo2_game_ticks() + ticks;
			}
		}
	}
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_evaluate_make_script_dormant (@retail 0x208750): sleep_forever,
this thread or a named script's */
static void hs_halo2_evaluate_sleep_forever(
	short function_index,
	long thread_index,
	boolean initialize)
{
	long argument_index = hs_halo2_first_argument(thread_index);
	long target_thread_index = thread_index;

	(void)function_index;
	(void)initialize;
	if (argument_index != NONE)
	{
		/* (K reads the argument into a local: it must be a constant or a
		global, which are read at once) */
		long script_index = NONE;
		struct hs_expression_node_halo2 *argument = hs_halo2_node_get(argument_index);

		if (argument->flags & _hs_halo2_node_primitive_bit)
			hs_halo2_thread_evaluate_expression(thread_index, &script_index, argument_index);
		target_thread_index = hs_halo2_thread_for_script((short)script_index);
	}
	if (target_thread_index != NONE)
		hs_halo2_thread_get(target_thread_index)->sleep_until = HS_HALO2_THREAD_DORMANT;
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_evaluate_wait_for_condition (@retail 0x2089b0): sleep_until, the
test every interval (a second by default) until true or the timeout */
static void hs_halo2_evaluate_sleep_until(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	union hs_halo2_value *condition = (union hs_halo2_value *)hs_halo2_frame_allocate_value(thread_index);
	union hs_halo2_value *interval = (union hs_halo2_value *)hs_halo2_frame_allocate_value(thread_index);
	long *timeout = hs_halo2_frame_allocate_value(thread_index);
	long *start = hs_halo2_frame_allocate_value(thread_index);
	short *state = hs_halo2_frame_reserve(thread_index, sizeof(short));
	long test_index = hs_halo2_first_argument(thread_index);
	long interval_node_index = hs_halo2_node_get(test_index)->next_node_index;
	long duration = NONE;

	(void)function_index;
	if (initialize)
	{
		condition->long_integer = 0;
		*start = hs_halo2_game_ticks();
		*state = _hs_halo2_wait_read_timeout;
		interval->short_integer = HS_HALO2_DEFAULT_POLL_INTERVAL;
		*timeout = NONE;
		if (interval_node_index != NONE)
		{
			hs_halo2_thread_evaluate_expression(thread_index, &interval->long_integer, interval_node_index);
			return;
		}
	}
	if (*state == _hs_halo2_wait_read_timeout)
	{
		*state = _hs_halo2_wait_test_condition;
		if (interval_node_index != NONE)
		{
			long timeout_node_index = hs_halo2_node_get(interval_node_index)->next_node_index;

			if (timeout_node_index != NONE)
			{
				hs_halo2_thread_evaluate_expression(thread_index, timeout, timeout_node_index);
				return;
			}
		}
	}
	else if (*state != _hs_halo2_wait_test_condition)
	{
		return;
	}
	if (*timeout != NONE)
		duration = hs_halo2_delay_ticks(*timeout);
	if (condition->boolean || (duration != NONE && hs_halo2_game_ticks() >= *start + duration))
	{
		hs_halo2_thread_return_value(thread_index, 0);
	}
	else
	{
		long ticks = hs_halo2_delay_ticks(interval->short_integer);

		hs_halo2_thread_evaluate_expression(thread_index, &condition->long_integer, test_index);
		thread->sleep_until = hs_halo2_game_ticks() + (ticks < 1 ? 1 : ticks);
		if (duration != NONE && *start + duration < thread->sleep_until)
			thread->sleep_until = *start + duration;
	}
}

/* K hs_evaluate_wake_named_script (@retail 0x208c40): wake, the argument's
script index read as it is */
static void hs_halo2_evaluate_wake(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct hs_expression_node_halo2 *argument = hs_halo2_node_get(hs_halo2_first_argument(thread_index));
	long target_thread_index = hs_halo2_thread_for_script((short)argument->value);

	(void)function_index;
	(void)initialize;
	if (target_thread_index != NONE)
		hs_halo2_thread_wake(target_thread_index);
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_evaluate_verbose_expression (@retail 0x208e10): the argument
evaluated, its text discarded (a verbose thread formats it; nothing shows
it) */
static void hs_halo2_evaluate_verbose(
	short function_index,
	long thread_index,
	boolean initialize)
{
	long *value = hs_halo2_frame_allocate_value(thread_index);

	(void)function_index;
	if (initialize)
		hs_halo2_thread_evaluate_expression(thread_index, value, hs_halo2_first_argument(thread_index));
	else
		hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_evaluate_object_filter_by_type (@retail 0x208f10): unit, the
object if its type is in the filter's mask, else NONE */
static void hs_halo2_evaluate_object_filter(
	short function_index,
	long thread_index,
	boolean initialize)
{
	/* K g_hs_object_filter_mask_table (object_kinds.h): all, the units
	(biped, vehicle), vehicle, weapon, the devices (machine, control, light
	fixture), scenery */
	static long const masks[] = { NONE, 0x3, 0x2, 0x4, 0x380, 0x40 };
	long *value = hs_halo2_frame_allocate_value(thread_index);

	if (initialize)
	{
		hs_halo2_thread_evaluate_expression(thread_index, value, hs_halo2_first_argument(thread_index));
	}
	else
	{
		struct object_halo2 *object = *value != NONE ? object_halo2_get(*value) : NULL;
		long filter = function_index - HS_HALO2_FILTER_FUNCTION_BASE;

		if (object && filter >= 0 && filter < (long)NUMBEROF(masks) && (masks[filter] & (1L << object->object_type)))
			hs_halo2_thread_return_value(thread_index, *value);
		else
			hs_halo2_thread_return_value(thread_index, NONE);
	}
}

/* K hs_evaluate_thread_invoke_script (@retail 0x209bf0): a scenario
script run on the caller's thread */
static void hs_halo2_evaluate_script_call(
	long thread_index,
	short script_index,
	boolean initialize)
{
	struct hs_script_halo2 *script = hs_halo2_script_get(script_index);
	long *value = hs_halo2_frame_allocate_value(thread_index);

	if (!script)
	{
		hs_halo2_thread_return_value(thread_index, 0);
		return;
	}
	if (initialize)
		hs_halo2_thread_evaluate_expression(thread_index, value, script->root_node_index);
	else
		hs_halo2_thread_return_value(thread_index, *value);
}

/* ---------- private code: the built-ins whose systems are here (K
hs_game_evaluators.cpp) */

union hs_halo2_value *hs_halo2_arguments(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct hs_halo2_function_definition const *definition = &hs_halo2_function_definitions[function_index];

	return hs_halo2_collect_parameters(thread_index, definition->parameter_count, definition->parameter_types, initialize);
}

/* K hs_evaluate_boolean_negation (@retail 0x2a0c40): not */
static void hs_halo2_evaluate_not(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
		hs_halo2_thread_return_value(thread_index, !arguments[0].boolean);
}

/* K hs_evaluate_real_clamp (@retail 0x2a0c90): pin */
static void hs_halo2_evaluate_pin(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;
		float value = arguments[0].real;

		result.real = value < arguments[1].real ? arguments[1].real : (value > arguments[2].real ? arguments[2].real : value);
		hs_halo2_thread_return_value(thread_index, (long)result.bits);
	}
}

/* K hs_evaluate_discard_evaluated_inputs (@retail 0x2ab6c0): the
arguments evaluated for their effects (print and the rest) */
static void hs_halo2_evaluate_discard(
	short function_index,
	long thread_index,
	boolean initialize)
{
	if (hs_halo2_arguments(function_index, thread_index, initialize))
		hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_evaluate_no_operation (@retail 0x2ab130): the arguments not even
evaluated (297 slots) */
static void hs_halo2_evaluate_no_operation(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_thread_return_value(thread_index, 0);
}

/* K hs_return_constant_false (@retail 0x2a5d50) */
static void hs_halo2_evaluate_false(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_thread_return_value(thread_index, FALSE);
}

/* K hs_return_constant_55 (@retail 0x2ac600) */
static void hs_halo2_evaluate_55(
	short function_index,
	long thread_index,
	boolean initialize)
{
	(void)function_index;
	(void)initialize;
	hs_halo2_thread_return_value(thread_index, 55);
}

/* K hs_evaluate_list_element (@retail 0x2a1010) */
static void hs_halo2_evaluate_list_get(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
		hs_halo2_thread_return_value(thread_index, hs_halo2_object_list_element(arguments[0].long_integer, arguments[1].short_integer));
}

/* K hs_evaluate_list_count (@retail 0x2a1060) */
static void hs_halo2_evaluate_list_count(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct hs_halo2_object_list *list = arguments[0].long_integer != NONE ? hs_halo2_object_list_get(arguments[0].long_integer) : NULL;

		hs_halo2_thread_return_value(thread_index, list ? list->count : 0);
	}
}

/* K random_short_from_seed and hs_evaluate_random_short (@retail
0x2a29d0): from the lower bound up to (not including) the upper */
static void hs_halo2_evaluate_random_range(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);
	unsigned int *seed = main_halo2_storage.random;

	if (arguments)
	{
		short lower = arguments[0].short_integer, upper = arguments[1].short_integer;
		short result = lower;

		if (seed)
		{
			*seed = *seed * HS_HALO2_RANDOM_MULTIPLIER + HS_HALO2_RANDOM_INCREMENT;
			result = (short)(lower + (short)(((long)(upper - lower) * (long)(*seed >> HS_HALO2_RANDOM_RESULT_SHIFT)) >> HS_HALO2_RANDOM_RESULT_SHIFT));
		}
		hs_halo2_thread_return_value(thread_index, result);
	}
}

/* K hs_evaluate_random_real (@retail 0x2a2a50) */
static void hs_halo2_evaluate_real_random_range(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);
	unsigned int *seed = main_halo2_storage.random;

	if (arguments)
	{
		union hs_halo2_value result;
		float lower = arguments[0].real, upper = arguments[1].real;

		result.real = lower;
		if (seed)
		{
			*seed = *seed * HS_HALO2_RANDOM_MULTIPLIER + HS_HALO2_RANDOM_INCREMENT;
			result.real = lower + (upper - lower) * ((float)(*seed >> HS_HALO2_RANDOM_RESULT_SHIFT) * (1.0f / 65535.0f));
		}
		hs_halo2_thread_return_value(thread_index, (long)result.bits);
	}
}

/* K hs_game_difficulty_clamped (@retail 0x2a8d30): the campaign's
difficulty, at least normal; normal outside the campaign */
static void hs_halo2_evaluate_game_difficulty_clamped(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	short difficulty = _hs_halo2_game_difficulty_normal;

	(void)function_index;
	(void)initialize;
	if (game && game->options.game_mode == _main_halo2_game_mode_campaign_level &&
		game->options.difficulty > _hs_halo2_game_difficulty_normal)
		difficulty = game->options.difficulty;
	hs_halo2_thread_return_value(thread_index, difficulty);
}

/* K hs_evaluate_game_difficulty (@retail 0x2a8d70): the game's difficulty */
static void hs_halo2_evaluate_game_difficulty(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	(void)function_index;
	(void)initialize;
	hs_halo2_thread_return_value(thread_index, game ? game->options.difficulty : _hs_halo2_game_difficulty_normal);
}

/* a function whose system isn't here yet: its arguments evaluated as the
Xbox does, its name logged once and counted, its type's empty value
returned (ours) */
static void hs_halo2_evaluate_not_yet(
	short function_index,
	long thread_index,
	boolean initialize)
{
	struct hs_halo2_function_definition const *definition = &hs_halo2_function_definitions[function_index];

	if (!(definition->flags & HS_HALO2_SIGNATURE_WITH_USAGE) &&
		!hs_halo2_collect_parameters(thread_index, definition->parameter_count, definition->parameter_types, initialize))
		return;
	if (!hs_halo2_globals.stub_logged[function_index])
	{
		hs_halo2_globals.stub_logged[function_index] = TRUE;
		hs_halo2_globals.statistics.stub_functions++;
		platform_log("halo2 scripts: not yet: %s (slot %d, K %s)", definition->name, function_index, definition->kirk_evaluator);
	}
	hs_halo2_globals.statistics.stub_calls++;
	hs_halo2_globals.statistics.stub_calls_by_function[function_index]++;
	hs_halo2_thread_return_value(thread_index, hs_halo2_empty_value(definition->return_type));
}

/* the evaluators here, by the name of Kirk's each one replaces */
static struct
{
	char const *kirk_evaluator;
	hs_halo2_evaluate evaluate;
} const hs_halo2_evaluator_names[] =
{
	{ "hs_evaluate_sequence", hs_halo2_evaluate_sequence },
	{ "hs_evaluate_random_sequence", hs_halo2_evaluate_random_sequence },
	{ "hs_evaluate_select_conditional_branch", hs_halo2_evaluate_if },
	{ "hs_evaluate_set_variable_from_expression", hs_halo2_evaluate_set },
	{ "hs_evaluate_and_or", hs_halo2_evaluate_and_or },
	{ "hs_evaluate_combine_numeric_operands", hs_halo2_evaluate_arithmetic },
	{ "hs_evaluate_compare_typed_values", hs_halo2_evaluate_equality },
	{ "hs_evaluate_numeric_comparison", hs_halo2_evaluate_comparison },
	{ "hs_evaluate_delay_script_thread", hs_halo2_evaluate_sleep },
	{ "hs_evaluate_make_script_dormant", hs_halo2_evaluate_sleep_forever },
	{ "hs_evaluate_wait_for_condition", hs_halo2_evaluate_sleep_until },
	{ "hs_evaluate_wake_named_script", hs_halo2_evaluate_wake },
	{ "hs_evaluate_verbose_expression", hs_halo2_evaluate_verbose },
	{ "hs_evaluate_object_filter_by_type", hs_halo2_evaluate_object_filter },
	{ "hs_evaluate_boolean_negation", hs_halo2_evaluate_not },
	{ "hs_evaluate_real_clamp", hs_halo2_evaluate_pin },
	{ "hs_evaluate_discard_evaluated_inputs", hs_halo2_evaluate_discard },
	{ "hs_evaluate_no_operation", hs_halo2_evaluate_no_operation },
	{ "hs_return_constant_false", hs_halo2_evaluate_false },
	{ "hs_return_constant_55", hs_halo2_evaluate_55 },
	{ "hs_evaluate_list_element", hs_halo2_evaluate_list_get },
	{ "hs_evaluate_list_count", hs_halo2_evaluate_list_count },
	{ "hs_evaluate_random_short", hs_halo2_evaluate_random_range },
	{ "hs_evaluate_random_real", hs_halo2_evaluate_real_random_range },
	{ "hs_game_difficulty_clamped", hs_halo2_evaluate_game_difficulty_clamped },
	{ "hs_evaluate_game_difficulty", hs_halo2_evaluate_game_difficulty },
};

static void hs_halo2_bind_functions(
	void)
{
	long function_index, i;

	for (function_index = 0; function_index < HS_HALO2_FUNCTION_COUNT; function_index++)
	{
		char const *name = hs_halo2_function_definitions[function_index].kirk_evaluator;

		/* K slot 3, the cond clauses, has no evaluator (the Xbox jumps to 0;
		K's port returns 0): the stub returns its empty value */
		hs_halo2_globals.evaluators[function_index] = hs_halo2_evaluate_not_yet;
		for (i = 0; i < (long)NUMBEROF(hs_halo2_evaluator_names); i++)
		{
			if (!strcmp(name, hs_halo2_evaluator_names[i].kirk_evaluator))
			{
				hs_halo2_globals.evaluators[function_index] = hs_halo2_evaluator_names[i].evaluate;
				break;
			}
		}
		/* the game's functions (hs_functions_halo2.c) */
		for (i = 0; i < hs_halo2_game_evaluator_count; i++)
		{
			if (!strcmp(name, hs_halo2_game_evaluators[i].kirk_evaluator))
			{
				hs_halo2_globals.evaluators[function_index] = hs_halo2_game_evaluators[i].evaluate;
				break;
			}
		}
		/* the AI's (ai_scripts_halo2.c) */
		for (i = 0; i < hs_halo2_ai_evaluator_count; i++)
		{
			if (!strcmp(name, hs_halo2_ai_evaluators[i].kirk_evaluator))
			{
				hs_halo2_globals.evaluators[function_index] = hs_halo2_ai_evaluators[i].evaluate;
				break;
			}
		}
		/* the objects' (object_functions_halo2.c) */
		for (i = 0; i < hs_halo2_object_evaluator_count; i++)
		{
			if (!strcmp(name, hs_halo2_object_evaluators[i].kirk_evaluator))
			{
				hs_halo2_globals.evaluators[function_index] = hs_halo2_object_evaluators[i].evaluate;
				break;
			}
		}
		/* the devices' (devices_halo2.c) */
		for (i = 0; i < hs_halo2_device_evaluator_count; i++)
		{
			if (!strcmp(name, hs_halo2_device_evaluators[i].kirk_evaluator))
			{
				hs_halo2_globals.evaluators[function_index] = hs_halo2_device_evaluators[i].evaluate;
				break;
			}
		}
	}
	memset(hs_halo2_globals.engine_storage, 0, sizeof(hs_halo2_globals.engine_storage));
	for (i = 0; i < (long)NUMBEROF(hs_halo2_engine_variables); i++)
	{
		hs_halo2_engine_values[i] = hs_halo2_engine_variables[i].first_value;
		hs_halo2_globals.engine_storage[hs_halo2_engine_variables[i].index] = &hs_halo2_engine_values[i];
	}
}

/* ---------- private code: the loop and the map (K hs_script_execution.cpp,
hs_scheduler.cpp) */

/* K hs_thread_run (@retail 0x209850): the top call again and again until
the thread finishes, sleeps or the scheduler stops */
static void hs_halo2_thread_run(
	long thread_index)
{
	struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
	struct hs_script_halo2 *script = NULL;
	struct main_halo2_current_game *game = main_halo2_current_game();
	XPTR(struct hs_halo2_frame) stack = xbox_address(&thread->stack);

	hs_halo2_globals.running_thread_index = thread_index;
	hs_halo2_globals.statistics.thread_runs++;
	if (thread->type == _hs_halo2_thread_script || thread->type == _hs_halo2_thread_command_script)
		script = hs_halo2_script_get(thread->script_index);
	thread->sleep_until = HS_HALO2_RUN_IMMEDIATELY;
	if (thread->frame == stack)
	{
		thread->stack.size = 0;
		if (!script)
		{
			/* (ours) a thread with no script to start finishes */
			thread->sleep_until = HS_HALO2_THREAD_FINISHED;
			hs_halo2_globals.running_thread_index = NONE;
			return;
		}
		hs_halo2_thread_evaluate_expression(thread_index, hs_halo2_frame_allocate_value(thread_index), script->root_node_index);
	}
	while (thread->frame != stack && thread->sleep_until >= 0 &&
		(!game || !game->is_running || thread->sleep_until <= hs_halo2_game_ticks()) && hs_halo2_globals.scheduler_active)
	{
		struct hs_halo2_frame *frame = xbox_pointer(thread->frame);
		struct hs_expression_node_halo2 *expression = hs_halo2_node_get(frame->expression_node_index);
		boolean initialize = (thread->flags & _hs_halo2_thread_initialize_bit) != 0;

		frame->size = 0;
		thread->flags &= ~_hs_halo2_thread_initialize_bit;
		if (expression->flags & _hs_halo2_node_script_call_bit)
		{
			hs_halo2_evaluate_script_call(thread_index, expression->function_index, initialize);
		}
		else if ((unsigned short)expression->function_index < HS_HALO2_FUNCTION_COUNT)
		{
			hs_halo2_globals.evaluators[expression->function_index](expression->function_index, thread_index, initialize);
		}
		else
		{
			/* (ours) a slot past the table returns nothing */
			hs_halo2_thread_return_value(thread_index, 0);
		}
	}
	if (thread->frame == stack)
	{
		if (thread->type == _hs_halo2_thread_script)
		{
			/* a continuous script starts again from its root on its next turn */
			if (script && (script->type == _hs_halo2_script_startup || script->type == _hs_halo2_script_dormant))
				thread->sleep_until = HS_HALO2_THREAD_FINISHED;
		}
		else if (thread->type == _hs_halo2_thread_command_script)
		{
			thread->sleep_until = HS_HALO2_THREAD_FINISHED;
		}
		else if (thread->type == _hs_halo2_thread_runtime_evaluate)
		{
			data_halo2_datum_delete(hs_halo2_globals.threads, thread_index);
		}
	}
	hs_halo2_globals.running_thread_index = NONE;
}

/* K hs_scheduler_map_begin (@retail 0x2090a0): the globals' first values
on one thread, in order, then a thread per startup, dormant and continuous
script (command scripts wait for the AI) */
static void hs_halo2_scheduler_map_begin(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct data_halo2_array *threads = hs_halo2_globals.threads;
	long i;

	if (!threads || !hs_halo2_globals.global_values)
		return;
	data_halo2_make_valid(threads);
	hs_halo2_globals.scheduler_active = TRUE;
	hs_halo2_globals.running_thread_index = NONE;
	if (!scenario || !hs_halo2_globals.nodes || (game && game->options.simulation_mode == _hs_halo2_simulation_distributed_client))
		return;
	{
		long thread_index = hs_halo2_thread_allocate(NONE, _hs_halo2_thread_global_initialize);
		struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);

		for (i = 0; thread && i < scenario->globals.count; i++)
		{
			struct hs_global_halo2 *global = hs_halo2_scenario_global_get(i);
			long value_index = data_halo2_datum_new_at_index(hs_halo2_globals.global_values, i + HS_HALO2_ENGINE_GLOBAL_COUNT);
			struct hs_halo2_global_value *value = data_halo2_datum_get_absolute(hs_halo2_globals.global_values,
				value_index & HS_HALO2_INDEX_MASK);

			if (!global || !value)
				continue;
			thread->script_index = NONE;
			((struct hs_halo2_frame *)xbox_pointer(thread->frame))->size = 0;
			hs_halo2_thread_evaluate_expression(thread_index, &value->value.long_integer, global->initial_value_node_index);
			if (thread->flags & _hs_halo2_thread_initialize_bit)
			{
				hs_halo2_thread_run(thread_index);
				if (global->type == _hs_halo2_type_object_list)
				{
					struct hs_halo2_object_list *list = hs_halo2_object_list_get(value->value.long_integer);

					if (list)
						list->reference_count++;
				}
			}
			hs_halo2_global_commit_value((short)i);
		}
		if (thread_index != NONE)
			data_halo2_datum_delete(threads, thread_index);
	}
	for (i = 0; i < scenario->scripts.count; i++)
	{
		struct hs_script_halo2 *script = hs_halo2_script_get(i);

		if (script && (script->type == _hs_halo2_script_startup || script->type == _hs_halo2_script_dormant ||
			script->type == _hs_halo2_script_continuous))
			hs_halo2_thread_allocate(i, _hs_halo2_thread_script);
	}
}

/* K hs_scheduler_map_end (@retail 0x209290): the threads stopped, the
scenario's global slots released (the engine's stay) */
static void hs_halo2_scheduler_map_end(
	void)
{
	struct data_halo2_array *values = hs_halo2_globals.global_values;
	long index;

	if (hs_halo2_globals.threads)
		hs_halo2_globals.threads->valid = FALSE;
	if (values)
	{
		for (index = data_halo2_next_index(values, NONE); index != NONE; index = data_halo2_next_index(values, index))
		{
			if ((index & HS_HALO2_INDEX_MASK) >= HS_HALO2_ENGINE_GLOBAL_COUNT)
				data_halo2_datum_delete(values, index);
		}
	}
	hs_halo2_globals.scheduler_active = FALSE;
}

/* K hs_bind_string_nodes (hs_game_evaluators.cpp): each string node's
value the address of its text, in the scenario's literal data */
static void hs_halo2_bind_string_nodes(
	struct scenario_halo2 const *scenario)
{
	long i;

	for (i = 0; i < hs_halo2_globals.node_count; i++)
	{
		struct hs_expression_node_halo2 *node = hs_halo2_globals.nodes + i;

		if (node->salt && node->type == _hs_halo2_type_string)
			node->value = node->source_offset + scenario->script_literal_data;
	}
}

/* ---------- public code */

/* K hs_init (hs_scheduler.cpp @retail 0x20a700): in the game state, the
object lists (K object_list_allocate_pools @retail 0x1ded00) and their
references, then the threads and the globals (K hs_scheduler_init @retail
0x208ff0) with the engine's 0x41D taken at their fixed slots; the script
nodes' pool is the scenario's (virtual memory on the Xbox, no game state).
Then K hs_map_begin with no scenario yet */
void hs_halo2_initialize(
	void)
{
	long i;

	memset(&hs_halo2_globals, 0, sizeof(hs_halo2_globals));
	hs_halo2_globals.running_thread_index = NONE;
	hs_halo2_bind_functions();
	hs_halo2_globals.object_lists = data_halo2_new("object list header", HS_HALO2_OBJECT_LIST_CAPACITY, HS_HALO2_OBJECT_LIST_SIZE, 0);
	hs_halo2_globals.list_references = reference_list_halo2_new("list object", 0, HS_HALO2_OBJECT_REFERENCE_CAPACITY);
	hs_halo2_globals.threads = data_halo2_new("hs thread", HS_HALO2_MAXIMUM_THREADS, HS_HALO2_THREAD_SIZE, 0);
	hs_halo2_globals.global_values = data_halo2_new("hs globals", HS_HALO2_MAXIMUM_GLOBALS, HS_HALO2_GLOBAL_VALUE_SIZE, 0);
	main_halo2_storage.hs_object_lists = hs_halo2_globals.object_lists;
	main_halo2_storage.hs_list_objects = hs_halo2_globals.list_references;
	main_halo2_storage.hs_threads = hs_halo2_globals.threads;
	main_halo2_storage.hs_globals = hs_halo2_globals.global_values;
	if (hs_halo2_globals.threads && hs_halo2_globals.global_values)
	{
		data_halo2_make_valid(hs_halo2_globals.global_values);
		for (i = 0; i < HS_HALO2_ENGINE_GLOBAL_COUNT; i++)
			data_halo2_datum_new_at_index(hs_halo2_globals.global_values, i);
	}
	hs_halo2_map_begin();
}

/* K script_nodes_dispose (hs_node_disposal.cpp @retail 0x20a810) */
void hs_halo2_dispose(
	void)
{
	hs_halo2_globals.nodes = NULL;
	hs_halo2_globals.node_count = 0;
	if (hs_halo2_globals.global_values)
		hs_halo2_globals.global_values->valid = FALSE;
	hs_halo2_globals.threads = NULL;
	hs_halo2_globals.global_values = NULL;
	hs_halo2_globals.object_lists = NULL;
	hs_halo2_globals.list_references = NULL;
	hs_halo2_globals.scheduler_active = FALSE;
}

/* K hs_map_begin (@retail 0x20a750): the scenario's nodes attached, their
strings bound, the object lists emptied, the scheduler started */
void hs_halo2_map_begin(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (scenario && !hs_halo2_globals.nodes &&
		tag_block_halo2_valid(&scenario->expression_nodes, (long)sizeof(struct hs_expression_node_halo2)))
	{
		hs_halo2_globals.nodes = TAG_BLOCK_HALO2_GET(&scenario->expression_nodes, 0, struct hs_expression_node_halo2);
		hs_halo2_globals.node_count = hs_halo2_globals.nodes ? scenario->expression_nodes.count : 0;
		if (hs_halo2_globals.node_count > HS_HALO2_MAXIMUM_EXPRESSION_NODES)
			hs_halo2_globals.node_count = HS_HALO2_MAXIMUM_EXPRESSION_NODES;
		if (hs_halo2_globals.nodes && (scenario->scripts.count || scenario->string_binding_skip_block_count <= 0))
			hs_halo2_bind_string_nodes(scenario);
	}
	if (hs_halo2_globals.object_lists)
		data_halo2_make_valid(hs_halo2_globals.object_lists);
	if (hs_halo2_globals.list_references)
		data_halo2_make_valid(hs_halo2_globals.list_references);
	hs_halo2_functions_reset();
	hs_halo2_scheduler_map_begin();
}

/* K hs_map_end (@retail 0x20a7d0): the scenario's nodes detached (K
hs_temporary_data_release first: the runtime's own expressions, which
ours never makes), the scheduler stopped, the lists invalid */
void hs_halo2_map_end(
	void)
{
	hs_halo2_globals.nodes = NULL;
	hs_halo2_globals.node_count = 0;
	hs_halo2_scheduler_map_end();
	if (hs_halo2_globals.object_lists)
		hs_halo2_globals.object_lists->valid = FALSE;
	if (hs_halo2_globals.list_references)
		hs_halo2_globals.list_references->valid = FALSE;
}

/* K hs_scheduler_update (@retail 0x209310): each thread due this tick
(command scripts are the AI's), then the lists no variable holds freed */
void hs_halo2_scheduler_update(
	void)
{
	struct data_halo2_array *threads = hs_halo2_globals.threads;
	long current_time = hs_halo2_game_ticks();
	long thread_index;

	if (!hs_halo2_globals.scheduler_active || !threads)
		return;
	for (thread_index = data_halo2_next_index(threads, NONE); thread_index != NONE && hs_halo2_globals.scheduler_active;
		thread_index = data_halo2_next_index(threads, thread_index))
	{
		struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);

		if (thread->type != _hs_halo2_thread_command_script && thread->sleep_until >= 0 && thread->sleep_until <= current_time)
			hs_halo2_thread_run(thread_index);
	}
	hs_halo2_object_lists_garbage_collect();
}

struct hs_halo2_statistics const *hs_halo2_statistics(
	void)
{
	return &hs_halo2_globals.statistics;
}

boolean hs_halo2_function_is_stub(
	short function_index)
{
	return function_index >= 0 && function_index < HS_HALO2_FUNCTION_COUNT &&
		hs_halo2_globals.evaluators[function_index] == hs_halo2_evaluate_not_yet;
}

long hs_halo2_stub_function_count(
	void)
{
	long count = 0, i;

	for (i = 0; i < HS_HALO2_FUNCTION_COUNT; i++)
		count += hs_halo2_function_is_stub((short)i);
	return count;
}

/* the scheduler's state in the log: a line per thread (its script, its
sleep, and the node its top frame is at), a line per scenario global, the
counts, and the stubs called with their calls, most first */
void hs_halo2_log_state(
	void (*log_line)(char const *format, ...))
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct hs_halo2_statistics const *statistics = &hs_halo2_globals.statistics;
	struct data_halo2_array *threads = hs_halo2_globals.threads;
	long thread_index, i, logged;
	boolean shown[HS_HALO2_FUNCTION_COUNT];

	log_line("halo2 scripts: %ld scripts, %ld globals, %ld nodes; %ld threads started, %ld runs, %ld evaluations, %ld assignments",
		scenario ? scenario->scripts.count : 0, scenario ? scenario->globals.count : 0, hs_halo2_globals.node_count,
		statistics->threads_started, statistics->thread_runs, statistics->evaluations, statistics->global_assignments);
	for (thread_index = threads ? data_halo2_next_index(threads, NONE) : NONE; thread_index != NONE;
		thread_index = data_halo2_next_index(threads, thread_index))
	{
		struct hs_halo2_thread *thread = hs_halo2_thread_get(thread_index);
		struct hs_script_halo2 *script = thread->script_index != NONE ? hs_halo2_script_get(thread->script_index) : NULL;
		struct hs_halo2_frame *frame = xbox_pointer(thread->frame);
		char name[HS_HALO2_NAME_SIZE + 1];

		memset(name, 0, sizeof(name));
		if (script)
			memcpy(name, script->name, HS_HALO2_NAME_SIZE);
		log_line("halo2 scripts: thread %s type %d sleep %ld node %08lx", script ? name : "(none)", script ? script->type : -1,
			thread->sleep_until, (unsigned long)frame->expression_node_index);
	}
	for (i = 0; scenario && i < scenario->globals.count; i++)
	{
		struct hs_global_halo2 *global = hs_halo2_scenario_global_get(i);
		char name[HS_HALO2_NAME_SIZE + 1];
		char text[64];
		union hs_halo2_value value;

		if (!global)
			continue;
		memset(name, 0, sizeof(name));
		memcpy(name, global->name, HS_HALO2_NAME_SIZE);
		value.bits = (unsigned long)hs_halo2_global_get_value((short)i);
		/* the bytes its type uses, as a script reads them */
		switch (global->type)
		{
		case _hs_halo2_type_boolean:
			snprintf(text, sizeof(text), "%s", value.byte ? "true" : "false");
			break;
		case _hs_halo2_type_real:
			snprintf(text, sizeof(text), "%g", (double)value.real);
			break;
		case _hs_halo2_type_long_integer:
			snprintf(text, sizeof(text), "%ld", value.long_integer);
			break;
		case _hs_halo2_type_string:
		{
			char const *string = xbox_pointer((unsigned int)value.bits);

			snprintf(text, sizeof(text), "\"%.40s\"", string ? string : "");
			break;
		}
		default:
			if (global->type >= 0 && global->type < HS_HALO2_TYPE_COUNT && hs_halo2_type_sizes[global->type] == 2)
				snprintf(text, sizeof(text), "%d", (int)value.short_integer);
			else
				snprintf(text, sizeof(text), "%08lx", value.bits);
			break;
		}
		log_line("halo2 scripts: global %s type %d = %s (%08lx)", name, global->type, text, value.bits);
	}
	log_line("halo2 scripts: stubbed: %ld calls to %ld functions (%ld of %d slots not yet), %ld missing casts", statistics->stub_calls,
		statistics->stub_functions, hs_halo2_stub_function_count(), (int)HS_HALO2_FUNCTION_COUNT, statistics->missing_casts);
	memset(shown, 0, sizeof(shown));
	for (logged = 0; logged < statistics->stub_functions; logged++)
	{
		long best = NONE;

		for (i = 0; i < HS_HALO2_FUNCTION_COUNT; i++)
		{
			if (!shown[i] && statistics->stub_calls_by_function[i] &&
				(best == NONE || statistics->stub_calls_by_function[i] > statistics->stub_calls_by_function[best]))
				best = i;
		}
		if (best == NONE)
			break;
		shown[best] = TRUE;
		log_line("halo2 scripts: stub %s %ld", hs_halo2_function_definitions[best].name, statistics->stub_calls_by_function[best]);
	}
	log_line("halo2 scripts: waiting: %ld unit facing tests, %ld unit look pitches",
		hs_halo2_function_statistics()->units_facing_waiting, hs_halo2_function_statistics()->unit_look_waiting);
	cinematics_halo2_log_state(log_line);
}

#endif
