/*
HASH_CHECK.C

tools/test_render_device.py runs this on the machine it's on: a pixel
variant's hash (rd_pixel_variant_hash's 64-bit FNV-1a in two halves), which
the test computes again its own way and compares
*/

#include <stdio.h>
#include "rasterizer/render_device.h"

int main(void)
{
	struct rd_pixel_variant variant;
	unsigned char *bytes = (unsigned char *)&variant;
	uint32_t hash[2];
	size_t index;

	for (index = 0; index < sizeof(variant); index++)
		bytes[index] = 0;
	variant.size = RD_SIZE(struct rd_pixel_variant);
	variant.alpha_test = 1;
	variant.alpha_compare = _rd_compare_greater;
	variant.texture_kind[2] = _rd_texture_cube;
	variant.extensions = RD_EXTENSION_MCC_BUMP_ATTENUATION | 0x10;
	variant.word_mask[0] = 1u << 5;
	variant.words[5] = 0xdeadbeef;
	/* (not hashed: its mask bit is clear) */
	variant.words[6] = 0x12345678;
	rd_pixel_variant_hash(&variant, hash);
	printf("%08x%08x\n", (unsigned)hash[1], (unsigned)hash[0]);
	return 0;
}
