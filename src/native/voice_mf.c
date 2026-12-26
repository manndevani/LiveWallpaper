/* voice_mf.c - see voice.h. Each sound has a thread of its own that reads a little ahead and sleeps in between; one that
 * is stopped costs nothing. Windows mixes them, and shows them as livewall in its volume mixer. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <string.h>
#include "voice.h"
#include "wasapi.h"

static const IID kIRender = {0xf294acfc, 0x3146, 0x4483, {0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2}};

#define FREE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)
#define STREAM ((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM)
#define SECOND 10000000.0   /* Media Foundation and WASAPI count in 100 ns */
enum { AHEAD_MS = 300, REST_MS = 100, AGAIN_MS = 2000 }; /* read ahead; the sleep between; until a missing sound device is tried again */

struct IStream *memory_stream(Bytes b); /* clip_mf.c */

struct Voice {
    Bytes file;
    char ext[8];
    int loop;
    volatile double speed;
    double had;             /* the speed the device was opened for */
    DWORD rate;             /* the file's own */
    HANDLE thread, wake;
    volatile LONG on, quit, ended, seeks;
    volatile float volume;
    volatile double to;     /* where the last voice_seek wants it */
    /* the thread's own */
    IMFSourceReader *rd;
    IMFSample *sample;      /* being played, from `used` bytes on */
    DWORD used;
    WAVEFORMATEX *form;
    IAudioClient *out;
    IAudioRenderClient *put;
    UINT32 room;            /* frames the device holds */
    int started, dry;       /* dry: the file has no more */
};

typedef HRESULT(WINAPI *ReaderFn)(IMFByteStream *, IMFAttributes *, IMFSourceReader **);

static HRESULT open_file(Voice *v)
{
    HMODULE lib = LoadLibraryExW(L"mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ReaderFn make = lib ? (ReaderFn)(void *)GetProcAddress(lib, "MFCreateSourceReaderFromByteStream") : NULL;
    IStream *s = memory_stream(v->file);
    IMFByteStream *b = NULL;
    IMFAttributes *a = NULL;
    IMFMediaType *t = NULL;
    WCHAR name[16] = L"sound";
    UINT32 size = 0;
    int i;
    HRESULT hr = make && s ? MFCreateMFByteStreamOnStream(s, &b) : E_FAIL;
    if (SUCCEEDED(hr) && SUCCEEDED(IMFByteStream_QueryInterface(b, &IID_IMFAttributes, (void **)&a))) {
        for (i = 0; v->ext[i]; i++) /* the ending helps Media Foundation find the right reader */
            name[5 + i] = (WCHAR)(BYTE)v->ext[i];
        name[5 + i] = 0;
        IMFAttributes_SetString(a, &MF_BYTESTREAM_ORIGIN_NAME, name);
        FREE(a);
    }
    if (SUCCEEDED(hr))
        hr = make(b, NULL, &v->rd);
    FREE(b);
    FREE(s);
    if (SUCCEEDED(hr)) {
        IMFSourceReader_SetStreamSelection(v->rd, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        hr = IMFSourceReader_SetStreamSelection(v->rd, STREAM, TRUE); /* fails for a video without sound */
    }
    if (SUCCEEDED(hr))
        hr = MFCreateMediaType(&t);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_Float);
        hr = IMFSourceReader_SetCurrentMediaType(v->rd, STREAM, NULL, t);
    }
    FREE(t);
    if (SUCCEEDED(hr))
        hr = IMFSourceReader_GetCurrentMediaType(v->rd, STREAM, &t);
    if (SUCCEEDED(hr))
        hr = MFCreateWaveFormatExFromMFMediaType(t, &v->form, &size, 0);
    FREE(t);
    if (SUCCEEDED(hr) && (!v->form->nBlockAlign || v->form->wBitsPerSample != 32))
        hr = E_UNEXPECTED;
    if (SUCCEEDED(hr))
        v->rate = v->form->nSamplesPerSec;
    return hr;
}

