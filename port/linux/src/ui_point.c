/*
UI_POINT.C

The menus' points and the window's (ui_point.h).
*/

#include "ui_point.h"

#include <math.h>

/* where the picture is drawn in the window's pixels: letterboxed to the
back buffer's shape, in the area it is shown in (all of the window, unless
the view says otherwise) */
static int picture_rectangle(struct ui_point_view const *view, int *left, int *top, int *width, int *height)
{
	int area_left = 0, area_top = 0, area_width = view->pixel_width, area_height = view->pixel_height;

	if (view->window_width <= 0 || view->window_height <= 0 || view->pixel_width <= 0 || view->pixel_height <= 0 ||
		view->target_width <= 0 || view->target_height <= 0 || view->gl_width <= 0 || view->gl_height <= 0)
	{
		return 0;
	}
	if (view->area_width > 0 && view->area_height > 0)
	{
		area_left = view->area_left;
		area_top = view->area_top;
		area_width = view->area_width;
		area_height = view->area_height;
	}
	*width = area_width;
	*height = (int)((long)area_width * view->gl_height / view->gl_width);
	if (*height > area_height)
	{
		*height = area_height;
		*width = (int)((long)area_height * view->gl_width / view->gl_height);
	}
	*left = area_left + (area_width - *width) / 2;
	*top = area_top + (area_height - *height) / 2;
	return 1;
}

int ui_point_from_window(struct ui_point_view const *view, float window_x, float window_y, short *x, short *y)
{
	int left, top, width, height;
	float screen_x, screen_y;

	*x = *y = -1;
	if (!picture_rectangle(view, &left, &top, &width, &height))
		return 0;
#ifdef HALO_STEREOSCOPY
	if (view->stereo_eyes[0][2] > 0 && view->stereo_eyes[0][3] > 0)
	{
		float pixel_x = window_x * view->pixel_width / view->window_width;
		float pixel_y = window_y * view->pixel_height / view->window_height;
		int eye;

		for (eye = 0; eye < 2; eye++)
		{
			const int *rect = view->stereo_eyes[eye];

			if (pixel_x >= rect[0] && pixel_y >= rect[1] &&
				pixel_x < rect[0] + rect[2] && pixel_y < rect[1] + rect[3])
				break;
		}
		if (eye == 2)
			return 0;
		left = view->stereo_eyes[eye][0];
		top = view->stereo_eyes[eye][1];
		width = view->stereo_eyes[eye][2];
		height = view->stereo_eyes[eye][3];
	}
#endif
	screen_x = (window_x * view->pixel_width / view->window_width - left) * (float)view->target_width / (float)width;
	screen_y = (window_y * view->pixel_height / view->window_height - top) * (float)view->target_height / (float)height;
	*x = (short)floorf(screen_x - (float)(view->screen_width - 640) / 2.0f);
	*y = (short)floorf(screen_y);
	return 1;
}

int ui_point_to_window(struct ui_point_view const *view, short x, short y, float *window_x, float *window_y)
{
	int left, top, width, height;
	float screen_x, screen_y;

	if (!picture_rectangle(view, &left, &top, &width, &height))
		return 0;
#ifdef HALO_STEREOSCOPY
	if (view->stereo_eyes[0][2] > 0 && view->stereo_eyes[0][3] > 0)
	{
		left = view->stereo_eyes[0][0];
		top = view->stereo_eyes[0][1];
		width = view->stereo_eyes[0][2];
		height = view->stereo_eyes[0][3];
	}
#endif
	screen_x = (float)x + 0.5f + (float)(view->screen_width - 640) / 2.0f;
	screen_y = (float)y + 0.5f;
	*window_x = (screen_x * (float)width / (float)view->target_width + left) * view->window_width / view->pixel_width;
	*window_y = (screen_y * (float)height / (float)view->target_height + top) * view->window_height / view->pixel_height;
	return 1;
}

int ui_point_prompt_part(struct ui_point_prompt const *prompt, short margin, short x, short y)
{
	if (prompt->right <= prompt->left ||
		y < prompt->top - margin || y >= prompt->bottom + margin ||
		x < prompt->left - margin || x >= prompt->right + margin)
	{
		return -1;
	}
	/* (a prompt of one part is all its first, its margin included) */
	return x < prompt->split || prompt->split >= prompt->right ? 0 : 1;
}
