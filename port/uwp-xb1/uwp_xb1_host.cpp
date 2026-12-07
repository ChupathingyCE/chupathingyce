#include "uwp_xb1_host.h"

#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.System.Profile.h>
#include <winrt/Windows.UI.Core.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#if defined(UWP_XB1_USE_SDL3)
#include <SDL3/SDL.h>
#endif

extern "C" int halo_uwp_main(void);

namespace {

using Microsoft::WRL::ComPtr;
using namespace winrt;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::Storage;
using namespace winrt::Windows::System;
using namespace winrt::Windows::System::Profile;
using namespace winrt::Windows::UI::Core;

std::mutex g_log_mutex;
FILE *g_log_file = nullptr;
int g_backbuffer_width = 1920;
int g_backbuffer_height = 1080;

std::string wide_to_utf8(const std::wstring &text)
{
    if (text.empty()) {
        return {};
    }
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                   nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), size, nullptr, nullptr);
    return out;
}

void open_log_file(const std::filesystem::path &root)
{
    std::lock_guard<std::mutex> guard(g_log_mutex);
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    const auto log_path = root / L"chupathingyce_xb1.log";
    FILE *fp = nullptr;
    CREATEFILE2_EXTENDED_PARAMETERS ext = {};
    ext.dwSize = sizeof(ext);
    ext.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    HANDLE hlog = CreateFile2(log_path.c_str(), FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              OPEN_ALWAYS, &ext);
    if (hlog != INVALID_HANDLE_VALUE) {
        int fd = _open_osfhandle(reinterpret_cast<intptr_t>(hlog), _O_APPEND | _O_TEXT);
        if (fd != -1) {
            fp = _fdopen(fd, "a");
            if (!fp) {
                _close(fd);
            }
        } else {
            CloseHandle(hlog);
        }
    }
    if (fp) {
        setvbuf(fp, nullptr, _IONBF, 0);
        if (g_log_file) {
            fclose(g_log_file);
        }
        g_log_file = fp;
        fprintf(g_log_file, "\n=== ChupathingyCE XB1 UWP D3D11 (FL 10_1) log opened ===\n");
    }
}

bool directory_writable(const std::filesystem::path &root)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(root.parent_path(), ec)) {
        return false;
    }
    std::filesystem::create_directories(root, ec);
    if (ec) {
        return false;
    }
    const auto probe = root / (L".xb1-write-probe-" + std::to_wstring(GetCurrentProcessId()));
    std::ofstream out(probe, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.put('1');
    out.close();
    if (!out) {
        return false;
    }
    std::filesystem::remove(probe, ec);
    return !ec;
}

bool has_ui_map(const std::filesystem::path &root)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(root / L"maps" / L"ui.map", ec);
}

void copy_cstr(char *dst, size_t dst_size, const std::string &src)
{
    if (!dst || dst_size == 0) {
        return;
    }
    strncpy_s(dst, dst_size, src.c_str(), _TRUNCATE);
}

} // namespace

