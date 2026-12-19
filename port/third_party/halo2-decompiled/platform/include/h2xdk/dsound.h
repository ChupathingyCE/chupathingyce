/* h2xdk/dsound.h: DirectSound (the Xbox's), XMediaObject and WMA
   declarations the Halo 2 decompilation uses. Our own declarations, NOT an
   XDK header: from the public DirectSound/DirectX 8 documentation, public
   Xbox audio documentation (xboxdevwiki), the field names and calls in
   upstream src/, and docs/xdk-inventory.csv. The C++ method wrappers are
   our own and forward to the C entry points, which the platform layer
   implements (for now as logged silent stubs). */
#ifndef H2XDK_DSOUND_H
#define H2XDK_DSOUND_H

#include "../win32_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tWAVEFORMATEX {
	WORD wFormatTag;
	WORD nChannels;
	DWORD nSamplesPerSec;
	DWORD nAvgBytesPerSec;
	WORD nBlockAlign;
	WORD wBitsPerSample;
	WORD cbSize;
} WAVEFORMATEX, *PWAVEFORMATEX, *LPWAVEFORMATEX;
typedef const WAVEFORMATEX *LPCWAVEFORMATEX;
typedef struct xbox_adpcmwaveformat_tag { WAVEFORMATEX wfx; WORD wSamplesPerBlock; } XBOXADPCMWAVEFORMAT, *PXBOXADPCMWAVEFORMAT, *LPXBOXADPCMWAVEFORMAT;
#define WAVE_FORMAT_PCM 1
#define WAVE_FORMAT_XBOX_ADPCM 0x0069

typedef struct _DSMIXBINVOLUMEPAIR { DWORD dwMixBin; LONG lVolume; } DSMIXBINVOLUMEPAIR, *LPDSMIXBINVOLUMEPAIR;
typedef const DSMIXBINVOLUMEPAIR *LPCDSMIXBINVOLUMEPAIR;
typedef struct _DSMIXBINS { DWORD dwMixBinCount; LPCDSMIXBINVOLUMEPAIR lpMixBinVolumePairs; } DSMIXBINS, *LPDSMIXBINS;
typedef const DSMIXBINS *LPCDSMIXBINS;

typedef struct _DSBUFFERDESC {
	DWORD dwSize;
	DWORD dwFlags;
	DWORD dwBufferBytes;
	LPWAVEFORMATEX lpwfxFormat;
	LPCDSMIXBINS lpMixBins;
	DWORD dwInputMixBin;
} DSBUFFERDESC, *LPDSBUFFERDESC;
typedef const DSBUFFERDESC *LPCDSBUFFERDESC;

typedef struct _XMEDIAPACKET {
	LPVOID pvBuffer;
	DWORD dwMaxSize;
	PDWORD pdwCompletedSize;
	PDWORD pdwStatus;
	union { HANDLE hCompletionEvent; PVOID pContext; };
	PLONGLONG prtTimestamp;
} XMEDIAPACKET, *PXMEDIAPACKET, *LPXMEDIAPACKET;
typedef const XMEDIAPACKET *LPCXMEDIAPACKET;
#define XMEDIAPACKET_STATUS_SUCCESS S_OK
#define XMEDIAPACKET_STATUS_PENDING E_PENDING
#define XMEDIAPACKET_STATUS_FLUSHED E_ABORT
#define XMEDIAPACKET_STATUS_FAILURE E_FAIL
typedef struct _XMEDIAINFO { DWORD dwFlags; DWORD dwInputSize; DWORD dwOutputSize; DWORD dwMaxLookahead; } XMEDIAINFO, *PXMEDIAINFO, *LPXMEDIAINFO;
typedef void (CALLBACK *LPFNXMOCALLBACK)(LPVOID stream_context, LPVOID packet_context, DWORD status);

typedef struct _DSSTREAMDESC {
	DWORD dwFlags;
	DWORD dwMaxAttachedPackets;
	LPWAVEFORMATEX lpwfxFormat;
	LPFNXMOCALLBACK lpfnCallback;
	LPVOID lpvContext;
	LPCDSMIXBINS lpMixBins;
} DSSTREAMDESC, *LPDSSTREAMDESC;
typedef const DSSTREAMDESC *LPCDSSTREAMDESC;

