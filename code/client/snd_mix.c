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
#include "client.h"
#include "snd_local.h"

static portable_samplepair_t paintbuffer[PAINTBUFFER_SIZE];
static int snd_vol;

static float S_ClampSample(float v) {
    if (v > 1.0f) {
        return 1.0f;
    }
    if (v < -1.0f) {
        return -1.0f;
    }
    return v;
}

static short S_FloatToShort(float v) {
    if (v >= 1.0f) {
        return 32767;
    }
    if (v <= -1.0f) {
        return -32768;
    }
    return (short)(v * 32768.0f);
}

void S_TransferPaintBuffer(int endtime) {
    int frames = endtime - s_paintedtime;
    int out_idx;
    int i, ch;

    if (!dma.buffer || frames <= 0 || dma.samples <= 0 || dma.channels <= 0) {
        return;
    }

    if (s_testsound->integer) {
        for (i = 0; i < frames; i++) {
            float v = (float)sin((s_paintedtime + i) * 0.1) * (20000.0f / 32768.0f);

            paintbuffer[i].left = v;
            paintbuffer[i].right = v;
        }
    }

    out_idx = ((unsigned int)s_paintedtime * (unsigned int)dma.channels) % (unsigned int)dma.samples;

    if (dma.isfloat && dma.samplebits == 32) {
        float* out = (float*)dma.buffer;

        for (i = 0; i < frames; i++) {
            float l = S_ClampSample(paintbuffer[i].left);
            float r = S_ClampSample(paintbuffer[i].right);

            for (ch = 0; ch < dma.channels; ch++) {
                out[out_idx] = (ch == 0) ? l : (ch == 1) ? r : 0.0f;
                if (++out_idx >= dma.samples) {
                    out_idx = 0;
                }
            }
        }
    } else if (dma.samplebits == 16) {
        short* out = (short*)dma.buffer;

        if (CL_VideoRecording() && dma.channels == 2) {
            static short recBuffer[PAINTBUFFER_SIZE * 2];

            for (i = 0; i < frames; i++) {
                short l = S_FloatToShort(paintbuffer[i].left);
                short r = S_FloatToShort(paintbuffer[i].right);

                recBuffer[i * 2] = out[out_idx] = l;
                if (++out_idx >= dma.samples) {
                    out_idx = 0;
                }
                recBuffer[i * 2 + 1] = out[out_idx] = r;
                if (++out_idx >= dma.samples) {
                    out_idx = 0;
                }
            }
            CL_WriteAVIAudioFrame((const byte*)recBuffer, frames * 2 * (int)sizeof(short));
        } else {
            for (i = 0; i < frames; i++) {
                short l = S_FloatToShort(paintbuffer[i].left);
                short r = S_FloatToShort(paintbuffer[i].right);

                for (ch = 0; ch < dma.channels; ch++) {
                    out[out_idx] = (ch == 0) ? l : (ch == 1) ? r : 0;
                    if (++out_idx >= dma.samples) {
                        out_idx = 0;
                    }
                }
            }
        }
    } else if (dma.samplebits == 8) {
        unsigned char* out = (unsigned char*)dma.buffer;

        for (i = 0; i < frames; i++) {
            int l = (S_FloatToShort(S_ClampSample(paintbuffer[i].left)) >> 8) + 128;
            int r = (S_FloatToShort(S_ClampSample(paintbuffer[i].right)) >> 8) + 128;

            for (ch = 0; ch < dma.channels; ch++) {
                out[out_idx] = (unsigned char)((ch == 0) ? l : (ch == 1) ? r : 128);
                if (++out_idx >= dma.samples) {
                    out_idx = 0;
                }
            }
        }
    }
}
static void S_PaintChannelFrom16_scalar(channel_t* ch, const sfx_t* sc, int count, int sampleOffset, int bufferOffset) {
    int aoff, boff;
    int leftvol, rightvol;
    int i, j;
    portable_samplepair_t* samp;
    sndBuffer* chunk;
    float* samples;
    float fleftvol, frightvol;

    if (sc->soundChannels <= 0) {
        return;
    }

    samp = &paintbuffer[bufferOffset];

    if (ch->doppler) {
        sampleOffset = sampleOffset * ch->oldDopplerScale;
    }

    if (sc->soundChannels == 2) {
        sampleOffset *= sc->soundChannels;

        if (sampleOffset & 1) {
            sampleOffset &= ~1;
        }
    }

    chunk = sc->soundData;
    while (sampleOffset >= SND_CHUNK_SIZE) {
        chunk = chunk->next;
        sampleOffset -= SND_CHUNK_SIZE;
        if (!chunk) {
            chunk = sc->soundData;
        }
    }

    if (!ch->doppler || ch->dopplerScale == 1.0f) {
        leftvol = ch->leftvol * snd_vol;
        rightvol = ch->rightvol * snd_vol;
        samples = chunk->sndChunk;
        for (i = 0; i < count; i++) {
            float data = samples[sampleOffset++];
            samp[i].left += data * ((float)leftvol * (1.0f / 65536.0f));

            if (sc->soundChannels == 2) {
                data = samples[sampleOffset++];
            }
            samp[i].right += data * ((float)rightvol * (1.0f / 65536.0f));

            if (sampleOffset == SND_CHUNK_SIZE) {
                chunk = chunk->next;
                samples = chunk->sndChunk;
                sampleOffset = 0;
            }
        }
    } else {
        float ooff = (float)sampleOffset;
        fleftvol = ch->leftvol * snd_vol;
        frightvol = ch->rightvol * snd_vol;

        samples = chunk->sndChunk;
        for (i = 0; i < count; i++) {
            float fdata[2] = {0.0f, 0.0f};
            float frames;

            aoff = (int)ooff;
            ooff += ch->dopplerScale * sc->soundChannels;
            boff = (int)ooff;
            for (j = aoff; j < boff; j += sc->soundChannels) {
                if (j == SND_CHUNK_SIZE) {
                    chunk = chunk->next;
                    if (!chunk) {
                        chunk = sc->soundData;
                    }
                    samples = chunk->sndChunk;
                    ooff -= SND_CHUNK_SIZE;
                }
                if (sc->soundChannels == 2) {
                    fdata[0] += samples[j & (SND_CHUNK_SIZE - 1)];
                    fdata[1] += samples[(j + 1) & (SND_CHUNK_SIZE - 1)];
                } else {
                    const float v = samples[j & (SND_CHUNK_SIZE - 1)];
                    fdata[0] += v;
                    fdata[1] += v;
                }
            }
            frames = (float)(boff - aoff) / (float)sc->soundChannels;
            if (frames <= 0.0f) {
                frames = 1.0f;
            }
            samp[i].left += (fdata[0] / frames) * ((float)fleftvol * (1.0f / 65536.0f));
            samp[i].right += (fdata[1] / frames) * ((float)frightvol * (1.0f / 65536.0f));
        }
    }
}
static void S_PaintChannelFrom16(channel_t* ch, const sfx_t* sc, int count, int sampleOffset, int bufferOffset) {
    if (ch->hrtf &&
        S_HrtfPaint(ch, sc, count, sampleOffset, &paintbuffer[bufferOffset], snd_vol, ch >= loop_channels && ch < loop_channels + MAX_CHANNELS)) {
        return;
    }
    S_PaintChannelFrom16_scalar(ch, sc, count, sampleOffset, bufferOffset);
}

