/* h2xdk/xapi.h: the Win32 subset and XAPI declarations the Halo 2
   decompilation calls, for the native platform layer (platform/src).

   Our own declarations, NOT an XDK header. Written from: the public Win32
   documentation (types, constants, prototypes of the Win32 functions), the
   names and call shapes in the decompiled sources (upstream src/, which say
   how each XAPI function is called), docs/xdk-inventory.csv (names,
   argument byte counts from the retail stdcall decorations, e.g.
   _XCreateSaveGame@24), and public Xbox documentation (xboxdevwiki, nxdk).
   Where a value leaves no trace there, it is the platform layer's own choice
   and says so. */
#ifndef H2XDK_XAPI_H
#define H2XDK_XAPI_H

#include "../win32_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- more base types */
typedef DWORD *LPDWORD_;
typedef struct _SECURITY_ATTRIBUTES *LPSECURITY_ATTRIBUTES;
typedef struct _OVERLAPPED {
	ULONG_PTR Internal;
	ULONG_PTR InternalHigh;
	DWORD Offset;
	DWORD OffsetHigh;
	HANDLE hEvent;
} OVERLAPPED, *LPOVERLAPPED;
typedef VOID (WINAPI *LPOVERLAPPED_COMPLETION_ROUTINE)(DWORD error, DWORD bytes, LPOVERLAPPED overlapped);
typedef DWORD (WINAPI *LPTHREAD_START_ROUTINE)(LPVOID parameter);
typedef LPTHREAD_START_ROUTINE PTHREAD_START_ROUTINE;

/* the kernel's critical section: 7 dwords on the Xbox (an embedded
   dispatcher header + counts); the layer keeps its own lock behind it */
typedef struct _RTL_CRITICAL_SECTION {
	DWORD Synchronization[4];
	LONG LockCount;
	LONG RecursionCount;
	HANDLE OwningThread;
} RTL_CRITICAL_SECTION, *PRTL_CRITICAL_SECTION, CRITICAL_SECTION, *LPCRITICAL_SECTION;

typedef struct _MEMORYSTATUS {
	DWORD dwLength;
	DWORD dwMemoryLoad;
	SIZE_T dwTotalPhys;
	SIZE_T dwAvailPhys;
	SIZE_T dwTotalPageFile;
	SIZE_T dwAvailPageFile;
	SIZE_T dwTotalVirtual;
	SIZE_T dwAvailVirtual;
} MEMORYSTATUS, *LPMEMORYSTATUS;

typedef struct _WIN32_FIND_DATAA {
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
	DWORD dwReserved0;
	DWORD dwReserved1;
	CHAR cFileName[MAX_PATH];
	CHAR cAlternateFileName[14];
} WIN32_FIND_DATAA, *PWIN32_FIND_DATAA, *LPWIN32_FIND_DATAA, WIN32_FIND_DATA, *PWIN32_FIND_DATA, *LPWIN32_FIND_DATA;

