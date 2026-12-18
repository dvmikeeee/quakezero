/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
#include <stdlib.h>
#include <stdio.h>

#include <SDL3/SDL.h>

#include "../qcommon/q_shared.h"
#include "../client/snd_local.h"
#include "../client/client.h"

#define SND_MAX_AUDIO_DEVICES 64
#define SND_DEVICE_LABEL_LEN 128

typedef struct {
    int rate;
    int samplebits;
    SDL_AudioFormat format;
    const char* name;
} snd_preset_t;

typedef struct {
    SDL_AudioDeviceID id;
    char label[SND_DEVICE_LABEL_LEN];
} snd_device_t;

static const snd_preset_t sndPresets[] = {
    { 22050, 16, SDL_AUDIO_S16, "Classic (22050 Hz, 16-bit PCM)" },
    { 44100, 16, SDL_AUDIO_S16, "CD (44100 Hz, 16-bit PCM)" },
    { 48000, 16, SDL_AUDIO_S16, "Studio (48000 Hz, 16-bit PCM)" },
    { 96000, 32, SDL_AUDIO_F32, "Hi-Res (96000 Hz, 32-bit float)" },
    { 192000, 32, SDL_AUDIO_F32, "Hi-Res (192000 Hz, 32-bit float)" },
};

static snd_device_t sndDevices[SND_MAX_AUDIO_DEVICES];
static int sndDeviceCount = 0;

qboolean snd_inited = qfalse;

static SDL_AudioStream* sdlPlaybackStream;

static SDL_AtomicInt sdlMuted;

static int sdlAudioRefCount = 0;
static qboolean sdlAudioInitialized = qfalse;

static int dmapos = 0;
static int dmasize = 0;
static int sdlQueuedSamples = 0;

static qboolean SNDDMA_AcquireAudioSubsystem(void) {
    if (!sdlAudioInitialized) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            return qfalse;
        }
        sdlAudioInitialized = qtrue;
    }
    sdlAudioRefCount++;
    return qtrue;
}

static void SNDDMA_ReleaseAudioSubsystem(void) {
    if (sdlAudioRefCount <= 0) {
        return;
    }

    sdlAudioRefCount--;
    if (sdlAudioRefCount == 0 && sdlAudioInitialized) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sdlAudioInitialized = qfalse;
    }
}

static void SNDDMA_ResetDeviceTable(void) {
    sndDeviceCount = 0;
    sndDevices[sndDeviceCount].id = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    Q_strncpyz(sndDevices[sndDeviceCount].label, "System Default", sizeof(sndDevices[sndDeviceCount].label));
    sndDeviceCount++;
}

static qboolean SNDDMA_DeviceLabelExists(const char* label) {
    int i;

    for (i = 0; i < sndDeviceCount; i++) {
        if (!Q_stricmp(sndDevices[i].label, label)) {
            return qtrue;
        }
    }
    return qfalse;
}

static void SNDDMA_AddDevice(SDL_AudioDeviceID id, const char* name) {
    char base[SND_DEVICE_LABEL_LEN - 16];
    char label[SND_DEVICE_LABEL_LEN];
    int suffix = 2;

    if (sndDeviceCount >= SND_MAX_AUDIO_DEVICES) {
        return;
    }

    if (!name || !name[0]) {
        name = "Unknown Audio Device";
    }

    Q_strncpyz(base, name, sizeof(base));
    Q_strncpyz(label, base, sizeof(label));
    while (SNDDMA_DeviceLabelExists(label) && suffix < 1000) {
        Com_sprintf(label, sizeof(label), "%s (%d)", base, suffix++);
    }

    sndDevices[sndDeviceCount].id = id;
    Q_strncpyz(sndDevices[sndDeviceCount].label, label, sizeof(sndDevices[sndDeviceCount].label));
    sndDeviceCount++;
}

static void SNDDMA_RefreshDevicesLocked(void) {
    SDL_AudioDeviceID* ids;
    int count = 0;
    int i;

    SNDDMA_ResetDeviceTable();

    ids = SDL_GetAudioPlaybackDevices(&count);
    if (!ids) {
        return;
    }

    for (i = 0; i < count && ids[i] != 0; i++) {
        const char* name;

        if (sndDeviceCount >= SND_MAX_AUDIO_DEVICES) {
            break;
        }

        name = SDL_GetAudioDeviceName(ids[i]);
        SNDDMA_AddDevice(ids[i], name);
    }

    SDL_free(ids);
}

