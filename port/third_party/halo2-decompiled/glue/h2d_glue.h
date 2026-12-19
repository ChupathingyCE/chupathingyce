/* h2d_glue.h: Project Ark's glue between Halo 2 mode (port/linux/game/halo2/h2d_api.h)
   and the vendored decompilation units. Compiled with the decompilation's flags. Not
   upstream code.

   Every API call runs inside H2D_CALL: the decompilation's world pointers it uses are
   pointed at a scratch world for the call and put back after, and a trap reached
   (glue/h2d_traps.S: a function the vendored units do not have) jumps back here, the
   call answering H2D_TRAPPED. */

#ifndef H2D_GLUE_H
#define H2D_GLUE_H

#include <setjmp.h>
#include <string.h>

#ifndef HALO_H2_DECOMP
#define HALO_H2_DECOMP 1
#endif
extern "C" {
#include "h2d_api.h"
}

/* (glue/h2d_api.cpp) */
extern jmp_buf *h2d_trap_return;
extern bool h2d_attached;
extern long h2d_instance_count;
extern struct h2d_tag_instance const *h2d_instances;

/* a tag's data in the window, if index (a tag index or salted handle) names one
   of the window's tags and its group is group_tag (0: any) */
unsigned char *h2d_tag_data(long index, unsigned long group_tag);

/* the scratch world: object 0 (g_4e0300's datum 0) and actor 0 (g_4f55f0's), zeroed,
   at least size bytes (the caller's type), and the game time globals (g_510c54) */
void *h2d_scratch_object(unsigned long size);
void *h2d_scratch_actor(unsigned long size);
void h2d_scratch_time(short ticks_per_second);
/* the decompilation's world pointers saved / put back (round every call) */
void h2d_world_save(void);
void h2d_world_restore(void);

#define H2D_CALL(body) \
	do \
	{ \
		jmp_buf h2d_buffer_; \
		jmp_buf *h2d_outer_ = h2d_trap_return; \
		if (!h2d_attached) \
			return H2D_NOT_ATTACHED; \
		h2d_world_save(); \
		if (setjmp(h2d_buffer_)) \
		{ \
			h2d_trap_return = h2d_outer_; \
			h2d_world_restore(); \
			return H2D_TRAPPED; \
		} \
		h2d_trap_return = &h2d_buffer_; \
		body \
		h2d_trap_return = h2d_outer_; \
		h2d_world_restore(); \
	} while (0)

#endif
