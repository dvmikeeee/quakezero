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
#include "ui_web.h"

#define TR_SECTION_H SM_Len(675.0f)
#define TR_RETAIL_CARDS 3
#define TR_BAR 8.0f
#define TR_LINE SM_LineHeight(TR_TEXT_SIZE, 1.6f)

typedef enum {
    TR_HIT_NONE,
    TR_HIT_CARD,
    TR_HIT_START,
    TR_HIT_VIDEO,
    TR_HIT_VIDEO_BLOCK,
    TR_HIT_VIDEO_CLOSE,
    TR_HIT_VIDEO_SCREEN,
    TR_HIT_VIDEO_PLAY,
    TR_HIT_MAP,
    TR_HIT_BACK,
    TR_HIT_MODE_DUEL,
    TR_HIT_MODE_TDM
} trHitType_t;

typedef struct {
    const char* map;
    const char* picture;
    const char* title;
    const char* subtitle;
    const char* text;
    const char* command;
    const char* video;
    float length;
    const char* author;
} trCard_t;

static const trCard_t trCards[] = {
    {"qztraining", "webui/img/training/training.jpg", "Crash Course", "Welcome to the Arena",
     "Meet _Crash_, our IRON VEIL trainer, and get a guided tour of some of the basic items of combat.",
     "map qztraining _training", NULL, 0, NULL},
    {"qzpractice2", "webui/img/training/strafe.jpg", "Accelerate", "Travelling at High Speed",
     "Practice the basics of _Strafe Jumping_, an essential skill to learning how to move faster than other arena "
     "combatants.",
     "map qzpractice2 _sj; wait 2; team f", "strafe.mp4", 110.63f, NULL},
    {"qzpractice1", "webui/img/training/rocket.jpg", "Elevate", "Reaching Great Heights",
     "Use your projectile weapons to perform _Rocket Jumps_, and access areas of the arena in entirely different "
     "ways.",
     "map qzpractice1 _rj; wait 2; team f", "rocket.mp4", 104.77f, NULL},
    {"thunderstruck", "", "Tracking", "Keeping the Beam On",
     "Keep the _Lightning Gun_ on a bot that does nothing but dodge. It never fights back and never goes "
     "down.",
     "map thunderstruck _lgtrack; wait 2; team f; addbot crash 5", NULL, 0, NULL},
    {"", "webui/img/training/spawntrainer.jpg", "Spawn Trainer", "Spawn Chances and Item Timers",
     "Pick a map: every spawn point is marked with the engine's spawn chance for your position, and every "
     "item shows its respawn timer. Runs as a local game with cheats so the overlay is visible.",
     NULL, NULL, 0, "by mijkeeee"},
};
#define TR_NUM_CARDS ((int)ARRAY_LEN(trCards))
#define TR_MAX_MAPS 256
#define TR_MAP_NAME 64

static struct {
    qboolean loaded;
    qhandle_t picture[TR_NUM_CARDS];
    float hover[TR_NUM_CARDS];
    int lastTime;
    float scroll;
    float content;
    qboolean videoOpen;
    int video;
    qboolean cinOn;
    int cin;
    int extents[4];
    qboolean paused;
    qboolean ended;
    qboolean failed;
    float played;
    float progress;
    int screen;
    int mode;
    char mapNames[TR_MAX_MAPS][TR_MAP_NAME];
    qhandle_t mapShots[TR_MAX_MAPS];
    int mapCount;
    float mapScroll;
    float mapMaxScroll;
    float mapHover[TR_MAX_MAPS];
} tr;

static const vec4_t trYellow = SM_RGB(124, 190, 255);
static const vec4_t trBlack80 = {0.0f, 0.0f, 0.0f, 0.52f};

#define TR_VIDEO_W 1280.0f
#define TR_VIDEO_PAD 15.0f
#define TR_VIDEO_TITLE 57.6f
#define TR_VIDEO_ROW 24.0f
#define TR_VIDEO_GAP 15.0f
#define TR_VIDEO_GLYPH 14.0f
#define TR_VIDEO_BIG 36.0f
#define TR_VIDEO_STALL 0.25f

static const vec4_t trDialog = {0.032f, 0.042f, 0.058f, 0.97f};

static void TR_VideoClose(void) {
    if (tr.cinOn) {
        trap_CIN_StopCinematic(tr.cin);
    }
    tr.cinOn = qfalse;
    tr.videoOpen = qfalse;
}

static void TR_VideoStart(void) {
    tr.cin = trap_CIN_PlayCinematic(trCards[tr.video].video, 0, 0, 0, 0, CIN_hold);
    tr.cinOn = tr.cin >= 0 ? qtrue : qfalse;
    tr.failed = !tr.cinOn;
    tr.extents[2] = 0;
    tr.played = 0;
    tr.paused = qfalse;
    tr.ended = qfalse;
}

static void TR_VideoOpen(int i) {
    TR_VideoClose();
    tr.videoOpen = qtrue;
    tr.video = i;
    tr.failed = qfalse;
    tr.paused = qfalse;
    tr.ended = qfalse;
    tr.played = 0;
    tr.progress = 0;
    trap_Cmd_ExecuteText(EXEC_NOW, va("videofetch %s\n", trCards[i].video));
}

