/*
DATA_HALO2.C

Halo 2's data arrays (data_halo2.h). Each function cites its original in
Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later). Ours on top: a datum index out of the array's range
finds nothing, and a delete of a free or wrong-salt record is ignored (the
Xbox's trusts its callers).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "saved games/game_state_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZE/CHECK_OFFSET) */
typedef char data_halo2_header_size_check[sizeof(struct data_halo2_array) == DATA_HALO2_HEADER_SIZE ? 1 : -1];
typedef char data_halo2_signature_check[offsetof(struct data_halo2_array, signature) == 0x2C ? 1 : -1];
typedef char data_halo2_data_check[offsetof(struct data_halo2_array, data) == 0x44 ? 1 : -1];

enum
{
	DATA_HALO2_INDEX_MASK = 0xFFFF,
	DATA_HALO2_SALT_SHIFT = 16,
	DATA_HALO2_WORD_SHIFT = 5,
	DATA_HALO2_BIT_MASK = 31,
	/* the salts run 0x8000 to 0xFFFE and start again */
	DATA_HALO2_SALT_HIGH_BIT = 0x8000,
	DATA_HALO2_SALT_WRAP = 0xFFFF,
	DATA_HALO2_FREE_FILL = 0xBA,
};

/* ---------- private code */

static long data_halo2_bitmap_size(
	long maximum_count)
{
	return ((maximum_count + DATA_HALO2_BIT_MASK) >> DATA_HALO2_WORD_SHIFT) * 4;
}

static unsigned char *data_halo2_records(
	struct data_halo2_array const *data)
{
	return xbox_pointer(data->data);
}

static unsigned int *data_halo2_bits(
	struct data_halo2_array const *data)
{
	return xbox_pointer(data->bitmap);
}

static short *data_halo2_salt(
	struct data_halo2_array const *data,
	long index)
{
	return (short *)(data_halo2_records(data) + data->size * index);
}

static void data_halo2_next_salt(
	struct data_halo2_array *data)
{
	data->next_salt++;
	if ((unsigned short)data->next_salt == DATA_HALO2_SALT_WRAP)
		data->next_salt = (short)DATA_HALO2_SALT_HIGH_BIT;
}

/* K record_pool_clear_new_record (@retail 0x16ba00) */
static void data_halo2_clear_new_record(
	struct data_halo2_array *data,
	unsigned char *datum)
{
	memset(datum, 0, data->size);
	*(short *)datum = data->next_salt;
	data_halo2_next_salt(data);
}

/* K record_pool_get_next_used_index (@retail 0x16bc00) */
static long data_halo2_next_used(
	struct data_halo2_array const *data,
	long index)
{
	unsigned int const *bits = data_halo2_bits(data);

	if (index < 0)
		return NONE;
	for (; index < data->high_water_index; index++)
	{
		if (bits[index >> DATA_HALO2_WORD_SHIFT] & (1U << (index & DATA_HALO2_BIT_MASK)))
			return index;
	}
	return NONE;
}

/* ---------- public code */

long data_halo2_allocation_size(
	long maximum_count,
	long size,
	long alignment_bits)
{
	return DATA_HALO2_HEADER_SIZE + maximum_count * size + data_halo2_bitmap_size(maximum_count) + (1L << alignment_bits) - 1;
}

/* K data_new (@retail 0x16b570), record_pool_initialize_in_place (@retail
0x16b5f0) and data_array_construct (@retail 0x16b650), with the game
state's allocator (K c_game_state_allocator::allocate @retail 0x124700) */
struct data_halo2_array *data_halo2_new(
	char const *name,
	long maximum_count,
	long size,
	long alignment_bits)
{
	struct data_halo2_array *data;
	unsigned long mask = (1UL << alignment_bits) - 1;
	unsigned char *records;

	if (maximum_count < 0 || maximum_count > DATA_HALO2_INDEX_MASK || size < (long)sizeof(short))
		return NULL;
	data = game_state_halo2_reserve_block(name, "data array", data_halo2_allocation_size(maximum_count, size, alignment_bits));
	if (!data)
		return NULL;
	records = xbox_pointer((xbox_address(data) + DATA_HALO2_HEADER_SIZE + mask) & ~mask);
	memset(data, 0, sizeof(*data));
	strncpy(data->name, name, sizeof(data->name));
	data->name[sizeof(data->name) - 1] = 0;
	data->maximum_count = maximum_count;
	data->size = size;
	data->alignment_bits = (unsigned char)alignment_bits;
	data->signature = DATA_HALO2_SIGNATURE;
	data->bitmap = xbox_address(records + maximum_count * size);
	data->allocator = xbox_address(game_state_halo2_allocator());
	data->data = xbox_address(records);
	data->flags = _data_halo2_allocated_bit;
	memset(data_halo2_bits(data), 0, data_halo2_bitmap_size(maximum_count));
	return data;
}