void S_PaintChannels(int endtime) {
    int i;
    int end;
    int stream;
    channel_t* ch;
    sfx_t* sc;
    int ltime, count;
    int sampleOffset;

    snd_vol = s_volume->value * 255;

    while (s_paintedtime < endtime) {
        end = endtime;
        if (endtime - s_paintedtime > PAINTBUFFER_SIZE) {
            end = s_paintedtime + PAINTBUFFER_SIZE;
        }

        Com_Memset(paintbuffer, 0, sizeof(paintbuffer));
        for (stream = 0; stream < MAX_RAW_STREAMS; stream++) {
            if (s_rawend[stream] >= s_paintedtime) {
                const portable_samplepair_t* rawsamples = s_rawsamples[stream];
                const int stop = (end < s_rawend[stream]) ? end : s_rawend[stream];
                for (i = s_paintedtime; i < stop; i++) {
                    const int s = i & (MAX_RAW_SAMPLES - 1);
                    paintbuffer[i - s_paintedtime].left += rawsamples[s].left;
                    paintbuffer[i - s_paintedtime].right += rawsamples[s].right;
                }
            }
        }

        if (s_voiceVolume->value > 0.0f) {
            voiceChannel_t* vc = s_voiceChannels;

            for (stream = 0; stream < MAX_VOICE_CHANNELS; stream++, vc++) {
                const float gain = s_voiceVolume->value * vc->volume;
                int from;
                int to;

                if (vc->start >= vc->end) {
                    continue;
                }
                from = (vc->start < s_paintedtime) ? s_paintedtime : vc->start;
                to = (vc->end > end) ? end : vc->end;
                if (from < to) {
                    for (i = from; i < to; i++) {
                        const float v = vc->samples[i & (MAX_VOICE_SAMPLES - 1)] * gain;
                        paintbuffer[i - s_paintedtime].left += v;
                        paintbuffer[i - s_paintedtime].right += v;
                    }
                } else {
                    Com_DPrintf("voice channel %d: no data in the paint window\n", stream);
                }
                if (vc->start < s_paintedtime) {
                    vc->start = s_paintedtime;
                    if (vc->end <= s_paintedtime) {
                        Com_DPrintf("voice channel %d: consumed all buffered voice samples\n", stream);
                    }
                }
            }
        }

        ch = s_channels;
        for (i = 0; i < MAX_CHANNELS; i++, ch++) {
            if (!ch->thesfx || (ch->leftvol < 0.25 && ch->rightvol < 0.25)) {
                continue;
            }

            ltime = s_paintedtime;
            sc = ch->thesfx;

            if (sc->soundData == NULL || sc->soundLength == 0) {
                continue;
            }

            sampleOffset = ltime - ch->startSample;
            count = end - ltime;
            if (sampleOffset + count > sc->soundLength) {
                count = sc->soundLength - sampleOffset;
            }

            if (count > 0) {
                S_PaintChannelFrom16(ch, sc, count, sampleOffset, ltime - s_paintedtime);
            }
        }

        ch = loop_channels;
        for (i = 0; i < numLoopChannels; i++, ch++) {
            if (!ch->thesfx || (!ch->leftvol && !ch->rightvol)) {
                continue;
            }

            ltime = s_paintedtime;
            sc = ch->thesfx;

            if (sc->soundData == NULL || sc->soundLength == 0) {
                continue;
            }
            do {
                sampleOffset = (ltime % sc->soundLength);

                count = end - ltime;
                if (sampleOffset + count > sc->soundLength) {
                    count = sc->soundLength - sampleOffset;
                }

                if (count > 0) {
                    S_PaintChannelFrom16(ch, sc, count, sampleOffset, ltime - s_paintedtime);
                    ltime += count;
                }
            } while (ltime < end);
        }

        S_TransferPaintBuffer(end);
        s_paintedtime = end;
    }
}