static void TR_VideoToggle(void) {
    if (!tr.cinOn) {
        return;
    }
    if (tr.ended) {
        trap_CIN_StopCinematic(tr.cin);
        TR_VideoStart();
        return;
    }
    tr.paused = !tr.paused;
}

static void TR_VideoUpdate(float dt) {
    if (!tr.cinOn) {
        if (!tr.failed) {
            tr.progress = trap_Cvar_VariableValue("cl_videoProgress");
            if (tr.progress < 0) {
                tr.failed = qtrue;
            } else if (tr.progress >= 100) {
                TR_VideoStart();
            }
        }
        return;
    }
    if (tr.paused || tr.ended) {
        return;
    }
    switch (trap_CIN_RunCinematic(tr.cin)) {
        case FMV_IDLE:
            tr.ended = qtrue;
            tr.played = trCards[tr.video].length;
            break;
        case FMV_EOF:
            tr.cinOn = qfalse;
            tr.failed = qtrue;
            break;
        default:
            if (dt < TR_VIDEO_STALL) {
                tr.played += dt;
            }
            break;
    }
    if (tr.played > trCards[tr.video].length) {
        tr.played = trCards[tr.video].length;
    }
}

static void TR_Triangle(float x, float y, float size, const vec4_t color) {
    int rows = (int)(size * smScale + 0.5f);
    int r;

    for (r = 0; r < rows; r++) {
        float t = (r + 0.5f) / rows;

        SM_Fill(x, y + r / smScale, (t < 0.5f ? t : 1.0f - t) * 2.0f * size * 0.866f, 1.0f / smScale, color, NULL);
    }
}

static void TR_Glyph(float x, float y, float size, qboolean pause, const vec4_t color) {
    if (pause) {
        SM_Fill(x + size * 0.15f, y, size * 0.25f, size, color, NULL);
        SM_Fill(x + size * 0.6f, y, size * 0.25f, size, color, NULL);
    } else {
        TR_Triangle(x + size * 0.15f, y, size, color);
    }
}

static void TR_Loader(float x, float y) {
    float size = SM_Len(24.0f), thick = SM_LenBorder(4.0f);
    float r = (size - thick) * 0.5f;
    float cx = x + size * 0.5f, cy = y + size * 0.5f;
    float turn = (uiInfo.uiDC.realTime % 750) / 750.0f * 2 * M_PI;
    int i;

    for (i = 0; i < 36; i++) {
        float a = i * (2 * M_PI / 36);
        float rel = a - turn;

        rel = rel - 2 * M_PI * floor(rel / (2 * M_PI));
        if (rel > M_PI * 0.25f && rel < M_PI * 0.75f) {
            continue;
        }
        SM_Fill(cx + cos(a) * r - thick * 0.5f, cy + sin(a) * r - thick * 0.5f, thick, thick, trYellow, NULL);
    }
}