/* K record_pool_activate (@retail 0x16b790) */
void data_halo2_make_valid(
	struct data_halo2_array *data)
{
	data->valid = TRUE;
	data_halo2_delete_all(data);
}

/* K record_pool_release_all (@retail 0x16b7a0): the salts start again from
the name's first two letters, the top bit set */
void data_halo2_delete_all(
	struct data_halo2_array *data)
{
	long index;

	data->high_water_index = 0;
	data->actual_count = 0;
	data->free_search_start = 0;
	memcpy(&data->next_salt, data->name, sizeof(data->next_salt));
	data->next_salt |= (short)DATA_HALO2_SALT_HIGH_BIT;
	if (data->flags & _data_halo2_initialize_to_bad_bit)
		memset(data_halo2_records(data), DATA_HALO2_FREE_FILL, data->size * data->maximum_count);
	for (index = 0; index < data->maximum_count; index++)
		*data_halo2_salt(data, index) = 0;
	memset(data_halo2_bits(data), 0, data_halo2_bitmap_size(data->maximum_count));
}

/* K record_pool_allocate (@retail 0x16b840) */
long data_halo2_datum_new(
	struct data_halo2_array *data)
{
	unsigned int *bits = data_halo2_bits(data);
	long index;
	long slot = NONE;
	unsigned char *datum;

	for (index = data->free_search_start; index < data->high_water_index; index++)
	{
		if (!(bits[index >> DATA_HALO2_WORD_SHIFT] & (1U << (index & DATA_HALO2_BIT_MASK))))
		{
			slot = index;
			break;
		}
	}
	if (slot == NONE && data->high_water_index < data->maximum_count)
		slot = data->high_water_index;
	if (slot == NONE)
		return NONE;
	datum = data_halo2_records(data) + data->size * slot;
	bits[slot >> DATA_HALO2_WORD_SHIFT] |= 1U << (slot & DATA_HALO2_BIT_MASK);
	data->actual_count++;
	data->free_search_start = slot + 1;
	if (data->high_water_index <= slot)
		data->high_water_index = slot + 1;
	data_halo2_clear_new_record(data, datum);
	return ((long)(unsigned short)*(short *)datum << DATA_HALO2_SALT_SHIFT) | slot;
}

/* K record_pool_allocate_at_index (@retail 0x16b990) */
long data_halo2_datum_new_at_index(
	struct data_halo2_array *data,
	long index)
{
	unsigned char *datum;

	if (index < 0 || index >= data->maximum_count)
		return NONE;
	datum = data_halo2_records(data) + data->size * index;
	if (*(short *)datum)
		return NONE;
	data_halo2_bits(data)[index >> DATA_HALO2_WORD_SHIFT] |= 1U << (index & DATA_HALO2_BIT_MASK);
	data->actual_count++;
	if (index >= data->high_water_index)
		data->high_water_index = index + 1;
	data_halo2_clear_new_record(data, datum);
	return ((long)(unsigned short)*(short *)datum << DATA_HALO2_SALT_SHIFT) | index;
}