static void close_device(Voice *v)
{
    if (v->out)
        IAudioClient_Stop(v->out);
    FREE(v->put);
    FREE(v->out);
    v->started = 0;
}

static HRESULT open_device(Voice *v)
{
    IMMDeviceEnumerator *all = NULL;
    IMMDevice *d = NULL;
    HRESULT hr;
    /* The speed: played as if it had been recorded at another rate. Windows converts it. */
    v->had = v->speed;
    v->form->nSamplesPerSec = (DWORD)(v->rate * v->had + 0.5);
    v->form->nAvgBytesPerSec = v->form->nSamplesPerSec * v->form->nBlockAlign;
    hr = CoCreateInstance(&kEnumerator, NULL, CLSCTX_ALL, &kIEnumerator, (void **)&all);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eRender, eMultimedia, &d);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(d, &kIAudioClient, CLSCTX_ALL, NULL, (void **)&v->out);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(v->out, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                     (REFERENCE_TIME)AHEAD_MS * 10000, 0, v->form, NULL);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetBufferSize(v->out, &v->room);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetService(v->out, &kIRender, (void **)&v->put);
    FREE(d);
    FREE(all);
    if (FAILED(hr))
        close_device(v);
    return hr;
}

static HRESULT go_to(Voice *v, double t)
{
    PROPVARIANT p;
    memset(&p, 0, sizeof p);
    p.vt = VT_I8;
    p.hVal.QuadPart = (LONGLONG)(t * SECOND);
    FREE(v->sample);
    v->dry = 0;
    return IMFSourceReader_SetCurrentPosition(v->rd, &GUID_NULL, &p);
}

/* The next piece of the file, from the start again on a loop. */
static HRESULT next(Voice *v)
{
    int n, wraps = 0;
    v->used = 0;
    for (n = 0; n < 64 && !v->sample; n++) {
        DWORD flags = 0;
        HRESULT hr = IMFSourceReader_ReadSample(v->rd, STREAM, 0, NULL, &flags, NULL, &v->sample);
        if (FAILED(hr))
            return hr;
        if (v->sample || !(flags & MF_SOURCE_READERF_ENDOFSTREAM))
            continue;
        if (!v->loop) {
            v->dry = 1;
            return S_OK;
        }
        if (wraps++) /* nothing in it at all */
            return E_FAIL;
        hr = go_to(v, 0);
        if (FAILED(hr))
            return hr;
    }
    return v->sample ? S_OK : E_FAIL;
}

/* As much as fits. */
static HRESULT fill(Voice *v)
{
    UINT32 waiting = 0, free_, align = v->form->nBlockAlign;
    HRESULT hr = IAudioClient_GetCurrentPadding(v->out, &waiting);
    free_ = SUCCEEDED(hr) ? v->room - waiting : 0;
    while (SUCCEEDED(hr) && free_ && !v->dry) {
        IMFMediaBuffer *b = NULL;
        BYTE *from = NULL, *to;
        DWORD n = 0, i;
        UINT32 k;
        if (!v->sample && (FAILED(next(v)) || !v->sample)) {
            v->dry = 1; /* damaged from here on: it ends */
            break;
        }
        hr = IMFSample_ConvertToContiguousBuffer(v->sample, &b);
        if (SUCCEEDED(hr))
            hr = IMFMediaBuffer_Lock(b, &from, NULL, &n);
        if (SUCCEEDED(hr)) {
            k = n > v->used ? (n - v->used) / align : 0;
            k = k < free_ ? k : free_;
            if (k && SUCCEEDED(hr = IAudioRenderClient_GetBuffer(v->put, k, &to))) {
                const float *f = (const float *)(from + v->used);
                float vol = v->volume;
#ifdef LW_TEST_SCENE
                vol *= 0.002f; /* tests are measured, not heard */
#endif
                for (i = 0; i < k * align / 4; i++)
                    ((float *)to)[i] = f[i] * vol;
                hr = IAudioRenderClient_ReleaseBuffer(v->put, k, 0);
            }
            IMFMediaBuffer_Unlock(b);
            v->used += k * align;
            free_ -= k;
            if (!k || v->used + align > n)
                FREE(v->sample);
        }
        FREE(b);
    }
    if (SUCCEEDED(hr) && !v->started) {
        hr = IAudioClient_Start(v->out);
        v->started = SUCCEEDED(hr);
    }
    if (SUCCEEDED(hr) && v->dry && (FAILED(IAudioClient_GetCurrentPadding(v->out, &waiting)) || !waiting))
        InterlockedExchange(&v->ended, 1);
    return hr;
}

