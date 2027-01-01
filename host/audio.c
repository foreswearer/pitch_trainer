// Microphone and speaker as mono 48 kHz floats, polled from one thread.
// Windows uses WASAPI and waveOut, Android uses AAudio; other systems report no microphone.
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { RATE = 48000, MIC_OK = 0, MIC_MISSING = 1, MIC_DENIED = 2 };

int32_t pt_mic_open(void);
void pt_mic_close(void);
int64_t pt_mic_read(float *out, size_t cap);
void pt_play(const float *x, size_t n);
void pt_hush(void);

#if defined(_WIN32)

#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <audioclient.h>

static const GUID clsid_enumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const GUID iid_enumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const GUID iid_client = {0x726778CD, 0xF60A, 0x4EDA, {0x82, 0xDE, 0xE4, 0x76, 0x10, 0xCD, 0x78, 0xAA}};
static const GUID iid_capture = {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};

static IAudioClient2 *mic;
static IAudioCaptureClient *mic_data;

static HWAVEOUT out_dev;
static WAVEHDR out_hdr;
static int16_t *out_pcm;

static WAVEFORMATEX pcm16(void) {
    WAVEFORMATEX f = {0};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 1;
    f.nSamplesPerSec = RATE;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 2;
    f.nAvgBytesPerSec = RATE * 2;
    return f;
}

// `raw` skips the speech clean-up that Windows and drivers apply, which removes sustained
// instrument notes as if they were noise. Not every device offers it.
static HRESULT mic_start(IMMDevice *dev, BOOL raw) {
    HRESULT hr = IMMDevice_Activate(dev, &iid_client, CLSCTX_ALL, NULL, (void **)&mic);
    if (SUCCEEDED(hr) && raw) {
        AudioClientProperties p = {0};
        p.cbSize = sizeof p;
        p.eCategory = AudioCategory_Other;
        p.Options = AUDCLNT_STREAMOPTIONS_RAW;
        hr = IAudioClient2_SetClientProperties(mic, &p);
    }
    WAVEFORMATEX f = {0};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = 1;
    f.nSamplesPerSec = RATE;
    f.wBitsPerSample = 32;
    f.nBlockAlign = 4;
    f.nAvgBytesPerSec = RATE * 4;
    const REFERENCE_TIME buffer = 2000000; // 200 ms in 100 ns units
    if (SUCCEEDED(hr))
        hr = IAudioClient2_Initialize(mic, AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, buffer, 0, &f, NULL);
    if (SUCCEEDED(hr)) hr = IAudioClient2_GetService(mic, &iid_capture, (void **)&mic_data);
    if (SUCCEEDED(hr)) hr = IAudioClient2_Start(mic);
    if (FAILED(hr)) pt_mic_close();
    return hr;
}

int32_t pt_mic_open(void) {
    if (mic) return MIC_OK;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED); // harmless when the window already did
    IMMDeviceEnumerator *all = NULL;
    IMMDevice *dev = NULL;
    HRESULT hr = CoCreateInstance(&clsid_enumerator, NULL, CLSCTX_ALL, &iid_enumerator, (void **)&all);
    if (SUCCEEDED(hr)) hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eCapture, eConsole, &dev);
    if (SUCCEEDED(hr)) {
        hr = mic_start(dev, TRUE);
        if (FAILED(hr) && hr != E_ACCESSDENIED) hr = mic_start(dev, FALSE);
    }
    if (dev) IMMDevice_Release(dev);
    if (all) IMMDeviceEnumerator_Release(all);
    return SUCCEEDED(hr) ? MIC_OK : hr == E_ACCESSDENIED ? MIC_DENIED : MIC_MISSING;
}

void pt_mic_close(void) {
    if (mic_data) IAudioCaptureClient_Release(mic_data);
    if (mic) {
        IAudioClient2_Stop(mic);
        IAudioClient2_Release(mic);
    }
    mic_data = NULL;
    mic = NULL;
}

int64_t pt_mic_read(float *out, size_t cap) {
    if (!mic) return -1;
    size_t n = 0;
    for (;;) {
        BYTE *data;
        UINT32 frames;
        DWORD flags;
        HRESULT hr = IAudioCaptureClient_GetBuffer(mic_data, &data, &frames, &flags, NULL, NULL);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) return (int64_t)n;
        if (FAILED(hr)) return -1;
        if (frames > cap - n && n > 0) { // leave it for the next call
            IAudioCaptureClient_ReleaseBuffer(mic_data, 0);
            return (int64_t)n;
        }
        size_t take = frames < cap ? frames : cap;
        if (flags & AUDCLNT_BUFFERFLAGS_SILENT) memset(out + n, 0, take * sizeof(float));
        else memcpy(out + n, data, take * sizeof(float));
        n += take;
        if (FAILED(IAudioCaptureClient_ReleaseBuffer(mic_data, frames))) return -1;
    }
}

