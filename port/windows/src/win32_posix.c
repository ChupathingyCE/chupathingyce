/*
WIN32_POSIX.C

The POSIX calls the platform layer shared with Linux makes, implemented with
Windows (the headers are in port/windows/include/posix): threads, mutexes and
condition variables, clocks and sleeping, sysconf, and the memory mapping the
Xbox memory window uses. Also the process start-up the Windows build needs.
*/

#include <windows.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef HALO_XBOX_UWP
#include <timeapi.h>
#endif

#include "pthread.h"
#include "sched.h"
#include "sys/mman.h"
#include "time.h"
#include "unistd.h"

/* ---------- start-up */

void *win32_system_library(const char *name)
{
#ifdef HALO_XBOX_UWP
	wchar_t wide[MAX_PATH];
	if (!name || !MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, MAX_PATH))
		return NULL;
	return (void *)LoadPackagedLibrary(wide, 0);
#else
	wchar_t path[MAX_PATH];
	UINT length = GetSystemDirectoryW(path, MAX_PATH);

	/* (System32's full path, which every Windows takes: the
	LOAD_LIBRARY_SEARCH flags need KB2533623 on Windows 7) */
	if (!length || length + 2 >= MAX_PATH)
		return NULL;
	path[length++] = L'\\';
	if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, path + length, (int)(MAX_PATH - length)))
		return NULL;
	return (void *)LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
#endif
}

void *win32_library_symbol(void *module, const char *name)
{
	return module && name ? (void *)GetProcAddress((HMODULE)module, name) : NULL;
}

void win32_library_identity(void *module, char *text, unsigned long size)
{
#ifdef HALO_XBOX_UWP
	(void)module;
	if (text && size)
		snprintf(text, size, "uwp-xb1 native");
	return;
#else
	typedef const char *(__cdecl *wine_version)(void);
	wchar_t path[MAX_PATH];
	DWORD handle = 0, length;
	unsigned major = 0, minor = 0, build = 0, revision = 0;
	wine_version wine = (wine_version)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version");

	if (GetModuleFileNameW((HMODULE)module, path, MAX_PATH) &&
		(length = GetFileVersionInfoSizeW(path, &handle)) != 0)
	{
		void *data = malloc(length);
		VS_FIXEDFILEINFO *info;
		UINT info_length;

		if (data && GetFileVersionInfoW(path, 0, length, data) &&
			VerQueryValueW(data, L"\\", (void **)&info, &info_length) && info_length >= sizeof(*info))
		{
			major = HIWORD(info->dwFileVersionMS);
			minor = LOWORD(info->dwFileVersionMS);
			build = HIWORD(info->dwFileVersionLS);
			revision = LOWORD(info->dwFileVersionLS);
		}
		free(data);
	}
	/* (Wine's own DLLs carry Windows-like versions: which one it is too) */
	snprintf(text, size, "%u.%u.%u.%u %s%s", major, minor, build, revision, wine ? "wine " : "native",
		wine ? wine() : "");
#endif
}

/* laptops with a second, faster GPU (NVIDIA Optimus, AMD switchable
graphics) run a program on the integrated one unless it exports these */
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;

/* win32_crash.c's: whether this process is a crash reporter, which leaves
halo.log to the game it reports */
int crash_reporter_process(void);
/* xbox_files.c's: the logs folder, before the game knows its data root */
int platform_logs_folder_early(char *path, unsigned long size);

/* Windows 11 throttles a process whose windows are minimized or behind
others: EcoQoS (a slower, more efficient core and clock) and its timer
resolution requests ignored, so the 1 ms of timeBeginPeriod (below) turns
back into 15.6 ms. The game keeps simulating and sending in the background
(a network game, a host, a player alt-tabbed out), so it opts out of both,
for a little power. SetProcessInformation's ProcessPowerThrottling is from
Windows 10 1709 and its IGNORE_TIMER_RESOLUTION from Windows 11: an older
Windows refuses the flag (asked again without it) or has no such call (the
game runs on as before). Based on work by goatbutt and the OpenH1 team. */
#define POWER_THROTTLING_INFORMATION_CLASS 4 /* ProcessPowerThrottling */
#define POWER_THROTTLING_VERSION 1
#define POWER_THROTTLING_EXECUTION_SPEED 0x1
#define POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4