typedef struct _DSCAPS { DWORD dwFree2DBuffers; DWORD dwFree3DBuffers; DWORD dwFreeBufferSGEs; DWORD dwMemoryAllocated; } DSCAPS, *LPDSCAPS;
typedef struct _DSFILTERDESC { DWORD dwMode; DWORD dwQCoefficient; DWORD adwCoefficients[4]; } DSFILTERDESC, *LPDSFILTERDESC;
typedef const DSFILTERDESC *LPCDSFILTERDESC;
typedef struct _DSLFODESC { DWORD dwLFO; DWORD dwDelay; DWORD dwDelta; LONG lPitchModulation; LONG lFilterCutOffRange; LONG lAmplitudeModulation; } DSLFODESC, *LPDSLFODESC;
typedef const DSLFODESC *LPCDSLFODESC;
typedef struct _DSENVELOPEDESC {
	DWORD dwEG;
	DWORD dwMode;
	DWORD dwDelay;
	DWORD dwAttack;
	DWORD dwHold;
	DWORD dwDecay;
	DWORD dwRelease;
	DWORD dwSustain;
	LONG lPitchScale;
	LONG lFilterCutOff;
} DSENVELOPEDESC, *LPDSENVELOPEDESC;
typedef const DSENVELOPEDESC *LPCDSENVELOPEDESC;
typedef struct _DSI3DL2OBSTRUCTION { LONG lHFLevel; FLOAT flLFRatio; } DSI3DL2OBSTRUCTION;
typedef struct _DSI3DL2OCCLUSION { LONG lHFLevel; FLOAT flLFRatio; } DSI3DL2OCCLUSION;
typedef struct _DSI3DL2BUFFER {
	LONG lDirect;
	LONG lDirectHF;
	LONG lRoom;
	LONG lRoomHF;
	FLOAT flRoomRolloffFactor;
	DSI3DL2OBSTRUCTION Obstruction;
	DSI3DL2OCCLUSION Occlusion;
} DSI3DL2BUFFER, *LPDSI3DL2BUFFER;
typedef const DSI3DL2BUFFER *LPCDSI3DL2BUFFER;
typedef struct _DSI3DL2LISTENER {
	LONG lRoom;
	LONG lRoomHF;
	FLOAT flRoomRolloffFactor;
	FLOAT flDecayTime;
	FLOAT flDecayHFRatio;
	LONG lReflections;
	FLOAT flReflectionsDelay;
	LONG lReverb;
	FLOAT flReverbDelay;
	FLOAT flDiffusion;
	FLOAT flDensity;
	FLOAT flHFReference;
} DSI3DL2LISTENER, *LPDSI3DL2LISTENER;
typedef struct _DSEFFECTMAP { LPVOID lpvCodeSegment; DWORD dwCodeSize; LPVOID lpvStateSegment; DWORD dwStateSize; LPVOID lpvYMemorySegment; DWORD dwYMemorySize; LPVOID lpvScratchSegment; DWORD dwScratchSize; } DSEFFECTMAP;
typedef struct _DSEFFECTIMAGEDESC { DWORD dwEffectCount; DWORD dwTotalScratchSize; DSEFFECTMAP aEffectMaps[1]; } DSEFFECTIMAGEDESC, *LPDSEFFECTIMAGEDESC;
typedef struct _DSEFFECTIMAGELOC { DWORD dwI3DL2ReverbIndex; DWORD dwCrosstalkIndex; } DSEFFECTIMAGELOC, *LPDSEFFECTIMAGELOC;
typedef const DSEFFECTIMAGELOC *LPCDSEFFECTIMAGELOC;
typedef struct _DSFX_HIGH_LEVEL_EFFECT_DESCRIPTION { DWORD effectType; DSI3DL2LISTENER I3DL2Reverb; } DSFX_HIGH_LEVEL_EFFECT_DESCRIPTION, *LPDSFX_HIGH_LEVEL_EFFECT_DESCRIPTION;
typedef const DSFX_HIGH_LEVEL_EFFECT_DESCRIPTION *LPCDSFX_HIGH_LEVEL_EFFECT_DESCRIPTION;
#define DSFX_EFFECT_TYPE_I3DL2REVERB 1
typedef struct _DSVOICEPROPS { DWORD dwMixBinCount; DSMIXBINVOLUMEPAIR MixBinVolumePairs[8]; LONG lPitch; LONG l3DDistanceVolume; LONG l3DConeVolume; LONG l3DDopplerPitch; LONG lI3DL2DirectVolume; LONG lI3DL2RoomVolume; } DSVOICEPROPS, *LPDSVOICEPROPS;
typedef struct _D3DVECTOR_DS { FLOAT x, y, z; } DSVECTOR_;