static void TR_DrawVideo(void) {
    const trCard_t* card = &trCards[tr.video];
    float side = smVW * 0.15f, width = smVW * 0.7f;
    float inner = width - 2 * TR_VIDEO_PAD;
    float vw = inner < TR_VIDEO_W ? inner : TR_VIDEO_W;
    float vh = vw * 9.0f / 16.0f;
    float room = smBottom - 2 * TR_VIDEO_GAP - (2 * TR_VIDEO_PAD + TR_VIDEO_TITLE + TR_VIDEO_GAP + TR_VIDEO_ROW);
    float h, top, x, y, vx, vy, sx, sy, row, tw, tx, fill;
    int e[4];
    smRect_t band;
    char time[32];

    if (vh > room) {
        vh = room;
        vw = vh * 16.0f / 9.0f;
    }
    h = 2 * TR_VIDEO_PAD + TR_VIDEO_TITLE + vh + TR_VIDEO_GAP + TR_VIDEO_ROW;
    top = smBottom * 0.5f - h * 0.5f;
    x = side + TR_VIDEO_PAD;
    y = top + TR_VIDEO_PAD;
    band = SM_R(0, top, smVW, h);

    SM_Fill(0, 0, smVW, smBottom, trBlack80, NULL);
    SM_Hit(0, 0, smVW, smBottom, TR_HIT_VIDEO_BLOCK, 0, NULL);
    SM_Fill(0, top, smVW, h, trDialog, NULL);
    if (tr.picture[tr.video]) {
        SM_Pic(0, top + h * 0.5f - smVW * 0.5f, smVW, smVW, tr.picture[tr.video], &band);
    }
    SM_Fill(side, top, width, h, trBlack80, NULL);

    y += TR_VIDEO_TITLE;

    sx = 640.0f / uiInfo.uiDC.glconfig.vidWidth;
    sy = 480.0f / uiInfo.uiDC.glconfig.vidHeight;
    e[0] = (int)((x + (inner - vw) * 0.5f) * smScale * sx + 0.5f);
    e[1] = (int)((smTop + y * smScale) * sy + 0.5f);
    e[2] = (int)(vw * smScale * sx + 0.5f);
    e[3] = (int)(vh * smScale * sy + 0.5f);
    vx = e[0] / sx / smScale;
    vy = (e[1] / sy - smTop) / smScale;
    vw = e[2] / sx / smScale;
    vh = e[3] / sy / smScale;

    SM_TextRaw(vx + vw - SM_Advance(FONT_SANS, 32, "\xc3\x97", -1),
               SM_Baseline(FONT_SANS, 32, vy - TR_VIDEO_TITLE, 18.6667f), FONT_SANS, 32, trYellow, "\xc3\x97", -1, qfalse);
    SM_Hit(vx + vw - 24, vy - TR_VIDEO_TITLE - 8, 24, 32, TR_HIT_VIDEO_CLOSE, 0, NULL);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(vx, SM_Baseline(FONT_DEFAULT, 48, vy - TR_VIDEO_TITLE, TR_VIDEO_TITLE), FONT_DEFAULT, 48, smText, card->title,
            -1, qfalse);
    SM_SetSpacing(0);
    SM_Fill(vx, vy, vw, vh, smPage, NULL);
    if (tr.cinOn) {
        if (memcmp(e, tr.extents, sizeof(e))) {
            memcpy(tr.extents, e, sizeof(e));
            trap_CIN_SetExtents(tr.cin, e[0], e[1], e[2], e[3]);
        }
        trap_CIN_DrawCinematic(tr.cin);
        if (tr.paused || tr.ended) {
            float box = TR_VIDEO_BIG * 2;

            SM_Fill(vx + (vw - box) * 0.5f, vy + (vh - box) * 0.5f, box, box, trBlack80, NULL);
            TR_Glyph(vx + (vw - TR_VIDEO_BIG) * 0.5f + TR_VIDEO_BIG * 0.1f, vy + (vh - TR_VIDEO_BIG) * 0.5f,
                     TR_VIDEO_BIG, qfalse, smText);
        }
    } else if (tr.failed) {
        const char* text = "Video unavailable";

        SM_Text(vx + SM_Center(vw, SM_Advance(FONT_SANS, 21.3333f, text, -1)),
                SM_Baseline(FONT_SANS, 21.3333f, vy + vh * 0.5f - 17.0f, 34.0f), FONT_SANS, 21.3333f, smText, text, -1,
                qfalse);
    } else {
        TR_Loader(vx + vw * 0.5f - SM_Len(12.0f), vy + vh * 0.5f - SM_Len(12.0f));
    }
    SM_Hit(vx, vy, vw, vh, TR_HIT_VIDEO_SCREEN, 0, NULL);

    row = vy + vh + TR_VIDEO_GAP;
    if (tr.cinOn) {
        int now = (int)tr.played, all = (int)trCards[tr.video].length;

        Com_sprintf(time, sizeof(time), "%i:%02i / %i:%02i", now / 60, now % 60, all / 60, all % 60);
        fill = trCards[tr.video].length > 0 ? tr.played / trCards[tr.video].length : 0;
    } else {
        Com_sprintf(time, sizeof(time), "%i%%", tr.failed ? 0 : (int)tr.progress);
        fill = tr.failed ? 0 : tr.progress / 100.0f;
    }
    TR_Glyph(vx + (TR_VIDEO_ROW - TR_VIDEO_GLYPH) * 0.5f, row + (TR_VIDEO_ROW - TR_VIDEO_GLYPH) * 0.5f, TR_VIDEO_GLYPH,
             tr.cinOn && !tr.paused && !tr.ended, SM_Over(TR_HIT_VIDEO_PLAY, 0) ? trYellow : smText);
    SM_Hit(vx, row, TR_VIDEO_ROW, TR_VIDEO_ROW, TR_HIT_VIDEO_PLAY, 0, NULL);
    tw = SM_Advance(FONT_SANS, 15, time, -1);
    SM_Text(vx + vw - tw, SM_Baseline(FONT_SANS, 15, row, TR_VIDEO_ROW), FONT_SANS, 15, smText, time, -1, qfalse);
    tx = vx + TR_VIDEO_ROW + 12;
    tw = vw - (tx - vx) - tw - 12;
    SM_Fill(tx, row + TR_VIDEO_ROW * 0.5f - 2, tw, 4, smBorder, NULL);
    if (fill > 0) {
        SM_Fill(tx, row + TR_VIDEO_ROW * 0.5f - 2, tw * (fill > 1 ? 1 : fill), 4, trYellow, NULL);
    }
}

static void TR_BuildMapList(void);

static void TR_Launch(int i) {
    if (i < 0 || i >= TR_NUM_CARDS) {
        return;
    }
    if (!trCards[i].command) {
        /* the Spawn Trainer card opens the map picker instead of starting a map */
        tr.screen = 1;
        tr.scroll = 0;
        TR_BuildMapList();
        return;
    }
    trap_Cvar_Set("bot_minplayers", "0");
    trap_Cvar_Set("sv_serverType", "0");
    trap_Cvar_Set("g_ranked", "0");
    trap_Cmd_ExecuteText(EXEC_APPEND, va("%s\n", trCards[i].command));
}

#define TR_MAX_WORDS 48
#define TR_TEXT_SIZE 15.0f

typedef struct {
    char text[32];
    float width;
} trWord_t;

