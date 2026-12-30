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
#include "snd_local.h"
#include "snd_codec.h"

#define DEF_COMSOUNDMEGS "16"

static sndBuffer* buffer = NULL;
static sndBuffer* freelist = NULL;
static int inUse = 0;
static int totalInUse = 0;
static int soundChunks = 0;

void SND_free(sndBuffer* v) {
    *(sndBuffer**)v = freelist;
    freelist = (sndBuffer*)v;
    inUse += sizeof(sndBuffer);
}

sndBuffer* SND_malloc(void) {
    sndBuffer* v;
redo:
    if (freelist == NULL) {
        S_FreeOldestSound();
        goto redo;
    }

    inUse -= sizeof(sndBuffer);
    totalInUse += sizeof(sndBuffer);

    v = freelist;
    freelist = *(sndBuffer**)freelist;
    v->next = NULL;
    return v;
}

#define SOUND_CHUNKS_PER_MEG 1536
#define SOUND_ROOMY_MEGS 48

void SND_setup(void) {
    sndBuffer *p, *q;
    cvar_t* cv;
    int scs;

    cv = Cvar_Get("com_soundMegs", DEF_COMSOUNDMEGS, CVAR_LATCH | CVAR_ARCHIVE);

    scs = cv->integer * SOUND_CHUNKS_PER_MEG;
    if (scs < SOUND_ROOMY_MEGS * SOUND_CHUNKS_PER_MEG) {
        scs = MIN(scs * 2, SOUND_ROOMY_MEGS * SOUND_CHUNKS_PER_MEG);
    }

    buffer = malloc(scs * sizeof(sndBuffer));

    inUse = scs * sizeof(sndBuffer);
    soundChunks = scs;
    p = buffer;
    ;
    q = p + scs;
    while (--q > p)
        *(sndBuffer**)q = q - 1;

    *(sndBuffer**)q = NULL;
    freelist = p + scs - 1;

    Com_Printf("Sound memory manager started\n");
}

void SND_shutdown(void) {
    free(buffer);
}

#define RESAMPLE_BETA 8.6

