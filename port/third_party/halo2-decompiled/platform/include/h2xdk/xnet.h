/* h2xdk/xnet.h: Winsock (the Xbox's) and XNet declarations the Halo 2
   decompilation uses. Our own declarations, NOT an XDK header: from the
   public Winsock documentation, the names and call shapes in upstream src/,
   docs/xdk-inventory.csv, and public Xbox networking documentation. Winsock
   functions are renamed to xnet_* (as the Halo CE port does) so they never
   bind to the host C library's BSD socket functions, whose types differ. */
#ifndef H2XDK_XNET_H
#define H2XDK_XNET_H

#include "../win32_base.h"
/* the host C library's fd_set/timeval first, then ours under other names */
#if defined(__linux__)
#include <sys/select.h>
#include <sys/time.h>
#endif
#define fd_set xnet_fd_set
#define timeval xnet_timeval
#define linger xnet_linger
#define sockaddr xnet_sockaddr
#define sockaddr_in xnet_sockaddr_in
#define in_addr xnet_in_addr
#undef FD_SETSIZE
#undef FD_ZERO
#undef FD_SET
#undef FD_ISSET
#undef FD_CLR

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;
typedef UINT_PTR SOCKET;
#define INVALID_SOCKET ((SOCKET)(~0))
#define SOCKET_ERROR (-1)

typedef struct in_addr {
	union {
		struct { u_char s_b1, s_b2, s_b3, s_b4; } S_un_b;
		struct { u_short s_w1, s_w2; } S_un_w;
		u_long S_addr;
	} S_un;
} IN_ADDR, *PIN_ADDR, *LPIN_ADDR;
#define s_addr S_un.S_addr

struct sockaddr { u_short sa_family; char sa_data[14]; };
struct sockaddr_in { short sin_family; u_short sin_port; struct in_addr sin_addr; char sin_zero[8]; };
typedef struct sockaddr SOCKADDR, *PSOCKADDR;
typedef struct sockaddr_in SOCKADDR_IN, *PSOCKADDR_IN;
#ifndef FD_SETSIZE
#define FD_SETSIZE 64
#endif
typedef struct fd_set { u_int fd_count; SOCKET fd_array[FD_SETSIZE]; } fd_set;
struct timeval { long tv_sec; long tv_usec; };
struct linger { u_short l_onoff; u_short l_linger; };
typedef struct WSAData {
	WORD wVersion;
	WORD wHighVersion;
	char szDescription[257];
	char szSystemStatus[129];
	unsigned short iMaxSockets;
	unsigned short iMaxUdpDg;
	char *lpVendorInfo;
} WSADATA, *LPWSADATA;

#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define IPPROTO_VDP 254 /* Xbox voice/data protocol */
#define INADDR_ANY ((u_long)0x00000000)
#define INADDR_BROADCAST ((u_long)0xffffffff)
#define INADDR_NONE 0xffffffff
#define SOL_SOCKET 0xffff
#define SO_DEBUG 0x0001
#define SO_ACCEPTCONN 0x0002
#define SO_REUSEADDR 0x0004
#define SO_KEEPALIVE 0x0008
#define SO_BROADCAST 0x0020
#define SO_LINGER 0x0080
#define SO_SNDBUF 0x1001
#define SO_RCVBUF 0x1002
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006
#define SO_ERROR 0x1007
#define SO_TYPE 0x1008
#define TCP_NODELAY 0x0001
#define FIONBIO 0x8004667EL
#define FIONREAD 0x4004667FL
#define SD_RECEIVE 0
#define SD_SEND 1
#define SD_BOTH 2
#define WSABASEERR 10000
#define WSAEINTR (WSABASEERR + 4)
#define WSAEINVAL (WSABASEERR + 22)
#define WSAEWOULDBLOCK (WSABASEERR + 35)
#define WSAEINPROGRESS (WSABASEERR + 36)
#define WSAEALREADY (WSABASEERR + 37)
#define WSAEMSGSIZE (WSABASEERR + 40)
#define WSAEADDRINUSE (WSABASEERR + 48)
#define WSAENETDOWN (WSABASEERR + 50)
#define WSAENETUNREACH (WSABASEERR + 51)
#define WSAECONNABORTED (WSABASEERR + 53)
#define WSAECONNRESET (WSABASEERR + 54)
#define WSAENOBUFS (WSABASEERR + 55)
#define WSAEISCONN (WSABASEERR + 56)
#define WSAENOTCONN (WSABASEERR + 57)
#define WSAETIMEDOUT (WSABASEERR + 60)
#define WSAECONNREFUSED (WSABASEERR + 61)
#define WSAEHOSTUNREACH (WSABASEERR + 65)
#define FD_ZERO(set) (((fd_set *)(set))->fd_count = 0)

