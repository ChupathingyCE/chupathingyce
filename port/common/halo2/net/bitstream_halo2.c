/*
BITSTREAM_HALO2.C

Halo 2's bit stream (bitstream_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/base/bitstream_reading_and_writing.cpp and the inlines of
K/include/base/bitstream.h, K/src/network/out_of_band_packets.cpp
(gateway_stream_begin, stream_finish_writing). The orientation and
logarithmic helpers of that file (and bitstream_vectors.cpp) come with the
simulation's entity updates.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

#include "bitstream_halo2.h"

#include <string.h>

/* ---------- the words (ours) */

/* word index of the buffer, little-endian, the bytes past size read as zero */
static uint32_t load_dword(unsigned char const *data, int32_t size, int32_t index)
{
	uint32_t value = 0;
	int32_t first = index * 4, i;

	for (i = 0; i < 4; i++)
	{
		if (first + i >= 0 && first + i < size)
			value |= (uint32_t)data[first + i] << (8 * i);
	}
	return value;
}

/* the bytes of word index that lie in the buffer */
static void store_dword(unsigned char *data, int32_t size, int32_t index, uint32_t value)
{
	int32_t first = index * 4, i;

	for (i = 0; i < 4; i++)
	{
		if (first + i >= 0 && first + i < size)
			data[first + i] = (unsigned char)(value >> (8 * i));
	}
}

static uint32_t low_mask(int32_t bits)
{
	return bits >= 32 ? 0xFFFFFFFFUL : ((1UL << bits) - 1);
}

/* ---------- setting up */

/* K stream_set_buffer (bitstream.h) */
void bitstream_halo2_set_buffer(
	struct bitstream_halo2 *stream,
	void const *data,
	int32_t size)
{
	stream->data = (unsigned char *)data;
	stream->size_in_bytes = size;
	stream->mode = _bitstream_halo2_mode_none;
	stream->bit_position = 0;
	stream->checkpoint_count = 0;
	stream->error = 0;
}

/* K gateway_stream_begin (out_of_band_packets.cpp) */
void bitstream_halo2_begin_writing(
	struct bitstream_halo2 *stream,
	int32_t byte_alignment)
{
	stream->byte_alignment = byte_alignment > 0 ? byte_alignment : 1;
	stream->mode = _bitstream_halo2_mode_writing;
	memset(stream->data, 0, (size_t)stream->size_in_bytes);
	stream->bit_position = 0;
	stream->checkpoint_count = 0;
	stream->error = 0;
	stream->discarded_bit_count = 0;
	stream->rollback_count = 0;
}

/* K stream_finish_writing (out_of_band_packets.cpp) */
void bitstream_halo2_finish_writing(
	struct bitstream_halo2 *stream)
{
	int32_t size_in_bytes = (stream->bit_position + (BITSTREAM_HALO2_BITS_PER_BYTE - 1)) / BITSTREAM_HALO2_BITS_PER_BYTE;
	int32_t remainder;

	stream->size_in_bytes = size_in_bytes;
	remainder = size_in_bytes % stream->byte_alignment;
	if (remainder != 0)
		stream->size_in_bytes = stream->byte_alignment - remainder + size_in_bytes;
	stream->mode = _bitstream_halo2_mode_written;
}

/* K bitstream_begin_reading (@retail 0x1947a0) */
void bitstream_halo2_begin_reading(
	struct bitstream_halo2 *stream)
{
	stream->mode = _bitstream_halo2_mode_reading;
	stream->bit_position = 0;
	stream->checkpoint_count = 0;
	stream->error = 0;
	if (bitstream_halo2_read_number(stream, BITSTREAM_HALO2_DWORD_BITS) == BITSTREAM_HALO2_DEBUG_MARKER)
	{
		stream->error = 1;
		return;
	}
	stream->bit_position = 0;
	stream->error = 0;
}

/* K bitstream_has_failed (@retail 0x1946f0), stream_overflowed */
int bitstream_halo2_has_failed(
	struct bitstream_halo2 const *stream)
{
	return stream->error || stream->bit_position > stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE;
}

/* K stream_save_position (bitstream.h). (ours: a fifth is not kept) */
void bitstream_halo2_save_position(
	struct bitstream_halo2 *stream)
{
	if (stream->checkpoint_count < BITSTREAM_HALO2_CHECKPOINT_COUNT)
		stream->checkpoints[stream->checkpoint_count] = stream->bit_position;
	stream->checkpoint_count++;
}