struct power_throttling_state
{
	ULONG version;
	ULONG control_mask;
	ULONG state_mask;
};

static void power_throttling_opt_out(void)
{
#ifdef HALO_XBOX_UWP
	return;
#else
	typedef BOOL (WINAPI *set_information_function)(HANDLE, int, void *, DWORD);
	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	set_information_function set_information = kernel ?
		(set_information_function)(void *)GetProcAddress(kernel, "SetProcessInformation") : NULL;
	struct power_throttling_state state;
	DWORD error;

	if (!set_information)
	{
		fprintf(stderr, "power throttling: left to Windows (no SetProcessInformation)\n");
		return;
	}
	/* (a set control bit with its state bit clear: that throttling off) */
	memset(&state, 0, sizeof(state));
	state.version = POWER_THROTTLING_VERSION;
	state.control_mask = POWER_THROTTLING_EXECUTION_SPEED | POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
	if (set_information(GetCurrentProcess(), POWER_THROTTLING_INFORMATION_CLASS, &state, sizeof(state)))
	{
		fprintf(stderr, "power throttling: off (full speed and the 1 ms timer kept in the background)\n");
		return;
	}
	error = GetLastError();
	state.control_mask = POWER_THROTTLING_EXECUTION_SPEED;
	if (set_information(GetCurrentProcess(), POWER_THROTTLING_INFORMATION_CLASS, &state, sizeof(state)))
	{
		fprintf(stderr, "power throttling: off; this Windows keeps the timer's own (error %lu)\n",
			(unsigned long)error);
		return;
	}
	fprintf(stderr, "power throttling: left to Windows (error %lu)\n", (unsigned long)GetLastError());
#endif
}

__attribute__((constructor))
static void windows_startup(void)
{
	/* files are binary unless opened otherwise, as on the Xbox (the C
	runtime's default text mode would translate line ends) */
	_set_fmode(_O_BINARY);
	/* DLLs the game loads by name come from its own folder and System32,
	never the working directory or PATH, where a planted one could stand in
	(a game started from a downloads folder). The DLLs it links (SDL3.dll)
	are loaded before this runs, from its folder as before. (Looked up, not
	imported: Windows 7 without KB2533623 has no such call, and an import
	of one would keep the game from starting there) */
#ifndef HALO_XBOX_UWP
	{
		typedef BOOL (WINAPI *set_directories_proc)(DWORD flags);
		set_directories_proc set_directories = (set_directories_proc)(void *)GetProcAddress(
			GetModuleHandleW(L"kernel32.dll"), "SetDefaultDllDirectories");

		if (set_directories)
			set_directories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	}
	/* Sleep() waits in 1 ms steps rather than the default 15.6 ms: the
	game's frame pacing sleeps for short intervals */
	timeBeginPeriod(1);
	/* a release build has no console (/SUBSYSTEM:WINDOWS), so the platform
	layer's log (platform_log's stderr: invite links, the data root, crash
	reports) goes to halo.log in the logs folder (beside maps\, or
	paths.logs), unless stderr already goes somewhere (a pipe or a file the
	game was started with). (Before 0.8.0 it was next to halo.exe; one there
	is left as it was.) */
	if (_fileno(stderr) < 0 && !crash_reporter_process())
	{
		char path[MAX_PATH];

		if (platform_logs_folder_early(path, sizeof(path)) && strlen(path) + sizeof("/halo.log") <= sizeof(path))
		{
			strcat(path, "/halo.log");
			if (freopen(path, "w", stderr))
				setvbuf(stderr, NULL, _IONBF, 0);
		}
	}
	/* (after the log is open, so its line lands in halo.log) */
	power_throttling_opt_out();
#endif
}