static float TR_WordWidth(const char* word, qboolean* italic) {
    char piece[32];
    float w = 0;
    int n = 0;

    for (;; word++) {
        if (*word == '_' || !*word) {
            piece[n] = '\0';
            if (n) {
                w += SM_Advance(*italic ? SM_ItalicFace() : FONT_SANS, TR_TEXT_SIZE, piece, -1);
            }
            n = 0;
            if (!*word) {
                return w;
            }
            *italic = (qboolean)!*italic;
            continue;
        }
        if (n < (int)sizeof(piece) - 1) {
            piece[n++] = *word;
        }
    }
}

static float TR_DrawWord(float x, float baseline, const char* word, qboolean* italic, const smRect_t* clip) {
    char piece[32];
    int n = 0;

    for (;; word++) {
        if (*word == '_' || !*word) {
            piece[n] = '\0';
            if (n) {
                int font = *italic ? SM_ItalicFace() : FONT_SANS;

                if (SM_TextInside(baseline, TR_TEXT_SIZE, clip)) {
                    SM_Text(x, baseline, font, TR_TEXT_SIZE, smText, piece, -1, qfalse);
                }
                x += SM_Advance(font, TR_TEXT_SIZE, piece, -1);
            }
            n = 0;
            if (!*word) {
                return x;
            }
            *italic = (qboolean)!*italic;
            continue;
        }
        if (n < (int)sizeof(piece) - 1) {
            piece[n++] = *word;
        }
    }
}

static void TR_DrawParagraph(float x, float y, float width, const char* text, const smRect_t* clip) {
    trWord_t words[TR_MAX_WORDS];
    float space = SM_Advance(FONT_SANS, TR_TEXT_SIZE, " ", -1);
    qboolean measureItalic = qfalse, drawItalic = qfalse;
    int count = 0, first = 0;
    const char* p = text;

    while (*p && count < TR_MAX_WORDS) {
        int n = 0;

        while (*p == ' ') {
            p++;
        }
        while (*p && *p != ' ' && n < (int)sizeof(words[0].text) - 1) {
            words[count].text[n++] = *p++;
        }
        words[count].text[n] = '\0';
        if (n) {
            words[count].width = TR_WordWidth(words[count].text, &measureItalic);
            count++;
        }
    }

    while (first < count) {
        float used = words[first].width;
        float gap = space;
        float cx = x;
        int last = first;
        int i;

        while (last + 1 < count && used + space + words[last + 1].width <= width) {
            last++;
            used += space + words[last].width;
        }
        if (last + 1 < count && last > first) {
            gap = space + (width - used) / (last - first);
        }
        for (i = first; i <= last; i++) {
            TR_DrawWord(cx, SM_Baseline(FONT_SANS, TR_TEXT_SIZE, y, TR_LINE), words[i].text, &drawItalic, clip);
            cx += words[i].width + gap;
        }
        y += TR_LINE;
        first = last + 1;
    }
}

static float TR_Ease(float t) {
    return t * t * (3 - 2 * t);
}

static void TR_Button(float x, float y, float w, const char* label, qboolean over, const smRect_t* clip) {
    if (SM_Narrow()) {
        SM_WebButtonPadded(x, y, w, 0, 2.75f, label, qfalse, over, clip);
    } else {
        SM_WebButton(x, y, w, label, qfalse, over, clip);
    }
}

