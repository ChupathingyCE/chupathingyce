/*
DRAW_HASH_TEST.C

Tests of the draw-stream hash's arithmetic (port/linux/src/draw_hash.h), for
tools/test_draw_hash.py: what makes two hashes the same and what keeps them
apart, and the constants and inputs read from an Xbox vertex program.
*/

#include "draw_hash.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do { if (!(condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static void test_bytes(void)
{
	unsigned char a[37], b[37];
	uint64_t first;

	memset(a, 0x5a, sizeof(a));
	memcpy(b, a, sizeof(b));
	first = draw_hash_bytes(DRAW_HASH_SEED, a, sizeof(a));
	CHECK(first == draw_hash_bytes(DRAW_HASH_SEED, b, sizeof(b)));
	/* a byte changed anywhere, the tail included */
	b[36] ^= 1;
	CHECK(first != draw_hash_bytes(DRAW_HASH_SEED, b, sizeof(b)));
	b[36] ^= 1;
	b[3] ^= 0x80;
	CHECK(first != draw_hash_bytes(DRAW_HASH_SEED, b, sizeof(b)));
	/* the length counts: zeros are not a shorter run of zeros */
	memset(a, 0, sizeof(a));
	CHECK(draw_hash_bytes(DRAW_HASH_SEED, a, 16) != draw_hash_bytes(DRAW_HASH_SEED, a, 24));
	CHECK(draw_hash_bytes(DRAW_HASH_SEED, a, 0) != draw_hash_bytes(DRAW_HASH_SEED, NULL, 0));
}

static float float_of(uint32_t word)
{
	float value;

	memcpy(&value, &word, sizeof(value));
	return value;
}

static void test_floats(void)
{
	float a[4] = { 1.0f, -2.5f, 0.0f, 3.0f };
	float b[4];

	/* NaNs of any payload are one value: a stack's leftovers in a lane */
	a[3] = float_of(0x7fc00001u);
	memcpy(b, a, sizeof(b));
	b[3] = float_of(0xffbadbadu);
	CHECK(draw_hash_floats(DRAW_HASH_SEED, a, 4) == draw_hash_floats(DRAW_HASH_SEED, b, 4));
	/* an infinity is not a NaN */
	b[3] = float_of(0x7f800000u);
	CHECK(draw_hash_floats(DRAW_HASH_SEED, a, 4) != draw_hash_floats(DRAW_HASH_SEED, b, 4));
	/* the last bit of a number counts, and so does a zero's sign */
	memcpy(b, a, sizeof(b));
	b[0] = float_of(0x3f800001u);
	CHECK(draw_hash_floats(DRAW_HASH_SEED, a, 4) != draw_hash_floats(DRAW_HASH_SEED, b, 4));
	memcpy(b, a, sizeof(b));
	b[2] = -0.0f;
	CHECK(draw_hash_floats(DRAW_HASH_SEED, a, 4) != draw_hash_floats(DRAW_HASH_SEED, b, 4));
}

static uint64_t a_draw(int which)
{
	uint64_t parts[NUMBER_OF_DRAW_HASH_PARTS];
	int part;

	for (part = 0; part < NUMBER_OF_DRAW_HASH_PARTS; part++)
		parts[part] = draw_hash_word(DRAW_HASH_SEED, (uint64_t)(which * 100 + part));
	return draw_hash_of_parts(parts);
}

