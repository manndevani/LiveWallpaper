/* audiocap.c - see audiocap.h.
 *
 * Like Wallpaper Engine's own capture (docs/FINDINGS.md "Audio input, capture
 * side"): the default playback device is read with WASAPI loopback, each
 * channel goes through an FFT, the bins are gathered into 64 bands per
 * channel (low frequencies get more bands; a band keeps its largest bin) and
 * scaled by the input volume (Wallpaper Engine's default, 50, gives 1). There
 * is no smoothing here: the scene player does that each frame as Wallpaper
 * Engine does, and it also scales each group of bands by its own peak, so
 * only the shape of the spectrum matters. Its exact FFT length and band
 * spacing were not read from the program (SCENES.md, open points). */
#include "common.h"
#include "audiocap.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <xmmintrin.h>

#define FFT_MAX 2048
#define BANDS 64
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
    UINT n, rate, channels, have, since;
    BOOL is_float;
    float ring[2][FFT_MAX];  /* the last n samples of each channel */
    float re[FFT_MAX], im[FFT_MAX], window[FFT_MAX];
    BYTE band_of[FFT_MAX / 2];
    UINT bins;               /* bins 1..bins-1 are used */
} t;

static float fsqrt(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }

/* cos and sin for the window and the FFT, worked out once per device. */
static double dcos(double x) /* x in 0..2pi, by its Taylor series after folding */
{
    double s = 1.0, term = 1.0, x2;
    int i, sign = 1;
    while (x > 3.14159265358979323846)
        x -= 6.28318530717958647692;
    while (x < -3.14159265358979323846)
        x += 6.28318530717958647692;
    if (x < 0)
        x = -x;
    if (x > 1.57079632679489661923) {
        x = 3.14159265358979323846 - x;
        sign = -1;
    }
    x2 = x * x;
    for (i = 1; i < 12; i++) {
        term *= -x2 / ((2 * i - 1) * (2 * i));
        s += term;
    }
    return sign * s;
}
static double dsin(double x) { return dcos(x - 1.57079632679489661923); }

static float tw_re[FFT_MAX / 2], tw_im[FFT_MAX / 2];

static void setup(UINT rate)
{
    UINT i, b = 0;
    double scale = rate > 44100 ? (double)rate / 44100.0 : 1.0;
    t.rate = rate;
    for (t.n = 1024; t.n < FFT_MAX && t.n < 1024 * scale; t.n *= 2)
        ; /* about 23 ms of sound */
    for (i = 0; i < t.n; i++)
        t.window[i] = (float)(0.5 - 0.5 * dcos(6.28318530717958647692 * i / (t.n - 1)));
    for (i = 0; i < t.n / 2; i++) {
        tw_re[i] = (float)dcos(-6.28318530717958647692 * i / t.n);
        tw_im[i] = (float)dsin(-6.28318530717958647692 * i / t.n);
    }
    /* Up to about 11 kHz; the band grows with the square root of the bin, so
       the low end, where most music is, gets most bands. */
    t.bins = (UINT)((double)t.n * 11000.0 / rate);
    if (t.bins > t.n / 2)
        t.bins = t.n / 2;
    for (i = 1; i < t.bins; i++) {
        UINT want = (UINT)(BANDS * fsqrt((float)(i - 1) / (float)(t.bins - 1)));
        if (want > b + 1)
            want = b + 1; /* never skip a band */
        if (want >= BANDS)
            want = BANDS - 1;
        t.band_of[i] = (BYTE)want;
        b = want;
    }
    t.have = t.since = 0;
}

/* In place, radix 2. */
static void fft(void)
{
    UINT i, j = 0, len, k;
    for (i = 1; i < t.n; i++) {
        UINT bit = t.n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float a = t.re[i];
            t.re[i] = t.re[j];
            t.re[j] = a;
            a = t.im[i];
            t.im[i] = t.im[j];
            t.im[j] = a;
        }
    }
    for (len = 2; len <= t.n; len <<= 1) {
        UINT step = t.n / len;
        for (i = 0; i < t.n; i += len)
            for (k = 0; k < len / 2; k++) {
                float wr = tw_re[k * step], wi = tw_im[k * step];
                float *ar = &t.re[i + k], *ai = &t.im[i + k], *br = &t.re[i + k + len / 2], *bi = &t.im[i + k + len / 2];
                float xr = *br * wr - *bi * wi, xi = *br * wi + *bi * wr;
                *br = *ar - xr;
                *bi = *ai - xi;
                *ar += xr;
                *ai += xi;
            }
    }
}

static void spectrum(void)
{
    static float vals[AUDIOCAP_VALUES];
    UINT c, i, start = t.have % t.n; /* the oldest sample in the ring */
    float scale = 4.0f / (float)t.n;   /* a full-scale sine comes out near 1 */
    for (c = 0; c < 2; c++) {
        float *band = vals + c * BANDS;
        for (i = 0; i < BANDS; i++)
            band[i] = 0.0f;
        for (i = 0; i < t.n; i++) {
            t.re[i] = t.ring[c][(start + i) % t.n] * t.window[i];
            t.im[i] = 0.0f;
        }
        fft();
        for (i = 1; i < t.bins; i++) {
            float m = fsqrt(t.re[i] * t.re[i] + t.im[i] * t.im[i]) * scale;
            if (m > band[t.band_of[i]])
                band[t.band_of[i]] = m;
        }
    }
    EnterCriticalSection(&g.lock);
    memcpy(g.out, vals, sizeof vals);
    g.fresh = TRUE;
    LeaveCriticalSection(&g.lock);
}

static void take(const BYTE *data, UINT frames, BOOL silent)
{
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
        t.ring[0][t.have % t.n] = l;
        t.ring[1][t.have % t.n] = r;
        t.have++;
        if (++t.since >= t.n / 2 && t.have >= t.n) { /* half a window of new sound */
            t.since = 0;
            spectrum();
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
    setup(fmt->nSamplesPerSec);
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