static void TR_DrawSection(int i, float x, float y, float w, const smRect_t* clip) {
    const trCard_t* card = &trCards[i];
    float f = TR_Ease(tr.hover[i]);
    vec4_t back = {0.028f, 0.038f, 0.052f, 0.42f + 0.24f * f};
    vec4_t shade = {0, 0, 0, 0.38f * (1 - f)};
    float titleLine = SM_LineHeight(36.0f, 1.25f), subLine = SM_LineHeight(18.6667f, 1.3f);
    float ty = y + w + SM_StrutBelow(TR_TEXT_SIZE, TR_LINE);
    float pad = SM_Len(15.0f);
    int buttons = card->video ? 2 : 1;
    float bw = SM_Percent(w, 45.0f), gap = SM_Percent(w, 4.0f);
    float bx = x + SM_Center(w, buttons * bw + gap);
    float by = y + TR_SECTION_H - pad - SM_WEB_BUTTON_H;

    SM_Fill(x, y, w, TR_SECTION_H, back, clip);
    SM_Pic(x, y, w, w, tr.picture[i], clip);
    SM_Fill(x, y, w, w, shade, clip);
    SM_Border(x, y, w, TR_SECTION_H, SM_LenBorder(1.0f), f > 0.5f ? smPrimary : smBorder, clip);

    if (SM_TextInside(SM_Baseline(FONT_DEFAULT, 36, ty, titleLine), 36, clip)) {
        SM_SetSpacing(SM_SPACING_H1);
        SM_Text(x + SM_Center(w, SM_Advance(FONT_DEFAULT, 36, card->title, -1)),
                SM_Baseline(FONT_DEFAULT, 36, ty, titleLine), FONT_DEFAULT, 36, smText, card->title, -1, qfalse);
        SM_SetSpacing(0);
    }
    ty += titleLine;
    if (SM_TextInside(SM_Baseline(FONT_SANS, 18.6667f, ty, subLine), 18.6667f, clip)) {
        SM_SetSpacing(SM_SPACING_H1);
        SM_Text(x + SM_Center(w, SM_AdvanceBold(FONT_SANS, 18.6667f, card->subtitle, -1, qtrue)),
                SM_Baseline(FONT_SANS, 18.6667f, ty, subLine), FONT_SANS, 18.6667f, smMuted, card->subtitle, -1, qtrue);
        SM_SetSpacing(0);
    }
    ty += subLine;
    if (card->author && card->author[0]) {
        float authLine = SM_LineHeight(15.0f, 1.3f);

        if (SM_TextInside(SM_Baseline(FONT_SANS, 15.0f, ty, authLine), 15.0f, clip)) {
            SM_SetSpacing(SM_SPACING_H1);
            SM_Text(x + SM_Center(w, SM_Advance(FONT_SANS, 15.0f, card->author, -1)),
                    SM_Baseline(FONT_SANS, 15.0f, ty, authLine), FONT_SANS, 15.0f, trYellow, card->author, -1,
                    qfalse);
            SM_SetSpacing(0);
        }
        ty += authLine;
    }
    ty += SM_Rem(20.0f);
    TR_DrawParagraph(x + pad, ty + pad, w - 2 * pad, card->text, clip);

    SM_Hit(x, y, w, TR_SECTION_H, TR_HIT_CARD, i, clip);
    if (card->video) {
        TR_Button(bx, by, bw, "Watch Video", SM_Over(TR_HIT_VIDEO, i), clip);
        SM_Hit(bx, by, bw, SM_WEB_BUTTON_H, TR_HIT_VIDEO, i, clip);
        bx += bw + gap;
    }
    TR_Button(bx, by, bw, "Start Training", SM_Over(TR_HIT_START, i), clip);
    SM_Hit(bx, by, bw, SM_WEB_BUTTON_H, TR_HIT_START, i, clip);
}

static void TR_SectionAt(int i, float left, float top, float w, float margin, float* x, float* y) {
    if (i < TR_RETAIL_CARDS) {
        *x = left + i * (w + margin);
        *y = top;
    } else {
        *x = left + (i - TR_RETAIL_CARDS) * (w + margin);
        *y = top + TR_SECTION_H + margin + SM_TITLE_H + margin;
    }
}

static void TR_BuildMapList(void) {
    int gt = tr.mode ? GT_TEAM : GT_DUEL;
    int n = UI_SM_MapCount(gt);
    int count = 0, i;

    if (n < 0) {
        n = 0;
    }
    if (n > TR_MAX_MAPS) {
        n = TR_MAX_MAPS;
    }
    for (i = 0; i < n; i++) {
        const char* name = UI_SM_MapName(gt, i);

        if (!name || !name[0]) {
            continue;
        }
        Q_strncpyz(tr.mapNames[count], name, sizeof(tr.mapNames[count]));
        tr.mapShots[count] = UI_SM_MapShot(gt, i);
        count++;
    }
    tr.mapCount = count;
    tr.mapScroll = 0.0f;
    tr.mapMaxScroll = 0.0f;
    for (i = 0; i < TR_MAX_MAPS; i++) {
        tr.mapHover[i] = 0.0f;
    }
}

static qboolean TR_ValidMapName(const char* map) {
    const char* p;

    if (!map || !map[0] || map[0] == '.' || strstr(map, "..")) {
        return qfalse;
    }
    for (p = map; *p; p++) {
        unsigned char c = (unsigned char)*p;

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
            c == '-' || c == '.') {
            continue;
        }
        return qfalse;
    }
    return qtrue;
}

static void TR_StartSpawnTrainer(const char* map, int mode) {
    char safeMap[TR_MAP_NAME];
    int tdm = mode ? 1 : 0;

    if (!TR_ValidMapName(map) || strlen(map) >= sizeof(safeMap)) {
        return;
    }
    Q_strncpyz(safeMap, map, sizeof(safeMap));
    trap_Cvar_Set("bot_minplayers", "0");
    trap_Cvar_Set("sv_serverType", "0");
    trap_Cvar_Set("g_ranked", "0");
    trap_Cmd_ExecuteText(EXEC_APPEND, va("devmap %s %s\n"
                                         "wait 2\n"
                                         "set cg_spawnPeek 1\n"
                                         "set cg_spawnPeekSpawns 1\n"
                                         "set cg_spawnPeekItems 1\n"
                                         "set cg_spawnPeekScale 1.2\n",
                                         safeMap, tdm ? "tdm" : "duel"));
}

static void TR_ModeButton(float x, float y, float w, const char* label, qboolean selected, int hitType,
                          const smRect_t* clip) {
    TR_Button(x, y, w, label, (qboolean)(selected || SM_Over(hitType, 0)), clip);
    if (selected) {
        SM_Fill(x + SM_LenBorder(1.0f), y + SM_WEB_BUTTON_H - SM_Len(3.0f),
                w - 2 * SM_LenBorder(1.0f), SM_Len(2.0f), trYellow, clip);
    }
    SM_Hit(x, y, w, SM_WEB_BUTTON_H, hitType, 0, clip);
}