#ifdef HALO_64BIT
/* ---------- backtraces */

/* Unwinds context, a frame at a time, with the unwind information every x64
function has (its frame pointer, when it keeps one, points partway into its
frame: there is no chain to follow); the return addresses, at most count,
go to frames. Also the crash reports' (win32_memory_watch.c). */
int win32_unwind(CONTEXT *context, void **frames, int count)
{
#ifdef HALO_XBOX_UWP
	(void)context; (void)frames; (void)count;
	return 0;
#else
	int captured = 0;

	while (captured < count)
	{
		DWORD64 image_base, establisher_frame;
		void *handler_data;
		RUNTIME_FUNCTION *function = RtlLookupFunctionEntry(context->Rip, &image_base, NULL);

		if (function)
		{
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, context->Rip, function, context, &handler_data,
				&establisher_frame, NULL);
		}
		else
		{
#ifdef HALO_XBOX_UWP
			break;
#else
			/* a leaf function: the return address is on top of the stack */
			if (IsBadReadPtr((const void *)context->Rsp, sizeof(DWORD64)))
				break;
#endif
			context->Rip = *(const DWORD64 *)context->Rsp;
			context->Rsp += sizeof(DWORD64);
		}
		if (!context->Rip)
			break;
		frames[captured++] = (void *)context->Rip;
	}
	return captured;
#endif
}

/* <execinfo.h>'s, for the 64-bit game's stack dumps
(source/cseries/stack_walk_windows.c, interface/hud_draw.c's
get_return_eip): the return addresses of the calls that led here, the one
into the caller first */
__attribute__((noinline)) int backtrace(void **frames, int count)
{
#ifdef HALO_XBOX_UWP
	(void)frames; (void)count;
	return 0;
#else
	CONTEXT context;

	/* (a place in this function: the first frame unwound is its own) */
	RtlCaptureContext(&context);
	return win32_unwind(&context, frames, count);
#endif
}
#endif

static int errno_from_windows_error(DWORD error)
{
	switch (error)
	{
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
	case ERROR_INVALID_DRIVE:
		return ENOENT;
	case ERROR_ACCESS_DENIED:
	case ERROR_SHARING_VIOLATION:
	case ERROR_LOCK_VIOLATION:
		return EACCES;
	case ERROR_ALREADY_EXISTS:
	case ERROR_FILE_EXISTS:
		return EEXIST;
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:
	case ERROR_COMMITMENT_LIMIT:
		return ENOMEM;
	case ERROR_INVALID_ADDRESS:
	case ERROR_INVALID_PARAMETER:
		return EINVAL;
	default:
		return EIO;
	}
}

/* ---------- threads */

struct thread_start
{
	void *(*start)(void *);
	void *argument;
};

static DWORD WINAPI thread_main(LPVOID parameter)
{
	struct thread_start start = *(struct thread_start *)parameter;

	free(parameter);
	start.start(start.argument);
	return 0;
}

#ifdef HALO_XBOX_UWP
#define UWP_THREAD_SLOTS 128
static struct { DWORD id; HANDLE handle; } uwp_threads[UWP_THREAD_SLOTS];
static SRWLOCK uwp_threads_lock = SRWLOCK_INIT;

static void uwp_thread_store(DWORD id, HANDLE handle)
{
	int i;
	AcquireSRWLockExclusive(&uwp_threads_lock);
	for (i = 0; i < UWP_THREAD_SLOTS; i++)
	{
		if (!uwp_threads[i].handle)
		{
			uwp_threads[i].id = id;
			uwp_threads[i].handle = handle;
			ReleaseSRWLockExclusive(&uwp_threads_lock);
			return;
		}
	}
	ReleaseSRWLockExclusive(&uwp_threads_lock);
	CloseHandle(handle);
}

