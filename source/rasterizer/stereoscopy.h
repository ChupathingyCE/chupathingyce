/*
STEREOSCOPY.H

Desktop stereo presentation and render-only eye state.
*/

#ifndef __STEREOSCOPY_H
#define __STEREOSCOPY_H

#ifdef HALO_STEREOSCOPY

enum
{
	_stereoscopy_off,
	_stereoscopy_half_sbs,
	_stereoscopy_full_sbs,
	_stereoscopy_half_tab,
	_stereoscopy_full_tab
};

int halo_stereo_begin(void);
int halo_stereo_available(void);
short halo_stereo_aim_pixels(void);
extern int halo_stereo_eye; /* 0 mono, 1 left, 2 right */
extern float halo_stereo_separation;
extern float halo_stereo_convergence;
extern float halo_stereo_aim_offset;
#endif

#endif
