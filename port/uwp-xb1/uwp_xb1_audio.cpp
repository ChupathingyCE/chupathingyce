// Xbox One UWP MTA WASAPI audio output for ChupathingyCE (console_audio_start).
// Runs ActivateAudioInterfaceAsync and IAudioClient on a dedicated MTA thread
// so WinRT's UI STA thread is never blocked or deadlocked.

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Devices.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000u
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000u
#endif

extern "C" void platform_log(const char *format, ...);
extern "C" int thread_stop_requested(void);

namespace {

using Microsoft::WRL::ComPtr;

using MixFn = void (*)(float *output, unsigned long frames);

constexpr unsigned long kMixChunkFrames = 256;
constexpr wchar_t kDefaultRenderFallbackId[] = L"{E6327CAD-DCEC-4949-AE8A-991E976A79D2}";
constexpr GUID kSubtypeIeeeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
constexpr GUID kSubtypePcm       = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

// Lightweight agile COM completion handler for ActivateAudioInterfaceAsync.
class WasapiActivationHandler final
    : public IActivateAudioInterfaceCompletionHandler
    , public IAgileObject
{
public:
    WasapiActivationHandler() : ref_count_(1), activate_hr_(E_FAIL)
    {
        done_event_ = CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
    }

    ~WasapiActivationHandler()
    {
        if (done_event_)
            CloseHandle(done_event_);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IActivateAudioInterfaceCompletionHandler))
        {
            *ppv = static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
            AddRef();
            return S_OK;
        }
        if (riid == __uuidof(IAgileObject))
        {
            *ppv = static_cast<IAgileObject *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return static_cast<ULONG>(InterlockedIncrement(&ref_count_));
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        ULONG count = static_cast<ULONG>(InterlockedDecrement(&ref_count_));
        if (count == 0)
            delete this;
        return count;
    }

    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *op) override
    {
        HRESULT hr_activate = E_FAIL;
        ComPtr<IUnknown> activated;
        HRESULT hr = op ? op->GetActivateResult(&hr_activate, &activated) : E_POINTER;
        if (SUCCEEDED(hr) && SUCCEEDED(hr_activate) && activated)
        {
            activate_hr_ = activated.As(&client_);
        }
        else
        {
            activate_hr_ = FAILED(hr) ? hr : hr_activate;
        }
        if (done_event_)
            SetEvent(done_event_);
        return S_OK;
    }

    HANDLE done_event() const { return done_event_; }
    HRESULT activate_hr() const { return activate_hr_; }
    ComPtr<IAudioClient> take_client() { return client_; }

private:
    volatile LONG ref_count_;
    HANDLE done_event_;
    HRESULT activate_hr_;
    ComPtr<IAudioClient> client_;
};

struct AudioThreadState
{
    int rate = 48000;
    int channels = 2;
    MixFn mix = nullptr;
    std::atomic<bool> running{false};
};

static AudioThreadState g_audio;

static bool is_ieee_float_format(const WAVEFORMATEX *wf)
{
    if (!wf)
        return false;
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        return true;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
    {
        const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(wf);
        return IsEqualGUID(ext->SubFormat, kSubtypeIeeeFloat) != 0;
    }
    return false;
}

static bool is_pcm16_format(const WAVEFORMATEX *wf)
{
    if (!wf || wf->wBitsPerSample != 16)
        return false;
    if (wf->wFormatTag == WAVE_FORMAT_PCM)
        return true;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
    {
        const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(wf);
        return IsEqualGUID(ext->SubFormat, kSubtypePcm) != 0;
    }
    return false;
}

static void mix_into_output(MixFn mix_fn, int src_channels, BYTE *dst, UINT32 frames,
                            const WAVEFORMATEX *dst_fmt, bool direct_f32_stereo)
{
    float temp[kMixChunkFrames * 2];
    const int dst_channels = dst_fmt->nChannels > 0 ? dst_fmt->nChannels : 2;
    const bool dst_float = direct_f32_stereo || is_ieee_float_format(dst_fmt);
    const bool dst_pcm16 = !dst_float && is_pcm16_format(dst_fmt);
    UINT32 done = 0;

    while (done < frames)
    {
        UINT32 chunk = frames - done;
        if (chunk > kMixChunkFrames)
            chunk = kMixChunkFrames;

        if (direct_f32_stereo && src_channels == 2)
        {
            mix_fn(reinterpret_cast<float *>(dst) + static_cast<size_t>(done) * 2, chunk);
        }
        else
        {
            mix_fn(temp, chunk);
            if (dst_float)
            {
                float *out = reinterpret_cast<float *>(dst) + static_cast<size_t>(done) * dst_channels;
                for (UINT32 f = 0; f < chunk; ++f)
                {
                    float l = temp[f * 2 + 0];
                    float r = temp[f * 2 + 1];
                    out[f * dst_channels + 0] = l;
                    if (dst_channels > 1)
                        out[f * dst_channels + 1] = r;
                    for (int ch = 2; ch < dst_channels; ++ch)
                        out[f * dst_channels + ch] = 0.0f;
                }
            }
            else if (dst_pcm16)
            {
                int16_t *out = reinterpret_cast<int16_t *>(dst) + static_cast<size_t>(done) * dst_channels;
                for (UINT32 f = 0; f < chunk; ++f)
                {
                    float l = std::clamp(temp[f * 2 + 0], -1.0f, 1.0f);
                    float r = std::clamp(temp[f * 2 + 1], -1.0f, 1.0f);
                    out[f * dst_channels + 0] = static_cast<int16_t>(l * 32767.0f);
                    if (dst_channels > 1)
                        out[f * dst_channels + 1] = static_cast<int16_t>(r * 32767.0f);
                    for (int ch = 2; ch < dst_channels; ++ch)
                        out[f * dst_channels + ch] = 0;
                }
            }
            else
            {
                std::memset(dst + static_cast<size_t>(done) * dst_fmt->nBlockAlign, 0,
                            static_cast<size_t>(chunk) * dst_fmt->nBlockAlign);
            }
        }
        done += chunk;
    }
}