int S_AudioDeviceCount(void) {
    if (SNDDMA_AcquireAudioSubsystem()) {
        SNDDMA_RefreshDevicesLocked();
        SNDDMA_ReleaseAudioSubsystem();
    } else {
        SNDDMA_ResetDeviceTable();
    }

    return sndDeviceCount;
}

qboolean S_AudioDeviceName(int index, char* buf, int bufSize) {
    if (!buf || bufSize <= 0 || index < 0) {
        return qfalse;
    }

    if (sndDeviceCount == 0) {
        S_AudioDeviceCount();
    }

    if (index >= sndDeviceCount) {
        return qfalse;
    }

    Q_strncpyz(buf, sndDevices[index].label, bufSize);
    return qtrue;
}

static const char* SNDDMA_DeviceLabel(SDL_AudioDeviceID id) {
    int i;

    for (i = 0; i < sndDeviceCount; i++) {
        if (sndDevices[i].id == id) {
            return sndDevices[i].label;
        }
    }
    return "System Default";
}

static SDL_AudioDeviceID SNDDMA_ResolveDevice(void) {
    const char* wanted = s_audioDevice ? s_audioDevice->string : "default";
    int i;

    if (!wanted || !wanted[0] || !Q_stricmp(wanted, "default")) {
        return SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    }

    for (i = 1; i < sndDeviceCount; i++) {
        if (!Q_stricmp(sndDevices[i].label, wanted)) {
            return sndDevices[i].id;
        }
    }

    Com_Printf(S_COLOR_YELLOW "Warning: audio device \"%s\" not found; falling back to system default.\n", wanted);
    return SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
}

static void SDLCALL SNDDMA_AudioCallback(void* userdata, SDL_AudioStream* stream, int additional, int total) {
    int bytes = dma.samplebits / 8;
    int pos;

    (void)userdata;
    (void)total;

    if (additional <= 0 || !snd_inited || !dma.buffer || bytes <= 0 || dmasize <= 0)
        return;

    pos = dmapos * bytes;
    if (pos >= dmasize)
        pos = 0;

    while (additional > 0) {
        int chunk = dmasize - pos;

        if (chunk > additional)
            chunk = additional;

        if (SDL_GetAtomicInt(&sdlMuted)) {
            byte silence[1024];
            int left = chunk;

            memset(silence, (dma.samplebits == 8) ? 0x80 : 0, sizeof(silence));
            while (left > 0) {
                const int n = left > (int)sizeof(silence) ? (int)sizeof(silence) : left;
                SDL_PutAudioStreamData(stream, silence, n);
                left -= n;
            }
        } else {
            SDL_PutAudioStreamData(stream, dma.buffer + pos, chunk);
        }
        additional -= chunk;
        pos += chunk;

        if (pos >= dmasize)
            pos = 0;
    }

    dmapos = pos / bytes;
}

static void SNDDMA_PrintAudiospec(const char* str, const SDL_AudioSpec* spec, int frames) {
    Com_Printf("%s:\n", str);
    Com_Printf("  Format:   %s\n", SDL_GetAudioFormatName(spec->format));
    Com_Printf("  Freq:     %d\n", spec->freq);
    Com_Printf("  Frames:   %d\n", frames);
    Com_Printf("  Channels: %d\n", spec->channels);
}

