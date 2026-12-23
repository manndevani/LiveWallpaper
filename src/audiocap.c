/* audiocap.c - see audiocap.h.
 *
 * Like Wallpaper Engine's own capture (docs/FINDINGS.md "Audio input, capture
 * side"): the default playback device is read with WASAPI loopback, and
 * spectrum.c turns the samples into bands. */
#include "common.h"
#include "audiocap.h"
#include "spectrum.h"
#include <mmdeviceapi.h>
#include <audioclient.h>

#define LOOK_MS 10          /* how often the thread takes what was played */
#define RETRY_MS 1000       /* after the device went away (e.g. headphones unplugged) */

static const CLSID kEnumerator = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
static const IID kIEnumerator = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
static const IID kIAudioClient = {0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}};
static const IID kICapture = {0xc8adbd64, 0xe71e, 0x48a0, {0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17}};
static const GUID kFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

static struct {
    HANDLE thread, stop;
    CRITICAL_SECTION lock;
    BOOL lock_made, fresh;
    float out[AUDIOCAP_VALUES];
} g;

/* The thread's own state. */
static struct {
    UINT channels;
    BOOL is_float;
} t;

static void take(const BYTE *data, UINT frames, BOOL silent)
{
    static float vals[AUDIOCAP_VALUES];
    UINT f;
    for (f = 0; f < frames; f++) {
        float l = 0.0f, r = 0.0f;
        if (!silent) {
            if (t.is_float) {
                const float *s = (const float *)data + (SIZE_T)f * t.channels;
                l = s[0];
                r = t.channels > 1 ? s[1] : l; /* mono: the left copied to the right */
            } else {
                const short *s = (const short *)data + (SIZE_T)f * t.channels;
                l = s[0] / 32768.0f;
                r = t.channels > 1 ? s[1] / 32768.0f : l;
            }
        }
        if (spectrum_feed(l, r, vals)) {
            EnterCriticalSection(&g.lock);
            memcpy(g.out, vals, sizeof vals);
            g.fresh = TRUE;
            LeaveCriticalSection(&g.lock);
        }
    }
}

/* Reads until told to stop or the device goes away. FALSE if it never opened. */
static BOOL listen(void)
{
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioClient *client = NULL;
    IAudioCaptureClient *cap = NULL;
    WAVEFORMATEX *fmt = NULL;
    BOOL opened = FALSE;
    HRESULT hr;

    if (FAILED(CoCreateInstance(&kEnumerator, NULL, CLSCTX_ALL, &kIEnumerator, (void **)&en)) ||
        FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev)) ||
        FAILED(IMMDevice_Activate(dev, &kIAudioClient, CLSCTX_ALL, NULL, (void **)&client)) ||
        FAILED(IAudioClient_GetMixFormat(client, &fmt)) || fmt->nChannels < 1 ||
        FAILED(IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, fmt,
                                       NULL)) ||
        FAILED(IAudioClient_GetService(client, &kICapture, (void **)&cap)) || FAILED(IAudioClient_Start(client)))
        goto done;
    opened = TRUE;
    t.channels = fmt->nChannels;
    t.is_float = fmt->wFormatTag == 3 /* WAVE_FORMAT_IEEE_FLOAT */ ||
                 (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                  !memcmp(&((WAVEFORMATEXTENSIBLE *)fmt)->SubFormat, &kFloat, sizeof kFloat));
    if (!t.is_float && fmt->wBitsPerSample != 16)
        goto done; /* never seen for a shared-mode mix format */
    spectrum_setup(fmt->nSamplesPerSec);
    while (WaitForSingleObject(g.stop, LOOK_MS) == WAIT_TIMEOUT) {
        UINT32 n = 0;
        while (SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(cap, &n)) && n) {
            BYTE *data;
            UINT32 frames;
            DWORD flags;
            if (FAILED(hr = IAudioCaptureClient_GetBuffer(cap, &data, &frames, &flags, NULL, NULL)))
                break;
            take(data, frames, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0);
            IAudioCaptureClient_ReleaseBuffer(cap, frames);
        }
        if (FAILED(hr))
            break; /* e.g. AUDCLNT_E_DEVICE_INVALIDATED: open the new default device */
    }
    IAudioClient_Stop(client);
done:
    CoTaskMemFree(fmt);
    RELEASE(cap);
    RELEASE(client);
    RELEASE(dev);
    RELEASE(en);
    return opened;
}

static DWORD WINAPI capture_thread(void *arg)
{
    BOOL said = FALSE;
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    do {
        if (!listen() && !said) {
            said = TRUE;
            log_line(L"web: no sound device to listen to");
        }
    } while (WaitForSingleObject(g.stop, RETRY_MS) == WAIT_TIMEOUT);
    CoUninitialize();
    return 0;
}

BOOL audiocap_start(void)
{
    if (g.thread)
        return TRUE;
    if (!g.lock_made) {
        InitializeCriticalSection(&g.lock);
        g.lock_made = TRUE;
    }
    g.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    g.thread = g.stop ? CreateThread(NULL, 0, capture_thread, NULL, 0, NULL) : NULL;
    if (!g.thread && g.stop) {
        CloseHandle(g.stop);
        g.stop = NULL;
    }
    return g.thread != NULL;
}

void audiocap_stop(void)
{
    if (!g.thread)
        return;
    SetEvent(g.stop);
    WaitForSingleObject(g.thread, INFINITE);
    CloseHandle(g.thread);
    CloseHandle(g.stop);
    g.thread = g.stop = NULL;
    g.fresh = FALSE;
}

BOOL audiocap_read(float out[AUDIOCAP_VALUES])
{
    BOOL fresh;
    if (!g.thread)
        return FALSE;
    EnterCriticalSection(&g.lock);
    fresh = g.fresh;
    if (fresh)
        memcpy(out, g.out, sizeof g.out);
    g.fresh = FALSE;
    LeaveCriticalSection(&g.lock);
    return fresh;
}
