/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.
Copyright (C) 2005 Stuart Dalton (badcdev@gmail.com)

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
#include "snd_codec.h"

static int FGetLittleLong(fileHandle_t f) {
    int v;

    FS_Read(&v, sizeof(v), f);

    return LittleLong(v);
}

static short FGetLittleShort(fileHandle_t f) {
    short v;

    FS_Read(&v, sizeof(v), f);

    return LittleShort(v);
}

static int S_ReadChunkInfo(fileHandle_t f, char* name) {
    int len, r;

    name[4] = 0;

    r = FS_Read(name, 4, f);
    if (r != 4)
        return -1;

    len = FGetLittleLong(f);
    if (len < 0 || len > INT_MAX - 2) {
        Com_Printf(S_COLOR_YELLOW "WARNING: Invalid chunk length\n");
        return -1;
    }

    return len;
}

static int S_FindRIFFChunk(fileHandle_t f, char* chunk) {
    char name[5];
    int len;

    while ((len = S_ReadChunkInfo(f, name)) >= 0) {
        if (!Q_strncmp(name, chunk, 4))
            return len;

        len = PAD(len, 2);

        FS_Seek(f, len, FS_SEEK_CUR);
    }

    return -1;
}

static void S_ByteSwapRawSamples(int samples, int width, int s_channels, const byte* data) {
    int i;

    if (width != 2) {
        return;
    }
    if (LittleShort(256) == 256) {
        return;
    }

    if (s_channels == 2) {
        samples <<= 1;
    }
    for (i = 0; i < samples; i++) {
        ((short*)data)[i] = LittleShort(((short*)data)[i]);
    }
}

static qboolean S_ReadRIFFHeader(fileHandle_t file, snd_info_t* info) {
    char dump[16];
    int bits;
    int fmtlen = 0;

    FS_Read(dump, 12, file);

    if ((fmtlen = S_FindRIFFChunk(file, "fmt ")) < 0) {
        Com_Printf(S_COLOR_RED "ERROR: Couldn't find \"fmt\" chunk\n");
        return qfalse;
    }

    FGetLittleShort(file);
    info->channels = FGetLittleShort(file);
    info->rate = FGetLittleLong(file);
    FGetLittleLong(file);
    FGetLittleShort(file);
    bits = FGetLittleShort(file);

    if (bits < 8) {
        Com_Printf(S_COLOR_RED "ERROR: Less than 8 bit sound is not supported\n");
        return qfalse;
    }

    if (info->channels < 1 || info->rate < 1) {
        Com_Printf(S_COLOR_RED "ERROR: Invalid channel count or sample rate\n");
        return qfalse;
    }

    info->width = bits / 8;
    info->dataofs = 0;

    if (fmtlen > 16) {
        fmtlen -= 16;
        FS_Seek(file, fmtlen, FS_SEEK_CUR);
    }

    if ((info->size = S_FindRIFFChunk(file, "data")) < 0) {
        Com_Printf(S_COLOR_RED "ERROR: Couldn't find \"data\" chunk\n");
        return qfalse;
    }
    info->samples = (info->size / info->width) / info->channels;

    return qtrue;
}

snd_codec_t wav_codec =
    {
        "wav",
        S_WAV_CodecLoad,
        S_WAV_CodecOpenStream,
        S_WAV_CodecReadStream,
        S_WAV_CodecCloseStream,
        NULL};

void* S_WAV_CodecLoad(const char* filename, snd_info_t* info) {
    fileHandle_t file;
    void* buffer;

    FS_FOpenFileRead(filename, &file, qtrue);
    if (!file) {
        return NULL;
    }

    if (!S_ReadRIFFHeader(file, info)) {
        FS_FCloseFile(file);
        Com_Printf(S_COLOR_RED "ERROR: Incorrect/unsupported format in \"%s\"\n",
                   filename);
        return NULL;
    }

    buffer = Hunk_AllocateTempMemory(info->size);
    if (!buffer) {
        FS_FCloseFile(file);
        Com_Printf(S_COLOR_RED "ERROR: Out of memory reading \"%s\"\n",
                   filename);
        return NULL;
    }

    FS_Read(buffer, info->size, file);
    S_ByteSwapRawSamples(info->samples, info->width, info->channels, (byte*)buffer);

    FS_FCloseFile(file);
    return buffer;
}

static unsigned int S_WAVMemLong(const byte* p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static unsigned short S_WAVMemShort(const byte* p) {
    return (unsigned short)(p[0] | (p[1] << 8));
}

static qboolean S_WAVFindChunkMem(const byte* data, int length, int start, const char* id, int* chunkPos, int* chunkLen) {
    int pos = start;

    while (pos >= 0 && pos + 8 <= length) {
        int len = (int)S_WAVMemLong(data + pos + 4);

        if (len < 0 || len > length - pos - 8) {
            return qfalse;
        }
        if (!memcmp(data + pos, id, 4)) {
            *chunkPos = pos + 8;
            *chunkLen = len;
            return qtrue;
        }
        pos += 8 + PAD(len, 2);
    }
    return qfalse;
}

byte* S_WAV_DecodeMemory(const byte* data, int length, snd_info_t* info) {
    int fmtPos, fmtLen, dataPos, dataLen, bits;
    byte* pcm;

    if (!data || length < 12 || !info) {
        return NULL;
    }
    if (!S_WAVFindChunkMem(data, length, 12, "fmt ", &fmtPos, &fmtLen) || fmtLen < 16) {
        return NULL;
    }
    if (!S_WAVFindChunkMem(data, length, fmtPos + PAD(fmtLen, 2), "data", &dataPos, &dataLen) || dataLen <= 0) {
        return NULL;
    }

    info->channels = S_WAVMemShort(data + fmtPos + 2);
    info->rate = (int)S_WAVMemLong(data + fmtPos + 4);
    bits = S_WAVMemShort(data + fmtPos + 14);
    if (info->channels < 1 || info->rate < 1 || bits < 8) {
        return NULL;
    }
    info->width = bits / 8;
    if (info->width < 1 || dataLen % (info->width * info->channels)) {
        return NULL;
    }
    info->size = dataLen;
    info->dataofs = 0;
    info->samples = (dataLen / info->width) / info->channels;

    pcm = (byte*)malloc(dataLen);
    if (!pcm) {
        return NULL;
    }
    memcpy(pcm, data + dataPos, dataLen);
    S_ByteSwapRawSamples(info->samples, info->width, info->channels, pcm);
    return pcm;
}

snd_stream_t* S_WAV_CodecOpenStream(const char* filename) {
    snd_stream_t* rv;

    rv = S_CodecUtilOpen(filename, &wav_codec);
    if (!rv)
        return NULL;

    if (!S_ReadRIFFHeader(rv->file, &rv->info)) {
        S_CodecUtilClose(&rv);
        return NULL;
    }

    return rv;
}

void S_WAV_CodecCloseStream(snd_stream_t* stream) {
    S_CodecUtilClose(&stream);
}

int S_WAV_CodecReadStream(snd_stream_t* stream, int bytes, void* buffer) {
    int remaining = stream->info.size - stream->pos;
    int samples;

    if (remaining <= 0)
        return 0;
    if (bytes > remaining)
        bytes = remaining;
    stream->pos += bytes;
    samples = (bytes / stream->info.width) / stream->info.channels;
    FS_Read(buffer, bytes, stream->file);
    S_ByteSwapRawSamples(samples, stream->info.width, stream->info.channels, buffer);
    return bytes;
}