static qboolean SNDDMA_TryOpenDevice(SDL_AudioDeviceID device, const char* deviceLabel, int quality) {
    const snd_preset_t* preset = &sndPresets[quality];
    SDL_AudioSpec spec;
    SDL_AudioSpec srcSpec;
    SDL_AudioSpec dstSpec;
    SDL_AudioSpec deviceSpec;
    SDL_AudioStream* stream;
    SDL_AudioDeviceID openedDevice;
    byte* buffer;
    char hint[32];
    int hintFrames;
    int bytesPerSample;
    int channels;
    int frameBytes;
    int frames;
    int minFrames;
    int samples;
    int dmaBufSize;
    int deviceFrames = 0;

    SDL_zero(spec);
    spec.freq = preset->rate;
    spec.format = preset->format;
    spec.channels = 2;

    if (preset->rate <= 48000) {
        hintFrames = 256;
    } else {
        hintFrames = 512;
    }
    Com_sprintf(hint, sizeof(hint), "%d", hintFrames);
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, hint);

    stream = SDL_OpenAudioDeviceStream(device, &spec, SNDDMA_AudioCallback, NULL);
    if (!stream) {
        Com_Printf("SDL_OpenAudioDeviceStream(%s, %s) failed: %s\n", deviceLabel, preset->name, SDL_GetError());
        return qfalse;
    }

    SDL_zero(srcSpec);
    SDL_zero(dstSpec);
    if (!SDL_GetAudioStreamFormat(stream, &srcSpec, &dstSpec)) {
        Com_Printf("SDL_GetAudioStreamFormat() failed: %s\n", SDL_GetError());
        SDL_DestroyAudioStream(stream);
        return qfalse;
    }

    if (srcSpec.freq != spec.freq || srcSpec.channels != spec.channels || srcSpec.format != spec.format) {
        Com_Printf("SDL audio stream format mismatch for %s (%s): requested %s %d Hz %d channels, got %s %d Hz %d channels.\n",
                   deviceLabel, preset->name, SDL_GetAudioFormatName(spec.format), spec.freq, spec.channels,
                   SDL_GetAudioFormatName(srcSpec.format), srcSpec.freq, srcSpec.channels);
        SDL_DestroyAudioStream(stream);
        return qfalse;
    }

    channels = spec.channels;
    bytesPerSample = preset->samplebits / 8;
    frameBytes = channels * bytesPerSample;
    frames = preset->rate / 2;
    minFrames = (65536 + frameBytes - 1) / frameBytes;
    if (frames < minFrames) {
        frames = minFrames;
    }
    if (frames < 1) {
        frames = 1;
    }
    samples = frames * channels;
    dmaBufSize = samples * bytesPerSample;

    buffer = calloc(1, dmaBufSize);
    if (!buffer) {
        Com_Printf("Failed to allocate %d byte SDL audio ring buffer.\n", dmaBufSize);
        SDL_DestroyAudioStream(stream);
        return qfalse;
    }

    memset(&dma, 0, sizeof(dma));
    dmapos = 0;
    dmasize = dmaBufSize;
    sdlQueuedSamples = 0;
    dma.buffer = buffer;
    dma.channels = channels;
    dma.samples = samples;
    dma.fullsamples = frames;
    dma.submission_chunk = 1;
    dma.samplebits = preset->samplebits;
    dma.isfloat = SDL_AUDIO_ISFLOAT(srcSpec.format) ? 1 : 0;
    dma.speed = spec.freq;
    dma.writeLead = 0;

    sdlPlaybackStream = stream;
    snd_inited = qtrue;

    if (!SDL_ResumeAudioStreamDevice(stream)) {
        Com_Printf("SDL_ResumeAudioStreamDevice() failed: %s\n", SDL_GetError());
        snd_inited = qfalse;
        sdlPlaybackStream = NULL;
        SDL_DestroyAudioStream(stream);
        free(buffer);
        memset(&dma, 0, sizeof(dma));
        dmapos = 0;
        dmasize = 0;
        return qfalse;
    }

    Com_Printf("SDL audio device: %s\n", deviceLabel);
    SNDDMA_PrintAudiospec("Mix format", &srcSpec, frames);

    openedDevice = SDL_GetAudioStreamDevice(stream);
    if (SDL_GetAudioDeviceFormat(openedDevice, &deviceSpec, &deviceFrames)) {
        SNDDMA_PrintAudiospec("Device format", &deviceSpec, deviceFrames);
    } else {
        Com_Printf("SDL_GetAudioDeviceFormat() failed: %s\n", SDL_GetError());
    }

    Com_Printf("Starting SDL audio callback...\n");
    return qtrue;
}

