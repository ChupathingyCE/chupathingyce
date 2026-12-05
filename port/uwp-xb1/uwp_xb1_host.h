#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UWP_XB1_PROT_NONE  0
#define UWP_XB1_PROT_READ  1
#define UWP_XB1_PROT_WRITE 2
#define UWP_XB1_PROT_EXEC  4

struct uwp_xb1_memory_probe {
    uintptr_t reserved_base;
    size_t reserved_size;
    int used_write_watch;
    unsigned long last_error;
};

struct uwp_xb1_runtime_info {
    char device_family[64];
    char adapter_name[128];
    unsigned int feature_level;
    uint64_t memory_usage_limit_bytes;
    int game_mode_likely;
    int backbuffer_width;
    int backbuffer_height;
    char data_root[512];
    char save_root[512];
    int has_ui_map;
};

void uwp_xb1_logf(const char *format, ...);

int uwp_xb1_reserve_guest_window(uintptr_t preferred_base, size_t size,
                                 struct uwp_xb1_memory_probe *out_probe);
void uwp_xb1_release_guest_window(uintptr_t base);
void *uwp_xb1_commit_pages(void *address, size_t size, int prot);
int uwp_xb1_decommit_pages(void *address, size_t size);
int uwp_xb1_protect_pages(void *address, size_t size, int prot);

const char *uwp_xb1_default_renderer(void);
void *uwp_xb1_get_core_window_from_sdl(void *sdl_window);
void uwp_xb1_get_backbuffer_size(int *width, int *height);
int uwp_xb1_get_local_root(char *buffer, size_t size);
unsigned long long uwp_xb1_memory_limit_bytes(void);
int uwp_xb1_probe_storage(char *data_root, size_t data_root_size,
                          char *save_root, size_t save_root_size,
                          int *out_has_ui_map);

#ifdef __cplusplus
}
#endif
