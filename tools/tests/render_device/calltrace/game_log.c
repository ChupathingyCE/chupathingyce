/*
GAME_LOG.C

Logging stand-ins for the game functions every moved file calls (errors,
asserts, memory), for the call trace (tools/test_render_device_calltrace.py).
A file's own (its helpers in rasterizer_xbox.c, bitmaps.c) are its driver's.
*/

#include "cseries.h"
#include "cseries/errors.h"
#include "rasterizer/rasterizer.h"

void trace(char const *format, ...);
long d3d8_log_place(void const *pointer);

struct rasterizer_globals_definition rasterizer_globals;

void error(short priority, char const *format, ...)
{
	trace("error %d %s\n", priority, format);
}

void rasterizer_error(long error_result, char const *format, ...)
{
	trace("rasterizer_error %ld %s\n", error_result, format);
}

void display_assert(char *information, char *file, long line, boolean fatal)
{
	trace("assert %s %ld %d\n", information ? information : "", line, fatal);
	(void)file;
}

#ifdef HALO_RELEASE
/* (a release build's asserts) */
void release_assert_failed(char const *information, char const *file, long line, boolean fatal)
{
	trace("assert %s %ld %d\n", information ? information : "", line, fatal);
	(void)file;
}
#endif

void system_exit(long code)
{
	trace("system_exit %ld\n", code);
}

/* (where the copy went: a place in d3d8_log.c's block, or the lock memory's) */
void *csmemcpy(void *destination, void const *source, unsigned long size)
{
	unsigned char *to = destination;
	unsigned char const *from = source;
	unsigned long index;

	trace("csmemcpy %ld %lu", d3d8_log_place(destination), size);
	for (index = 0; index < size && index < 16; index++)
		trace(" %02x", from[index]);
	trace("\n");
	for (index = 0; index < size; index++)
		to[index] = from[index];
	return destination;
}

void *csmemset(void *destination, long value, unsigned long size)
{
	unsigned char *to = destination;

	while (size--)
		*to++ = (unsigned char)value;
	return destination;
}
