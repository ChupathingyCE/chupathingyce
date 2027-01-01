/*
BITSTREAM_HALO2.H

Halo 2's bit stream (K/include/base/bitstream.h,
K/src/base/bitstream_reading_and_writing.cpp): network messages pack
numbers, flags and strings into a buffer, low bit first, in 32-bit words
read and written little-endian. The position advances by the full request
even past the end, so a stream shows overflow; the error flag records
other failures. Saved positions let a sender back out a message that did
not fit.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors). Each function cites its
retail address. Ours: the words are assembled byte by byte, so a buffer
whose size is not a multiple of four is never read or written past its end
(the Xbox's loads and stores touch the whole word), and the bytes are the
same on a big-endian machine. Everything inside the buffer is the Xbox's,
bit for bit (tools/test_halo2_net.py compares it with Kirk's own code).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __BITSTREAM_HALO2_H
#define __BITSTREAM_HALO2_H
#pragma once

#include <stdint.h>

/* ---------- constants */

enum
{
	BITSTREAM_HALO2_BITS_PER_BYTE = 8,
	BITSTREAM_HALO2_WORD_BITS = 16,
	BITSTREAM_HALO2_DWORD_BITS = 32,
	BITSTREAM_HALO2_CHECKPOINT_COUNT = 4,
};

/* K k_debug_marker: a stream that starts with 'debg' is refused */
#define BITSTREAM_HALO2_DEBUG_MARKER 0x64656267UL

/* K e_bitstream_mode */
enum
{
	_bitstream_halo2_mode_none,
	_bitstream_halo2_mode_writing,
	_bitstream_halo2_mode_written,
	_bitstream_halo2_mode_reading,
	_bitstream_halo2_mode_skipping,
	_bitstream_halo2_mode_read,
};

/* ---------- structures */

/* K s_bitstream (a host record: it never goes on the wire) */
struct bitstream_halo2
{
	unsigned char *data;
	int32_t size_in_bytes; /* the buffer's capacity while writing, then the written size */
	int32_t byte_alignment; /* a written size is rounded up to a multiple of this */
	int32_t mode;
	int32_t bit_position;
	unsigned char error;
	int32_t checkpoint_count;
	int32_t checkpoints[BITSTREAM_HALO2_CHECKPOINT_COUNT];
	int32_t discarded_bit_count;
	int32_t rollback_count;
};

/* ---------- prototypes */

/* K stream_set_buffer: points a stream at size bytes and resets it */
void bitstream_halo2_set_buffer(struct bitstream_halo2 *stream, void const *data, int32_t size);
/* (K gateway_stream_begin, the writers' start: the buffer cleared) */
void bitstream_halo2_begin_writing(struct bitstream_halo2 *stream, int32_t byte_alignment);
/* (K stream_finish_writing: the size in bytes, rounded up to the alignment) */
void bitstream_halo2_finish_writing(struct bitstream_halo2 *stream);
void bitstream_halo2_begin_reading(struct bitstream_halo2 *stream);

int bitstream_halo2_has_failed(struct bitstream_halo2 const *stream);
#define bitstream_halo2_overflowed bitstream_halo2_has_failed

void bitstream_halo2_save_position(struct bitstream_halo2 *stream);
void bitstream_halo2_pop_saved_position(struct bitstream_halo2 *stream, int discard);

void bitstream_halo2_write_number(struct bitstream_halo2 *stream, uint32_t value, int32_t count);
void bitstream_halo2_write_number_checked(struct bitstream_halo2 *stream, uint32_t value, int32_t bits);
uint32_t bitstream_halo2_read_number(struct bitstream_halo2 *stream, int32_t count);

void bitstream_halo2_write_bit(struct bitstream_halo2 *stream, int value);
int bitstream_halo2_read_flag(struct bitstream_halo2 *stream);
#define bitstream_halo2_read_bit bitstream_halo2_read_flag

void bitstream_halo2_write_buffer(struct bitstream_halo2 *stream, void const *source, int32_t bits);
void bitstream_halo2_read_buffer(struct bitstream_halo2 *stream, void *destination, int32_t bits);

/* 16-bit strings: written up to and with their zero, at most count words;
read back with the last word forced to zero and the error set if no zero
came in count words (K read_word_string, bitstream_read_wide_string) */
void bitstream_halo2_write_word_string(struct bitstream_halo2 *stream, uint16_t const *string, int32_t count);
void bitstream_halo2_read_word_string(struct bitstream_halo2 *stream, uint16_t *string, int32_t count);

#endif