static void pump_silent_ms(MixFn mix_fn, int rate, int ms)
{
    float scratch[kMixChunkFrames * 2];
    unsigned long remaining = static_cast<unsigned long>((static_cast<long long>(rate) * ms) / 1000);
    while (remaining > 0)
    {
        unsigned long chunk = remaining > kMixChunkFrames ? kMixChunkFrames : remaining;
        mix_fn(scratch, chunk);
        remaining -= chunk;
    }
}

static std::wstring query_default_render_device_id()
{
    try
    {
        auto id = winrt::Windows::Media::Devices::MediaDevice::GetDefaultAudioRenderId(
            winrt::Windows::Media::Devices::AudioDeviceRole::Default);
        if (!id.empty())
            return std::wstring(id.c_str());
    }
    catch (...)
    {
    }
    return std::wstring(kDefaultRenderFallbackId);
}

static HRESULT activate_wasapi_client(ComPtr<IAudioClient> &out_client)
{
    std::wstring device_id = query_default_render_device_id();
    ComPtr<WasapiActivationHandler> handler;
    handler.Attach(new WasapiActivationHandler());
    if (!handler->done_event())
        return E_OUTOFMEMORY;

    ComPtr<IActivateAudioInterfaceAsyncOperation> op;
    HRESULT hr = ActivateAudioInterfaceAsync(
        device_id.c_str(),
        __uuidof(IAudioClient),
        nullptr,
        handler.Get(),
        &op);
    if (FAILED(hr))
        return hr;

    DWORD wait_res = WaitForSingleObjectEx(handler->done_event(), 3000, FALSE);
    if (wait_res != WAIT_OBJECT_0)
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if (FAILED(handler->activate_hr()))
        return handler->activate_hr();

    out_client = handler->take_client();
    return out_client ? S_OK : E_POINTER;
}