static float TR_MapLabelWidth(const char* name, int len) {
    float w;

    SM_SetSpacing(SM_SPACING_H1);
    w = SM_AdvanceBold(FONT_SANS, 24.0f, name, len, qtrue);
    SM_SetSpacing(0);
    return w;
}

static float TR_MapTileWidth(const char* name, float tileW, float maxW) {
    float tw = TR_MapLabelWidth(name, -1) + SM_Len(12.0f);

    if (tw < tileW) {
        tw = tileW;
    }
    if (maxW > 0.0f && tw > maxW) {
        tw = maxW;
    }
    return tw;
}

static float TR_MapGridContent(float width, float tileW, float tileH, float gap) {
    float cx = 0.0f, cy = 0.0f;
    int i;

    for (i = 0; i < tr.mapCount; i++) {
        float tw = TR_MapTileWidth(tr.mapNames[i], tileW, width);

        if (cx > 0.0f && cx + tw + gap > width) {
            cx = 0.0f;
            cy += tileH + gap;
        }
        cx += tw + gap;
    }
    return tr.mapCount ? cy + tileH : 0.0f;
}

/*
Spawn Trainer: a grid of arena maps. Picking a tile starts a local game with
cheats enabled (devmap sets sv_cheats 1), so the spawn ghosts and item timers
are visible immediately.
*/
static void TR_DrawMapPicker(float left, float top, float view, float dt) {
    float width = HM_CONTAINER_W - SM_Len(TR_BAR);
    float titleH = SM_TITLE_H;
    float buttonY = top + (titleH - SM_WEB_BUTTON_H) * 0.5f;
    float modeX = left + SM_Len(230.0f);
    float modeW = SM_Len(84.0f);
    float backW = SM_Len(120.0f);
    float backX = left + HM_CONTAINER_W - backW - SM_Len(8.0f);
    float gridTop = top + titleH + SM_Len(20.0f);
    float gridH = top + view - gridTop;
    float tileW = SM_Len(250.0f);
    float shotH = SM_Len(140.0f);
    float tileH = SM_Len(190.0f);
    float gap = SM_Len(24.0f);
    float cx = 0.0f, cy = 0.0f, content;
    smRect_t clip = SM_R(left, top, HM_CONTAINER_W, view);
    smRect_t gridClip;
    int i;

    SM_Fill(left, top, HM_CONTAINER_W, titleH, trBlack80, &clip);
    SM_Fill(left, top + titleH - SM_LenBorder(1.0f), HM_CONTAINER_W, SM_LenBorder(1.0f), smBorder, &clip);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(left + SM_Len(6.4f), SM_Baseline(FONT_DEFAULT, 32.0f, top + SM_H1_PAD, SM_H1_LINE), FONT_DEFAULT,
            32.0f, smText, "Spawn Trainer", -1, qfalse);
    SM_SetSpacing(0);

    TR_ModeButton(modeX, buttonY, modeW, "DUEL", (qboolean)(tr.mode == 0), TR_HIT_MODE_DUEL, &clip);
    TR_ModeButton(modeX + modeW + SM_Len(8.0f), buttonY, modeW, "TDM", (qboolean)(tr.mode == 1),
                  TR_HIT_MODE_TDM, &clip);
    TR_Button(backX, buttonY, backW, "Back", SM_Over(TR_HIT_BACK, 0), &clip);
    SM_Hit(backX, buttonY, backW, SM_WEB_BUTTON_H, TR_HIT_BACK, 0, &clip);

    if (gridH <= 0.0f) {
        tr.mapScroll = 0.0f;
        tr.mapMaxScroll = 0.0f;
        return;
    }
    gridClip = SM_R(left, gridTop, width, gridH);
    content = TR_MapGridContent(width, tileW, tileH, gap);
    tr.mapMaxScroll = content > gridH ? content - gridH : 0.0f;
    if (tr.mapScroll > tr.mapMaxScroll) {
        tr.mapScroll = tr.mapMaxScroll;
    }
    if (tr.mapScroll < 0.0f) {
        tr.mapScroll = 0.0f;
    }

    if (!tr.mapCount) {
        const char* empty = "No maps available for this mode.";
        float baseline = SM_Baseline(FONT_SANS, 18.6667f, gridTop + SM_Len(24.0f), SM_Len(28.0f));

        if (SM_TextInside(baseline, 18.6667f, &gridClip)) {
            SM_Text(left + SM_Center(width, SM_Advance(FONT_SANS, 18.6667f, empty, -1)), baseline, FONT_SANS,
                    18.6667f, smMuted, empty, -1, qfalse);
        }
        return;
    }

    /* the map list is the game's own arena list, filtered by game type */
    for (i = 0; i < tr.mapCount; i++) {
        const char* name = tr.mapNames[i];
        float nw = TR_MapLabelWidth(name, -1);
        float tw = nw + SM_Len(12.0f);
        float x, y, f;
        smRect_t box;
        vec4_t back, shade;
        int fit;

        if (tw < tileW) {
            tw = tileW;
        }
        if (tw > width && width > 0.0f) {
            tw = width;
        }
        if (cx > 0.0f && cx + tw + gap > width) {
            cx = 0.0f;
            cy += tileH + gap;
        }
        x = left + cx;
        y = gridTop + cy - tr.mapScroll;
        box = SM_R(x, y, tw, tileH);

        tr.mapHover[i] += SM_In(&box, smMX, smMY) && SM_In(&gridClip, smMX, smMY) ? dt : -dt;
        if (tr.mapHover[i] < 0.0f) {
            tr.mapHover[i] = 0.0f;
        } else if (tr.mapHover[i] > 1.0f) {
            tr.mapHover[i] = 1.0f;
        }
        if (y + tileH > gridClip.y && y < gridClip.y + gridClip.h) {
            float shotX = x + (tw - tileW) * 0.5f;
            float labelTop = y + SM_Len(146.0f);
            float labelLine = tileH - SM_Len(146.0f);

            f = TR_Ease(tr.mapHover[i]);
            back[0] = 0.028f;
            back[1] = 0.038f;
            back[2] = 0.052f;
            back[3] = 0.42f + 0.24f * f;
            shade[0] = 0.0f;
            shade[1] = 0.0f;
            shade[2] = 0.0f;
            shade[3] = 0.38f * (1.0f - f);

            SM_Fill(x, y, tw, tileH, back, &gridClip);
            if (tr.mapShots[i]) {
                SM_Pic(shotX, y + SM_Len(6.0f), tileW, shotH, tr.mapShots[i], &gridClip);
                SM_Fill(shotX, y + SM_Len(6.0f), tileW, shotH, shade, &gridClip);
            } else {
                SM_Fill(shotX, y + SM_Len(6.0f), tileW, shotH, smPanel, &gridClip);
            }
            SM_Border(x, y, tw, tileH, SM_LenBorder(1.0f), f > 0.5f ? smPrimary : smBorder, &gridClip);

            SM_SetSpacing(SM_SPACING_H1);
            fit = SM_Fit(FONT_SANS, 24.0f, name, tw - SM_Len(8.0f));
            if (fit > 0) {
                float base = SM_Baseline(FONT_SANS, 24.0f, labelTop, labelLine);
                float textW = SM_AdvanceBold(FONT_SANS, 24.0f, name, fit, qtrue);

                if (SM_TextInside(base, 24.0f, &gridClip)) {
                    SM_Text(x + SM_Center(tw, textW), base, FONT_SANS, 24.0f, f > 0.5f ? trYellow : smText,
                            name, fit, qtrue);
                }
            }
            SM_SetSpacing(0);

            SM_Hit(x, y, tw, tileH, TR_HIT_MAP, i, &gridClip);
        }
        cx += tw + gap;
    }

    if (tr.mapMaxScroll > 0.0f) {
        float barX = left + width + SM_Len(1.0f);
        float barW = SM_Len(6.0f);
        float thumbH = gridH * gridH / content;
        float thumbY;

        if (thumbH < SM_Len(24.0f)) {
            thumbH = SM_Len(24.0f);
        }
        if (thumbH > gridH) {
            thumbH = gridH;
        }
        thumbY = gridTop + (gridH - thumbH) * tr.mapScroll / tr.mapMaxScroll;
        SM_Fill(barX, gridTop, barW, gridH, smField, NULL);
        SM_Fill(barX, thumbY, barW, thumbH, smMuted, NULL);
    }
}