#define socket xnet_socket
#define bind xnet_bind
#define connect xnet_connect
#define listen xnet_listen
#define accept xnet_accept
#define send xnet_send
#define recv xnet_recv
#define sendto xnet_sendto
#define recvfrom xnet_recvfrom
#define shutdown xnet_shutdown
#define closesocket xnet_closesocket
#define select xnet_select
#define setsockopt xnet_setsockopt
#define getsockopt xnet_getsockopt
#define ioctlsocket xnet_ioctlsocket
#define getsockname xnet_getsockname
#define getpeername xnet_getpeername
#define inet_addr xnet_inet_addr
#define htons xnet_htons
#define ntohs xnet_ntohs
#define htonl xnet_htonl
#define ntohl xnet_ntohl
#define __WSAFDIsSet xnet___WSAFDIsSet
SOCKET WINAPI xnet_socket(int family, int type, int protocol);
int WINAPI xnet_bind(SOCKET s, const struct sockaddr *name, int length);
int WINAPI xnet_connect(SOCKET s, const struct sockaddr *name, int length);
int WINAPI xnet_listen(SOCKET s, int backlog);
SOCKET WINAPI xnet_accept(SOCKET s, struct sockaddr *address, int *length);
int WINAPI xnet_send(SOCKET s, const char *buffer, int length, int flags);
int WINAPI xnet_recv(SOCKET s, char *buffer, int length, int flags);
int WINAPI xnet_sendto(SOCKET s, const char *buffer, int length, int flags, const struct sockaddr *to, int to_length);
int WINAPI xnet_recvfrom(SOCKET s, char *buffer, int length, int flags, struct sockaddr *from, int *from_length);
int WINAPI xnet_shutdown(SOCKET s, int how);
int WINAPI xnet_closesocket(SOCKET s);
int WINAPI xnet_select(int nfds, fd_set *read, fd_set *write, fd_set *except, const struct timeval *timeout);
int WINAPI xnet_setsockopt(SOCKET s, int level, int name, const char *value, int length);
int WINAPI xnet_getsockopt(SOCKET s, int level, int name, char *value, int *length);
int WINAPI xnet_ioctlsocket(SOCKET s, long command, u_long *argument);
int WINAPI xnet_getsockname(SOCKET s, struct sockaddr *name, int *length);
int WINAPI xnet_getpeername(SOCKET s, struct sockaddr *name, int *length);
unsigned long WINAPI xnet_inet_addr(const char *text);
u_short WINAPI xnet_htons(u_short value);
u_short WINAPI xnet_ntohs(u_short value);
u_long WINAPI xnet_htonl(u_long value);
u_long WINAPI xnet_ntohl(u_long value);
int WINAPI xnet___WSAFDIsSet(SOCKET s, fd_set *set);
#define FD_ISSET(s, set) xnet___WSAFDIsSet((SOCKET)(s), (fd_set *)(set))
#define FD_SET(s, set) do { fd_set *set_ = (set); if (set_->fd_count < FD_SETSIZE) set_->fd_array[set_->fd_count++] = (s); } while (0)
int WINAPI WSAStartup(WORD version, LPWSADATA data);
int WINAPI WSACleanup(void);
int WINAPI WSAGetLastError(void);
void WINAPI WSASetLastError(int error);

/* ---------- XNet */
typedef struct _XNADDR {
	IN_ADDR ina;
	IN_ADDR inaOnline;
	WORD wPortOnline;
	BYTE abEnet[6];
	BYTE abOnline[20];
} XNADDR, *PXNADDR;
typedef struct _XNKID { BYTE ab[8]; } XNKID, *PXNKID;
typedef struct _XNKEY { BYTE ab[16]; } XNKEY, *PXNKEY;
typedef struct _TSADDR { IN_ADDR ina; IN_ADDR inaOnline; WORD wPortOnline; WORD wReserved; } TSADDR, *PTSADDR;
typedef struct _XNQOSINFO {
	BYTE bFlags;
	BYTE bReserved;
	WORD cProbesXmit;
	WORD cProbesRecv;
	WORD cbData;
	BYTE *pbData;
	WORD wRttMinInMsecs;
	WORD wRttMedInMsecs;
	DWORD dwUpBitsPerSec;
	DWORD dwDnBitsPerSec;
} XNQOSINFO, *PXNQOSINFO;
typedef struct _XNQOS {
	UINT cxnqos;
	UINT cxnqosPending;
	XNQOSINFO axnqosinfo[1];
} XNQOS, *PXNQOS;
typedef struct _XNetStartupParams {
	BYTE cfgSizeOfStruct;
	BYTE cfgFlags;
	BYTE cfgPrivatePoolSizeInPages;
	BYTE cfgEnetReceiveQueueLength;
	BYTE cfgIpFragMaxSimultaneous;
	BYTE cfgIpFragMaxPacketDiv256;
	BYTE cfgSockMaxSockets;
	BYTE cfgSockDefaultRecvBufsizeInK;
	BYTE cfgSockDefaultSendBufsizeInK;
	BYTE cfgKeyRegMax;
	BYTE cfgSecRegMax;
	BYTE cfgQosDataLimitDiv4;
} XNetStartupParams;

