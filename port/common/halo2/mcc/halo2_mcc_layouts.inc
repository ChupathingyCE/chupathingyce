/*
HALO2_MCC_LAYOUTS.INC

The groups MCC lays out differently beyond our native tag core's three
(h2_xbox_tags.inc: phmo, lsnd, char), in its tables' shapes: each span
{ MCC offset, Xbox offset, bytes }, each block { MCC offset, Xbox offset,
its elements' table }. Found by comparing the same tags of the Xbox's twelve
multiplayer maps and MCC's, word by word (README.md says how); the Xbox's
sizes and offsets checked against Kirk's definitions (kirklandsig/
halo2-decompiled 3768648, the file named at each).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

/* ---------- matg: the globals */

/* the sound globals (the Xbox's 0x24, K include/main/globals.h
s_tag_header_globals sound_globals at 0xC0): MCC's begin with an 8-byte tag
reference the Xbox's has not, the rest alike, 8 bytes on (12 maps' globals,
every word) */
static struct h2x_span const halo2_mcc_matg_sound_globals_spans[] =
{
	{ 0x08, 0x00, 0x24 },
};
static struct h2x_struct const halo2_mcc_matg_sound_globals = H2X_STRUCT_SPANS(0x2C, 0x24, halo2_mcc_matg_sound_globals_spans);

/* the root (0x188, K s_tag_header_globals; MCC's the same size) alike but
its sound globals */
static struct h2x_span const halo2_mcc_matg_spans[] =
{
	{ 0x000, 0x000, 0x188 },
};
static struct h2x_block const halo2_mcc_matg_blocks[] =
{
	{ 0xC0, 0xC0, &halo2_mcc_matg_sound_globals },
};
static struct h2x_struct const halo2_mcc_matg = H2X_STRUCT(0x188, 0x188, halo2_mcc_matg_spans, halo2_mcc_matg_blocks);

/* ---------- hudg: the HUD globals */

/* a player hint (the Xbox's 0x14, K include/main/globals.h
s_hud_globals_definition hints at 0x420): its string id, then MCC's two
more string ids the Xbox's has not, then the rest alike (320 hints) */
static struct h2x_span const halo2_mcc_hudg_hint_spans[] =
{
	{ 0x00, 0x00, 0x04 },
	{ 0x0C, 0x04, 0x10 },
};
static struct h2x_struct const halo2_mcc_hudg_hint = H2X_STRUCT_SPANS(0x1C, 0x14, halo2_mcc_hudg_hint_spans);

/* the root (0x488, K s_hud_globals_definition; MCC's the same size) */
static struct h2x_span const halo2_mcc_hudg_spans[] =
{
	{ 0x000, 0x000, 0x488 },
};
static struct h2x_block const halo2_mcc_hudg_blocks[] =
{
	{ 0x420, 0x420, &halo2_mcc_hudg_hint },
};
static struct h2x_struct const halo2_mcc_hudg = H2X_STRUCT(0x488, 0x488, halo2_mcc_hudg_spans, halo2_mcc_hudg_blocks);

/* ---------- sncl: the sound classes */

/* a class's settings (the Xbox's 0x5C, K include/sound/
sound_class_definitions.h s_sound_class_settings): alike to 0x5C, MCC's
going on 0x1C bytes the Xbox's has not (324 classes) */
static struct h2x_span const halo2_mcc_sncl_class_spans[] =
{
	{ 0x00, 0x00, 0x5C },
};
static struct h2x_struct const halo2_mcc_sncl_class = H2X_STRUCT_SPANS(0x78, 0x5C, halo2_mcc_sncl_class_spans);

/* the root (8, K s_sound_classes_tag): the classes' block */
static struct h2x_span const halo2_mcc_sncl_spans[] =
{
	{ 0x00, 0x00, 0x08 },
};
static struct h2x_block const halo2_mcc_sncl_blocks[] =
{
	{ 0x00, 0x00, &halo2_mcc_sncl_class },
};
static struct h2x_struct const halo2_mcc_sncl = H2X_STRUCT(0x08, 0x08, halo2_mcc_sncl_spans, halo2_mcc_sncl_blocks);