static DWORD WINAPI run(void *p)
{
    Voice *v = p;
    LONG seeks = 0;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr))
        hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (SUCCEEDED(hr))
        hr = open_file(v);
    if (FAILED(hr))
        InterlockedExchange(&v->ended, 1);
    while (SUCCEEDED(hr) && !v->quit) {
        DWORD rest = REST_MS;
        if (seeks != v->seeks) {
            seeks = v->seeks;
            if (v->out) {
                IAudioClient_Stop(v->out);
                IAudioClient_Reset(v->out);
                v->started = 0;
            }
            if (FAILED(go_to(v, v->to)))
                v->dry = 1;
            InterlockedExchange(&v->ended, 0);
        }
        if (v->out && v->had != v->speed)
            close_device(v);
        if (!v->on || v->ended) {
            if (v->out && v->started)
                IAudioClient_Stop(v->out); /* what it holds is played when it goes on */
            v->started = 0;
            rest = INFINITE;
        } else if ((!v->out && FAILED(open_device(v))) || FAILED(fill(v))) {
            close_device(v); /* another one was chosen, or there is none */
            rest = AGAIN_MS;
        }
        WaitForSingleObject(v->wake, rest);
    }
    close_device(v);
    FREE(v->sample);
    FREE(v->rd);
    if (v->form)
        CoTaskMemFree(v->form);
    return 0;
}

Voice *voice_open(Bytes file, const char *ext, int loop, double speed)
{
    Voice *v = nat_alloc(sizeof *v);
    int i;
    if (!v)
        return NULL;
    v->file = file;
    for (i = 0; ext[i] && i < (int)sizeof v->ext - 1; i++)
        v->ext[i] = ext[i];
    v->loop = loop;
    v->speed = speed > 0.1 ? speed : 1;
    v->volume = 1;
    v->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    v->thread = v->wake ? CreateThread(NULL, 0, run, v, 0, NULL) : NULL;
    if (!v->thread) {
        voice_close(v);
        return NULL;
    }
    return v;
}

void voice_play(Voice *v, int on)
{
    if (v && v->on != on) {
        InterlockedExchange(&v->on, on);
        SetEvent(v->wake);
    }
}

void voice_volume(Voice *v, float volume)
{
    if (v)
        v->volume = volume > 0 ? volume < 1 ? volume : 1 : 0;
}

void voice_speed(Voice *v, double speed)
{
    if (v && speed > 0.1 && v->speed != speed) {
        v->speed = speed;
        SetEvent(v->wake);
    }
}

void voice_seek(Voice *v, double t)
{
    if (!v)
        return;
    v->to = t;
    InterlockedExchange(&v->ended, 0);
    InterlockedIncrement(&v->seeks);
    SetEvent(v->wake);
}

int voice_ended(Voice *v) { return !v || v->ended; }

void voice_close(Voice *v)
{
    if (!v)
        return;
    if (v->thread) {
        InterlockedExchange(&v->quit, 1);
        SetEvent(v->wake);
        WaitForSingleObject(v->thread, INFINITE); /* it reads the file's bytes */
        CloseHandle(v->thread);
    }
    if (v->wake)
        CloseHandle(v->wake);
    nat_free(v);
}