static double S_ResampleBessel(double x) {
    double sum = 1.0, term = 1.0;
    int k;

    for (k = 1; k < 32; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

void S_ResampleKernel(float* out, int half, double phase, double cutoff) {
    double h[RESAMPLE_HALF * 2];
    double sum = 0.0;
    int k;

    for (k = 0; k < half * 2; k++) {
        const double d = (k - (half - 1)) - phase;
        const double u = d / half;
        const double x = M_PI * cutoff * d;

        h[k] = fabs(x) < 1e-9 ? 1.0 : sin(x) / x;
        h[k] *= fabs(u) < 1.0 ? S_ResampleBessel(RESAMPLE_BETA * sqrt(1.0 - u * u)) : 0.0;
        sum += h[k];
    }
    for (k = 0; k < half * 2; k++) {
        out[k] = (float)(h[k] / sum);
    }
}

static int S_ResampleDivisor(int a, int b) {
    while (b) {
        const int c = a % b;

        a = b;
        b = c;
    }
    return a;
}

static short S_ResampleRound(float v) {
    const int s = (int)floorf(v + 0.5f);

    return (short)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
}

qboolean S_SupportedRate(int rate) {
    return (qboolean)(rate >= SOUND_MIN_RATE && rate <= SOUND_MAX_RATE);
}

void S_ResampleReset(resampleStream_t* st) {
    st->index = 0;
    st->phase = 0;
    st->count = RESAMPLE_STREAM_HALF - 1;
    Com_Memset(st->fifo, 0, sizeof(st->fifo));
}

static void S_ResampleBuild(resampleTable_t* t, int inRate, int outRate) {
    const int divisor = S_ResampleDivisor(inRate, outRate);
    const double cutoff = outRate < inRate ? 0.95 * outRate / inRate : 1.0;
    int p;

    t->inRate = inRate;
    t->outRate = outRate;
    t->up = outRate / divisor;
    t->down = inRate / divisor;
    t->phases = MIN(t->up, RESAMPLE_MAX_PHASES);
    for (p = 0; p < t->phases; p++) {
        S_ResampleKernel(t->coef[p], RESAMPLE_STREAM_HALF, (double)p / t->phases, cutoff);
    }
}

int S_ResampleStream(resampleStream_t* st, resampleTable_t* table, int inRate, const short* in, int frames, short* out) {
    int n = 0;
    int k;

    if (!S_SupportedRate(inRate) || frames < 1 || frames > RESAMPLE_STREAM_BLOCK) {
        return 0;
    }
    if (inRate == dma.speed) {
        Com_Memcpy(out, in, frames * 2 * sizeof(short));
        return frames;
    }
    if (table->inRate != inRate || table->outRate != dma.speed) {
        S_ResampleBuild(table, inRate, dma.speed);
    }
    if (st->table != table || st->count < RESAMPLE_STREAM_HALF - 1 || st->count > RESAMPLE_STREAM_HALF * 2) {
        st->table = table;
        S_ResampleReset(st);
    }

    Com_Memcpy(st->fifo + st->count * 2, in, frames * 2 * sizeof(short));
    st->count += frames;
    while (st->index + RESAMPLE_STREAM_HALF * 2 <= st->count && n < RESAMPLE_STREAM_OUT) {
        const float* h = table->coef[(int)((int64_t)st->phase * table->phases / table->up)];
        const short* s = st->fifo + st->index * 2;
        float l = 0.0f, r = 0.0f;

        for (k = 0; k < RESAMPLE_STREAM_HALF * 2; k++) {
            l += h[k] * s[k * 2];
            r += h[k] * s[k * 2 + 1];
        }
        out[n * 2] = S_ResampleRound(l);
        out[n * 2 + 1] = S_ResampleRound(r);
        n++;
        st->phase += table->down;
        st->index += st->phase / table->up;
        st->phase %= table->up;
    }
    k = MIN(st->index, st->count);
    memmove(st->fifo, st->fifo + k * 2, (st->count - k) * 2 * sizeof(short));
    st->count -= k;
    st->index -= k;
    return n;
}

static short* S_ConvertSound(const byte* data, const snd_info_t* info, int speed, int* outFrames, float* gain) {
    const int chans = info->channels;
    const int frames = info->samples;
    int divisor, up, down, phases, c, i, k;
    int64_t count;
    float peak = 0.0f;
    float* in;
    float* wide;
    float* table;
    short* out;

    *gain = 1.0f;
    if ((chans != 1 && chans != 2) || !S_SupportedRate(info->rate) || frames < 1 || speed < 1) {
        return NULL;
    }
    divisor = S_ResampleDivisor(info->rate, speed);
    up = speed / divisor;
    down = info->rate / divisor;
    count = (int64_t)frames * up / down;
    if (count < 1 || (count * chans + SND_CHUNK_SIZE - 1) / SND_CHUNK_SIZE > soundChunks) {
        return NULL;
    }
    *outFrames = (int)count;

    out = (short*)malloc((size_t)count * chans * sizeof(short));
    if (!out) {
        return NULL;
    }
    if (up == down) {
        for (i = 0; i < frames * chans; i++) {
            out[i] = info->width == 2 ? ((const short*)data)[i] : (short)((data[i] - 128) * 256);
        }
        return out;
    }

    phases = MIN(up, RESAMPLE_MAX_PHASES);
    in = (float*)malloc(((size_t)frames + RESAMPLE_HALF * 2) * sizeof(float));
    wide = (float*)malloc((size_t)count * chans * sizeof(float));
    table = (float*)malloc((size_t)phases * RESAMPLE_HALF * 2 * sizeof(float));
    if (!in || !wide || !table) {
        free(in);
        free(wide);
        free(table);
        free(out);
        return NULL;
    }
    for (i = 0; i < phases; i++) {
        S_ResampleKernel(table + i * RESAMPLE_HALF * 2, RESAMPLE_HALF, (double)i / phases,
                         up < down ? 0.95 * up / down : 1.0);
    }

    for (c = 0; c < chans; c++) {
        float* x = in + RESAMPLE_HALF - 1;
        float top = 1.0f;
        int index = 0, phase = 0;

        for (i = 0; i < frames; i++) {
            const int at = i * chans + c;

            x[i] = info->width == 2 ? ((const short*)data)[at] : (float)((data[at] - 128) * 256);
            top = MAX(top, fabsf(x[i]));
        }
        if (fabsf(x[0] - x[frames - 1]) <= top * 0.0625f) {
            for (i = 0; i < RESAMPLE_HALF - 1; i++) {
                in[i] = x[(frames - (RESAMPLE_HALF - 1 - i) % frames) % frames];
            }
            for (i = 0; i <= RESAMPLE_HALF; i++) {
                x[frames + i] = x[i % frames];
            }
        } else {
            for (i = 0; i < RESAMPLE_HALF - 1; i++) {
                in[i] = 0.0f;
            }
            for (i = 0; i <= RESAMPLE_HALF; i++) {
                x[frames + i] = 0.0f;
            }
        }

        for (i = 0; i < *outFrames; i++) {
            const float* h = table + (int)((int64_t)phase * phases / up) * RESAMPLE_HALF * 2;
            const float* s = in + index;
            float v = 0.0f;

            if (!phase && up > down) {
                v = s[RESAMPLE_HALF - 1];
            } else {
                for (k = 0; k < RESAMPLE_HALF * 2; k++) {
                    v += h[k] * s[k];
                }
            }
            wide[i * chans + c] = v;
            peak = MAX(peak, fabsf(v));
            phase += down;
            index += phase / up;
            phase %= up;
        }
    }

    if (peak > 32767.0f) {
        *gain = peak / 32767.0f;
    }
    for (i = 0; i < *outFrames * chans; i++) {
        out[i] = S_ResampleRound(wide[i] / *gain);
    }
    free(in);
    free(wide);
    free(table);
    return out;
}

static qboolean S_SetSound(sfx_t* sfx, const short* pcm, int frames, int channels, float gain) {
    sndBuffer* chunks = NULL;
    sndBuffer* last = NULL;
    int left = pcm ? frames * channels : 0;
    const short* in = pcm;

    while (left > 0) {
        const int run = MIN(left, SND_CHUNK_SIZE);
        sndBuffer* chunk = SND_malloc();

        Com_Memcpy(chunk->sndChunk, in, run * sizeof(short));
        if (last) {
            last->next = chunk;
        } else {
            chunks = chunk;
        }
        last = chunk;
        in += run;
        left -= run;
    }

    SNDDMA_Lock();
    sfx->soundData = chunks;
    sfx->soundLength = pcm ? frames : 0;
    sfx->soundChannels = pcm ? channels : 0;
    sfx->gain = gain;
    sfx->loading = qfalse;
    SNDDMA_Unlock();
    return pcm ? qtrue : qfalse;
}

#define MAX_SOUND_JOBS 1024

typedef struct {
    sfx_t* sfx;
    byte* file;
    int fileLen;
    short* pcm;
    int frames;
    int speed;
    float gain;
    snd_info_t info;
    Q_ATOMIC int state;
} soundJob_t;

static soundJob_t s_soundJobs[MAX_SOUND_JOBS];
static int s_soundJobCount;
static qboolean s_asyncActive;
static cvar_t* s_asyncLoad;

#ifdef USE_CODEC_VORBIS
static void S_DecodeJob(void* data) {
    soundJob_t* job = (soundJob_t*)data;

    byte* pcm = S_OGG_DecodeMemory(job->file, job->fileLen, &job->info);

    if (!pcm) {
        job->state = 3;
        return;
    }
    job->pcm = S_ConvertSound(pcm + job->info.dataofs, &job->info, job->speed, &job->frames, &job->gain);
    free(pcm);
    job->state = 2;
}
#endif

void S_AsyncLoadBegin(void) {
    if (!s_asyncLoad) {
        s_asyncLoad = Cvar_Get("s_asyncLoad", "1", CVAR_ARCHIVE | CVAR_USERSAVE);
    }
    S_AsyncLoadFinish();
    s_asyncActive = (qboolean)(Com_JobWorkers() > 0 && s_asyncLoad->integer);
}

void S_AsyncLoadFinish(void) {
    int i;

    for (i = 0; i < s_soundJobCount; i++) {
        soundJob_t* job = &s_soundJobs[i];

        while (job->state == 1) {
            Sys_ThreadYield();
        }
        if (job->state == 2 && !S_SetSound(job->sfx, job->pcm, job->frames, job->info.channels, job->gain)) {
            Com_Printf(S_COLOR_YELLOW "WARNING: %s does not fit in sound memory\n", job->sfx->soundName);
            job->sfx->defaultSound = qtrue;
        } else if (job->state != 2) {
            job->sfx->loading = qfalse;
            Com_Printf(S_COLOR_YELLOW "WARNING: couldn't load sound: %s\n", job->sfx->soundName);
            job->sfx->defaultSound = qtrue;
        }
        if (job->pcm) {
            free(job->pcm);
            job->pcm = NULL;
        }
        if (job->file) {
            free(job->file);
            job->file = NULL;
        }
    }
    s_soundJobCount = 0;
    s_asyncActive = qfalse;
}

void S_AsyncLoadDiscard(void) {
    int i;

    for (i = 0; i < s_soundJobCount; i++) {
        soundJob_t* job = &s_soundJobs[i];

        while (job->state == 1) {
            Sys_ThreadYield();
        }
        job->sfx->loading = qfalse;
        if (job->pcm) {
            free(job->pcm);
            job->pcm = NULL;
        }
        if (job->file) {
            free(job->file);
            job->file = NULL;
        }
    }
    s_soundJobCount = 0;
    s_asyncActive = qfalse;
}

static qboolean S_LoadSoundAsync(sfx_t* sfx, const char* name) {
#ifndef USE_CODEC_VORBIS
    (void)sfx;
    (void)name;
    return qfalse;
#else
    soundJob_t* job;
    void* fileData = NULL;
    int len;

    if (!s_asyncActive || s_soundJobCount >= MAX_SOUND_JOBS || Q_stricmp(COM_GetExtension(name), "ogg")) {
        return qfalse;
    }
    len = FS_ReadFile(name, &fileData);
    if (len <= 0 || !fileData) {
        if (fileData) {
            FS_FreeFile(fileData);
        }
        return qfalse;
    }

    job = &s_soundJobs[s_soundJobCount];
    job->file = (byte*)malloc(len);
    if (!job->file) {
        FS_FreeFile(fileData);
        return qfalse;
    }
    Com_Memcpy(job->file, fileData, len);
    FS_FreeFile(fileData);

    job->sfx = sfx;
    job->fileLen = len;
    job->pcm = NULL;
    job->speed = dma.speed;
    job->state = 1;
    s_soundJobCount++;

    SNDDMA_Lock();
    sfx->soundData = NULL;
    sfx->soundLength = 0;
    sfx->loading = qtrue;
    SNDDMA_Unlock();
    sfx->lastTimeUsed = Com_Milliseconds();

    Com_JobsSubmit(S_DecodeJob, job);
    return qtrue;
#endif
}

static int64_t s_loadLookupUs, s_loadCodecUs, s_loadResampleUs;
static int s_loadWav, s_loadOgg;

void S_SoundLoadReport_f(void) {
    Com_Printf("sounds: %i wav, %i ogg | %.2f s finding, %.2f s reading and decoding, %.2f s resampling\n",
               s_loadWav, s_loadOgg, s_loadLookupUs / 1000000.0f, s_loadCodecUs / 1000000.0f,
               s_loadResampleUs / 1000000.0f);
    s_loadLookupUs = s_loadCodecUs = s_loadResampleUs = 0;
    s_loadWav = s_loadOgg = 0;
}

qboolean S_LoadSound(sfx_t* sfx) {
    byte* data;
    snd_info_t info;
    char name[MAX_QPATH];
    int64_t start;
    qboolean fits;
    short* pcm;
    int frames = 0;
    float gain;

    start = Sys_Microseconds();
    Q_strncpyz(name, sfx->soundName, sizeof(name));
    if (FS_ReadFile(name, NULL) < 0) {
        COM_StripExtension(sfx->soundName, name, sizeof(name));
        COM_DefaultExtension(name, sizeof(name), ".ogg");
    }
    s_loadLookupUs += Sys_Microseconds() - start;

    start = Sys_Microseconds();
    if (S_LoadSoundAsync(sfx, name)) {
        s_loadCodecUs += Sys_Microseconds() - start;
        s_loadOgg++;
        return qtrue;
    }

    start = Sys_Microseconds();
    data = S_CodecLoad(name, &info);
    s_loadCodecUs += Sys_Microseconds() - start;
    if (!data)
        return qfalse;
    if (!Q_stricmp(COM_GetExtension(name), "ogg")) {
        s_loadOgg++;
    } else {
        s_loadWav++;
    }

    if (info.width == 1) {
        Com_DPrintf(S_COLOR_YELLOW "WARNING: %s is an 8-bit audio file\n", sfx->soundName);
    }

    start = Sys_Microseconds();
    pcm = S_ConvertSound(data + info.dataofs, &info, dma.speed, &frames, &gain);
    fits = S_SetSound(sfx, pcm, frames, info.channels, gain);
    free(pcm);
    s_loadResampleUs += Sys_Microseconds() - start;
    Hunk_FreeTempMemory(data);
    if (!fits) {
        Com_Printf(S_COLOR_YELLOW "WARNING: %s does not fit in sound memory\n", sfx->soundName);
        return qfalse;
    }

    sfx->lastTimeUsed = Com_Milliseconds();

    return qtrue;
}

void S_DisplayFreeMemory(void) {
    Com_Printf("%d bytes sound buffer memory in use, %d free \n", totalInUse, inUse);
}