static HANDLE uwp_thread_take(DWORD id)
{
	int i;
	HANDLE h = NULL;
	AcquireSRWLockExclusive(&uwp_threads_lock);
	for (i = 0; i < UWP_THREAD_SLOTS; i++)
	{
		if (uwp_threads[i].handle && uwp_threads[i].id == id)
		{
			h = uwp_threads[i].handle;
			uwp_threads[i].handle = NULL;
			uwp_threads[i].id = 0;
			break;
		}
	}
	ReleaseSRWLockExclusive(&uwp_threads_lock);
	return h;
}
#endif

int pthread_create(pthread_t *thread, const pthread_attr_t *attributes, void *(*start)(void *), void *argument)
{
	struct thread_start *parameter = malloc(sizeof(*parameter));
	DWORD identifier;
	HANDLE handle;

	if (!parameter)
		return EAGAIN;
	parameter->start = start;
	parameter->argument = argument;
	handle = CreateThread(NULL, attributes ? attributes->stack_size : 0, thread_main, parameter,
		STACK_SIZE_PARAM_IS_A_RESERVATION, &identifier);
	if (!handle)
	{
		free(parameter);
		return EAGAIN;
	}
#ifdef HALO_XBOX_UWP
	if (attributes && attributes->detached)
		CloseHandle(handle);
	else
		uwp_thread_store(identifier, handle);
#else
	/* nothing joins threads: the handle is not needed */
	CloseHandle(handle);
#endif
	*thread = identifier;
	return 0;
}

int pthread_detach(pthread_t thread)
{
#ifdef HALO_XBOX_UWP
	HANDLE handle = uwp_thread_take((DWORD)thread);
	if (handle)
		CloseHandle(handle);
#else
	(void)thread;
#endif
	return 0;
}

/* (the thread by its identifier: one that has ended already is not there
to open, and is joined) */
int pthread_join(pthread_t thread, void **value)
{
#ifdef HALO_XBOX_UWP
	HANDLE handle = uwp_thread_take((DWORD)thread);
#else
	HANDLE handle = OpenThread(SYNCHRONIZE, FALSE, (DWORD)thread);
#endif

	if (value)
		*value = NULL;
	if (!handle)
		return 0;
#ifdef HALO_XBOX_UWP
	WaitForSingleObjectEx(handle, INFINITE, FALSE);
#else
	WaitForSingleObject(handle, INFINITE);
#endif
	CloseHandle(handle);
	return 0;
}

pthread_t pthread_self(void)
{
	return GetCurrentThreadId();
}

int pthread_equal(pthread_t thread1, pthread_t thread2)
{
	return thread1 == thread2;
}

_Static_assert(sizeof(INIT_ONCE) == sizeof(void *), "pthread_once_t holds an INIT_ONCE");

static BOOL CALLBACK once_routine(PINIT_ONCE once, PVOID routine, PVOID *context)
{
	(void)once;
	(void)context;
	((void (*)(void))routine)();
	return TRUE;
}

int pthread_once(pthread_once_t *once, void (*routine)(void))
{
	return InitOnceExecuteOnce((PINIT_ONCE)&once->once, once_routine, (PVOID)routine, NULL) ? 0 : -1;
}

int pthread_attr_init(pthread_attr_t *attributes)
{
	attributes->stack_size = 0;
	attributes->detached = 0;
	return 0;
}

int pthread_attr_destroy(pthread_attr_t *attributes)
{
	(void)attributes;
	return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *attributes, int state)
{
	attributes->detached = state;
	return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *attributes, size_t size)
{
	attributes->stack_size = size;
	return 0;
}

/* ---------- mutexes */

int pthread_mutexattr_init(pthread_mutexattr_t *attributes)
{
	attributes->type = PTHREAD_MUTEX_DEFAULT;
	return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *attributes)
{
	(void)attributes;
	return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *attributes, int type)
{
	attributes->type = type;
	return 0;
}