/* ---------- jmad: the model animation graphs */

/* a clip (the Xbox's 0x6C, K include/animation/animation_graph_lookups.h
s_animation, the graph's animations at 0x2C; MCC's 0x60): alike to 0x20
(name, type, movement, node and frame counts, flags, weight); MCC has no
resource index or offset and no first frame (the Xbox's 0x20..0x2E: zero in
the copy, and MCC's internal flags lack the in-resource bit, its data in
the tag), then its loop frame and variants (MCC's 0x20..0x26), and from its
data on alike (MCC's 0x28..0x60). The twelve maps' 723 graphs, their
29,331 clips paired by name: all alike so, but the string ids' numbers
(string_ids_halo2.h), the weights' last bits, the data size of a clip the
Xbox keeps in a resource, and 144 clips whose events MCC changed */
static struct h2x_span const halo2_mcc_jmad_animation_spans[] =
{
	{ 0x00, 0x00, 0x20 },
	{ 0x20, 0x2E, 0x06 },
	{ 0x28, 0x34, 0x38 },
};
static struct h2x_struct const halo2_mcc_jmad_animation = H2X_STRUCT_SPANS(0x60, 0x6C, halo2_mcc_jmad_animation_spans);

/* the root (the Xbox's 0xBC, K s_graph_tag; MCC's 0xAC): alike to 0xAC;
MCC's has no animation resources or first frames (the Xbox's 0xAC..0xBC:
empty blocks in the copy) */
static struct h2x_span const halo2_mcc_jmad_spans[] =
{
	{ 0x00, 0x00, 0xAC },
};
static struct h2x_block const halo2_mcc_jmad_blocks[] =
{
	{ 0x2C, 0x2C, &halo2_mcc_jmad_animation },
};
static struct h2x_struct const halo2_mcc_jmad = H2X_STRUCT(0xAC, 0xBC, halo2_mcc_jmad_spans, halo2_mcc_jmad_blocks);

/* ---------- the groups (after h2_xbox_tags.inc's) */

static struct h2x_group const halo2_mcc_groups[] =
{
	{ 'matg', &halo2_mcc_matg },
	{ 'hudg', &halo2_mcc_hudg },
	{ 'sncl', &halo2_mcc_sncl },
	{ 'jmad', &halo2_mcc_jmad },
};

/* ---------- found, not yet read into copies (README.md): the slice that
reads each, and what differs (the Xbox's size, MCC's) */

struct halo2_mcc_pending
{
	unsigned long group_tag;
	char const *slice;
	char const *what;
};

static struct halo2_mcc_pending const halo2_mcc_pending_groups[] =
{
	{ 'bipd', "S6 physics", "its physics shapes: dead spheres (0x284) 0x80 -> 0xC0, pills (0x28C) 0x50 -> 0x70, spheres (0x294)" },
	{ 'vehi', "S6 physics", "its physics geometry (0x2F8) 0x2A0 -> 0x310" },
	{ 'phmo', "S6 physics", "its phantom shapes (0x108) 0x20 -> 0x40 (its other shapes are read into the copy)" },
	{ 'coll', "S6 physics", "its regions' permutations' BSP physics (0x1C, 0x4, 0xC) 0x70 -> 0xA0" },
	{ 'bitm', "S7 render", "its bitmaps' data (0x44) 0x74 -> 0xA8: the pixels in textures.dat" },
	{ 'spas', "S7 render", "its passes' implementations (0x1C, 0x0) 0x134 -> 0x184: MCC's shaders" },
	{ 'vrtx', "S7 render", "the root 0xC -> 0x24: MCC's vertex shaders (the Xbox's own are not in MCC's maps)" },
	{ 'snd!', "S8 sound", "the root 0x14 -> 0x1C (alike to 0x14, MCC's going on): its indices name MCC's ugh!" },
	{ 'ugh!', "S8 sound", "the root 0x58 -> 0x78: MCC's sound gestalt and sounds_*.dat" },
};
