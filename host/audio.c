// Microphone and speaker as mono 48 kHz floats, polled from one thread.
// Windows uses waveIn/waveOut, Android uses AAudio; other systems report no microphone.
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

#include <windows.h>
#include <mmsystem.h>

enum { BUFS = 16, BUF_FRAMES = 480 }; // 10 ms each

static HWAVEIN mic;
static WAVEHDR mic_hdr[BUFS];
static int16_t mic_pcm[BUFS][BUF_FRAMES];
static size_t mic_next, mic_used;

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

int32_t pt_mic_open(void) {
    if (mic) return MIC_OK;
    if (waveInGetNumDevs() == 0) return MIC_MISSING;
    WAVEFORMATEX f = pcm16();
    if (waveInOpen(&mic, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        mic = NULL;
        return MIC_DENIED; // a device exists, so the privacy setting or another app blocks it
    }
    memset(mic_hdr, 0, sizeof mic_hdr);
    mic_next = mic_used = 0;
    for (int i = 0; i < BUFS; i++) {
        mic_hdr[i].lpData = (LPSTR)mic_pcm[i];
        mic_hdr[i].dwBufferLength = sizeof mic_pcm[i];
        if (waveInPrepareHeader(mic, &mic_hdr[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR ||
            waveInAddBuffer(mic, &mic_hdr[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            pt_mic_close();
            return MIC_MISSING;
        }
    }
    if (waveInStart(mic) != MMSYSERR_NOERROR) {
        pt_mic_close();
        return MIC_MISSING;
    }
    return MIC_OK;
}

void pt_mic_close(void) {
    if (!mic) return;
    waveInReset(mic);
    for (int i = 0; i < BUFS; i++) waveInUnprepareHeader(mic, &mic_hdr[i], sizeof(WAVEHDR));
    waveInClose(mic);
    mic = NULL;
}

int64_t pt_mic_read(float *out, size_t cap) {
    if (!mic) return -1;
    size_t n = 0;
    while (n < cap && (mic_hdr[mic_next].dwFlags & WHDR_DONE)) {
        WAVEHDR *h = &mic_hdr[mic_next];
        size_t have = h->dwBytesRecorded / 2;
        while (n < cap && mic_used < have) out[n++] = (float)mic_pcm[mic_next][mic_used++] / 32768.0f;
        if (mic_used < have) break;
        mic_used = 0;
        mic_next = (mic_next + 1) % BUFS;
        if (waveInAddBuffer(mic, h, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) return -1;
    }
    return (int64_t)n;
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
    // This preset skips the gain control and noise suppression that distort sung notes.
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
