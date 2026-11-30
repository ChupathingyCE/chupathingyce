/* crc_checksum_buffer's eight bytes a step (HALO_CONSOLE_SAFE_SAVES,
source/memory/crc.c) against the byte at a time: the same CRC-32 */
#include "harness.h"

#include "under_test.inc"

/* the byte at a time, as retail */
static unsigned long reference(unsigned long crc, const byte *bytes, long size)
{
	static unsigned long table[256];
	static boolean built;
	long index;

	if (!built)
	{
		build_crc_table(table);
		built = TRUE;
	}
	for (index = 0; index < size; index++)
		crc = table[(bytes[index] ^ crc) & 0xFF] ^ (crc >> 8);
	return crc;
}

static unsigned long next_random(unsigned long *state)
{
	*state = *state * 1103515245UL + 12345UL;
	return (*state >> 8) & 0xFFFFFFUL;
}

int main(int argc, char **argv)
{
	const char *case_name = argv[1];
	static byte buffer[70000];
	unsigned long state = 1;
	long index;

	for (index = 0; index < (long)sizeof(buffer); index++)
		buffer[index] = (byte)next_random(&state);
	if (!strcmp(case_name, "known"))
	{
		unsigned long crc;
		/* (padded past 16 bytes: the slices take it) */
		static const char text[] = "123456789123456789123456789";

		crc_new(&crc);
		crc_checksum_buffer(&crc, text, 9);
		CHECK(crc == (0xCBF43926UL ^ 0xFFFFFFFFUL), "\"123456789\": %08lX", crc);
		crc_new(&crc);
		crc_checksum_buffer(&crc, text, 27);
		CHECK(crc == reference(0xFFFFFFFFUL, (const byte *)text, 27), "27 bytes: %08lX", crc);
		return 0;
	}
	if (!strcmp(case_name, "random"))
	{
		long trial;

		for (trial = 0; trial < 20000; trial++)
		{
			long offset = (long)(next_random(&state) % 64);
			long size = trial < 400 ? trial : (long)(next_random(&state) % (trial % 7 ? 300 : 65000));
			unsigned long start = trial % 3 ? (next_random(&state) << 8 ^ next_random(&state)) & 0xFFFFFFFFUL : 0xFFFFFFFFUL;
			unsigned long crc = start;

			crc_checksum_buffer(&crc, buffer + offset, size);
			CHECK(crc == reference(start, buffer + offset, size),
				"trial %ld: %ld bytes at %ld from %08lX: %08lX", trial, size, offset, start, crc);
		}
		return 0;
	}
	if (!strcmp(case_name, "pieces"))
	{
		/* a buffer in pieces of any size is the buffer whole */
		unsigned long whole, pieces;
		long at = 0;

		crc_new(&whole);
		crc_checksum_buffer(&whole, buffer, sizeof(buffer));
		crc_new(&pieces);
		while (at < (long)sizeof(buffer))
		{
			long size = (long)(next_random(&state) % 5000);

			if (size > (long)sizeof(buffer) - at)
				size = (long)sizeof(buffer) - at;
			crc_checksum_buffer(&pieces, buffer + at, size);
			at += size;
		}
		CHECK(whole == pieces, "whole %08lX, in pieces %08lX", whole, pieces);
		CHECK(whole == reference(0xFFFFFFFFUL, buffer, sizeof(buffer)), "whole %08lX", whole);
		return 0;
	}
	CHECK(FALSE, "no case %s", case_name);
	return 1;
}