/* K s_bitstream::bitstream_pop_saved_position (@retail 0x194710): with
discard, back to the saved position, and while writing the bits after it
cleared */
void bitstream_halo2_pop_saved_position(
	struct bitstream_halo2 *stream,
	int discard)
{
	int32_t saved;

	if (stream->checkpoint_count <= 0)
		return;
	stream->checkpoint_count--;
	saved = stream->checkpoint_count < BITSTREAM_HALO2_CHECKPOINT_COUNT ? stream->checkpoints[stream->checkpoint_count] : stream->bit_position;
	if (!discard)
		return;
	if (stream->mode == _bitstream_halo2_mode_writing && saved < stream->bit_position)
	{
		int32_t bytes_to_clear;

		stream->rollback_count++;
		stream->discarded_bit_count = stream->bit_position - saved;
		if (saved / BITSTREAM_HALO2_BITS_PER_BYTE < stream->size_in_bytes)
			stream->data[saved / BITSTREAM_HALO2_BITS_PER_BYTE] &= (unsigned char)((1 << (saved % BITSTREAM_HALO2_BITS_PER_BYTE)) - 1);
		bytes_to_clear = stream->size_in_bytes - saved / BITSTREAM_HALO2_BITS_PER_BYTE - 1;
		if (bytes_to_clear > 0)
			memset(stream->data + saved / BITSTREAM_HALO2_BITS_PER_BYTE + 1, 0, (size_t)bytes_to_clear);
	}
	stream->bit_position = saved;
}

/* ---------- numbers and bits */

/* K bitstream_write_number (@retail 0x195720): the low count bits, as many
as fit; the first word is ORed (unwritten bits must be zero), a second word
the write reaches is replaced */
void bitstream_halo2_write_number(
	struct bitstream_halo2 *stream,
	uint32_t value,
	int32_t count)
{
	int32_t remaining = stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE - stream->bit_position;
	int32_t write_bits = remaining > count ? count : remaining;

	if (write_bits > 0)
	{
		int32_t first = stream->bit_position >> 5;
		int32_t last = (stream->bit_position + write_bits - 1) >> 5;
		int32_t offset = stream->bit_position & 31;

		value &= low_mask(write_bits);
		store_dword(stream->data, stream->size_in_bytes, first,
			load_dword(stream->data, stream->size_in_bytes, first) | (value << offset));
		if (first != last)
			store_dword(stream->data, stream->size_in_bytes, first + 1, value >> (32 - offset));
	}
	stream->bit_position += count;
}

/* K bitstream_write_number_checked (@retail 0x1947e0), stream_write_checked:
an oversized value loses its high bits (the Xbox formats a warning and
drops it) */
void bitstream_halo2_write_number_checked(
	struct bitstream_halo2 *stream,
	uint32_t value,
	int32_t bits)
{
	bitstream_halo2_write_number(stream, value, bits);
}

/* K bitstream_read_number (@retail 0x1959c0): bits past the data read as 0 */
uint32_t bitstream_halo2_read_number(
	struct bitstream_halo2 *stream,
	int32_t count)
{
	int32_t position = stream->bit_position;
	int32_t remaining = stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE - position;
	int32_t read_bits = remaining > count ? count : remaining;
	uint32_t result = 0;

	if (read_bits > 0)
	{
		int32_t first = position >> 5;
		int32_t last = (position + read_bits - 1) >> 5;
		int32_t offset = position & 31;

		if (first == last)
			result = load_dword(stream->data, stream->size_in_bytes, first) >> offset;
		else
			result = (load_dword(stream->data, stream->size_in_bytes, first + 1) << (32 - offset)) |
				(load_dword(stream->data, stream->size_in_bytes, first) >> offset);
		result &= low_mask(read_bits);
	}
	stream->bit_position = position + count;
	return result;
}

/* K stream_write_bit (bitstream.h): sets the bit if it fits, always advances */
void bitstream_halo2_write_bit(
	struct bitstream_halo2 *stream,
	int value)
{
	if (stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE - stream->bit_position >= 1 && value)
		stream->data[stream->bit_position / BITSTREAM_HALO2_BITS_PER_BYTE] |=
			(unsigned char)(1 << (stream->bit_position % BITSTREAM_HALO2_BITS_PER_BYTE));
	stream->bit_position++;
}

/* K bitstream_read_flag (@retail 0x1957d0), stream_read_bit: every bit past
the data is false (the PC form of STREAM_HOLDS_BIT: the Xbox reads the
first bit past the end from the next byte; either way the stream has then
overflowed) */
int bitstream_halo2_read_flag(
	struct bitstream_halo2 *stream)
{
	int32_t position = stream->bit_position;
	int bit = 0;

	if (position < stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE)
		bit = (stream->data[position / BITSTREAM_HALO2_BITS_PER_BYTE] & (1 << (position % BITSTREAM_HALO2_BITS_PER_BYTE))) != 0;
	stream->bit_position = position + 1;
	return bit;
}

/* ---------- buffers */