typedef enum _GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard, GetFileExMaxInfoLevel } GET_FILEEX_INFO_LEVELS;
typedef struct _WIN32_FILE_ATTRIBUTE_DATA {
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA, *LPWIN32_FILE_ATTRIBUTE_DATA;

/* ---------- constants (public Win32 values) */
#define ERROR_SUCCESS 0L
#define NO_ERROR 0L
#define ERROR_FILE_NOT_FOUND 2L
#define ERROR_PATH_NOT_FOUND 3L
#define ERROR_TOO_MANY_OPEN_FILES 4L
#define ERROR_ACCESS_DENIED 5L
#define ERROR_INVALID_HANDLE 6L
#define ERROR_NOT_ENOUGH_MEMORY 8L
#define ERROR_INVALID_DATA 13L
#define ERROR_OUTOFMEMORY 14L
#define ERROR_NO_MORE_FILES 18L
#define ERROR_WRITE_PROTECT 19L
#define ERROR_NOT_READY 21L
#define ERROR_SHARING_VIOLATION 32L
#define ERROR_HANDLE_EOF 38L
#define ERROR_NOT_SUPPORTED 50L
#define ERROR_FILE_EXISTS 80L
#define ERROR_INVALID_PARAMETER 87L
#define ERROR_DISK_FULL 112L
#define ERROR_INSUFFICIENT_BUFFER 122L
#define ERROR_INVALID_NAME 123L
#define ERROR_ALREADY_EXISTS 183L
#define ERROR_NO_MORE_ITEMS 259L
#define ERROR_IO_INCOMPLETE 996L
#define ERROR_IO_PENDING 997L
#define ERROR_CANCELLED 1223L
#define ERROR_DEVICE_NOT_CONNECTED 1167L
#define ERROR_INVALID_LEVEL 124L
#define ERROR_UNRECOGNIZED_VOLUME 1005L
#define ERROR_FUNCTION_FAILED 1627L

#define E_NOTIMPL ((HRESULT)0x80004001L)
#define E_OUTOFMEMORY ((HRESULT)0x8007000EL)
#define E_INVALIDARG ((HRESULT)0x80070057L)
#define E_PENDING ((HRESULT)0x8000000AL)
#define E_POINTER ((HRESULT)0x80004003L)
#define E_ABORT ((HRESULT)0x80004004L)
#define E_UNEXPECTED ((HRESULT)0x8000FFFFL)
#define HRESULT_FROM_WIN32(x) ((HRESULT)(x) <= 0 ? ((HRESULT)(x)) : ((HRESULT)(((x) & 0x0000FFFF) | 0x80070000)))
#define MAKE_HRESULT(sev, fac, code) ((HRESULT)(((unsigned long)(sev) << 31) | ((unsigned long)(fac) << 16) | ((unsigned long)(code))))

#define GENERIC_READ 0x80000000UL
#define GENERIC_WRITE 0x40000000UL
#define GENERIC_EXECUTE 0x20000000UL
#define GENERIC_ALL 0x10000000UL
#define FILE_SHARE_READ 0x00000001
#define FILE_SHARE_WRITE 0x00000002
#define FILE_SHARE_DELETE 0x00000004
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_READONLY 0x00000001
#define FILE_ATTRIBUTE_HIDDEN 0x00000002
#define FILE_ATTRIBUTE_SYSTEM 0x00000004
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010
#define FILE_ATTRIBUTE_ARCHIVE 0x00000020
#define FILE_ATTRIBUTE_NORMAL 0x00000080
#define FILE_ATTRIBUTE_TEMPORARY 0x00000100
#define FILE_FLAG_WRITE_THROUGH 0x80000000UL
#define FILE_FLAG_OVERLAPPED 0x40000000
#define FILE_FLAG_NO_BUFFERING 0x20000000
#define FILE_FLAG_RANDOM_ACCESS 0x10000000
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define FILE_FLAG_DELETE_ON_CLOSE 0x04000000
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define INVALID_FILE_SIZE ((DWORD)0xFFFFFFFF)
#define INVALID_SET_FILE_POINTER ((DWORD)-1)
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)

#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_DECOMMIT 0x4000
#define MEM_RELEASE 0x8000
#define MEM_RESET 0x80000
#define MEM_TOP_DOWN 0x100000
#define MEM_NOZERO 0x800000
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define PAGE_WRITECOPY 0x08
#define PAGE_EXECUTE 0x10
#define PAGE_EXECUTE_READ 0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_GUARD 0x100
#define PAGE_NOCACHE 0x200
#define PAGE_WRITECOMBINE 0x400

#define WAIT_OBJECT_0 0x00000000L
#define WAIT_ABANDONED 0x00000080L
#define WAIT_IO_COMPLETION 0x000000C0L
#define WAIT_TIMEOUT 0x00000102L
#define WAIT_FAILED ((DWORD)0xFFFFFFFF)
#define STILL_ACTIVE 0x00000103L
#define CREATE_SUSPENDED 0x00000004
#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define THREAD_PRIORITY_IDLE (-15)

/* ---------- Win32 functions the game calls */
DWORD WINAPI GetLastError(void);
void WINAPI SetLastError(DWORD error);
BOOL WINAPI CloseHandle(HANDLE object);

HANDLE WINAPI CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
	DWORD disposition, DWORD flags, HANDLE template_file);
BOOL WINAPI ReadFile(HANDLE file, LPVOID buffer, DWORD count, LPDWORD read, LPOVERLAPPED overlapped);
BOOL WINAPI WriteFile(HANDLE file, LPCVOID buffer, DWORD count, LPDWORD written, LPOVERLAPPED overlapped);
BOOL WINAPI ReadFileEx(HANDLE file, LPVOID buffer, DWORD count, LPOVERLAPPED overlapped,
	LPOVERLAPPED_COMPLETION_ROUTINE routine);