#define XNET_STARTUP_BYPASS_SECURITY 0x01
#define XNET_GET_XNADDR_PENDING 0x00000000
#define XNET_GET_XNADDR_NONE 0x00000001
#define XNET_GET_XNADDR_ETHERNET 0x00000002
#define XNET_GET_XNADDR_STATIC 0x00000004
#define XNET_GET_XNADDR_DHCP 0x00000008
#define XNET_GET_XNADDR_PPPOE 0x00000010
#define XNET_GET_XNADDR_GATEWAY 0x00000020
#define XNET_GET_XNADDR_DNS 0x00000040
#define XNET_GET_XNADDR_ONLINE 0x00000080
#define XNET_GET_XNADDR_TROUBLESHOOT 0x00008000
#define XNET_ETHERNET_LINK_ACTIVE 0x01
#define XNET_ETHERNET_LINK_100MBPS 0x02
#define XNET_ETHERNET_LINK_10MBPS 0x04
#define XNET_ETHERNET_LINK_FULL_DUPLEX 0x08
#define XNET_ETHERNET_LINK_HALF_DUPLEX 0x10
#define XNET_XNKID_MASK 0xF0
#define XNET_XNKID_SYSTEM_LINK 0x00
#define XNET_XNKID_ONLINE_PEER 0x80
#define XNET_XNKID_ONLINE_SECURE 0xC0
#define XNET_QOS_LISTEN_ENABLE 0x00000001
#define XNET_QOS_LISTEN_DISABLE 0x00000002
#define XNET_QOS_LISTEN_SET_DATA 0x00000004
#define XNET_QOS_LISTEN_SET_BITSPERSEC 0x00000008
#define XNET_QOS_LISTEN_RELEASE 0x00000010
#define XNET_XNQOSINFO_COMPLETE 0x01
#define XNET_XNQOSINFO_TARGET_CONTACTED 0x02
#define XNET_XNQOSINFO_TARGET_DISABLED 0x04
#define XNET_XNQOSINFO_DATA_RECEIVED 0x08
#define XNET_XNQOSINFO_PARTIAL_COMPLETE 0x10
#define XNET_CONNECT_STATUS_IDLE 0x00000000
#define XNET_CONNECT_STATUS_PENDING 0x00000001
#define XNET_CONNECT_STATUS_CONNECTED 0x00000002
#define XNET_CONNECT_STATUS_LOST 0x00000003

INT WINAPI XNetStartup(const XNetStartupParams *parameters);
INT WINAPI XNetCleanup(void);
INT WINAPI XNetRandom(BYTE *buffer, UINT size);
INT WINAPI XNetCreateKey(XNKID *kid, XNKEY *key);
INT WINAPI XNetRegisterKey(const XNKID *kid, const XNKEY *key);
INT WINAPI XNetUnregisterKey(const XNKID *kid);
INT WINAPI XNetXnAddrToInAddr(const XNADDR *xna, const XNKID *kid, IN_ADDR *ina);
INT WINAPI XNetServerToInAddr(const IN_ADDR ina, DWORD service, IN_ADDR *out);
INT WINAPI XNetTsAddrToInAddr(const TSADDR *tsa, DWORD service, const XNKID *kid, IN_ADDR *ina);
INT WINAPI XNetInAddrToXnAddr(const IN_ADDR ina, XNADDR *xna, XNKID *kid);
INT WINAPI XNetInAddrToServer(const IN_ADDR ina, IN_ADDR *server);
INT WINAPI XNetUnregisterInAddr(const IN_ADDR ina);
INT WINAPI XNetConnect(const IN_ADDR ina);
DWORD WINAPI XNetGetConnectStatus(const IN_ADDR ina);
DWORD WINAPI XNetGetTitleXnAddr(XNADDR *xna);
DWORD WINAPI XNetGetDebugXnAddr(XNADDR *xna);
DWORD WINAPI XNetGetEthernetLinkStatus(void);
INT WINAPI XNetQosListen(const XNKID *kid, const BYTE *data, UINT size, DWORD bits_per_second, DWORD flags);
INT WINAPI XNetQosLookup(UINT count, const XNADDR *addresses[], const XNKID *kids[], const XNKEY *keys[],
	UINT servers, const IN_ADDR *server_addresses, const DWORD *services, UINT probes, DWORD bits_per_second,
	DWORD flags, HANDLE event, XNQOS **qos);
INT WINAPI XNetQosServiceLookup(DWORD flags, HANDLE event, XNQOS **qos);
INT WINAPI XNetQosRelease(XNQOS *qos);
INT WINAPI XNetGetOpt(DWORD option, BYTE *value, DWORD *size);
INT WINAPI XNetSetOpt(DWORD option, const BYTE *value, DWORD size);

#ifdef __cplusplus
}
#endif

#endif