/* the critical section behind a mutex, created on first use so that
PTHREAD_MUTEX_INITIALIZER can be a constant */
static CRITICAL_SECTION *mutex_section(pthread_mutex_t *mutex)
{
	CRITICAL_SECTION *section = mutex->section;

	if (!section)
	{
		CRITICAL_SECTION *created = malloc(sizeof(*created));

		if (!created)
			abort();
#ifdef HALO_XBOX_UWP
		InitializeCriticalSectionEx(created, 0, 0);
#else
		InitializeCriticalSection(created);
#endif
		section = InterlockedCompareExchangePointer(&mutex->section, created, NULL);
		if (section)
		{
			DeleteCriticalSection(created);
			free(created);
		}
		else
		{
			section = created;
		}
	}
	return section;
}

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attributes)
{
	(void)attributes;
	mutex->section = NULL;
	mutex_section(mutex);
	return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex)
{
	CRITICAL_SECTION *section = mutex->section;

	if (section)
	{
		DeleteCriticalSection(section);
		free(section);
		mutex->section = NULL;
	}
	return 0;
}

int pthread_mutex_lock(pthread_mutex_t *mutex)
{
	EnterCriticalSection(mutex_section(mutex));
	return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *mutex)
{
	return TryEnterCriticalSection(mutex_section(mutex)) ? 0 : EBUSY;
}

int pthread_mutex_unlock(pthread_mutex_t *mutex)
{
	LeaveCriticalSection(mutex_section(mutex));
	return 0;
}

/* ---------- condition variables */

_Static_assert(sizeof(CONDITION_VARIABLE) == sizeof(void *), "pthread_cond_t holds a CONDITION_VARIABLE");

int pthread_cond_init(pthread_cond_t *condition, const pthread_condattr_t *attributes)
{
	(void)attributes;
	InitializeConditionVariable((PCONDITION_VARIABLE)&condition->variable);
	return 0;
}

int pthread_cond_destroy(pthread_cond_t *condition)
{
	(void)condition;
	return 0;
}

int pthread_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{
	SleepConditionVariableCS((PCONDITION_VARIABLE)&condition->variable, mutex_section(mutex), INFINITE);
	return 0;
}

int pthread_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex, const struct timespec *deadline)
{
	struct timespec now;
	long long milliseconds;

	clock_gettime(CLOCK_REALTIME, &now);
	milliseconds = ((long long)deadline->tv_sec - now.tv_sec) * 1000 + (deadline->tv_nsec - now.tv_nsec) / 1000000;
	if (milliseconds < 0)
		milliseconds = 0;
	if (!SleepConditionVariableCS((PCONDITION_VARIABLE)&condition->variable, mutex_section(mutex),
		milliseconds >= INFINITE ? INFINITE - 1 : (DWORD)milliseconds))
	{
		return GetLastError() == ERROR_TIMEOUT ? ETIMEDOUT : EINVAL;
	}
	return 0;
}

int pthread_cond_signal(pthread_cond_t *condition)
{
	WakeConditionVariable((PCONDITION_VARIABLE)&condition->variable);
	return 0;
}

int pthread_cond_broadcast(pthread_cond_t *condition)
{
	WakeAllConditionVariable((PCONDITION_VARIABLE)&condition->variable);
	return 0;
}

/* ---------- time */

typedef VOID (WINAPI *system_time_proc)(LPFILETIME);

/* the wall clock: GetSystemTimePreciseAsFileTime where Windows has it
(Windows 8 and later), else GetSystemTimeAsFileTime. Importing the precise
one directly would keep the game from starting on Windows 7. Threads that
race here store the same pointer. */
static void system_time(FILETIME *now)
{
#ifdef HALO_XBOX_UWP
	GetSystemTimePreciseAsFileTime(now);
	return;
#else
	static system_time_proc volatile proc;
	system_time_proc get_time = proc;

	if (!get_time)
	{
		get_time = (system_time_proc)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
			"GetSystemTimePreciseAsFileTime");
		if (!get_time)
			get_time = GetSystemTimeAsFileTime;
		proc = get_time;
	}
	get_time(now);