BOOL WINAPI WriteFileEx(HANDLE file, LPCVOID buffer, DWORD count, LPOVERLAPPED overlapped,
	LPOVERLAPPED_COMPLETION_ROUTINE routine);
BOOL WINAPI GetOverlappedResult(HANDLE file, LPOVERLAPPED overlapped, LPDWORD bytes, BOOL wait);
DWORD WINAPI SetFilePointer(HANDLE file, LONG distance, PLONG distance_high, DWORD method);
BOOL WINAPI SetFilePointerEx(HANDLE file, LARGE_INTEGER distance, PLARGE_INTEGER new_position, DWORD method);
DWORD WINAPI GetFileSize(HANDLE file, LPDWORD size_high);
BOOL WINAPI GetFileSizeEx(HANDLE file, PLARGE_INTEGER size);
BOOL WINAPI SetEndOfFile(HANDLE file);
BOOL WINAPI FlushFileBuffers(HANDLE file);
BOOL WINAPI DeleteFileA(LPCSTR name);
BOOL WINAPI CreateDirectoryA(LPCSTR name, LPSECURITY_ATTRIBUTES security);
BOOL WINAPI RemoveDirectoryA(LPCSTR name);
DWORD WINAPI GetFileAttributesA(LPCSTR name);
BOOL WINAPI SetFileAttributesA(LPCSTR name, DWORD attributes);
BOOL WINAPI GetFileAttributesExA(LPCSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID information);
#define GetFileAttributesEx GetFileAttributesExA
BOOL WINAPI CopyFileA(LPCSTR existing, LPCSTR destination, BOOL fail_if_exists);
BOOL WINAPI MoveFileA(LPCSTR existing, LPCSTR destination);
BOOL WINAPI GetFileTime(HANDLE file, LPFILETIME creation, LPFILETIME access, LPFILETIME write);
BOOL WINAPI SetFileTime(HANDLE file, const FILETIME *creation, const FILETIME *access, const FILETIME *write);
HANDLE WINAPI FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data);
BOOL WINAPI FindNextFileA(HANDLE find, LPWIN32_FIND_DATAA data);
BOOL WINAPI FindClose(HANDLE find);
BOOL WINAPI GetDiskFreeSpaceExA(LPCSTR root, PULARGE_INTEGER available, PULARGE_INTEGER total, PULARGE_INTEGER free_bytes);

LPVOID WINAPI VirtualAlloc(LPVOID address, SIZE_T size, DWORD type, DWORD protect);
BOOL WINAPI VirtualFree(LPVOID address, SIZE_T size, DWORD type);
BOOL WINAPI VirtualProtect(LPVOID address, SIZE_T size, DWORD protect, PDWORD old_protect);
VOID WINAPI GlobalMemoryStatus(LPMEMORYSTATUS status);

HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES security, BOOL manual_reset, BOOL initial_state, LPCSTR name);
BOOL WINAPI SetEvent(HANDLE event);
BOOL WINAPI ResetEvent(HANDLE event);
BOOL WINAPI PulseEvent(HANDLE event);
HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES security, BOOL initial_owner, LPCSTR name);
BOOL WINAPI ReleaseMutex(HANDLE mutex);
HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES security, LONG initial_count, LONG maximum_count, LPCSTR name);
BOOL WINAPI ReleaseSemaphore(HANDLE semaphore, LONG release_count, LPLONG previous_count);
DWORD WINAPI WaitForSingleObject(HANDLE object, DWORD milliseconds);
DWORD WINAPI WaitForSingleObjectEx(HANDLE object, DWORD milliseconds, BOOL alertable);
DWORD WINAPI WaitForMultipleObjects(DWORD count, const HANDLE *objects, BOOL wait_all, DWORD milliseconds);
DWORD WINAPI WaitForMultipleObjectsEx(DWORD count, const HANDLE *objects, BOOL wait_all, DWORD milliseconds, BOOL alertable);
#define CreateEvent CreateEventA
#define CreateMutex CreateMutexA
#define CreateSemaphore CreateSemaphoreA
#define CreateFile CreateFileA
#define DeleteFile DeleteFileA
#define CreateDirectory CreateDirectoryA
#define RemoveDirectory RemoveDirectoryA
#define GetFileAttributes GetFileAttributesA
#define FindFirstFile FindFirstFileA
#define FindNextFile FindNextFileA
#define GetDiskFreeSpaceEx GetDiskFreeSpaceExA
#define OutputDebugString OutputDebugStringA

