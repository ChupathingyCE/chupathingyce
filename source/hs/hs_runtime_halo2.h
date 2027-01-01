/*
HS_RUNTIME_HALO2.H

Halo 2's script runtime (docs/halo2-engine.md "Scripts"): the threads and
globals in the game state, the scheduler that runs the scenario's startup,
dormant and continuous scripts each tick, the evaluator, the type casts,
the object lists, and the 911-slot function table.

Halo 1's runtime (hs_runtime.c) is the same lineage with another thread
layout, so this is Kirk's beside it. The records are the Xbox's (0x418-byte
threads, 0x10-byte frames, 8-byte global slots), their pointers Xbox
addresses (XPTR) in the window, so a saved game's scripts read in Kirk's
builds and ours.

A function whose system isn't here yet (AI, sound, the HUD, the objects'
changes...) is bound to a counted "not yet" stub: it evaluates its
arguments as the Xbox does, logs its name once, and returns its type's
empty value (false, 0, NONE), so the scripts keep running. As each system
comes over, its functions are bound to real evaluators in
hs_runtime_halo2.c's table or hs_functions_halo2.c's (the players, the
game, the cinematics).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/include/scripts/hs.h,
hs_scheduler.h, hs_global_values.h, script_object_list.h;
K/src/scripts/hs_scheduler.cpp, hs_script_execution.cpp, hs_evaluation.cpp,
hs_function_arguments.cpp, hs_global_values.cpp, hs_cast_table.cpp,
hs_scalar_casts.cpp, hs_node_disposal.cpp, object_list_storage.cpp,
object_list_creation.cpp, hs_game_evaluators.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HS_RUNTIME_HALO2_H
#define __HS_RUNTIME_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "cseries/xbox_address.h"
#include "../../port/common/halo2/definitions/hs_definitions_halo2.h"

/* ---------- constants */

enum
{
	/* K k_hs_builtin_function_count, k_hs_engine_global_count */
	HS_HALO2_FUNCTION_COUNT = 911,
	HS_HALO2_ENGINE_GLOBAL_COUNT = 0x41D,
	HS_HALO2_MAXIMUM_PARAMETERS = 8,
	/* K k_maximum_hs_threads, k_maximum_hs_globals, k_maximum_hs_expression_nodes */
	HS_HALO2_MAXIMUM_THREADS = 0x140,
	HS_HALO2_MAXIMUM_GLOBALS = 0xC00,
	HS_HALO2_MAXIMUM_EXPRESSION_NODES = 0x9000,
	/* K k_script_object_list_capacity, k_script_object_reference_capacity */
	HS_HALO2_OBJECT_LIST_CAPACITY = 0x30,
	HS_HALO2_OBJECT_REFERENCE_CAPACITY = 0x80,
	HS_HALO2_THREAD_SIZE = 0x418,
	HS_HALO2_FRAME_SIZE = 0x10,
	HS_HALO2_THREAD_STACK_BYTES = HS_HALO2_THREAD_SIZE - 0x28,
	HS_HALO2_GLOBAL_VALUE_SIZE = 8,
	HS_HALO2_OBJECT_LIST_SIZE = 0xC,

	/* a signature's flags (K k_hs_signature_with_usage,
	k_hs_yields_to_command_script_flag) */
	HS_HALO2_YIELDS_TO_COMMAND_SCRIPT = 1,
	HS_HALO2_SIGNATURE_WITH_USAGE = 2,

	/* K hs_global_values.h: an engine global's index has this bit */
	HS_HALO2_EXTERNAL_GLOBAL_BIT = 0x8000,
	HS_HALO2_GLOBAL_INDEX_MASK = 0x7FFF,
	/* K _hs_object_referenced_bit: an object_flags bit */
	HS_HALO2_OBJECT_REFERENCED_BIT = 28,

	/* K the thread's sleep states */
	HS_HALO2_RUN_IMMEDIATELY = 0,
	HS_HALO2_THREAD_FINISHED = -1,
	HS_HALO2_THREAD_DORMANT = -2,
	HS_HALO2_THREAD_COMMAND_SCRIPT = -3,
};

/* K e_hs_thread_kind */
enum
{
	_hs_halo2_thread_script = 0,
	_hs_halo2_thread_global_initialize,
	_hs_halo2_thread_runtime_evaluate,
	_hs_halo2_thread_expression_evaluate,
	_hs_halo2_thread_command_script,
};

/* K e_hs_thread_flags */
enum
{
	_hs_halo2_thread_initialize_bit = 0x1,
	_hs_halo2_thread_sleep_overridden_bit = 0x2,
	_hs_halo2_thread_verbose_bit = 0x4,
};

/* ---------- structures */

/* K script_value: every value in one 32-bit slot; a string is its Xbox
address */
union hs_halo2_value
{
	unsigned long bits;
	float real;
	long long_integer;
	short short_integer;
	unsigned short word;
	unsigned char byte;
	unsigned char boolean;
};

/* an unfinished call on a thread's stack (K s_hs_frame). next is the
caller's frame, result where the caller wants the value; size counts the
bytes in use from data, which run on into the thread's stack */
struct hs_halo2_frame
{
	XPTR(struct hs_halo2_frame) next;
	long expression_node_index; /* NONE in the bottom frame */
	XPTR(long) result;
	short size;
	unsigned char data[2];
};

/* a running script or expression (K s_hs_thread), in the game state's
"hs thread" array */
struct hs_halo2_thread
{
	short salt;
	unsigned char type; /* _hs_halo2_thread_* */
	unsigned char flags; /* _hs_halo2_thread_*_bit */
	long script_index; /* NONE for globals and expressions */
	long sleep_until; /* a game tick, or HS_HALO2_THREAD_* */
	long saved_sleep_until;
	XPTR(struct hs_halo2_frame) frame; /* the top of the stack */
	long result;
	struct hs_halo2_frame stack;
	unsigned char stack_bytes[HS_HALO2_THREAD_STACK_BYTES];
};

