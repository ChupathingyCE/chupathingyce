#include "uwp_xb1_host.h"

#include <windows.h>

static DWORD uwp_xb1_to_page_protect(int prot)
{
    int rw = prot & (UWP_XB1_PROT_READ | UWP_XB1_PROT_WRITE);
    int ex = prot & UWP_XB1_PROT_EXEC;

    /* UWP enforces W^X: never request PAGE_EXECUTE_READWRITE. */
    if (ex) {
        return (prot & UWP_XB1_PROT_READ) ? PAGE_EXECUTE_READ : PAGE_EXECUTE;
    }
    if (rw == (UWP_XB1_PROT_READ | UWP_XB1_PROT_WRITE) || rw == UWP_XB1_PROT_WRITE) {
        return PAGE_READWRITE;
    }
    if (rw == UWP_XB1_PROT_READ) {
        return PAGE_READONLY;
    }
    return PAGE_NOACCESS;
}

int uwp_xb1_reserve_guest_window(uintptr_t preferred_base, size_t size,
                                 struct uwp_xb1_memory_probe *out_probe)
{
    void *result = NULL;
    int used_write_watch = 0;
    DWORD err = ERROR_SUCCESS;

    if (out_probe) {
        out_probe->reserved_base = 0;
        out_probe->reserved_size = 0;
        out_probe->used_write_watch = 0;
        out_probe->last_error = ERROR_SUCCESS;
    }

    if (size == 0) {
        return 0;
    }

    /*
     * chupathingyce reserves a contiguous 4 GB virtual address space (typically at 1 TB:
     * 0x10000000000) so 32-bit Xbox pointers resolve as base + offset.
     * On UWP, VirtualAlloc is restricted; VirtualAllocFromApp must be used instead.
     */
    SetLastError(ERROR_SUCCESS);
    result = VirtualAllocFromApp((PVOID)preferred_base, size,
                                 MEM_RESERVE | MEM_WRITE_WATCH, PAGE_NOACCESS);
    if (result != NULL) {
        used_write_watch = 1;
    } else {
        err = GetLastError();
        uwp_xb1_logf("uwp_xb1: VirtualAllocFromApp(base=0x%llx, size=0x%llx, MEM_WRITE_WATCH) failed (%lu), retrying without MEM_WRITE_WATCH",
                     (unsigned long long)preferred_base, (unsigned long long)size, (unsigned long)err);
        SetLastError(ERROR_SUCCESS);
        result = VirtualAllocFromApp((PVOID)preferred_base, size,
                                     MEM_RESERVE, PAGE_NOACCESS);
        if (result == NULL && preferred_base != 0) {
            err = GetLastError();
            uwp_xb1_logf("uwp_xb1: fixed base 0x%llx unavailable (%lu), probing OS-chosen base",
                         (unsigned long long)preferred_base, (unsigned long)err);
            SetLastError(ERROR_SUCCESS);
            result = VirtualAllocFromApp(NULL, size, MEM_RESERVE, PAGE_NOACCESS);
        }
    }

    if (result == NULL) {
        err = GetLastError();
        uwp_xb1_logf("uwp_xb1: guest window reservation failed completely (size=0x%llx, error=%lu)",
                     (unsigned long long)size, (unsigned long)err);
        if (out_probe) {
            out_probe->last_error = err;
        }
        return 0;
    }

    if (out_probe) {
        out_probe->reserved_base = (uintptr_t)result;
        out_probe->reserved_size = size;
        out_probe->used_write_watch = used_write_watch;
        out_probe->last_error = ERROR_SUCCESS;
    }

    uwp_xb1_logf("uwp_xb1: reserved guest window at 0x%llx (size=0x%llx, write_watch=%d)",
                 (unsigned long long)(uintptr_t)result, (unsigned long long)size, used_write_watch);
    return 1;
}

void uwp_xb1_release_guest_window(uintptr_t base)
{
    if (base != 0) {
        VirtualFree((PVOID)base, 0, MEM_RELEASE);
    }
}

void *uwp_xb1_commit_pages(void *address, size_t size, int prot)
{
    return VirtualAllocFromApp(address, size, MEM_COMMIT, uwp_xb1_to_page_protect(prot));
}

int uwp_xb1_decommit_pages(void *address, size_t size)
{
    return VirtualFree(address, size, MEM_DECOMMIT) != FALSE;
}

int uwp_xb1_protect_pages(void *address, size_t size, int prot)
{
    ULONG old_protect = 0;
    return VirtualProtectFromApp(address, size, uwp_xb1_to_page_protect(prot), &old_protect) != FALSE;
}

const char *uwp_xb1_default_renderer(void)
{
    return "d3d11";
}