VOID NTAPI RtlInitializeCriticalSection(PRTL_CRITICAL_SECTION section);
VOID NTAPI RtlEnterCriticalSection(PRTL_CRITICAL_SECTION section);
VOID NTAPI RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION section);
BOOL NTAPI RtlTryEnterCriticalSection(PRTL_CRITICAL_SECTION section);
VOID NTAPI RtlDeleteCriticalSection(PRTL_CRITICAL_SECTION section);
#define InitializeCriticalSection RtlInitializeCriticalSection
#define EnterCriticalSection RtlEnterCriticalSection
#define LeaveCriticalSection RtlLeaveCriticalSection
#define TryEnterCriticalSection RtlTryEnterCriticalSection
#define DeleteCriticalSection RtlDeleteCriticalSection

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES security, DWORD stack_size, LPTHREAD_START_ROUTINE start,
	LPVOID parameter, DWORD flags, LPDWORD thread_id);
VOID WINAPI ExitThread(DWORD exit_code);
DWORD WINAPI ResumeThread(HANDLE thread);
DWORD WINAPI SuspendThread(HANDLE thread);
BOOL WINAPI SetThreadPriority(HANDLE thread, int priority);
int WINAPI GetThreadPriority(HANDLE thread);
BOOL WINAPI SetThreadPriorityBoost(HANDLE thread, BOOL disable);
BOOL WINAPI GetExitCodeThread(HANDLE thread, LPDWORD exit_code);
DWORD WINAPI GetCurrentThreadId(void);
HANDLE WINAPI GetCurrentThread(void);
BOOL WINAPI SwitchToThread(void);
VOID WINAPI Sleep(DWORD milliseconds);
DWORD WINAPI SleepEx(DWORD milliseconds, BOOL alertable);
DWORD WINAPI QueueUserAPC(VOID (WINAPI *routine)(ULONG_PTR), HANDLE thread, ULONG_PTR data);
DWORD WINAPI TlsAlloc(void);
LPVOID WINAPI TlsGetValue(DWORD index);
BOOL WINAPI TlsSetValue(DWORD index, LPVOID value);

DWORD WINAPI GetTickCount(void);
BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *count);
BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *frequency);
VOID WINAPI GetSystemTime(LPSYSTEMTIME time);
VOID WINAPI GetLocalTime(LPSYSTEMTIME time);
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME time);
BOOL WINAPI FileTimeToSystemTime(const FILETIME *file_time, LPSYSTEMTIME system_time);
BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME *system_time, LPFILETIME file_time);
BOOL WINAPI FileTimeToLocalFileTime(const FILETIME *file_time, LPFILETIME local_time);
BOOL WINAPI LocalFileTimeToFileTime(const FILETIME *local_time, LPFILETIME file_time);
LONG WINAPI CompareFileTime(const FILETIME *time1, const FILETIME *time2);

VOID WINAPI OutputDebugStringA(LPCSTR text);
VOID WINAPI DebugBreak(void);

LONG WINAPI InterlockedIncrement(LONG volatile *addend);
LONG WINAPI InterlockedDecrement(LONG volatile *addend);
LONG WINAPI InterlockedExchange(LONG volatile *target, LONG value);
LONG WINAPI InterlockedExchangeAdd(LONG volatile *addend, LONG value);
LONG WINAPI InterlockedCompareExchange(LONG volatile *destination, LONG exchange, LONG comparand);

/* ---------- XAPI: memory */
/* XALLOC_ATTRIBUTES is the dword XMemAlloc takes: allocator id, alignment,
   physical flag and so on in bit fields (public Xbox documentation) */
