/*
STEREO_LAYOUT.H

The packed canvas and its eye rectangles, in top-left pixel coordinates.
*/

#ifndef __STEREO_LAYOUT_H
#define __STEREO_LAYOUT_H

#include "rasterizer/stereoscopy.h"

#ifdef HALO_STEREOSCOPY
struct stereo_layout
{
	int width, height;
	int eye[2][4];
};

/* A drawable already shaped for Full stereo supplies the packed size.
   The widest normal eye is 16:9 and the narrowest is 4:3, so a packed
   target is at least 8:3 for SBS or at most 8:9 for TAB. Allow one pixel
   of rounding at those boundaries. */
static void stereo_target_eye_size(int mode, long *width, long *height)
{
	if (mode == _stereoscopy_full_sbs && *width >= 2 && 3LL * *width >= 8LL * *height - 3)
		*width /= 2;
	else if (mode == _stereoscopy_full_tab && *height >= 2 && 9LL * *width <= 8LL * *height + 8)
		*height /= 2;
}

static void stereo_fit(int width, int height, int source_width, int source_height, int rect[4])
{
	rect[2] = width;
	rect[3] = (int)((long long)width * source_height / source_width);
	if (rect[3] > height)
	{
		rect[2] = (int)((long long)height * source_width / source_height);
		rect[3] = height;
	}
	rect[0] = (width - rect[2]) / 2;
	rect[1] = (height - rect[3]) / 2;
}

/* Both renderers map input to the eyes inside the letterboxed picture. */
static void stereo_window_rects(const struct stereo_layout *layout, int x, int y, int width, int height,
	int eyes[2][4])
{
	for (int eye = 0; eye < 2; eye++)
	{
		const int *rect = layout->eye[eye];
		int *out = eyes[eye];

		out[0] = x + (int)((long long)rect[0] * width / layout->width);
		out[1] = y + (int)((long long)rect[1] * height / layout->height);
		out[2] = (int)((long long)rect[2] * width / layout->width);
		out[3] = (int)((long long)rect[3] * height / layout->height);
	}
}

static void stereo_layout_make(struct stereo_layout *layout, int mode, int width, int height,
	int picture_width, int picture_height)
{
	int rect[4];
	int tab = mode == _stereoscopy_half_tab || mode == _stereoscopy_full_tab;
	int eye;

	layout->width = width * (mode == _stereoscopy_full_sbs ? 2 : 1);
	layout->height = height * (mode == _stereoscopy_full_tab ? 2 : 1);
	stereo_fit(width, height, picture_width, picture_height, rect);
	for (eye = 0; eye < 2; eye++)
	{
		int *out = layout->eye[eye];

		out[0] = rect[0];
		out[1] = rect[1];
		out[2] = rect[2];
		out[3] = rect[3];
		if (tab)
		{
			out[1] = out[1] * (layout->height / 2) / height;
			out[3] = out[3] * (layout->height / 2) / height;
			out[1] += eye * (layout->height - layout->height / 2);
		}
		else
		{
			out[0] = out[0] * (layout->width / 2) / width;
			out[2] = out[2] * (layout->width / 2) / width;
			out[0] += eye * (layout->width - layout->width / 2);
		}
	}
}
#endif

#endif
