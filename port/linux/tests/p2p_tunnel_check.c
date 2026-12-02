/*
P2P_TUNNEL_CHECK.C

Checks of the tunnel (port/linux/src/p2p.c) on the fuzz harness's stand-in
sockets (p2p_tunnel_fuzz.c, included whole): tools/test_host_fuzz.py
builds it without libFuzzer and runs it. It prints PASS, or what failed
(and exits 1).
*/

#include "p2p_tunnel_fuzz.c"

#include <stdio.h>

static int failures;

static void check(int passed, const char *what)
{
	if (!passed)
	{
		printf("FAIL: %s\n", what);
		failures++;
	}
}

static void queue_errors(const int *errors, int count)
{
	memcpy(queued_errors, errors, (size_t)count * sizeof(*errors));
	queued_error_count = count;
	queued_error_next = 0;
	reads = 0;
}

/* a datagram too big for the buffer, or Windows' word that one found no
one, leaves the ones behind it to be read in the same pass; would-block
ends the pass, and a flood of bad ones ends at the pass's bound */
static void check_reads_pass_bad_datagrams(void)
{
	static const int bad[] = { WSAEMSGSIZE, WSAECONNRESET, WSAEMSGSIZE };
	static int flood[300];
	int index;

	set_up(1);
	queue_errors(bad, 3);
	tunnel_readable();
	check(reads == 4, "the tunnel reads past an oversized datagram until it would block");
	queue_errors(bad, 3);
	proxy_readable(&p2p.proxies[0]);
	check(reads == 4, "a stand-in reads past an oversized datagram until it would block");
	for (index = 0; index < 300; index++)
		flood[index] = WSAEMSGSIZE;
	queue_errors(flood, 300);
	tunnel_readable();
	check(reads == 256, "the tunnel's reads stay bounded in a flood of oversized datagrams");
	flood[0] = 10038; /* WSAENOTSOCK */
	queue_errors(flood, 1);
	tunnel_readable();
	check(reads == 1, "another error ends the tunnel's reads");
	queue_errors(flood, 0);
}

int main(void)
{
	check_reads_pass_bad_datagrams();
	if (failures)
		return 1;
	printf("PASS\n");
	return 0;
}