/* K datum_new_at_index_with_salt (@retail 0x16b910): the pool's next salt
is used up even so */
long data_halo2_datum_new_at_index_with_salt(
	struct data_halo2_array *data,
	long datum_index)
{
	long index = datum_index & DATA_HALO2_INDEX_MASK;
	short salt = (short)((unsigned long)datum_index >> DATA_HALO2_SALT_SHIFT);
	unsigned char *datum;

	if (!salt || index >= data->maximum_count)
		return NONE;
	datum = data_halo2_records(data) + data->size * index;
	if (*(short *)datum)
		return NONE;
	data_halo2_bits(data)[index >> DATA_HALO2_WORD_SHIFT] |= 1U << (index & DATA_HALO2_BIT_MASK);
	data->actual_count++;
	if (index >= data->high_water_index)
		data->high_water_index = index + 1;
	data_halo2_clear_new_record(data, datum);
	*(short *)datum = salt;
	return ((long)(unsigned short)salt << DATA_HALO2_SALT_SHIFT) | index;
}

/* K record_pool_release (@retail 0x16ba40) */
void data_halo2_datum_delete(
	struct data_halo2_array *data,
	long datum_index)
{
	long index = datum_index & DATA_HALO2_INDEX_MASK;
	unsigned char *datum;

	if (!data_halo2_datum_get(data, datum_index))
		return;
	datum = data_halo2_records(data) + data->size * index;
	if (data->flags & _data_halo2_initialize_to_bad_bit)
		memset(datum, DATA_HALO2_FREE_FILL, data->size);
	data_halo2_bits(data)[index >> DATA_HALO2_WORD_SHIFT] &= ~(1U << (index & DATA_HALO2_BIT_MASK));
	*(short *)datum = 0;
	if (index < data->free_search_start)
		data->free_search_start = index;
	if (index + 1 == data->high_water_index)
	{
		do
		{
			datum -= data->size;
			data->high_water_index--;
		}
		while (data->high_water_index > 0 && !*(short *)datum);
	}
	data->actual_count--;
}

/* K record_pool_lookup (@retail 0x16bae0) */
void *data_halo2_datum_get(
	struct data_halo2_array *data,
	long datum_index)
{
	long index = datum_index & DATA_HALO2_INDEX_MASK;
	short salt;

	if (datum_index == NONE || index >= data->high_water_index)
		return NULL;
	salt = *data_halo2_salt(data, index);
	if (!salt || salt != (short)((unsigned long)datum_index >> DATA_HALO2_SALT_SHIFT))
		return NULL;
	return data_halo2_salt(data, index);
}

/* K datum_get_absolute (@retail 0x16bb20) */
void *data_halo2_datum_get_absolute(
	struct data_halo2_array *data,
	long index)
{
	if (index < 0 || index >= data->high_water_index || !*data_halo2_salt(data, index))
		return NULL;
	return data_halo2_salt(data, index);
}

/* K index_to_datum_index (@retail 0x16bb50) */
long data_halo2_index_to_datum_index(
	struct data_halo2_array *data,
	long index)
{
	if (index == NONE || index < 0 || index >= data->maximum_count)
		return NONE;
	return ((long)(unsigned short)*data_halo2_salt(data, index) << DATA_HALO2_SALT_SHIFT) | index;
}

void data_halo2_iterator_new(
	struct data_halo2_iterator *iterator,
	struct data_halo2_array *data)
{
	iterator->data = data;
	iterator->datum_index = NONE;
	iterator->index = NONE;
}

/* K record_pool_iterator_step (@retail 0x16bb70) */
void *data_halo2_iterator_next(
	struct data_halo2_iterator *iterator)
{
	struct data_halo2_array *data = iterator->data;
	long index = data_halo2_next_used(data, iterator->index + 1);

	if (index == NONE)
	{
		iterator->index = data->maximum_count;
		iterator->datum_index = NONE;
		return NULL;
	}
	iterator->index = index;
	iterator->datum_index = ((long)(unsigned short)*data_halo2_salt(data, index) << DATA_HALO2_SALT_SHIFT) | index;
	return data_halo2_salt(data, index);
}

/* K record_pool_next_used (@retail 0x16bbc0) */
long data_halo2_next_index(
	struct data_halo2_array *data,
	long datum_index)
{
	long index = data_halo2_next_used(data, datum_index == NONE ? 0 : (datum_index & DATA_HALO2_INDEX_MASK) + 1);

	return index == NONE ? NONE : ((long)(unsigned short)*data_halo2_salt(data, index) << DATA_HALO2_SALT_SHIFT) | index;
}

#endif