static DWORD WINAPI wasapi_thread_main(LPVOID)
{
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    WAVEFORMATEX desired = {};
    desired.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    desired.nChannels = static_cast<WORD>(g_audio.channels);
    desired.nSamplesPerSec = static_cast<DWORD>(g_audio.rate);
    desired.wBitsPerSample = 32;
    desired.nBlockAlign = desired.nChannels * (desired.wBitsPerSample / 8);
    desired.nAvgBytesPerSec = desired.nSamplesPerSec * desired.nBlockAlign;
    desired.cbSize = 0;

    bool logged_failure = false;

    while (!thread_stop_requested())
    {
        ComPtr<IAudioClient> client;
        HRESULT hr = activate_wasapi_client(client);
        if (FAILED(hr) || !client)
        {
            if (!logged_failure)
            {
                platform_log("wasapi: ActivateAudioInterfaceAsync failed (hr=0x%08x); falling back to silent clock",
                             static_cast<unsigned>(hr));
                logged_failure = true;
            }
            for (int i = 0; i < 100 && !thread_stop_requested(); ++i)
            {
                Sleep(10);
                pump_silent_ms(g_audio.mix, g_audio.rate, 10);
            }
            continue;
        }

        WAVEFORMATEX *mix_fmt = nullptr;
        const WAVEFORMATEX *active_fmt = &desired;
        bool direct_f32_stereo = true;
        // 20 ms shared-mode buffer (in 100-ns units)
        constexpr REFERENCE_TIME kBufferDuration = 200000;

        DWORD stream_flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK
                           | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
                           | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, stream_flags, kBufferDuration, 0, &desired, nullptr);
        if (FAILED(hr))
        {
            // Fallback to the device's native mix format with software channel/format conversion
            HRESULT fmt_hr = client->GetMixFormat(&mix_fmt);
            if (SUCCEEDED(fmt_hr) && mix_fmt)
            {
                active_fmt = mix_fmt;
                direct_f32_stereo = (mix_fmt->nChannels == 2 && mix_fmt->nSamplesPerSec == desired.nSamplesPerSec &&
                                     is_ieee_float_format(mix_fmt));
                hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                        kBufferDuration, 0, mix_fmt, nullptr);
            }
        }

        UINT32 buffer_frames = 0;
        ComPtr<IAudioRenderClient> render_client;
        HANDLE buffer_event = nullptr;

        if (SUCCEEDED(hr))
            hr = client->GetBufferSize(&buffer_frames);
        if (SUCCEEDED(hr))
        {
            buffer_event = CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS);
            if (!buffer_event)
                hr = E_OUTOFMEMORY;
        }
        if (SUCCEEDED(hr))
            hr = client->SetEventHandle(buffer_event);
        if (SUCCEEDED(hr))
            hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void **>(render_client.GetAddressOf()));

        if (FAILED(hr) || !render_client || buffer_frames == 0)
        {
            if (!logged_failure)
            {
                platform_log("wasapi: IAudioClient init failed (hr=0x%08x); falling back to silent clock",
                             static_cast<unsigned>(hr));
                logged_failure = true;
            }
            if (buffer_event)
                CloseHandle(buffer_event);
            if (mix_fmt)
                CoTaskMemFree(mix_fmt);
            for (int i = 0; i < 100 && !thread_stop_requested(); ++i)
            {
                Sleep(10);
                pump_silent_ms(g_audio.mix, g_audio.rate, 10);
            }
            continue;
        }

        // Prime initial buffer with silence before starting
        BYTE *initial_data = nullptr;
        if (SUCCEEDED(render_client->GetBuffer(buffer_frames, &initial_data)) && initial_data)
        {
            std::memset(initial_data, 0, static_cast<size_t>(buffer_frames) * active_fmt->nBlockAlign);
            render_client->ReleaseBuffer(buffer_frames, AUDCLNT_BUFFERFLAGS_SILENT);
        }

        hr = client->Start();
        if (SUCCEEDED(hr))
        {
            logged_failure = false;
            platform_log("wasapi: started shared MTA stream (%lu Hz, %u ch, %u-bit, buf=%u frames, direct=%d)",
                         static_cast<unsigned long>(active_fmt->nSamplesPerSec),
                         static_cast<unsigned>(active_fmt->nChannels),
                         static_cast<unsigned>(active_fmt->wBitsPerSample),
                         static_cast<unsigned>(buffer_frames),
                         direct_f32_stereo ? 1 : 0);

            while (!thread_stop_requested())
            {
                DWORD wait_res = WaitForSingleObjectEx(buffer_event, 100, FALSE);
                if (thread_stop_requested())
                    break;
                if (wait_res != WAIT_OBJECT_0 && wait_res != WAIT_TIMEOUT)
                    break;

                UINT32 padding = 0;
                hr = client->GetCurrentPadding(&padding);
                if (FAILED(hr))
                    break;
                if (padding >= buffer_frames)
                    continue;

                UINT32 avail = buffer_frames - padding;
                BYTE *data = nullptr;
                hr = render_client->GetBuffer(avail, &data);
                if (FAILED(hr))
                    break;
                if (data)
                {
                    mix_into_output(g_audio.mix, g_audio.channels, data, avail, active_fmt, direct_f32_stereo);
                }
                hr = render_client->ReleaseBuffer(avail, 0);
                if (FAILED(hr))
                    break;
            }

            client->Stop();
            if (!thread_stop_requested())
            {
                platform_log("wasapi: stream interrupted (hr=0x%08x); reconnecting", static_cast<unsigned>(hr));
            }
        }
        else if (!logged_failure)
        {
            platform_log("wasapi: IAudioClient::Start failed (hr=0x%08x)", static_cast<unsigned>(hr));
            logged_failure = true;
        }

        CloseHandle(buffer_event);
        if (mix_fmt)
            CoTaskMemFree(mix_fmt);

        if (!thread_stop_requested())
            Sleep(250);
    }

    if (SUCCEEDED(com_hr))
        CoUninitialize();
    g_audio.running.store(false);
    return 0;
}

} // namespace

extern "C" int console_audio_start(int rate, int channels, void (*mix_fn)(float *output, unsigned long frames))
{
    if (!mix_fn || rate <= 0 || channels <= 0)
        return 0;
    if (g_audio.running.exchange(true))
        return 1;

    g_audio.rate = rate;
    g_audio.channels = channels;
    g_audio.mix = mix_fn;

    HANDLE thread = CreateThread(nullptr, 0, wasapi_thread_main, nullptr, 0, nullptr);
    if (!thread)
    {
        g_audio.running.store(false);
        return 0;
    }
    CloseHandle(thread);
    return 1;
}