qboolean SNDDMA_Init(void) {
    SDL_AudioDeviceID preferred;
    SDL_AudioDeviceID candidates[2];
    const char* deviceLabel;
    int numCandidates = 0;
    int requestedQuality;
    int c, q;
    const char* driver;

    if (snd_inited)
        return qtrue;

    memset(&dma, 0, sizeof(dma));
    dmapos = 0;
    dmasize = 0;

    Com_Printf("SDL_InitSubSystem( SDL_INIT_AUDIO )... ");

    if (!SNDDMA_AcquireAudioSubsystem()) {
        Com_Printf("FAILED (%s)\n", SDL_GetError());
        return qfalse;
    }

    Com_Printf("OK\n");

    driver = SDL_GetCurrentAudioDriver();
    Com_Printf("SDL audio driver is \"%s\".\n", driver ? driver : "unknown");

    SNDDMA_RefreshDevicesLocked();

    preferred = SNDDMA_ResolveDevice();
    candidates[numCandidates++] = preferred;
    if (preferred != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK) {
        candidates[numCandidates++] = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    }

    requestedQuality = s_audioQuality ? s_audioQuality->integer : 0;
    if (requestedQuality < 0) {
        requestedQuality = 0;
    }
    if (requestedQuality > 4) {
        requestedQuality = 4;
    }

    for (c = 0; c < numCandidates; c++) {
        deviceLabel = SNDDMA_DeviceLabel(candidates[c]);

        for (q = requestedQuality; q >= 0; q--) {
            if (SNDDMA_TryOpenDevice(candidates[c], deviceLabel, q)) {
                if (q != requestedQuality) {
                    Com_Printf(S_COLOR_YELLOW "Requested audio quality %d unavailable on %s; using quality %d (%s).\n",
                               requestedQuality, deviceLabel, q, sndPresets[q].name);
                }
                Com_Printf("SDL audio initialized.\n");
                return qtrue;
            }
        }

        if (c == 0 && numCandidates > 1) {
            Com_Printf(S_COLOR_YELLOW "Failed to open audio device \"%s\"; trying system default.\n", deviceLabel);
        }
    }

    SNDDMA_ReleaseAudioSubsystem();
    memset(&dma, 0, sizeof(dma));
    dmapos = 0;
    dmasize = 0;
    Com_Printf("SDL audio initialization failed.\n");
    return qfalse;
}

void SNDDMA_Mute(qboolean mute) {
    SDL_SetAtomicInt(&sdlMuted, mute ? 1 : 0);
}

int SNDDMA_GetDMAPos(void) {
    int pos = dmapos - sdlQueuedSamples;

    if (dma.samples <= 0) {
        return 0;
    }
    while (pos < 0) {
        pos += dma.samples;
    }
    while (pos >= dma.samples) {
        pos -= dma.samples;
    }
    return pos;
}

void SNDDMA_Shutdown(void) {
    snd_inited = qfalse;

    if (sdlPlaybackStream) {
        Com_Printf("Closing SDL audio playback device...\n");
        SDL_DestroyAudioStream(sdlPlaybackStream);
        Com_Printf("SDL audio playback device closed.\n");
        sdlPlaybackStream = NULL;
    }

    free(dma.buffer);
    dma.buffer = NULL;
    memset(&dma, 0, sizeof(dma));
    dmapos = dmasize = 0;
    sdlQueuedSamples = 0;
    SNDDMA_ReleaseAudioSubsystem();
    Com_Printf("SDL audio shut down.\n");
}

void SNDDMA_Submit(void) {
    if (sdlPlaybackStream)
        SDL_UnlockAudioStream(sdlPlaybackStream);
}

void SNDDMA_BeginPainting(void) {
    if (sdlPlaybackStream) {
        int queued = SDL_GetAudioStreamQueued(sdlPlaybackStream);
        int frameBytes = dma.channels * (dma.samplebits / 8);

        sdlQueuedSamples = 0;
        if (queued > 0 && frameBytes > 0) {
            int frames = queued / frameBytes;

            if (frames > dma.fullsamples) {
                frames = dma.fullsamples;
            }
            sdlQueuedSamples = frames * dma.channels;
        }
        SDL_LockAudioStream(sdlPlaybackStream);
    }
}
