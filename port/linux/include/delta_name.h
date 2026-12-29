/*
DELTA_NAME.H

Names from other Delta networks (docs/delta/federation-names.md): a player
is handle:domain ("bob:horrible.dev"). A copy shows its own network's
players bare, as today, and everyone else's with their domain, so a
familiar name never hides where it came from (the site's federation_nodes.py
show_name, the same rule). In a game a player is the pair of their network
and their account, never their display name.

Each network has one mark, from its node certificate: a glyph from a fixed
set (the order is the site's MARK_GLYPHS, kept the same here) and a color.
The Delta glyph is chupathingy.org's alone (and its test networks under it),
whoever signs. A network with no certificate this copy checked, or one that
claims the Delta glyph, shows the plain unverified mark.

Header only, no game dependency: tools/test_delta_name.py compiles it alone.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef DELTA_NAME_H
#define DELTA_NAME_H

#include "halo_delta_mark.h"

enum
{
	/* a handle: 3 to 20 of a-z, 0-9, _ and - (identity.h's) */
	DELTA_NAME_HANDLE_LEAST = 3,
	DELTA_NAME_HANDLE_MOST = 20,
	DELTA_NAME_HANDLE_SIZE = DELTA_NAME_HANDLE_MOST + 1,
	/* a network's domain, as a node certificate carries it: 4 to 63 */
	DELTA_NAME_DOMAIN_LEAST = 4,
	DELTA_NAME_DOMAIN_MOST = 63,
	DELTA_NAME_DOMAIN_SIZE = DELTA_NAME_DOMAIN_MOST + 1,
	/* handle:domain, 84 characters at most */
	DELTA_NAME_MOST = DELTA_NAME_HANDLE_MOST + 1 + DELTA_NAME_DOMAIN_MOST,
	DELTA_NAME_SIZE = DELTA_NAME_MOST + 1,
};

/* the network the Delta glyph belongs to */
#define DELTA_NAME_DELTA_NETWORK "chupathingy.org"

/* the glyphs a network's mark may have (the node certificate's index; the
site's federation_nodes.MARK_GLYPHS, in its order) */
enum
{
	/* the plain network mark: a dot */
	DELTA_MARK_NONE = 0,
	DELTA_MARK_DELTA,
	DELTA_MARK_CIRCLE,
	DELTA_MARK_SQUARE,
	DELTA_MARK_DIAMOND,
	DELTA_MARK_TRIANGLE,
	DELTA_MARK_STAR,
	DELTA_MARK_HEX,
	NUMBER_OF_DELTA_MARKS
};

/* the color of the plain unverified mark (0xRRGGBB) */
#define DELTA_MARK_UNVERIFIED_COLOR 0x8A8F98u

/* a glyph's word, as the site's list has it ("circle"); "" past the last */
static inline const char *delta_mark_glyph_name(int glyph)
{
	static const char *const names[NUMBER_OF_DELTA_MARKS] =
		{ "none", "delta", "circle", "square", "diamond", "triangle", "star", "hex" };

	return glyph >= 0 && glyph < NUMBER_OF_DELTA_MARKS ? names[glyph] : "";
}

/* ---------- names */

static inline int delta_name_length(const char *text)
{
	int length = 0;

	while (text && text[length])
		length++;
	return length;
}

static inline int delta_name_same(const char *a, const char *b)
{
	int index;

	if (!a || !b)
		return 0;
	for (index = 0; a[index] && a[index] == b[index]; index++)
		;
	return a[index] == b[index];
}

/* whether text (length bytes) is a handle */
static inline int delta_name_handle_valid(const char *text, int length)
{
	int index;

	if (!text || length < DELTA_NAME_HANDLE_LEAST || length > DELTA_NAME_HANDLE_MOST)
		return 0;
	for (index = 0; index < length; index++)
	{
		char c = text[index];

		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
			return 0;
	}
	return 1;
}