#endif
}

int clock_gettime(clockid_t clock, struct timespec *time)
{
	if (clock == CLOCK_MONOTONIC)
	{
		static LARGE_INTEGER frequency;
		LARGE_INTEGER counter;

		if (!frequency.QuadPart)
			QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&counter);
		time->tv_sec = (time_t)(counter.QuadPart / frequency.QuadPart);
		time->tv_nsec = (long)((counter.QuadPart % frequency.QuadPart) * 1000000000LL / frequency.QuadPart);
	}
	else
	{
		/* 100 ns intervals since 1601 */
		FILETIME now;
		unsigned long long intervals;

		system_time(&now);
		intervals = ((unsigned long long)now.dwHighDateTime << 32) | now.dwLowDateTime;
		intervals -= 116444736000000000ULL;
		time->tv_sec = (time_t)(intervals / 10000000ULL);
		time->tv_nsec = (long)(intervals % 10000000ULL) * 100;
	}
	return 0;
}

int nanosleep(const struct timespec *duration, struct timespec *remaining)
{
	long long milliseconds = (long long)duration->tv_sec * 1000 + (duration->tv_nsec + 999999) / 1000000;

	Sleep(milliseconds > 0x7fffffff ? 0x7fffffff : (DWORD)milliseconds);
	if (remaining)
	{
		remaining->tv_sec = 0;
		remaining->tv_nsec = 0;
	}
	return 0;
}

int clock_nanosleep(clockid_t clock, int flags, const struct timespec *time, struct timespec *remaining)
{
	struct timespec now;
	long long nanoseconds;

	if (!(flags & TIMER_ABSTIME))
		return nanosleep(time, remaining);
	/* sleep until about a millisecond before the deadline (Sleep rounds
	up to the timer period), then yield until it passes */
	for (;;)
	{
		clock_gettime(clock, &now);
		nanoseconds = ((long long)time->tv_sec - now.tv_sec) * 1000000000LL + (time->tv_nsec - now.tv_nsec);
		if (nanoseconds <= 0)
			return 0;
		if (nanoseconds > 2000000)
			Sleep((DWORD)(nanoseconds / 1000000 - 1));
		else
			SwitchToThread();
	}
}

int sched_yield(void)
{
	SwitchToThread();
	return 0;
}

#ifdef HALO_XBOX_UWP
unsigned long long uwp_xb1_memory_limit_bytes(void);
#endif

long sysconf(int name)
{
	SYSTEM_INFO system;
#ifndef HALO_XBOX_UWP
	MEMORYSTATUSEX memory;
	GetSystemInfo(&system);
#else
	GetNativeSystemInfo(&system);
#endif
	switch (name)
	{
	case _SC_PAGESIZE:
		return (long)system.dwPageSize;
	case _SC_NPROCESSORS_ONLN:
		return (long)system.dwNumberOfProcessors;
	case _SC_PHYS_PAGES:
	case _SC_AVPHYS_PAGES:
#ifdef HALO_XBOX_UWP
		return (long)(uwp_xb1_memory_limit_bytes() / (system.dwPageSize ? system.dwPageSize : 4096));
#else
		memory.dwLength = sizeof(memory);
		if (!GlobalMemoryStatusEx(&memory))
			return -1;
		return (long)((name == _SC_PHYS_PAGES ? memory.ullTotalPhys : memory.ullAvailPhys) / system.dwPageSize);
#endif
	default:
		errno = EINVAL;
		return -1;
	}
}

/* ---------- files */

