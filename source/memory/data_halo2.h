/*
DATA_HALO2.H

Halo 2's data arrays (K record pools; docs/halo2-engine.md): fixed-size
records for players, objects, lights and the rest, in the game state.
A datum index holds the slot in its low 16 bits and the slot's salt in its
high 16; a slot reused gets a new salt, so an old index stops finding it.

Halo 1's arrays (source/memory/data.c) have another header. This one is
the Xbox Halo 2's, 0x4C bytes with its pointers as Xbox addresses (XPTR),
so an array in a saved game state reads in Kirk's builds and ours.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/include/base/data_array.h,
K/include/base/record_pool_slot.h, K/src/base/record_pool.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __DATA_HALO2_H
#define __DATA_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

#define DATA_HALO2_SIGNATURE 0x64407440UL

enum
{
	DATA_HALO2_HEADER_SIZE = 0x4C,
	DATA_HALO2_NAME_SIZE = 0x20,
	/* (the flags word: K's bit fields) */
	_data_halo2_uses_external_storage_bit = 0x1,
	_data_halo2_is_disconnected_bit = 0x2,
	_data_halo2_allocated_bit = 0x4,
	_data_halo2_initialize_to_bad_bit = 0x8,
};

/* ---------- structures */

/* K s_record_pool */
struct data_halo2_array
{
	char name[DATA_HALO2_NAME_SIZE];
	long maximum_count;
	long size;                     /* bytes per slot, the salt first */
	unsigned char alignment_bits;
	unsigned char valid;
	unsigned short flags;
	unsigned long signature;
	XPTR(void) allocator;          /* the game state's allocator block: nothing calls through it */
	long free_search_start;
	long high_water_index;         /* one past the last slot in use */
	long actual_count;
	short next_salt;
	unsigned short unknown42;
	XPTR(unsigned char) data;
	XPTR(unsigned long) bitmap;    /* a bit per slot in use */
};

/* K s_record_pool_iterator */
struct data_halo2_iterator
{
	struct data_halo2_array *data;
	long datum_index;
	long index;
};

/* ---------- prototypes/DATA_HALO2.C */

/* an inactive array, its records and bits in one block of the game state
(K data_new @retail 0x16b570 with the game state's allocator); NULL if the
state has no room */
struct data_halo2_array *data_halo2_new(char const *name, long maximum_count, long size, long alignment_bits);
/* the bytes data_halo2_new takes of the game state */
long data_halo2_allocation_size(long maximum_count, long size, long alignment_bits);

void data_halo2_make_valid(struct data_halo2_array *data);
void data_halo2_delete_all(struct data_halo2_array *data);

/* a record: the first free one, or a given slot; NONE if there is none */
long data_halo2_datum_new(struct data_halo2_array *data);
long data_halo2_datum_new_at_index(struct data_halo2_array *data, long index);
long data_halo2_datum_new_at_index_with_salt(struct data_halo2_array *data, long datum_index);
void data_halo2_datum_delete(struct data_halo2_array *data, long datum_index);

/* the record of an index with its salt, or of a slot; NULL if free */
void *data_halo2_datum_get(struct data_halo2_array *data, long datum_index);
void *data_halo2_datum_get_absolute(struct data_halo2_array *data, long index);
long data_halo2_index_to_datum_index(struct data_halo2_array *data, long index);

void data_halo2_iterator_new(struct data_halo2_iterator *iterator, struct data_halo2_array *data);
void *data_halo2_iterator_next(struct data_halo2_iterator *iterator);
long data_halo2_next_index(struct data_halo2_array *data, long datum_index);

#endif

#endif