/* K bitstream_write_buffer (@retail 0x1955d0): the source's bits, as far
as there is room; the position moves on by all of them */
void bitstream_halo2_write_buffer(
	struct bitstream_halo2 *stream,
	void const *source,
	int32_t bits)
{
	int32_t position = stream->bit_position;
	int32_t remaining = stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE - position;
	int32_t copy_bits = remaining > bits ? bits : remaining;
	unsigned char const *source_bytes = (unsigned char const *)source;
	int32_t source_size = (copy_bits + 7) >> 3;

	if (copy_bits > 0)
	{
		int32_t end_bit = position + copy_bits;

		if (position % BITSTREAM_HALO2_BITS_PER_BYTE == 0)
		{
			/* whole bytes, the extra bits of the last one cleared */
			memcpy(stream->data + (position >> 3), source, (size_t)source_size);
			if (end_bit & 7)
				stream->data[end_bit >> 3] &= (unsigned char)(0xFF >> (8 - (end_bit & 7)));
		}
		else
		{
			int32_t shift = position % 32;
			int32_t end = ((end_bit - 1) >> 5) + 1;
			int32_t destination = position >> 5;
			int32_t source_word = 0;

			/* the prefix kept, then the source's words joined across each
			boundary (the Xbox reads one source word more than it needs: its
			bits are masked off below, so it reads as zero here) */
			store_dword(stream->data, stream->size_in_bytes, destination,
				load_dword(stream->data, stream->size_in_bytes, destination) |
				(load_dword(source_bytes, source_size, source_word) << shift));
			destination++;
			while (destination < end)
			{
				uint32_t value = load_dword(source_bytes, source_size, source_word) >> (32 - shift);

				source_word++;
				value |= load_dword(source_bytes, source_size, source_word) << shift;
				store_dword(stream->data, stream->size_in_bytes, destination, value);
				destination++;
			}
			if (end_bit & 31)
			{
				int32_t last = end_bit >> 5;

				store_dword(stream->data, stream->size_in_bytes, last,
					load_dword(stream->data, stream->size_in_bytes, last) & low_mask(end_bit & 31));
			}
		}
	}
	stream->bit_position += bits;
}

/* K bitstream_read_buffer (@retail 0x195820): the bits into destination, as
far as there is data; the unused high bits of the last byte become 0 and
the bytes after it are kept */
void bitstream_halo2_read_buffer(
	struct bitstream_halo2 *stream,
	void *destination,
	int32_t bits)
{
	int32_t remaining = stream->size_in_bytes * BITSTREAM_HALO2_BITS_PER_BYTE - stream->bit_position;
	int32_t copy_bits = remaining > bits ? bits : remaining;
	unsigned char *destination_bytes = (unsigned char *)destination;

	if (copy_bits > 0)
	{
		int32_t position = stream->bit_position;
		int32_t bytes = (copy_bits + 7) >> 3;

		if (position % BITSTREAM_HALO2_BITS_PER_BYTE == 0)
		{
			memcpy(destination, stream->data + (position >> 3), (size_t)bytes);
		}
		else
		{
			int32_t shift = position % 32;
			int32_t source_word = position >> 5;
			int32_t words = ((copy_bits - 1) >> 5) + 1, i;

			/* the low and high parts of each unaligned word joined; only
			the bytes that hold the bits are stored (the Xbox stores whole
			words and puts the later bytes back) */
			for (i = 0; i < words; i++)
			{
				uint32_t value = load_dword(stream->data, stream->size_in_bytes, source_word) >> shift;

				source_word++;
				value |= load_dword(stream->data, stream->size_in_bytes, source_word) << (32 - shift);
				store_dword(destination_bytes, bytes, i, value);
			}
		}
		if (copy_bits & 7)
			destination_bytes[copy_bits >> 3] &= (unsigned char)(0xFF >> (8 - (copy_bits & 7)));
	}
	stream->bit_position += bits;
}

/* ---------- strings */

/* (the encoders' loop: each word up to and with the zero) */
void bitstream_halo2_write_word_string(
	struct bitstream_halo2 *stream,
	uint16_t const *string,
	int32_t count)
{
	int32_t i;

	for (i = 0; i < count; i++)
	{
		bitstream_halo2_write_number(stream, string[i], BITSTREAM_HALO2_WORD_BITS);
		if (!string[i])
			break;
	}
}

/* K read_word_string (bitstream.h), bitstream_read_wide_string (@retail 0x194fa0) */
void bitstream_halo2_read_word_string(
	struct bitstream_halo2 *stream,
	uint16_t *string,
	int32_t count)
{
	int32_t i;

	for (i = 0; i < count; i++)
	{
		string[i] = (uint16_t)bitstream_halo2_read_number(stream, BITSTREAM_HALO2_WORD_BITS);
		if (!string[i])
			break;
	}
	if (i >= count)
	{
		string[count - 1] = 0;
		stream->error = 1;
	}
}

#endif