typedef struct _XALLOC_ATTRIBUTES {
	DWORD dwObjectType : 13;
	DWORD dwHeapTracksAttributes : 1;
	DWORD dwMustSucceed : 1;
	DWORD dwFixedSize : 1;
	DWORD dwAllocatorId : 8;
	DWORD dwAlignment : 4;
	DWORD dwMemoryProtect : 2;
	DWORD dwZeroInitialize : 1;
	DWORD dwMemoryType : 1;
} XALLOC_ATTRIBUTES, *PXALLOC_ATTRIBUTES;
#define XALLOC_PHYSICAL_ALIGNMENT_DEFAULT 0
#define MAXULONG_PTR (~((ULONG_PTR)0))
LPVOID WINAPI XPhysicalAlloc(SIZE_T size, ULONG_PTR address, ULONG_PTR alignment, DWORD protect);
LPVOID WINAPI XPhysicalAllocEx(SIZE_T size, ULONG_PTR lowest, ULONG_PTR highest, ULONG_PTR alignment, DWORD protect);
VOID WINAPI XPhysicalFree(LPVOID address);
SIZE_T WINAPI XPhysicalSize(LPVOID address);
VOID WINAPI XPhysicalProtect(LPVOID address, SIZE_T size, DWORD protect);
DWORD WINAPI XQueryMemoryProtect(LPVOID address);
LPVOID WINAPI XMemAlloc(SIZE_T size, DWORD attributes);
VOID WINAPI XMemFree(PVOID address, DWORD attributes);
SIZE_T WINAPI XMemSize(PVOID address, DWORD attributes);
LPVOID WINAPI XMemAllocDefault(SIZE_T size, DWORD attributes);
VOID WINAPI XMemFreeDefault(PVOID address, DWORD attributes);
SIZE_T WINAPI XMemSizeDefault(PVOID address, DWORD attributes);
/* the physical-memory kernel calls (xboxkrnl) */
PVOID NTAPI MmAllocateContiguousMemory(ULONG size);
PVOID NTAPI MmAllocateContiguousMemoryEx(ULONG size, ULONG_PTR lowest, ULONG_PTR highest, ULONG alignment, ULONG protect);
VOID NTAPI MmFreeContiguousMemory(PVOID base);
ULONG_PTR NTAPI MmGetPhysicalAddress(PVOID base);
VOID NTAPI MmPersistContiguousMemory(PVOID base, ULONG size, BOOLEAN persist);

/* ---------- XAPI: sections, drives, misc */
LPVOID WINAPI XLoadSection(LPCSTR name);
BOOL WINAPI XFreeSection(LPCSTR name);
HANDLE WINAPI XGetSectionHandleA(LPCSTR name);
LPVOID WINAPI XLoadSectionByHandle(HANDLE section);
BOOL WINAPI XFreeSectionByHandle(HANDLE section);
DWORD WINAPI XGetSectionSize(HANDLE section);
#define XGetSectionHandle XGetSectionHandleA
BOOL WINAPI XMountUtilityDrive(BOOL format_clean);
BOOL WINAPI XMountSecondaryUtilityDrive(void);
BOOL WINAPI XFormatUtilityDrive(void);
DWORD WINAPI XGetDiskClusterSizeA(LPCSTR root);
DWORD WINAPI XGetDiskSectorSizeA(LPCSTR root);
#define XGetDiskClusterSize XGetDiskClusterSizeA
#define XGetDiskSectorSize XGetDiskSectorSizeA
DWORD WINAPI XMountMUA(DWORD port, DWORD slot, PCHAR drive);
DWORD WINAPI XUnmountMU(DWORD port, DWORD slot);
#define XMountMU XMountMUA
DWORD WINAPI XMUNameFromDriveLetter(CHAR drive, LPWSTR name, UINT count);
DWORD WINAPI XMUPortFromDriveLetter(CHAR drive);
DWORD WINAPI XMUSlotFromDriveLetter(CHAR drive);
DWORD WINAPI XGetLanguage(void);
DWORD WINAPI XGetGameRegion(void);
DWORD WINAPI XGetAVPack(void);
DWORD WINAPI XGetVideoStandard(void);
DWORD WINAPI XGetVideoFlags(void);
DWORD WINAPI XGetParentalControlSetting(void);
VOID WINAPI XSaveFloatingPointStateForDpc(void);
VOID WINAPI XRestoreFloatingPointStateForDpc(void);
DWORD WINAPI XGetFilePhysicalSortKey(HANDLE file);
BOOL WINAPI XSetFileCacheSize(SIZE_T size);
SIZE_T WINAPI XGetFileCacheSize(void);