#define DSBCAPS_CTRL3D 0x00000010
#define DSBCAPS_CTRLFREQUENCY 0x00000020
#define DSBCAPS_CTRLVOLUME 0x00000080
#define DSBCAPS_CTRLPOSITIONNOTIFY 0x00000100
#define DSBCAPS_MIXIN 0x00002000
#define DSBCAPS_MUTE3DATMAXDISTANCE 0x00020000
#define DSBCAPS_LOCDEFER 0x00040000
#define DSBCAPS_FXIN 0x00080000
#define DSBCAPS_FXIN2 0x00100000
#define DSSTREAMCAPS_CTRL3D DSBCAPS_CTRL3D
#define DSSTREAMCAPS_MUTE3DATMAXDISTANCE DSBCAPS_MUTE3DATMAXDISTANCE
#define DSSTREAMCAPS_LOCDEFER DSBCAPS_LOCDEFER
#define DSSTREAMCAPS_NOMERGE 0x20000000
#define DSSTREAMCAPS_ACCURATENOTIFY 0x40000000
#define DSBPLAY_LOOPING 0x00000001
#define DSBPLAY_FROMSTART 0x00000002
#define DSBPLAY_SYNCHPLAYBACK 0x00000004
#define DSBPAUSE_RESUME 0
#define DSBPAUSE_PAUSE 1
#define DSBPAUSE_SYNCHPLAYBACK 2
#define DSBSTATUS_PLAYING 0x00000001
#define DSBSTATUS_LOOPING 0x00000004
#define DSBSTATUS_PAUSED 0x00000010
#define DSSTREAMPAUSE_RESUME 0
#define DSSTREAMPAUSE_PAUSE 1
#define DSSTREAMPAUSE_SYNCHPLAYBACK 2
#define DSSTREAMSTATUS_READY 0x00000001
#define DSSTREAMSTATUS_PLAYING 0x00010000
#define DSSTREAMSTATUS_PAUSED 0x00020000
#define DSSTREAMSTATUS_STARVED 0x00040000
#define DSSTREAMSTATUS_ENVELOPE 0x00080000
#define DSSTREAMFLUSHEX_IMMEDIATE 0x00000000
#define DSSTREAMFLUSHEX_ASYNC 0x00000001
#define DSSTREAMFLUSHEX_ENVELOPE 0x00000002
#define DSSTREAMFLUSHEX_ENVELOPE2 0x00000004
#define DS3D_IMMEDIATE 0x00000000
#define DS3D_DEFERRED 0x00000001
#define DSFX_IMMEDIATE 0x00000000
#define DSFX_DEFERRED 0x00000001
#define DSFILTER_MODE_BYPASS 0x00000000
#define DSFILTER_MODE_DLS2 0x00000001
#define DSFILTER_MODE_PARAMEQ 0x00000002
#define DSFILTER_MODE_MULTI 0x00000003
#define DSEG_AMPLITUDE 0x00000000
#define DSEG_MULTI 0x00000001
#define DSEG_MODE_DISABLE 0x00000000
#define DSEG_MODE_DELAY 0x00000001
#define DSEG_MODE_ATTACK 0x00000002
#define DSEG_MODE_HOLD 0x00000003
#define DSEG_MODE_DECAY 0x00000004
#define DSEG_MODE_SUSTAIN 0x00000005
#define DSEG_MODE_RELEASE 0x00000006
#define DSLFO_MULTI 0
#define DSLFO_PITCH 1
#define DSBVOLUME_MIN (-10000)
#define DSBVOLUME_MAX 0
#define DSMIXBIN_FRONT_LEFT 0
#define DSMIXBIN_FRONT_RIGHT 1
#define DSMIXBIN_FRONT_CENTER 2
#define DSMIXBIN_LOW_FREQUENCY 3
#define DSMIXBIN_BACK_LEFT 4
#define DSMIXBIN_BACK_RIGHT 5
#define DSMIXBIN_XTLK_FRONT_LEFT 6
#define DSMIXBIN_XTLK_FRONT_RIGHT 7
#define DSMIXBIN_XTLK_BACK_LEFT 8
#define DSMIXBIN_XTLK_BACK_RIGHT 9
#define DSMIXBIN_I3DL2 10
#define DSMIXBIN_FXSEND_0 11
#define XAUDIO_DOWNLOADFX_EXTERNFILE 0x00000000
#define XAUDIO_DOWNLOADFX_XBESECTION 0x00000001