void UI_Training_Open(void) {
    menuDef_t* menu;
    itemDef_t* item;
    int i;

    if (!tr.loaded) {
        tr.loaded = qtrue;
        for (i = 0; i < TR_NUM_CARDS; i++) {
            tr.picture[i] = trCards[i].picture[0] ? trap_R_RegisterShaderNoMip(trCards[i].picture) : 0;
            if (!tr.picture[i] && trCards[i].map[0]) {
                tr.picture[i] = trap_R_RegisterShaderNoMip(va("levelshots/%s", trCards[i].map));
            }
        }
    }
    for (i = 0; i < TR_NUM_CARDS; i++) {
        tr.hover[i] = 0;
    }
    tr.lastTime = uiInfo.uiDC.realTime;
    tr.scroll = 0;
    tr.screen = 0;
    tr.mapScroll = 0.0f;
    tr.mapMaxScroll = 0.0f;
    TR_VideoClose();

    menu = Menus_FindByName("training");
    item = menu ? Menu_FindItemByName(menu, "training") : NULL;
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Training_Paint(void) {
    float left = UI_Home_Left();
    float width = HM_CONTAINER_W - SM_Len(TR_BAR);
    float w = SM_Percent(width, 30.0f);
    float margin = SM_Percent(width, 3.0f);
    float top, view, y, x, sy, dt;
    smRect_t clip;
    int i;

    SM_BeginFrame();
    if (!tr.loaded) {
        UI_Training_Open();
    }
    UI_Home_Backdrop();
    UI_Home_PageTop(HM_NAV_TRAINING);

    top = UI_Home_Header(HM_NAV_H, NULL, "Training Center");

    view = UI_Home_FrameBottom() - top;
    tr.content = margin + 2 * TR_SECTION_H + SM_TITLE_H + 2 * margin;
    if (tr.scroll > tr.content - view) {
        tr.scroll = tr.content - view;
    }
    if (tr.scroll < 0) {
        tr.scroll = 0;
    }
    clip = SM_R(left, top, HM_CONTAINER_W, view);
    y = top + margin - tr.scroll;

    dt = (uiInfo.uiDC.realTime - tr.lastTime) / 1000.0f;
    tr.lastTime = uiInfo.uiDC.realTime;
    if (dt < 0.0f) {
        dt = 0.0f;
    } else if (dt > 0.05f) {
        dt = 0.05f;
    }
    if (tr.screen == 1) {
        TR_DrawMapPicker(left, top, view, dt);
        UI_Home_Banner();
        SM_EndFrame();
        return;
    }
    for (i = 0; i < TR_NUM_CARDS; i++) {
        smRect_t box;

        TR_SectionAt(i, left, y, w, margin, &x, &sy);
        box = SM_R(x, sy, w, TR_SECTION_H);
        tr.hover[i] += !tr.videoOpen && SM_In(&box, smMX, smMY) && SM_In(&clip, smMX, smMY) ? dt : -dt;
        if (tr.hover[i] < 0) {
            tr.hover[i] = 0;
        } else if (tr.hover[i] > 1) {
            tr.hover[i] = 1;
        }
    }

    for (i = 0; i < TR_NUM_CARDS; i++) {
        TR_SectionAt(i, left, y, w, margin, &x, &sy);
        TR_DrawSection(i, x, sy, w, &clip);
    }

    sy = y + TR_SECTION_H + margin;
    if (SM_TextInside(SM_Baseline(FONT_DEFAULT, 32.0f, sy + SM_H1_PAD, SM_H1_LINE), 32.0f, &clip)) {
        SM_SetSpacing(SM_SPACING_H1);
        SM_Text(left + SM_Len(6.4f), SM_Baseline(FONT_DEFAULT, 32.0f, sy + SM_H1_PAD, SM_H1_LINE), FONT_DEFAULT, 32.0f,
                smText, "Advanced Training", -1, qfalse);
        SM_SetSpacing(0);
    }

    UI_Home_Banner();
    if (tr.videoOpen) {
        TR_VideoUpdate(dt);
        TR_DrawVideo();
    }
    SM_EndFrame();
}

static qboolean TR_VideoKey(int key) {
    const smHit_t* hit;

    if (key == K_ESCAPE) {
        TR_VideoClose();
    } else if (key == K_SPACE) {
        TR_VideoToggle();
    } else if (key == K_MOUSE1 && (hit = SM_HitAt(smMX, smMY)) != NULL) {
        if (hit->type == TR_HIT_VIDEO_CLOSE) {
            TR_VideoClose();
        } else if (hit->type == TR_HIT_VIDEO_SCREEN || hit->type == TR_HIT_VIDEO_PLAY) {
            TR_VideoToggle();
        }
    }
    return qtrue;
}

qboolean UI_Training_HandleKey(int key) {
    const smHit_t* hit;

    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    if (tr.videoOpen) {
        return TR_VideoKey(key);
    }
    if (tr.screen == 1) {
        if (key == K_ESCAPE) {
            tr.screen = 0;
            return qtrue;
        }
        if (key == K_MWHEELUP || key == K_MWHEELDOWN) {
            tr.mapScroll += key == K_MWHEELUP ? -60.0f : 60.0f;
            if (tr.mapScroll > tr.mapMaxScroll) {
                tr.mapScroll = tr.mapMaxScroll;
            }
            if (tr.mapScroll < 0.0f) {
                tr.mapScroll = 0.0f;
            }
            return qtrue;
        }
        if (key != K_MOUSE1) {
            return qtrue;
        }
        if (UI_Home_NavClick()) {
            return qtrue;
        }
        hit = SM_HitAt(smMX, smMY);
        if (!hit) {
            return qtrue;
        }
        switch (hit->type) {
            case TR_HIT_MAP:
                if (hit->index >= 0 && hit->index < tr.mapCount) {
                    TR_StartSpawnTrainer(tr.mapNames[hit->index], tr.mode);
                }
                break;
            case TR_HIT_BACK:
                tr.screen = 0;
                break;
            case TR_HIT_MODE_DUEL:
                tr.mode = 0;
                TR_BuildMapList();
                break;
            case TR_HIT_MODE_TDM:
                tr.mode = 1;
                TR_BuildMapList();
                break;
            default:
                break;
        }
        return qtrue;
    }
    if (key == K_MWHEELUP || key == K_MWHEELDOWN) {
        tr.scroll += key == K_MWHEELUP ? -60.0f : 60.0f;
        return qtrue;
    }
    if (key != K_MOUSE1) {
        return qfalse;
    }
    if (UI_Home_NavClick()) {
        return qtrue;
    }
    hit = SM_HitAt(smMX, smMY);
    if (!hit) {
        return qtrue;
    }
    switch (hit->type) {
        case TR_HIT_CARD:
        case TR_HIT_START:
            TR_Launch(hit->index);
            break;
        case TR_HIT_VIDEO:
            TR_VideoOpen(hit->index);
            break;
        default:
            break;
    }
    return qtrue;
}