/* a global's slot in the "hs globals" array (K s_hs_global_value): the
engine's first, the scenario's after them */
struct hs_halo2_global_value
{
	short salt;
	unsigned char pad02[2];
	union hs_halo2_value value;
};

/* K s_script_object_list, in the "object list header" array */
struct hs_halo2_object_list
{
	short salt;
	unsigned char pad02[2];
	short reference_count; /* the variables holding it */
	short count;
	long first_reference_index;
};

/* a function slot (K s_hs_builtin_signature), as hs_tables_halo2.c has it:
Kirk's numbers and the name of his evaluator */
struct hs_halo2_function_definition
{
	char const *name;
	char const *kirk_evaluator;
	short return_type;
	unsigned short flags;
	short parameter_count;
	short parameter_types[HS_HALO2_MAXIMUM_PARAMETERS];
};

/* an engine global K binds to an engine variable */
struct hs_halo2_external_binding
{
	long index;
	char const *kirk_variable;
};

/* what the runtime did (ours: the headless run and the tests read it) */
struct hs_halo2_statistics
{
	long threads_started;
	long thread_runs;
	long evaluations;
	long global_assignments;
	long stub_calls;
	long stub_functions; /* the distinct functions stubbed so far */
	long stub_calls_by_function[HS_HALO2_FUNCTION_COUNT];
	long missing_casts;
};

typedef void (*hs_halo2_evaluate)(short function_index, long thread_index, boolean initialize);

/* an evaluator, by the name of Kirk's it replaces */
struct hs_halo2_evaluator_name
{
	char const *kirk_evaluator;
	hs_halo2_evaluate evaluate;
};

/* ---------- globals */

extern struct hs_halo2_function_definition const hs_halo2_function_definitions[HS_HALO2_FUNCTION_COUNT];
extern short const hs_halo2_external_global_types[HS_HALO2_ENGINE_GLOBAL_COUNT];
extern struct hs_halo2_external_binding const hs_halo2_external_bindings[];

/* ---------- prototypes/HS_RUNTIME_HALO2.C */

/* the subsystem table's row 53 (K hs_init @retail 0x20a700,
script_nodes_dispose @0x20a810, hs_map_begin @0x20a750, hs_map_end
@0x20a7d0) */
void hs_halo2_initialize(void);
void hs_halo2_dispose(void);
void hs_halo2_map_begin(void);
void hs_halo2_map_end(void);
/* K hs_scheduler_update (@retail 0x209310): the threads due this tick */
void hs_halo2_scheduler_update(void);

/* for the evaluators (K hs_thread_evaluate_expression @0x2099f0,
hs_thread_return_value @0x209ae0, hs_evaluate_frame_collect_parameters
@0x209d50) */
void hs_halo2_thread_evaluate_expression(long thread_index, long *result, long expression_index);
void hs_halo2_thread_return_value(long thread_index, long value);
union hs_halo2_value *hs_halo2_collect_parameters(long thread_index, short parameter_count, short const *parameter_types,
	boolean initialize);

/* the slot's arguments for its evaluator (K hs_lookup_script_function and
hs_evaluate_frame_collect_parameters), NULL until they're all in */
union hs_halo2_value *hs_halo2_arguments(short function_index, long thread_index, boolean initialize);

/* the object lists (K object_list_create @0x1ded40 area, object_list_prepend
@0x1dedb0, object_list_begin_walk and object_list_advance_reference) */
long hs_halo2_object_list_create(void);
void hs_halo2_object_list_prepend(long list_index, long object_index);
long hs_halo2_object_list_first(long list_index, long *reference_index);
long hs_halo2_object_list_next(long *reference_index);

/* ---------- prototypes/HS_FUNCTIONS_HALO2.C */

/* the game's functions bound at the map's start beside the runtime's own:
the players, the game, the cinematics */
extern struct hs_halo2_evaluator_name const hs_halo2_game_evaluators[];
extern long const hs_halo2_game_evaluator_count;
/* the AI's (ai_scripts_halo2.c) */
extern struct hs_halo2_evaluator_name const hs_halo2_ai_evaluators[];
extern long const hs_halo2_ai_evaluator_count;
/* the objects' (object_functions_halo2.c: the named values [59-62]) */
extern struct hs_halo2_evaluator_name const hs_halo2_object_evaluators[];
extern long const hs_halo2_object_evaluator_count;
/* the devices' (devices_halo2.c) */
extern struct hs_halo2_evaluator_name const hs_halo2_device_evaluators[];
extern long const hs_halo2_device_evaluator_count;
/* (ours) what the game's functions reached that waits on a system, for
the log */
struct hs_halo2_function_statistics
{
	long units_facing_waiting;   /* K unit_is_facing_point: the units */
	long unit_look_waiting;      /* K s_unit_record::look_vector: the units */
};
struct hs_halo2_function_statistics const *hs_halo2_function_statistics(void);
void hs_halo2_functions_reset(void);

/* what's there (ours) */
struct hs_halo2_thread *hs_halo2_thread_get(long thread_index);
long hs_halo2_thread_for_script(short script_index);
long hs_halo2_global_get_value(short global_index);
struct hs_halo2_statistics const *hs_halo2_statistics(void);
boolean hs_halo2_function_is_stub(short function_index);
long hs_halo2_stub_function_count(void);
/* the scheduler's state and the counts in the game's log (the headless
run's "halo2 scripts:" lines) */
void hs_halo2_log_state(void (*log_line)(char const *format, ...));

#endif

#endif