#define XC_LANGUAGE_ENGLISH 1
#define XC_LANGUAGE_JAPANESE 2
#define XC_LANGUAGE_GERMAN 3
#define XC_LANGUAGE_FRENCH 4
#define XC_LANGUAGE_SPANISH 5
#define XC_LANGUAGE_ITALIAN 6
#define XC_LANGUAGE_KOREAN 7
#define XC_LANGUAGE_TCHINESE 8
#define XC_LANGUAGE_PORTUGUESE 9
#define XC_GAME_REGION_NA 0x00000001
#define XC_GAME_REGION_JAPAN 0x00000002
#define XC_GAME_REGION_RESTOFWORLD 0x00000004
#define XC_GAME_REGION_MANUFACTURING 0x80000000
#define XC_VIDEO_STANDARD_NTSC_M 1
#define XC_VIDEO_STANDARD_NTSC_J 2
#define XC_VIDEO_STANDARD_PAL_I 3
#define XC_VIDEO_FLAGS_WIDESCREEN 0x00000001
#define XC_VIDEO_FLAGS_HDTV_720p 0x00000002
#define XC_VIDEO_FLAGS_HDTV_1080i 0x00000004
#define XC_VIDEO_FLAGS_HDTV_480p 0x00000008
#define XC_VIDEO_FLAGS_LETTERBOX 0x00000010
#define XC_VIDEO_FLAGS_PAL_60Hz 0x00000040

/* ---------- XAPI: launching */
#define MAX_LAUNCH_DATA_SIZE 3072
typedef struct _LAUNCH_DATA { BYTE Data[MAX_LAUNCH_DATA_SIZE]; } LAUNCH_DATA, *PLAUNCH_DATA;
#define LDT_TITLE 0
#define LDT_FROM_DASHBOARD 2
#define LDT_FROM_DEBUGGER_CMDLINE 3
#define LDT_FROM_UPDATE 4
typedef struct _LD_LAUNCH_DASHBOARD {
	DWORD dwReason;
	DWORD dwContext;
	DWORD dwParameter1;
	DWORD dwParameter2;
	BYTE Reserved[MAX_LAUNCH_DATA_SIZE - 16];
} LD_LAUNCH_DASHBOARD, *PLD_LAUNCH_DASHBOARD;
/* LD_DOWNLOADER: in xonline.h */
#define XLD_LAUNCH_DASHBOARD_MAIN_MENU 0
#define XLD_LAUNCH_DASHBOARD_ERROR 1
#define XLD_LAUNCH_DASHBOARD_MEMORY 2
#define XLD_LAUNCH_DASHBOARD_SETTINGS 3
#define XLD_LAUNCH_DASHBOARD_MUSIC 4
#define XLD_LAUNCH_DASHBOARD_NETWORK_CONFIGURATION 6
#define XLD_LAUNCH_DASHBOARD_NEW_ACCOUNT_SIGNUP 7
#define XLD_LAUNCH_DASHBOARD_MESSAGE_SERVER_INFO 8
#define XLD_LAUNCH_DASHBOARD_POLICY_DOCUMENT 9
#define XLD_LAUNCH_DASHBOARD_ONLINE_MENU 10
#define XLD_LAUNCH_DASHBOARD_ACCOUNT_MANAGEMENT 13
DWORD WINAPI XLaunchNewImageA(LPCSTR image, PLAUNCH_DATA data);
#define XLaunchNewImage XLaunchNewImageA
DWORD WINAPI XGetLaunchInfo(PDWORD type, PLAUNCH_DATA data);
VOID WINAPI XapiBootToDash(DWORD reason, DWORD parameter1, DWORD parameter2);

/* ---------- XAPI: saved games, content, signatures */
#define MAX_GAMENAME 128
#define MAX_CONTENT_DISPLAY_NAME 128
typedef struct _XGAME_FIND_DATA {
	WIN32_FIND_DATAA wfd;
	CHAR szSaveGameDirectory[MAX_PATH];
	WCHAR szSaveGameName[MAX_GAMENAME];
} XGAME_FIND_DATA, *PXGAME_FIND_DATA;
typedef struct _XCONTENT_FIND_DATA {
	WIN32_FIND_DATAA wfd;
	DWORD dwFlagsOwned;
	CHAR szContentDirectory[MAX_PATH];
	WCHAR szDisplayName[MAX_CONTENT_DISPLAY_NAME];
	DWORD dwFlags;
	DWORD dwOfferingId;
} XCONTENT_FIND_DATA, *PXCONTENT_FIND_DATA;
#define CREATE_NEW_SAVEGAME CREATE_NEW
DWORD WINAPI XCreateSaveGame(LPCSTR root, LPCWSTR name, DWORD disposition, DWORD flags, LPSTR path, UINT size);
DWORD WINAPI XDeleteSaveGame(LPCSTR root, LPCWSTR name);
HANDLE WINAPI XFindFirstSaveGame(LPCSTR root, PXGAME_FIND_DATA data);
BOOL WINAPI XFindNextSaveGame(HANDLE find, PXGAME_FIND_DATA data);
BOOL WINAPI XFindClose(HANDLE find);
HANDLE WINAPI XFindFirstContent(LPCSTR root, DWORD flags, PXCONTENT_FIND_DATA data);
BOOL WINAPI XFindNextContent(HANDLE find, PXCONTENT_FIND_DATA data);
DWORD WINAPI XGetSaveGameCharacteristics(LPCSTR root, PDWORD flags);