static void test_frames(void)
{
	struct draw_hash_frame in_order, reordered, again, fewer;
	uint64_t parts[NUMBER_OF_DRAW_HASH_PARTS];
	uint64_t one;
	int part;

	draw_hash_frame_begin(&in_order);
	draw_hash_frame_begin(&reordered);
	draw_hash_frame_begin(&again);
	draw_hash_frame_begin(&fewer);
	draw_hash_frame_add(&in_order, a_draw(1), 1);
	draw_hash_frame_add(&in_order, a_draw(2), 0);
	draw_hash_frame_add(&in_order, a_draw(3), 0);
	draw_hash_frame_add(&again, a_draw(1), 1);
	draw_hash_frame_add(&again, a_draw(2), 0);
	draw_hash_frame_add(&again, a_draw(3), 0);
	/* the sky late: the same draws, one moved */
	draw_hash_frame_add(&reordered, a_draw(1), 1);
	draw_hash_frame_add(&reordered, a_draw(3), 0);
	draw_hash_frame_add(&reordered, a_draw(2), 0);
	draw_hash_frame_add(&fewer, a_draw(1), 1);
	draw_hash_frame_add(&fewer, a_draw(2), 0);
	CHECK(in_order.stream == again.stream && in_order.set == again.set);
	CHECK(in_order.draws == 2 && in_order.clears == 1);
	CHECK(in_order.stream != reordered.stream);
	CHECK(in_order.set == reordered.set);
	CHECK(in_order.stream != fewer.stream && in_order.set != fewer.set);
	/* a draw twice is not no draw: the set is a sum, not an exclusive or */
	draw_hash_frame_add(&fewer, a_draw(3), 0);
	draw_hash_frame_add(&fewer, a_draw(3), 0);
	CHECK(fewer.set != in_order.set);
	/* every part of a draw counts */
	for (part = 0; part < NUMBER_OF_DRAW_HASH_PARTS; part++)
		parts[part] = draw_hash_word(DRAW_HASH_SEED, (uint64_t)(100 + part));
	one = draw_hash_of_parts(parts);
	CHECK(one == a_draw(1));
	for (part = 0; part < NUMBER_OF_DRAW_HASH_PARTS; part++)
	{
		parts[part] ^= 1;
		CHECK(draw_hash_of_parts(parts) != one);
		parts[part] ^= 1;
	}
}

/* an instruction as the NV2A's vertex programs have them (nv2a_vsh.c's
fields): mac and ilu operations, the constant and input it reads, each
operand's source */
static void instruction(uint32_t *words, unsigned long mac, unsigned long ilu, unsigned long constant,
	unsigned long input, unsigned long mux_a, unsigned long mux_b, unsigned long mux_c, int relative, int last)
{
	memset(words, 0, 4 * sizeof(uint32_t));
	words[1] = (uint32_t)(ilu << 25 | mac << 21 | constant << 13 | input << 9);
	words[2] = (uint32_t)(mux_a << 26 | mux_b << 11);
	words[3] = (uint32_t)(mux_c << 28 | (unsigned long)relative << 1 | (unsigned long)last);
}

static int reads_constant(const struct draw_hash_reads *reads, unsigned long constant)
{
	return (reads->constants[constant / 32] >> (constant % 32)) & 1;
}

static int constants_read(const struct draw_hash_reads *reads)
{
	int count = 0;
	unsigned long constant;

	for (constant = 0; constant < DRAW_HASH_CONSTANT_COUNT; constant++)
		count += reads_constant(reads, constant);
	return count;
}

static void test_program_reads(void)
{
	uint32_t program[6 * 4];
	struct draw_hash_reads reads;

	/* dp4 oPos.x, v0, c[96]: v0 and c96 */
	instruction(program + 0, 7, 0, 96, 0, 2, 3, 0, 0, 0);
	/* mad r0, v3, c[100], r1: v3 and c100 */
	instruction(program + 4, 4, 0, 100, 3, 2, 3, 1, 0, 0);
	/* mov r1, v5 (B and C name c[7] and an input, but mov reads A alone) */
	instruction(program + 8, 1, 0, 7, 5, 2, 3, 3, 0, 0);
	/* rcp (the ILU reads C alone): c[150] */
	instruction(program + 12, 0, 2, 150, 9, 2, 2, 3, 0, 1);
	/* (after the last instruction: never read) */
	instruction(program + 16, 1, 0, 12, 12, 3, 0, 0, 0, 0);
	draw_hash_program_reads(program, 6, &reads);
	CHECK(reads.inputs == ((1u << 0) | (1u << 3) | (1u << 5)));
	CHECK(reads_constant(&reads, 96) && reads_constant(&reads, 100) && reads_constant(&reads, 150));
	CHECK(!reads_constant(&reads, 7) && !reads_constant(&reads, 12));
	CHECK(constants_read(&reads) == 3);

	/* add reads A and C, not B */
	instruction(program + 0, 3, 0, 20, 4, 1, 3, 2, 0, 1);
	draw_hash_program_reads(program, 1, &reads);
	CHECK(reads.inputs == (1u << 4) && constants_read(&reads) == 0);

	/* a constant read relative to a0: that one or any after it (a block
	indexed from its first row), never one before */
	instruction(program + 0, 1, 0, 40, 0, 3, 0, 0, 1, 1);
	draw_hash_program_reads(program, 1, &reads);
	CHECK(constants_read(&reads) == DRAW_HASH_CONSTANT_COUNT - 40);
	CHECK(!reads_constant(&reads, 39) && reads_constant(&reads, 40) && reads_constant(&reads, 191));
}