static ssize_t positioned_transfer(int descriptor, void *buffer, size_t count, off_t offset, BOOL write)
{
	HANDLE handle = (HANDLE)_get_osfhandle(descriptor);
	OVERLAPPED overlapped;
	DWORD transferred = 0;
	BOOL result;

	if (handle == INVALID_HANDLE_VALUE)
	{
		errno = EBADF;
		return -1;
	}
	memset(&overlapped, 0, sizeof(overlapped));
	overlapped.Offset = (DWORD)offset;
	overlapped.OffsetHigh = (DWORD)((unsigned long long)offset >> 32);
	result = write ?
		WriteFile(handle, buffer, (DWORD)count, &transferred, &overlapped) :
		ReadFile(handle, buffer, (DWORD)count, &transferred, &overlapped);
	if (!result)
	{
		if (!write && GetLastError() == ERROR_HANDLE_EOF)
			return 0;
		errno = errno_from_windows_error(GetLastError());
		return -1;
	}
	return (ssize_t)transferred;
}

ssize_t pread(int descriptor, void *buffer, size_t count, off_t offset)
{
	return positioned_transfer(descriptor, buffer, count, offset, FALSE);
}

ssize_t pwrite(int descriptor, const void *buffer, size_t count, off_t offset)
{
	return positioned_transfer(descriptor, (void *)buffer, count, offset, TRUE);
}

ssize_t readlink(const char *path, char *buffer, size_t size)
{
	DWORD length;
	DWORD index;

	if (strcmp(path, "/proc/self/exe") != 0)
	{
		errno = EINVAL;
		return -1;
	}
#ifdef HALO_XBOX_UWP
	{
		wchar_t wide[MAX_PATH];
		DWORD wlen = GetModuleFileNameW(NULL, wide, MAX_PATH);
		int ulen;
		if (!wlen || wlen >= MAX_PATH)
		{
			errno = ENAMETOOLONG;
			return -1;
		}
		ulen = WideCharToMultiByte(CP_UTF8, 0, wide, -1, buffer, (int)size, NULL, NULL);
		if (ulen <= 1 || (size_t)ulen > size)
		{
			errno = ENAMETOOLONG;
			return -1;
		}
		length = (DWORD)(ulen - 1);
	}
#else
	length = GetModuleFileNameA(NULL, buffer, (DWORD)size);
	if (!length || length >= size)
	{
		errno = ENAMETOOLONG;
		return -1;
	}
#endif
	for (index = 0; index < length; index++)
	{
		if (buffer[index] == '\\')
			buffer[index] = '/';
	}
	return (ssize_t)length;
}

int pause(void)
{
	Sleep(INFINITE);
	return -1;
}

/* ---------- memory mapping */

static DWORD windows_protection(int protection)
{
	switch (protection & (PROT_READ | PROT_WRITE | PROT_EXEC))
	{
	case PROT_NONE: return PAGE_NOACCESS;
	case PROT_READ: return PAGE_READONLY;
	case PROT_EXEC: return PAGE_EXECUTE;
	case PROT_READ | PROT_EXEC: return PAGE_EXECUTE_READ;
#ifdef HALO_XBOX_UWP
	case PROT_READ | PROT_WRITE | PROT_EXEC:
	case PROT_WRITE | PROT_EXEC: return PAGE_READWRITE;
#else
	case PROT_READ | PROT_WRITE | PROT_EXEC:
	case PROT_WRITE | PROT_EXEC: return PAGE_EXECUTE_READWRITE;
#endif
	default: return PAGE_READWRITE;
	}
}

static BOOL address_reserved(void *address)
{
	MEMORY_BASIC_INFORMATION information;

	return address && VirtualQuery(address, &information, sizeof(information)) &&
		information.State != MEM_FREE;
}

/* (mmap_last_error's: the Windows error behind this thread's last failed
mapping call) */
static __thread DWORD mman_windows_error;

/* errno for a mapping call Windows refused, its own error kept */
static int mman_error(void)
{
	mman_windows_error = GetLastError();
	return errno_from_windows_error(mman_windows_error);
}