extern "C" void uwp_xb1_logf(const char *format, ...)
{
    char buffer[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    std::lock_guard<std::mutex> guard(g_log_mutex);
    OutputDebugStringA(buffer);
    OutputDebugStringA("\n");
    if (g_log_file) {
        fprintf(g_log_file, "%s\n", buffer);
        fflush(g_log_file);
    }
}

extern "C" void uwp_xb1_get_backbuffer_size(int *width, int *height)
{
    if (width) {
        *width = g_backbuffer_width;
    }
    if (height) {
        *height = g_backbuffer_height;
    }
}

extern "C" unsigned long long uwp_xb1_memory_limit_bytes(void)
{
    try {
        return static_cast<unsigned long long>(MemoryManager::AppMemoryUsageLimit());
    } catch (...) {
        return 5ULL * 1024ULL * 1024ULL * 1024ULL;
    }
}

extern "C" int uwp_xb1_get_local_root(char *buffer, size_t size)
{
    if (!buffer || size == 0) {
        return 0;
    }
    try {
        const auto local_folder = ApplicationData::Current().LocalFolder().Path();
        const auto root = std::filesystem::path(local_folder.c_str()) / L"Warthog";
        std::error_code ec;
        std::filesystem::create_directories(root, ec);
        copy_cstr(buffer, size, wide_to_utf8(root.wstring()));
        return buffer[0] != '\0';
    } catch (...) {
        return 0;
    }
}

extern "C" void *uwp_xb1_get_core_window_from_sdl(void *sdl_window)
{
#if defined(UWP_XB1_USE_SDL3)
    if (!sdl_window) {
        return nullptr;
    }
    return SDL_GetPointerProperty(SDL_GetWindowProperties(static_cast<SDL_Window *>(sdl_window)),
                                  SDL_PROP_WINDOW_WINRT_WINDOW_POINTER, nullptr);
#else
    (void)sdl_window;
    if (auto cw = CoreWindow::GetForCurrentThread()) {
        return winrt::get_unknown(cw);
    }
    return nullptr;
#endif
}

extern "C" int uwp_xb1_probe_storage(char *data_root, size_t data_root_size,
                                     char *save_root, size_t save_root_size,
                                     int *out_has_ui_map)
{
    const auto local_folder = ApplicationData::Current().LocalFolder().Path();
    const std::filesystem::path legacy_internal = std::filesystem::path(local_folder.c_str()) / L"Warthog";
    std::filesystem::path writable_root = legacy_internal;
    open_log_file(legacy_internal);

    const bool is_xbox = AnalyticsInfo::VersionInfo().DeviceFamily() == L"Windows.Xbox";
    const std::filesystem::path dev_files_root = LR"(D:\DevelopmentFiles\Warthog)";
    if (is_xbox && directory_writable(dev_files_root)) {
        writable_root = dev_files_root;
        open_log_file(writable_root);
        uwp_xb1_logf("storage: using Xbox internal development root %s", wide_to_utf8(writable_root.wstring()).c_str());
    } else {
        uwp_xb1_logf("storage: using LocalState root %s", wide_to_utf8(writable_root.wstring()).c_str());
    }

    std::vector<std::filesystem::path> candidates{writable_root};
    if (writable_root != legacy_internal) {
        candidates.push_back(legacy_internal);
    }
    for (wchar_t drive = L'D'; drive <= L'Z'; ++drive) {
        if (is_xbox && drive == L'D') {
            continue;
        }
        std::wstring root_str{drive, L':', L'\\'};
        std::filesystem::path usb_root = std::filesystem::path(root_str) / L"Warthog";
        std::error_code ec;
        if (std::filesystem::is_directory(usb_root, ec)) {
            candidates.push_back(usb_root);
        }
    }

    std::filesystem::path selected = writable_root;
    int found_maps = 0;
    for (const auto &candidate : candidates) {
        if (has_ui_map(candidate)) {
            selected = candidate;
            found_maps = 1;
            break;
        }
    }

    std::error_code ec;
    std::filesystem::create_directories(writable_root / L"save", ec);
    std::filesystem::create_directories(writable_root / L"logs", ec);
    std::filesystem::create_directories(writable_root / L"custom_maps", ec);

    copy_cstr(data_root, data_root_size, wide_to_utf8(selected.wstring()));
    copy_cstr(save_root, save_root_size, wide_to_utf8((writable_root / L"save").wstring()));
    if (out_has_ui_map) {
        *out_has_ui_map = found_maps;
    }
    uwp_xb1_logf("storage: data_root=%s save_root=%s has_ui_map=%d",
                 data_root ? data_root : "", save_root ? save_root : "", found_maps);
    return 1;
}

#if !defined(UWP_XB1_STANDALONE_SMOKE) && defined(UWP_XB1_USE_SDL3)

extern "C" int SDL_main(int, char **)
{
    char data_root[512] = {0};
    char save_root[512] = {0};
    int found_maps = 0;

    uwp_xb1_probe_storage(data_root, sizeof(data_root), save_root, sizeof(save_root), &found_maps);

    const unsigned long long mem_limit = uwp_xb1_memory_limit_bytes();
    uwp_xb1_logf("engine: starting full ChupathingyCE (memory_limit=%.2f GiB, has_ui_map=%d)",
                 static_cast<double>(mem_limit) / (1024.0 * 1024.0 * 1024.0), found_maps);

    std::filesystem::path save_path = std::filesystem::path(winrt::to_hstring(save_root).c_str());
    std::filesystem::path logs_dir = save_path.parent_path() / L"logs";
    std::error_code ec;
    std::filesystem::create_directories(logs_dir, ec);
    std::filesystem::path halo_log = logs_dir / L"halo.log";
    CREATEFILE2_EXTENDED_PARAMETERS ext = {};
    ext.dwSize = sizeof(ext);
    ext.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    HANDLE hstderr = CreateFile2(halo_log.c_str(), GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 CREATE_ALWAYS, &ext);
    if (hstderr != INVALID_HANDLE_VALUE) {
        int fd = _open_osfhandle(reinterpret_cast<intptr_t>(hstderr), _O_WRONLY | _O_TEXT);
        if (fd != -1) {
            if (_dup2(fd, _fileno(stderr)) == 0) {
                setvbuf(stderr, nullptr, _IONBF, 0);
            }
            _close(fd);
        } else {
            CloseHandle(hstderr);
        }
    }

    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "1");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");

    _putenv_s("HALO_DATA_ROOT", data_root);
    _putenv_s("HALO_SAVE_ROOT", save_root);
    _putenv_s("HALO_LOG_ROOT", wide_to_utf8(logs_dir.wstring()).c_str());
    _putenv_s("HALO_RENDERER", "d3d11");
    _putenv_s("HALO_BGFX_RENDER_THREAD", "1");
    _putenv_s("HALO_DISPLAY_MODE", "fullscreen");
    _putenv_s("HALO_ANTI_ALIASING", "off");
    _putenv_s("HALO_UPDATE_AUTO", "false");
    _putenv_s("HALO_CRASH_REPORTS", "no");
    _putenv_s("HALO_NET_ALLOW_UPNP", "false");

    wchar_t module_path[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, module_path, MAX_PATH)) {
        auto brokers = std::filesystem::path(module_path).parent_path() / L"brokers.txt";
        if (std::filesystem::is_regular_file(brokers, ec)) {
            _putenv_s("HALO_NET_BROKERS_FILE", wide_to_utf8(brokers.wstring()).c_str());
        }
    }

    uwp_xb1_logf("engine: entering halo_uwp_main() with HALO_RENDERER=d3d11");
    return halo_uwp_main();
}

namespace bx {
struct WriterI;
class Error;
}

namespace bimg {
struct WicContainer {
    enum Enum { Png };
};
struct TextureFormat {
    enum Enum { Unknown };
};
int32_t imageEncodeWic(bx::WriterI *, WicContainer::Enum, uint32_t, uint32_t, uint32_t,
                       const void *, TextureFormat::Enum, bool, bx::Error *)
{
    return 0;
}
} // namespace bimg

#endif