/* whether text (length bytes) is a network's domain: lowercase labels of
a-z, 0-9 and -, neither starting nor ending with -, two labels or more, 4
to 63 characters, the last label not all digits (so never an address) */
static inline int delta_name_domain_valid(const char *text, int length)
{
	int index, start = 0, labels = 0, letter = 0;

	if (!text || length < DELTA_NAME_DOMAIN_LEAST || length > DELTA_NAME_DOMAIN_MOST)
		return 0;
	for (index = 0; index <= length; index++)
	{
		char c = index < length ? text[index] : '.';

		if (c == '.')
		{
			if (index == start || text[start] == '-' || text[index - 1] == '-')
				return 0;
			labels++;
			if (index < length)
			{
				start = index + 1;
				letter = 0;
			}
			continue;
		}
		if (c >= 'a' && c <= 'z')
			letter = 1;
		else if (!((c >= '0' && c <= '9') || c == '-'))
			return 0;
	}
	return labels >= 2 && letter;
}

/* whether a domain's players may show the Delta glyph: chupathingy.org and
the networks under it */
static inline int delta_name_delta_network(const char *domain)
{
	const char *home = DELTA_NAME_DELTA_NETWORK;
	int length = delta_name_length(domain), home_length = delta_name_length(home);

	if (delta_name_same(domain, home))
		return 1;
	return length > home_length + 1 && domain[length - home_length - 1] == '.' &&
		delta_name_same(domain + length - home_length, home);
}

/* a name as a player types it: spaces around it and one leading @ left
out, any capitals, split at the first colon; a handle alone is home's.
1 and the handle (DELTA_NAME_HANDLE_SIZE) and domain
(DELTA_NAME_DOMAIN_SIZE), lowercase, or 0 for one that isn't a name */
static inline int delta_name_parse(const char *typed, const char *home, char *handle, char *domain)
{
	int start = 0, end, colon = -1, index, handle_length, domain_length;

	if (!typed || !handle || !domain)
		return 0;
	handle[0] = domain[0] = 0;
	end = delta_name_length(typed);
	while (start < end && (typed[start] == ' ' || typed[start] == '\t'))
		start++;
	while (end > start && (typed[end - 1] == ' ' || typed[end - 1] == '\t' || typed[end - 1] == '\n' ||
		typed[end - 1] == '\r'))
	{
		end--;
	}
	if (start < end && typed[start] == '@')
		start++;
	for (index = start; index < end && colon < 0; index++)
	{
		if (typed[index] == ':')
			colon = index;
	}
	handle_length = (colon < 0 ? end : colon) - start;
	domain_length = colon < 0 ? delta_name_length(home) : end - colon - 1;
	if (handle_length < DELTA_NAME_HANDLE_LEAST || handle_length > DELTA_NAME_HANDLE_MOST ||
		domain_length < DELTA_NAME_DOMAIN_LEAST || domain_length > DELTA_NAME_DOMAIN_MOST)
	{
		return 0;
	}
	for (index = 0; index < handle_length; index++)
	{
		char c = typed[start + index];

		handle[index] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
	}
	handle[handle_length] = 0;
	for (index = 0; index < domain_length; index++)
	{
		char c = colon < 0 ? home[index] : typed[colon + 1 + index];

		domain[index] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
	}
	domain[domain_length] = 0;
	if (!delta_name_handle_valid(handle, handle_length) || !delta_name_domain_valid(domain, domain_length))
	{
		handle[0] = domain[0] = 0;
		return 0;
	}
	return 1;
}

/* whether a domain is this copy's own network ("" is) */
static inline int delta_name_is_home(const char *domain, const char *home)
{
	return !domain || !domain[0] || delta_name_same(domain, home);
}

/* the name as a player reads it into out (size bytes): name (a handle, or
the capitals its player picked) bare for home, name:domain for another
network. Its length, or -1 when it doesn't fit (out then empty) */
static inline int delta_name_show(const char *name, const char *domain, const char *home, char *out, int size)
{
	int used = 0, index;

	if (!out || size <= 0)
		return -1;
	out[0] = 0;
	if (!name)
		return -1;
	for (index = 0; name[index]; index++)
	{
		if (used >= size - 1)
			return out[0] = 0, -1;
		out[used++] = name[index];
	}
	if (!delta_name_is_home(domain, home))
	{
		if (used >= size - 1)
			return out[0] = 0, -1;
		out[used++] = ':';
		for (index = 0; domain[index]; index++)
		{
			if (used >= size - 1)
				return out[0] = 0, -1;
			out[used++] = domain[index];
		}
	}
	out[used] = 0;
	return used;
}