#define XCALCSIG_SIGNATURE_SIZE 20
typedef struct _XCALCSIG_SIGNATURE { BYTE Signature[XCALCSIG_SIGNATURE_SIZE]; } XCALCSIG_SIGNATURE, *PXCALCSIG_SIGNATURE;
#define XCALCSIG_FLAG_SAVE_GAME 0x00000000
#define XCALCSIG_FLAG_NON_ROAMABLE 0x00000001
#define XCALCSIG_FLAG_CONTENT 0x00000002
#define XCALCSIG_FLAG_DIGEST 0x00000004
HANDLE WINAPI XCalculateSignatureBegin(DWORD flags);
HANDLE WINAPI XCalculateSignatureBeginEx(DWORD flags, DWORD title_id);
DWORD WINAPI XCalculateSignatureUpdate(HANDLE handle, const BYTE *data, ULONG size);
DWORD WINAPI XCalculateSignatureEnd(HANDLE handle, PXCALCSIG_SIGNATURE signature);
DWORD WINAPI XCalculateSignatureGetSize(DWORD flags);

/* ---------- XAPI: devices and input */
typedef struct _XDEVICE_PREALLOC_TYPE { struct _XPP_DEVICE_TYPE *DeviceType; DWORD dwPreallocCount; } XDEVICE_PREALLOC_TYPE, *PXDEVICE_PREALLOC_TYPE;
typedef struct _XPP_DEVICE_TYPE { ULONG CurrentConnected; ULONG ChangeConnected; ULONG PreviousConnected; } XPP_DEVICE_TYPE, *PXPP_DEVICE_TYPE;
/* the device type "pointers": the platform layer defines one object per
   class (platform/src/xapi.c) and these name them */
extern XPP_DEVICE_TYPE XDEVICE_TYPE_GAMEPAD_TABLE;
extern XPP_DEVICE_TYPE XDEVICE_TYPE_MEMORY_UNIT_TABLE;
extern XPP_DEVICE_TYPE XDEVICE_TYPE_VOICE_MICROPHONE_TABLE;
extern XPP_DEVICE_TYPE XDEVICE_TYPE_VOICE_HEADPHONE_TABLE;
extern XPP_DEVICE_TYPE XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE;
#define XDEVICE_TYPE_GAMEPAD (&XDEVICE_TYPE_GAMEPAD_TABLE)
#define XDEVICE_TYPE_MEMORY_UNIT (&XDEVICE_TYPE_MEMORY_UNIT_TABLE)
#define XDEVICE_TYPE_VOICE_MICROPHONE (&XDEVICE_TYPE_VOICE_MICROPHONE_TABLE)
#define XDEVICE_TYPE_VOICE_HEADPHONE (&XDEVICE_TYPE_VOICE_HEADPHONE_TABLE)
#define XDEVICE_TYPE_DEBUG_KEYBOARD (&XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE)
#define XDEVICE_PORT0 0
#define XDEVICE_PORT1 1
#define XDEVICE_PORT2 2
#define XDEVICE_PORT3 3
#define XDEVICE_NO_SLOT 0
#define XDEVICE_TOP_SLOT 0
#define XDEVICE_BOTTOM_SLOT 1