unsigned long mmap_last_error(char *text, size_t size)
{
	DWORD length = 0;

#ifdef HALO_XBOX_UWP
	(void)length;
	if (size)
	{
		if (mman_windows_error)
			snprintf(text, size, "Windows error %lu", (unsigned long)mman_windows_error);
		else
			text[0] = 0;
	}
#else
	if (size && mman_windows_error)
	{
		length = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
			mman_windows_error, 0, text, (DWORD)size, NULL);
		/* (its line ends dropped) */
		while (length && (text[length - 1] == '\r' || text[length - 1] == '\n' || text[length - 1] == '.' ||
			text[length - 1] == ' '))
		{
			length--;
		}
	}
	if (size)
		text[length] = 0;
#endif
	return mman_windows_error;
}

void *mmap(void *address, size_t length, int protection, int flags, int descriptor, long offset)
{
	void *result;

	(void)descriptor;
	(void)offset;
	if (!(flags & MAP_ANONYMOUS))
	{
		mman_windows_error = 0;
		errno = ENODEV;
		return MAP_FAILED;
	}
	if (protection == PROT_NONE && (flags & MAP_NORESERVE))
	{
		if ((flags & MAP_FIXED) && address_reserved(address))
		{
			/* give pages inside a reservation back */
			if (!VirtualFree(address, length, MEM_DECOMMIT))
			{
				errno = mman_error();
				return MAP_FAILED;
			}
			return address;
		}
#ifdef HALO_XBOX_UWP
		/* Reserve the 4 GB Xbox address space with MEM_WRITE_WATCH so win32_memory_watch can use GetWriteWatch */
		if (length == 0x100000000ULL)
			result = VirtualAllocFromApp(address, length, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_NOACCESS);
		else
			result = NULL;
		if (!result)
			result = VirtualAllocFromApp(address, length, MEM_RESERVE, PAGE_NOACCESS);
	}
	else if ((flags & MAP_FIXED) && address_reserved(address))
	{
		/* fresh zeroed pages inside a reservation: committing pages that
		are already committed would keep their contents */
		VirtualFree(address, length, MEM_DECOMMIT);
		result = VirtualAllocFromApp(address, length, MEM_COMMIT, windows_protection(protection));
	}
	else
	{
		result = VirtualAllocFromApp(address, length, MEM_RESERVE | MEM_COMMIT, windows_protection(protection));
	}
#else
		result = VirtualAlloc(address, length, MEM_RESERVE, PAGE_NOACCESS);
	}
	else if ((flags & MAP_FIXED) && address_reserved(address))
	{
		/* fresh zeroed pages inside a reservation: committing pages that
		are already committed would keep their contents */
		VirtualFree(address, length, MEM_DECOMMIT);
		result = VirtualAlloc(address, length, MEM_COMMIT, windows_protection(protection));
	}
	else
	{
		result = VirtualAlloc(address, length, MEM_RESERVE | MEM_COMMIT, windows_protection(protection));
	}
#endif
	if (!result)
	{
		errno = mman_error();
		return MAP_FAILED;
	}
	return result;
}

int munmap(void *address, size_t length)
{
	MEMORY_BASIC_INFORMATION information;

	if (!VirtualQuery(address, &information, sizeof(information)))
	{
		mman_windows_error = 0;
		errno = EINVAL;
		return -1;
	}
	if (information.AllocationBase == address &&
		!VirtualFree(address, 0, MEM_RELEASE))
	{
		errno = mman_error();
		return -1;
	}
	if (information.AllocationBase != address &&
		!VirtualFree(address, length, MEM_DECOMMIT))
	{
		errno = mman_error();
		return -1;
	}
	return 0;
}

int mprotect(void *address, size_t length, int protection)
{
#ifdef HALO_XBOX_UWP
	ULONG previous;

	if (!VirtualProtectFromApp(address, length, windows_protection(protection), &previous))
#else
	DWORD previous;

	if (!VirtualProtect(address, length, windows_protection(protection), &previous))
#endif
	{
		errno = mman_error();
		return -1;
	}
	return 0;
}