/* the name fitted to a column of most characters (a title's name limit),
into out (size bytes): the whole of delta_name_show's where it fits; else,
for another network's player, the name cut and a colon after it
("Milenko:"), so it never reads as one of this network's players; a home
name cut. Never a cut domain. Its length */
static inline int delta_name_fit(const char *name, const char *domain, const char *home, int most, char *out,
	int size)
{
	int length, keep, home_name = delta_name_is_home(domain, home);

	if (!out || size <= 0)
		return 0;
	out[0] = 0;
	if (!name || most <= 0)
		return 0;
	if (most > size - 1)
		most = size - 1;
	length = delta_name_show(name, domain, home, out, size);
	if (length >= 0 && length <= most)
		return length;
	length = delta_name_length(name);
	keep = home_name ? most : most - 1;
	if (keep > length)
		keep = length;
	/* (a cut never splits a UTF-8 character) */
	while (keep > 0 && keep < length && ((unsigned char)name[keep] & 0xC0) == 0x80)
		keep--;
	for (length = 0; length < keep; length++)
		out[length] = name[length];
	if (!home_name && keep > 0)
		out[length++] = ':';
	out[length] = 0;
	return length;
}

/* ---------- marks */

struct delta_network_mark
{
	/* DELTA_MARK_* */
	int glyph;
	/* 0xRRGGBB */
	unsigned int color;
	/* the network's node certificate checked here, its mark allowed */
	int verified;
};

/* the mark a domain's players show with: home's the Delta mark (as today);
another network's the glyph and color its node certificate says (certified
NULL: none checked), or the plain unverified mark for none, a glyph this
copy doesn't know, or the Delta glyph off chupathingy.org */
static inline struct delta_network_mark delta_network_mark_for(const char *domain, const char *home,
	const struct delta_network_mark *certified)
{
	struct delta_network_mark mark;

	mark.glyph = DELTA_MARK_NONE;
	mark.color = DELTA_MARK_UNVERIFIED_COLOR;
	mark.verified = 0;
	if (delta_name_is_home(domain, home))
	{
		mark.glyph = delta_name_delta_network(home) ? DELTA_MARK_DELTA :
			certified && certified->glyph > DELTA_MARK_DELTA && certified->glyph < NUMBER_OF_DELTA_MARKS ?
				certified->glyph : DELTA_MARK_NONE;
		mark.color = certified && mark.glyph != DELTA_MARK_DELTA ? certified->color & 0xFFFFFFu : 0xFFFFFFu;
		mark.verified = 1;
		return mark;
	}
	if (!certified || !certified->verified || certified->glyph < 0 || certified->glyph >= NUMBER_OF_DELTA_MARKS ||
		(certified->glyph == DELTA_MARK_DELTA && !delta_name_delta_network(domain)))
	{
		return mark;
	}
	mark.glyph = certified->glyph;
	mark.color = certified->color & 0xFFFFFFu;
	mark.verified = 1;
	return mark;
}

/* (delta_mark_draw's) whether a point is inside a polygon of count corners
(even-odd) */
static inline int delta_mark_inside(const float (*corners)[2], int count, float x, float y)
{
	int index, other, inside = 0;

	for (index = 0, other = count - 1; index < count; other = index++)
	{
		float ax = corners[index][0], ay = corners[index][1], bx = corners[other][0], by = corners[other][1];

		if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax)
			inside = !inside;
	}
	return inside;
}