void pt_hush(void) {
    if (!out_dev) return;
    waveOutReset(out_dev);
    waveOutUnprepareHeader(out_dev, &out_hdr, sizeof out_hdr);
    waveOutClose(out_dev);
    out_dev = NULL;
    free(out_pcm);
    out_pcm = NULL;
}

void pt_play(const float *x, size_t n) {
    pt_hush(); // reopening also follows a changed default device
    WAVEFORMATEX f = pcm16();
    if (waveOutOpen(&out_dev, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        out_dev = NULL;
        return;
    }
    out_pcm = malloc(n * sizeof *out_pcm);
    if (!out_pcm) n = 0;
    for (size_t i = 0; i < n; i++) out_pcm[i] = (int16_t)(x[i] * 32767.0f);
    memset(&out_hdr, 0, sizeof out_hdr);
    out_hdr.lpData = (LPSTR)out_pcm;
    out_hdr.dwBufferLength = (DWORD)(n * sizeof *out_pcm);
    if (n && waveOutPrepareHeader(out_dev, &out_hdr, sizeof out_hdr) == MMSYSERR_NOERROR)
        waveOutWrite(out_dev, &out_hdr, sizeof out_hdr);
}

#elif defined(__ANDROID__)

#include <aaudio/AAudio.h>

static AAudioStream *mic;
static AAudioStream *speaker;
static float *sound;
static size_t sound_len, sound_at; // owned by the audio callback while the speaker is open

static AAudioStreamBuilder *builder(aaudio_direction_t dir) {
    AAudioStreamBuilder *b = NULL;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return NULL;
    AAudioStreamBuilder_setDirection(b, dir);
    AAudioStreamBuilder_setSampleRate(b, RATE);
    AAudioStreamBuilder_setChannelCount(b, 1);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    return b;
}

static AAudioStream *start(AAudioStreamBuilder *b) {
    AAudioStream *s = NULL;
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK) return NULL;
    if (AAudioStream_requestStart(s) != AAUDIO_OK) {
        AAudioStream_close(s);
        return NULL;
    }
    return s;
}

int32_t pt_mic_open(void) {
    if (mic) return MIC_OK;
    AAudioStreamBuilder *b = builder(AAUDIO_DIRECTION_INPUT);
    if (!b) return MIC_MISSING;
    // This preset skips the gain control and noise suppression that distort held notes.
    AAudioStreamBuilder_setInputPreset(b, AAUDIO_INPUT_PRESET_VOICE_RECOGNITION);
    AAudioStreamBuilder_setBufferCapacityInFrames(b, RATE / 5);
    mic = start(b);
    return mic ? MIC_OK : MIC_MISSING;
}

void pt_mic_close(void) {
    if (mic) AAudioStream_close(mic);
    mic = NULL;
}

int64_t pt_mic_read(float *out, size_t cap) {
    if (!mic) return -1;
    return AAudioStream_read(mic, out, (int32_t)cap, 0);
}

static aaudio_data_callback_result_t fill(AAudioStream *s, void *user, void *data, int32_t frames) {
    (void)s;
    (void)user;
    size_t want = (size_t)frames, have = sound_len - sound_at, n = want < have ? want : have;
    memcpy(data, sound + sound_at, n * sizeof(float));
    memset((float *)data + n, 0, (want - n) * sizeof(float));
    sound_at += n;
    return AAUDIO_CALLBACK_RESULT_CONTINUE; // silence until the next note or pt_hush
}

void pt_hush(void) {
    if (speaker) {
        AAudioStream_requestStop(speaker);
        AAudioStream_close(speaker); // waits for the callback to finish
    }
    speaker = NULL;
    free(sound);
    sound = NULL;
}

void pt_play(const float *x, size_t n) {
    pt_hush();
    sound = malloc(n * sizeof *sound);
    if (!sound) return;
    memcpy(sound, x, n * sizeof *sound);
    sound_len = n;
    sound_at = 0;
    AAudioStreamBuilder *b = builder(AAUDIO_DIRECTION_OUTPUT);
    if (!b) return;
    AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
    AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
    AAudioStreamBuilder_setDataCallback(b, fill, NULL);
    speaker = start(b);
}

#else

int32_t pt_mic_open(void) { return MIC_MISSING; }
void pt_mic_close(void) {}
int64_t pt_mic_read(float *out, size_t cap) { (void)out; (void)cap; return -1; }
void pt_play(const float *x, size_t n) { (void)x; (void)n; }
void pt_hush(void) {}

#endif
