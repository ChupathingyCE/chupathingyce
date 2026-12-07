/*
WIN32_UPNP.C

Internet play's UPnP on Windows: port/linux/src/posix_upnp.c, compiled here
with the Windows SDK (miniupnpc, port/third_party/miniupnpc, talks to
Winsock), in place of the Linux build's host ABI.
*/

#ifdef HALO_XBOX_UWP
#include "posix.h"
#include <stdio.h>

int posix_upnp_forward_udp(unsigned short port, unsigned short preferred_port, posix_ulong *external_address,
	unsigned short *external_port, char *error, int error_size)
{
	(void)port; (void)preferred_port; (void)external_address; (void)external_port;
	if (error && error_size > 0)
		snprintf(error, (size_t)error_size, "UPnP unavailable on Xbox UWP");
	return 0;
}

void posix_upnp_stop_forwarding_udp(unsigned short external_port)
{
	(void)external_port;
}
#else
#include "posix_upnp.c"
#endif