/* a glyph drawn as coverage (0 to 255, a byte a pixel) into size by size
pixels, rows stride bytes apart, each pixel from 4 by 4 samples: an outline
about a sixth of its size thick (the Delta glyph is halo_delta_mark_draw's,
the scoreboard's own), the plain mark a dot. Nothing for an unknown glyph */
static inline void delta_mark_draw(unsigned char *pixels, int glyph, int size, int stride)
{
	/* (unit shapes, centered on 0, 0, y down: outer corners, and the
	inner ones as a share of them) */
	static const float hex[6][2] =
		{ { 0.0f, -1.0f }, { 0.8660254f, -0.5f }, { 0.8660254f, 0.5f }, { 0.0f, 1.0f }, { -0.8660254f, 0.5f },
			{ -0.8660254f, -0.5f } };
	static const float star[10][2] =
		{ { 0.0f, -1.0f }, { 0.2245139f, -0.3090170f }, { 0.9510565f, -0.3090170f }, { 0.3632713f, 0.1180340f },
			{ 0.5877853f, 0.8090170f }, { 0.0f, 0.3819660f }, { -0.5877853f, 0.8090170f },
			{ -0.3632713f, 0.1180340f }, { -0.9510565f, -0.3090170f }, { -0.2245139f, -0.3090170f } };
	static const float square[4][2] = { { -0.8f, -0.8f }, { 0.8f, -0.8f }, { 0.8f, 0.8f }, { -0.8f, 0.8f } };
	static const float diamond[4][2] = { { 0.0f, -1.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }, { -1.0f, 0.0f } };
	/* (pointing down: the Delta glyph points up) */
	static const float triangle[3][2] = { { -0.9f, -0.7f }, { 0.9f, -0.7f }, { 0.0f, 0.9f } };
	float outer[10][2], inner[10][2];
	const float (*shape)[2] = 0;
	float half = 0.5f * (float)size, inset = 0.0f;
	int count = 0, x, y, index;

	if (!pixels || size <= 0 || glyph < 0 || glyph >= NUMBER_OF_DELTA_MARKS)
		return;
	for (y = 0; y < size; y++)
	{
		for (x = 0; x < size; x++)
			pixels[y * stride + x] = 0;
	}
	if (glyph == DELTA_MARK_DELTA)
	{
		int height = size * 7 / 8, width = halo_delta_mark_width(height);

		if (width > size)
			width = size;
		halo_delta_mark_draw(pixels + (size - height) / 2 * stride + (size - width) / 2, width, height, stride);
		return;
	}
	switch (glyph)
	{
	case DELTA_MARK_SQUARE: shape = square; count = 4; inset = 0.58f; break;
	case DELTA_MARK_DIAMOND: shape = diamond; count = 4; inset = 0.48f; break;
	case DELTA_MARK_TRIANGLE: shape = triangle; count = 3; inset = 0.42f; break;
	case DELTA_MARK_STAR: shape = star; count = 10; inset = 0.3f; break;
	case DELTA_MARK_HEX: shape = hex; count = 6; inset = 0.62f; break;
	default: break;
	}
	for (index = 0; index < count; index++)
	{
		outer[index][0] = half + shape[index][0] * half * 0.92f;
		outer[index][1] = half + shape[index][1] * half * 0.92f;
		inner[index][0] = half + shape[index][0] * half * 0.92f * inset;
		inner[index][1] = half + shape[index][1] * half * 0.92f * inset;
	}
	for (y = 0; y < size; y++)
	{
		for (x = 0; x < size; x++)
		{
			int samples = 0, sx, sy;

			for (sy = 0; sy < 4; sy++)
			{
				for (sx = 0; sx < 4; sx++)
				{
					float px = (float)x + (sx + 0.5f) * 0.25f, py = (float)y + (sy + 0.5f) * 0.25f;
					float dx = px - half, dy = py - half, distance = dx * dx + dy * dy;
					float radius = half * 0.92f;

					if (glyph == DELTA_MARK_NONE)
						samples += distance <= radius * radius * 0.25f;
					else if (glyph == DELTA_MARK_CIRCLE)
						samples += distance <= radius * radius && distance >= radius * radius * 0.42f;
					else
						samples += delta_mark_inside((const float (*)[2])outer, count, px, py) &&
							!delta_mark_inside((const float (*)[2])inner, count, px, py);
				}
			}
			pixels[y * stride + x] = (unsigned char)(samples * 255 / 16);
		}
	}
}

#endif
