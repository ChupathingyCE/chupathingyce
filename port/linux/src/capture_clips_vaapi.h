/*
CAPTURE_CLIPS_VAAPI.H

Clips' H.264 on Linux (capture_clips_vaapi.c): the GPU's encoder through
VAAPI, with libva loaded at run time. Only where FFmpeg is built with VAAPI
(HALO_CLIPS_VAAPI, the Linux builds: tools/linux_build.py).
*/

#ifndef __CAPTURE_CLIPS_VAAPI_H
#define __CAPTURE_CLIPS_VAAPI_H

#ifdef HALO_CLIPS_VAAPI

struct AVBufferRef;
struct AVCodecContext;
struct AVFrame;

/* what clips_vaapi_find found */
enum
{
	/* a device whose driver encodes H.264 */
	_clips_vaapi_found,
	/* no libva.so.2 and libva-drm.so.2 */
	_clips_vaapi_no_libva,
	/* libva, but no device that encodes H.264 */
	_clips_vaapi_no_encoder,
};

/* the first of paths (NULL ended; NULL: /dev/dri/renderD128 to 135) whose
VAAPI driver has an H.264 encoder: a reference to its device (NULL if none),
its path in name, and why not in *result */
struct AVBufferRef *clips_vaapi_find(const char *const *paths, char *name, int name_size, int *result);
/* the clips' device: clips_vaapi_find's of the render nodes, found once
(any thread: the first call opens the drivers, which can take a moment);
NULL when clips are not on this system */
struct AVBufferRef *clips_vaapi_device(void);
/* the clips' device's path and why there is none, for the log */
const char *clips_vaapi_device_name(void);
int clips_vaapi_result(void);

/* an h264_vaapi encoder's context before avcodec_open2, its size set: its
frames on device, made from NV12 (0 if they could not be) */
int clips_vaapi_prepare(struct AVCodecContext *context, struct AVBufferRef *device);
/* an NV12 picture (pts set) to that encoder, through a frame on the GPU:
avcodec_send_frame's result */
int clips_vaapi_send(struct AVCodecContext *context, const struct AVFrame *picture);

#endif

#endif