struct IDirectSound;
struct IDirectSoundBuffer;
struct IDirectSoundStream;
typedef struct IDirectSound IDirectSound, *LPDIRECTSOUND;
typedef struct IDirectSoundBuffer IDirectSoundBuffer, *LPDIRECTSOUNDBUFFER;
typedef struct IDirectSoundStream IDirectSoundStream, *LPDIRECTSOUNDSTREAM;
typedef struct IUnknown *LPUNKNOWN;

HRESULT WINAPI DirectSoundCreate(LPVOID guid, LPDIRECTSOUND *direct_sound, LPUNKNOWN outer);
HRESULT WINAPI DirectSoundCreateBuffer(LPCDSBUFFERDESC description, LPDIRECTSOUNDBUFFER *buffer);
HRESULT WINAPI DirectSoundCreateStream(LPCDSSTREAMDESC description, LPDIRECTSOUNDSTREAM *stream);
VOID WINAPI DirectSoundDoWork(void);
HRESULT WINAPI XAudioDownloadEffectsImage(LPCSTR image, LPCDSEFFECTIMAGELOC location, DWORD flags, LPDSEFFECTIMAGEDESC *description);
HRESULT WINAPI XAudioSetEffectData(DWORD effect, LPCDSFX_HIGH_LEVEL_EFFECT_DESCRIPTION data, LPVOID reserved);

ULONG WINAPI IDirectSound_AddRef(LPDIRECTSOUND self);
ULONG WINAPI IDirectSound_Release(LPDIRECTSOUND self);
HRESULT WINAPI IDirectSound_GetCaps(LPDIRECTSOUND self, LPDSCAPS caps);
HRESULT WINAPI IDirectSound_CreateSoundBuffer(LPDIRECTSOUND self, LPCDSBUFFERDESC description, LPDIRECTSOUNDBUFFER *buffer, LPUNKNOWN outer);
HRESULT WINAPI IDirectSound_CreateSoundStream(LPDIRECTSOUND self, LPCDSSTREAMDESC description, LPDIRECTSOUNDSTREAM *stream, LPUNKNOWN outer);
HRESULT WINAPI IDirectSound_SetMixBinHeadroom(LPDIRECTSOUND self, DWORD mixbin, DWORD headroom);
HRESULT WINAPI IDirectSound_SetPosition(LPDIRECTSOUND self, FLOAT x, FLOAT y, FLOAT z, DWORD apply);
HRESULT WINAPI IDirectSound_SetVelocity(LPDIRECTSOUND self, FLOAT x, FLOAT y, FLOAT z, DWORD apply);
HRESULT WINAPI IDirectSound_SetOrientation(LPDIRECTSOUND self, FLOAT xf, FLOAT yf, FLOAT zf, FLOAT xt, FLOAT yt, FLOAT zt, DWORD apply);
HRESULT WINAPI IDirectSound_SetDistanceFactor(LPDIRECTSOUND self, FLOAT factor, DWORD apply);
HRESULT WINAPI IDirectSound_SetRolloffFactor(LPDIRECTSOUND self, FLOAT factor, DWORD apply);
HRESULT WINAPI IDirectSound_SetDopplerFactor(LPDIRECTSOUND self, FLOAT factor, DWORD apply);
HRESULT WINAPI IDirectSound_SetI3DL2Listener(LPDIRECTSOUND self, const DSI3DL2LISTENER *listener, DWORD apply);
HRESULT WINAPI IDirectSound_CommitDeferredSettings(LPDIRECTSOUND self);
HRESULT WINAPI IDirectSound_SetEffectData(LPDIRECTSOUND self, DWORD effect, DWORD offset, LPCVOID data, DWORD size, DWORD apply);
HRESULT WINAPI IDirectSound_GetEffectData(LPDIRECTSOUND self, DWORD effect, DWORD offset, LPVOID data, DWORD size);
HRESULT WINAPI IDirectSound_SynchPlayback(LPDIRECTSOUND self);
HRESULT WINAPI IDirectSound_GetSpeakerConfig(LPDIRECTSOUND self, LPDWORD config);