typedef struct _XINPUT_GAMEPAD {
	WORD wButtons;
	BYTE bAnalogButtons[8];
	SHORT sThumbLX;
	SHORT sThumbLY;
	SHORT sThumbRX;
	SHORT sThumbRY;
} XINPUT_GAMEPAD, *PXINPUT_GAMEPAD;
typedef struct _XINPUT_STATE { DWORD dwPacketNumber; XINPUT_GAMEPAD Gamepad; } XINPUT_STATE, *PXINPUT_STATE;
#pragma pack(push, 1)
typedef struct _XINPUT_RUMBLE { WORD wLeftMotorSpeed; WORD wRightMotorSpeed; } XINPUT_RUMBLE, *PXINPUT_RUMBLE;
typedef struct _XINPUT_FEEDBACK_HEADER {
	DWORD dwStatus;
	HANDLE hEvent;
	BYTE Reserved[58];
} XINPUT_FEEDBACK_HEADER, *PXINPUT_FEEDBACK_HEADER;
typedef struct _XINPUT_FEEDBACK {
	XINPUT_FEEDBACK_HEADER Header;
	union { XINPUT_RUMBLE Rumble; };
} XINPUT_FEEDBACK, *PXINPUT_FEEDBACK;
typedef struct _XINPUT_CAPABILITIES {
	BYTE SubType;
	WORD Reserved;
	union { XINPUT_GAMEPAD Gamepad; } In;
	union { XINPUT_RUMBLE Rumble; } Out;
} XINPUT_CAPABILITIES, *PXINPUT_CAPABILITIES;
#pragma pack(pop)
typedef struct _XINPUT_POLLING_PARAMETERS {
	BYTE fAutoPoll : 1;
	BYTE fInterruptOut : 1;
	BYTE ReservedMBZ1 : 6;
	BYTE bInputInterval;
	BYTE bOutputInterval;
	BYTE ReservedMBZ2;
} XINPUT_POLLING_PARAMETERS, *PXINPUT_POLLING_PARAMETERS;
#define XINPUT_DEVSUBTYPE_GC_GAMEPAD 0x01
#define XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT 0x02
#define XINPUT_DEVSUBTYPE_GC_WHEEL 0x10
#define XINPUT_DEVSUBTYPE_GC_ARCADE_STICK 0x20
#define XINPUT_GAMEPAD_DPAD_UP 0x00000001
#define XINPUT_GAMEPAD_DPAD_DOWN 0x00000002
#define XINPUT_GAMEPAD_DPAD_LEFT 0x00000004
#define XINPUT_GAMEPAD_DPAD_RIGHT 0x00000008
#define XINPUT_GAMEPAD_START 0x00000010
#define XINPUT_GAMEPAD_BACK 0x00000020
#define XINPUT_GAMEPAD_LEFT_THUMB 0x00000040
#define XINPUT_GAMEPAD_RIGHT_THUMB 0x00000080
#define XINPUT_GAMEPAD_A 0
#define XINPUT_GAMEPAD_B 1
#define XINPUT_GAMEPAD_X 2
#define XINPUT_GAMEPAD_Y 3
#define XINPUT_GAMEPAD_BLACK 4
#define XINPUT_GAMEPAD_WHITE 5
#define XINPUT_GAMEPAD_LEFT_TRIGGER 6
#define XINPUT_GAMEPAD_RIGHT_TRIGGER 7
#define XINPUT_GAMEPAD_MAX_CROSSTALK 30
VOID WINAPI XInitDevices(DWORD count, PXDEVICE_PREALLOC_TYPE types);
DWORD WINAPI XGetDevices(PXPP_DEVICE_TYPE type);
BOOL WINAPI XGetDeviceChanges(PXPP_DEVICE_TYPE type, PDWORD insertions, PDWORD removals);
DWORD WINAPI XGetDeviceEnumerationStatus(void);
#define XDEVICE_ENUMERATION_IDLE 0
#define XDEVICE_ENUMERATION_BUSY 1
HANDLE WINAPI XInputOpen(PXPP_DEVICE_TYPE type, DWORD port, DWORD slot, PXINPUT_POLLING_PARAMETERS parameters);
VOID WINAPI XInputClose(HANDLE device);
DWORD WINAPI XInputGetState(HANDLE device, PXINPUT_STATE state);
DWORD WINAPI XInputSetState(HANDLE device, PXINPUT_FEEDBACK feedback);
DWORD WINAPI XInputGetCapabilities(HANDLE device, PXINPUT_CAPABILITIES capabilities);
DWORD WINAPI XInputPoll(HANDLE device);

/* ---------- AV pack (the one kernel call game code makes) */
VOID NTAPI AvSendTVEncoderOption(PVOID register_base, ULONG option, ULONG parameter, PULONG result);

#ifdef __cplusplus
}
#endif

#endif