/* a combiner input byte: register in the low four bits */
#define INPUTS(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))

static void test_combiners(void)
{
	uint32_t state[DRAW_HASH_PS_STATES], other[DRAW_HASH_PS_STATES];
	uint32_t canonical[DRAW_HASH_PS_STATES], canonical_other[DRAW_HASH_PS_STATES];
	int index;

	for (index = 0; index < DRAW_HASH_PS_STATES; index++)
		state[index] = 0x1000u + (uint32_t)index;
	/* two stages: stage 0 reads C0 (register 1) in its RGB inputs, stage 1
	reads C1 (register 2) in its alpha inputs; the final combiner reads C0
	in D, and E/F/G read texture registers (8, 9, 0xc) with flags in the
	low byte that look like a 2 */
	state[DRAW_HASH_PS_COMBINER_COUNT] = 0x00010002u;
	state[DRAW_HASH_PS_RGB_INPUTS + 0] = INPUTS(8, 1, 0x24, 0);
	state[DRAW_HASH_PS_ALPHA_INPUTS + 0] = INPUTS(0x18, 0x10, 0, 0);
	state[DRAW_HASH_PS_RGB_INPUTS + 1] = INPUTS(4, 5, 0, 0);
	state[DRAW_HASH_PS_ALPHA_INPUTS + 1] = INPUTS(0x12, 0x14, 0, 0);
	state[DRAW_HASH_PS_FINAL_ABCD] = INPUTS(0, 4, 8, 1);
	state[DRAW_HASH_PS_FINAL_EFG] = INPUTS(8, 9, 0xc, 0x82);
	memcpy(other, state, sizeof(other));
	/* what another draw may have left: stages 2 to 7, their constants,
	stage 0's C1 and stage 1's C0, the final combiner's C1 */
	for (index = 2; index < 8; index++)
	{
		other[DRAW_HASH_PS_ALPHA_INPUTS + index] ^= 0xffu;
		other[DRAW_HASH_PS_RGB_INPUTS + index] ^= 0xffu;
		other[DRAW_HASH_PS_ALPHA_OUTPUTS + index] ^= 0xffu;
		other[DRAW_HASH_PS_RGB_OUTPUTS + index] ^= 0xffu;
		other[DRAW_HASH_PS_CONSTANT0 + index] ^= 0xffu;
		other[DRAW_HASH_PS_CONSTANT1 + index] ^= 0xffu;
	}
	other[DRAW_HASH_PS_CONSTANT1 + 0] ^= 0xffu;
	other[DRAW_HASH_PS_CONSTANT0 + 1] ^= 0xffu;
	other[DRAW_HASH_PS_FINAL_CONSTANT1] ^= 0xffu;
	draw_hash_canonical_combiners(state, canonical);
	draw_hash_canonical_combiners(other, canonical_other);
	CHECK(!memcmp(canonical, canonical_other, sizeof(canonical)));
	/* what the draw does read counts */
	for (index = 0; index < 5; index++)
	{
		static const int read[5] = { DRAW_HASH_PS_CONSTANT0 + 0, DRAW_HASH_PS_CONSTANT1 + 1,
			DRAW_HASH_PS_FINAL_CONSTANT0, DRAW_HASH_PS_RGB_OUTPUTS + 1, DRAW_HASH_PS_COMBINER_COUNT };

		memcpy(other, state, sizeof(other));
		other[read[index]] ^= 0x100u;
		draw_hash_canonical_combiners(other, canonical_other);
		CHECK(memcmp(canonical, canonical_other, sizeof(canonical)) != 0);
	}
}

int main(void)
{
	test_bytes();
	test_floats();
	test_frames();
	test_program_reads();
	test_combiners();
	if (failures)
		printf("%d failed\n", failures);
	else
		printf("ok\n");
	return failures != 0;
}