ULONG WINAPI IDirectSoundBuffer_AddRef(LPDIRECTSOUNDBUFFER self);
ULONG WINAPI IDirectSoundBuffer_Release(LPDIRECTSOUNDBUFFER self);
HRESULT WINAPI IDirectSoundBuffer_SetBufferData(LPDIRECTSOUNDBUFFER self, LPVOID data, DWORD size);
HRESULT WINAPI IDirectSoundBuffer_SetPlayRegion(LPDIRECTSOUNDBUFFER self, DWORD offset, DWORD length);
HRESULT WINAPI IDirectSoundBuffer_SetLoopRegion(LPDIRECTSOUNDBUFFER self, DWORD offset, DWORD length);
HRESULT WINAPI IDirectSoundBuffer_GetStatus(LPDIRECTSOUNDBUFFER self, LPDWORD status);
HRESULT WINAPI IDirectSoundBuffer_GetCurrentPosition(LPDIRECTSOUNDBUFFER self, LPDWORD play, LPDWORD write);
HRESULT WINAPI IDirectSoundBuffer_SetCurrentPosition(LPDIRECTSOUNDBUFFER self, DWORD position);
HRESULT WINAPI IDirectSoundBuffer_Play(LPDIRECTSOUNDBUFFER self, DWORD reserved1, DWORD reserved2, DWORD flags);
HRESULT WINAPI IDirectSoundBuffer_PlayEx(LPDIRECTSOUNDBUFFER self, LONGLONG timestamp, DWORD flags);
HRESULT WINAPI IDirectSoundBuffer_Stop(LPDIRECTSOUNDBUFFER self);
HRESULT WINAPI IDirectSoundBuffer_StopEx(LPDIRECTSOUNDBUFFER self, LONGLONG timestamp, DWORD flags);
HRESULT WINAPI IDirectSoundBuffer_Pause(LPDIRECTSOUNDBUFFER self, DWORD pause);
HRESULT WINAPI IDirectSoundBuffer_Lock(LPDIRECTSOUNDBUFFER self, DWORD offset, DWORD bytes, LPVOID *data1, LPDWORD size1, LPVOID *data2, LPDWORD size2, DWORD flags);
HRESULT WINAPI IDirectSoundBuffer_SetFrequency(LPDIRECTSOUNDBUFFER self, DWORD frequency);
HRESULT WINAPI IDirectSoundBuffer_SetVolume(LPDIRECTSOUNDBUFFER self, LONG volume);
HRESULT WINAPI IDirectSoundBuffer_SetPitch(LPDIRECTSOUNDBUFFER self, LONG pitch);
HRESULT WINAPI IDirectSoundBuffer_SetHeadroom(LPDIRECTSOUNDBUFFER self, DWORD headroom);
HRESULT WINAPI IDirectSoundBuffer_SetMixBins(LPDIRECTSOUNDBUFFER self, LPCDSMIXBINS mixbins);
HRESULT WINAPI IDirectSoundBuffer_SetMixBinVolumes(LPDIRECTSOUNDBUFFER self, LPCDSMIXBINS mixbins);
HRESULT WINAPI IDirectSoundBuffer_SetFilter(LPDIRECTSOUNDBUFFER self, LPCDSFILTERDESC filter);
HRESULT WINAPI IDirectSoundBuffer_SetLFO(LPDIRECTSOUNDBUFFER self, LPCDSLFODESC lfo);
HRESULT WINAPI IDirectSoundBuffer_SetEG(LPDIRECTSOUNDBUFFER self, LPCDSENVELOPEDESC envelope);
HRESULT WINAPI IDirectSoundBuffer_SetPosition(LPDIRECTSOUNDBUFFER self, FLOAT x, FLOAT y, FLOAT z, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetVelocity(LPDIRECTSOUNDBUFFER self, FLOAT x, FLOAT y, FLOAT z, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetMinDistance(LPDIRECTSOUNDBUFFER self, FLOAT distance, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetMaxDistance(LPDIRECTSOUNDBUFFER self, FLOAT distance, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetRolloffFactor(LPDIRECTSOUNDBUFFER self, FLOAT factor, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetDopplerFactor(LPDIRECTSOUNDBUFFER self, FLOAT factor, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetConeOutsideVolume(LPDIRECTSOUNDBUFFER self, LONG volume, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetI3DL2Source(LPDIRECTSOUNDBUFFER self, LPCDSI3DL2BUFFER source, DWORD apply);
HRESULT WINAPI IDirectSoundBuffer_SetOutputBuffer(LPDIRECTSOUNDBUFFER self, LPDIRECTSOUNDBUFFER output);
HRESULT WINAPI IDirectSoundBuffer_GetVoiceProperties(LPDIRECTSOUNDBUFFER self, LPDSVOICEPROPS properties);

ULONG WINAPI IDirectSoundStream_AddRef(LPDIRECTSOUNDSTREAM self);
ULONG WINAPI IDirectSoundStream_Release(LPDIRECTSOUNDSTREAM self);
HRESULT WINAPI IDirectSoundStream_GetInfo(LPDIRECTSOUNDSTREAM self, LPXMEDIAINFO info);
HRESULT WINAPI IDirectSoundStream_GetStatus(LPDIRECTSOUNDSTREAM self, LPDWORD status);
HRESULT WINAPI IDirectSoundStream_Process(LPDIRECTSOUNDSTREAM self, LPCXMEDIAPACKET input, LPCXMEDIAPACKET output);
HRESULT WINAPI IDirectSoundStream_Discontinuity(LPDIRECTSOUNDSTREAM self);
HRESULT WINAPI IDirectSoundStream_Flush(LPDIRECTSOUNDSTREAM self);
HRESULT WINAPI IDirectSoundStream_FlushEx(LPDIRECTSOUNDSTREAM self, LONGLONG timestamp, DWORD flags);
HRESULT WINAPI IDirectSoundStream_Pause(LPDIRECTSOUNDSTREAM self, DWORD pause);
HRESULT WINAPI IDirectSoundStream_SetVolume(LPDIRECTSOUNDSTREAM self, LONG volume);
HRESULT WINAPI IDirectSoundStream_SetPitch(LPDIRECTSOUNDSTREAM self, LONG pitch);
HRESULT WINAPI IDirectSoundStream_SetFrequency(LPDIRECTSOUNDSTREAM self, DWORD frequency);
HRESULT WINAPI IDirectSoundStream_SetHeadroom(LPDIRECTSOUNDSTREAM self, DWORD headroom);
HRESULT WINAPI IDirectSoundStream_SetMixBins(LPDIRECTSOUNDSTREAM self, LPCDSMIXBINS mixbins);
HRESULT WINAPI IDirectSoundStream_SetMixBinVolumes(LPDIRECTSOUNDSTREAM self, LPCDSMIXBINS mixbins);
HRESULT WINAPI IDirectSoundStream_SetFilter(LPDIRECTSOUNDSTREAM self, LPCDSFILTERDESC filter);
HRESULT WINAPI IDirectSoundStream_SetLFO(LPDIRECTSOUNDSTREAM self, LPCDSLFODESC lfo);
HRESULT WINAPI IDirectSoundStream_SetEG(LPDIRECTSOUNDSTREAM self, LPCDSENVELOPEDESC envelope);
HRESULT WINAPI IDirectSoundStream_SetPosition(LPDIRECTSOUNDSTREAM self, FLOAT x, FLOAT y, FLOAT z, DWORD apply);
HRESULT WINAPI IDirectSoundStream_GetVoiceProperties(LPDIRECTSOUNDSTREAM self, LPDSVOICEPROPS properties);
HRESULT WINAPI IDirectSoundStream_SetOutputBuffer(LPDIRECTSOUNDSTREAM self, LPDIRECTSOUNDBUFFER output);
HRESULT WINAPI IDirectSoundStream_SetI3DL2Source(LPDIRECTSOUNDSTREAM self, LPCDSI3DL2BUFFER source, DWORD apply);

#ifdef __cplusplus
}

struct IDirectSound
{
	ULONG AddRef() { return IDirectSound_AddRef(this); }
	HRESULT GetCaps(LPDSCAPS caps) { return IDirectSound_GetCaps(this, caps); }
	HRESULT GetSpeakerConfig(LPDWORD config) { return IDirectSound_GetSpeakerConfig(this, config); }
	HRESULT CreateSoundBuffer(LPCDSBUFFERDESC description, LPDIRECTSOUNDBUFFER *buffer, LPUNKNOWN outer) { return IDirectSound_CreateSoundBuffer(this, description, buffer, outer); }
	HRESULT SetDistanceFactor(FLOAT factor, DWORD apply) { return IDirectSound_SetDistanceFactor(this, factor, apply); }
	HRESULT CommitDeferredSettings() { return IDirectSound_CommitDeferredSettings(this); }
	HRESULT SetDopplerFactor(FLOAT factor, DWORD apply) { return IDirectSound_SetDopplerFactor(this, factor, apply); }
	HRESULT SetRolloffFactor(FLOAT factor, DWORD apply) { return IDirectSound_SetRolloffFactor(this, factor, apply); }
	ULONG Release() { return IDirectSound_Release(this); }
	HRESULT SetMixBinHeadroom(DWORD mixbin, DWORD headroom) { return IDirectSound_SetMixBinHeadroom(this, mixbin, headroom); }
	HRESULT SynchPlayback() { return IDirectSound_SynchPlayback(this); }
};
struct IDirectSoundBuffer
{
	ULONG AddRef() { return IDirectSoundBuffer_AddRef(this); }
	ULONG Release() { return IDirectSoundBuffer_Release(this); }
	HRESULT Play(DWORD reserved1, DWORD reserved2, DWORD flags) { return IDirectSoundBuffer_Play(this, reserved1, reserved2, flags); }
	HRESULT Stop() { return IDirectSoundBuffer_Stop(this); }
	HRESULT Pause(DWORD pause) { return IDirectSoundBuffer_Pause(this, pause); }
	HRESULT GetStatus(LPDWORD status) { return IDirectSoundBuffer_GetStatus(this, status); }
	HRESULT SetVolume(LONG volume) { return IDirectSoundBuffer_SetVolume(this, volume); }
	HRESULT SetPitch(LONG pitch) { return IDirectSoundBuffer_SetPitch(this, pitch); }
	HRESULT SetHeadroom(DWORD headroom) { return IDirectSoundBuffer_SetHeadroom(this, headroom); }
	HRESULT SetMixBins(LPCDSMIXBINS mixbins) { return IDirectSoundBuffer_SetMixBins(this, mixbins); }
	HRESULT SetMixBinVolumes(LPCDSMIXBINS mixbins) { return IDirectSoundBuffer_SetMixBinVolumes(this, mixbins); }
	HRESULT SetBufferData(LPVOID data, DWORD size) { return IDirectSoundBuffer_SetBufferData(this, data, size); }
	HRESULT SetCurrentPosition(DWORD position) { return IDirectSoundBuffer_SetCurrentPosition(this, position); }
	HRESULT SetFilter(LPCDSFILTERDESC filter) { return IDirectSoundBuffer_SetFilter(this, filter); }
	HRESULT StopEx(LONGLONG timestamp, DWORD flags) { return IDirectSoundBuffer_StopEx(this, timestamp, flags); }
	HRESULT SetLFO(LPCDSLFODESC lfo) { return IDirectSoundBuffer_SetLFO(this, lfo); }
	HRESULT SetRolloffFactor(FLOAT factor, DWORD apply) { return IDirectSoundBuffer_SetRolloffFactor(this, factor, apply); }
	HRESULT SetDopplerFactor(FLOAT factor, DWORD apply) { return IDirectSoundBuffer_SetDopplerFactor(this, factor, apply); }
	HRESULT SetMinDistance(FLOAT distance, DWORD apply) { return IDirectSoundBuffer_SetMinDistance(this, distance, apply); }
	HRESULT SetMaxDistance(FLOAT distance, DWORD apply) { return IDirectSoundBuffer_SetMaxDistance(this, distance, apply); }
	HRESULT GetVoiceProperties(LPDSVOICEPROPS properties) { return IDirectSoundBuffer_GetVoiceProperties(this, properties); }
	HRESULT SetOutputBuffer(LPDIRECTSOUNDBUFFER output) { return IDirectSoundBuffer_SetOutputBuffer(this, output); }
};
struct IDirectSoundStream
{
	ULONG AddRef() { return IDirectSoundStream_AddRef(this); }
	ULONG Release() { return IDirectSoundStream_Release(this); }
	HRESULT GetInfo(LPXMEDIAINFO info) { return IDirectSoundStream_GetInfo(this, info); }
	HRESULT GetStatus(LPDWORD status) { return IDirectSoundStream_GetStatus(this, status); }
	HRESULT Process(LPCXMEDIAPACKET input, LPCXMEDIAPACKET output) { return IDirectSoundStream_Process(this, input, output); }
	HRESULT Discontinuity() { return IDirectSoundStream_Discontinuity(this); }
	HRESULT Flush() { return IDirectSoundStream_Flush(this); }
	HRESULT FlushEx(LONGLONG timestamp, DWORD flags) { return IDirectSoundStream_FlushEx(this, timestamp, flags); }
	HRESULT Pause(DWORD pause) { return IDirectSoundStream_Pause(this, pause); }
	HRESULT SetVolume(LONG volume) { return IDirectSoundStream_SetVolume(this, volume); }
	HRESULT SetPitch(LONG pitch) { return IDirectSoundStream_SetPitch(this, pitch); }
	HRESULT SetHeadroom(DWORD headroom) { return IDirectSoundStream_SetHeadroom(this, headroom); }
	HRESULT SetMixBins(LPCDSMIXBINS mixbins) { return IDirectSoundStream_SetMixBins(this, mixbins); }
	HRESULT SetMixBinVolumes(LPCDSMIXBINS mixbins) { return IDirectSoundStream_SetMixBinVolumes(this, mixbins); }
	HRESULT SetEG(LPCDSENVELOPEDESC envelope) { return IDirectSoundStream_SetEG(this, envelope); }
	HRESULT SetLFO(LPCDSLFODESC lfo) { return IDirectSoundStream_SetLFO(this, lfo); }
	HRESULT SetFilter(LPCDSFILTERDESC filter) { return IDirectSoundStream_SetFilter(this, filter); }
	HRESULT GetVoiceProperties(LPDSVOICEPROPS properties) { return IDirectSoundStream_GetVoiceProperties(this, properties); }
	HRESULT SetOutputBuffer(LPDIRECTSOUNDBUFFER output) { return IDirectSoundStream_SetOutputBuffer(this, output); }
};

/* XMediaObject: the media-object interface (the WMA decoder is one) */
struct XMediaObject
{
	virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
	virtual ULONG STDMETHODCALLTYPE Release() = 0;
	virtual HRESULT STDMETHODCALLTYPE GetInfo(LPXMEDIAINFO info) = 0;
	virtual HRESULT STDMETHODCALLTYPE GetStatus(LPDWORD status) = 0;
	virtual HRESULT STDMETHODCALLTYPE Process(LPCXMEDIAPACKET input, LPCXMEDIAPACKET output) = 0;
	virtual HRESULT STDMETHODCALLTYPE Discontinuity() = 0;
	virtual HRESULT STDMETHODCALLTYPE Flush() = 0;
};
typedef XMediaObject *LPXMEDIAOBJECT;
typedef DWORD (CALLBACK *LPFNMEDIAOBJECTREADCALLBACK)(LPVOID context, DWORD offset, DWORD size, LPVOID *data);
extern "C" HRESULT WINAPI WmaCreateInMemoryDecoder(LPFNMEDIAOBJECTREADCALLBACK callback, LPVOID context, DWORD flags,
	LPWAVEFORMATEX format, LPXMEDIAOBJECT *decoder);
#endif

#endif
