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
#include "cg_local.h"
#include "../client/keycodes.h"
#include "../../ui/menudef.h"

#define SCOREBOARD_X (0)

#define SB_HEADER 86
#define SB_TOP (SB_HEADER + 32)

#define SB_STATUSBAR 420

#define SB_NORMAL_HEIGHT 40
#define SB_INTER_HEIGHT 16

#define SB_MAXCLIENTS_NORMAL ((SB_STATUSBAR - SB_TOP) / SB_NORMAL_HEIGHT)
#define SB_MAXCLIENTS_INTER ((SB_STATUSBAR - SB_TOP) / SB_INTER_HEIGHT - 1)

#define SB_LEFT_BOTICON_X (SCOREBOARD_X + 0)
#define SB_LEFT_HEAD_X (SCOREBOARD_X + 32)
#define SB_RIGHT_BOTICON_X (SCOREBOARD_X + 64)
#define SB_RIGHT_HEAD_X (SCOREBOARD_X + 96)
#define SB_BOTICON_X (SCOREBOARD_X + 32)
#define SB_HEAD_X (SCOREBOARD_X + 64)

#define SB_SCORELINE_X 112

#define SB_RATING_WIDTH (6 * BIGCHAR_WIDTH)
#define SB_SCORE_X (SB_SCORELINE_X + BIGCHAR_WIDTH)
#define SB_RATING_X (SB_SCORELINE_X + 6 * BIGCHAR_WIDTH)
#define SB_PING_X (SB_SCORELINE_X + 12 * BIGCHAR_WIDTH + 8)
#define SB_TIME_X (SB_SCORELINE_X + 17 * BIGCHAR_WIDTH + 8)
#define SB_NAME_X (SB_SCORELINE_X + 22 * BIGCHAR_WIDTH)

static qboolean localClient;

static int CG_SBNameVisibleCount(const char* src) {
    const char* p = src;
    int count = 0;
    int len;

    if (!src) {
        return 0;
    }
    while (*p) {
        if (Q_IsColorString(p)) {
            p += 2;
            continue;
        }
        if ((unsigned char)*p < 0x20 || (unsigned char)*p == 0x7F) {
            p++;
            continue;
        }
        len = Q_UTF8_CharLen(p);
        if (len <= 0) {
            p++;
            continue;
        }
        p += len;
        count++;
    }
    return count;
}

static void CG_SBNamePrefix(char* dst, int dstSize, const char* src, int maxVisible, qboolean ellipsis) {
    const char* p = src;
    const char* q;
    int out = 0, visible = 0, len, hasMore;

    if (!dst || dstSize <= 0) {
        return;
    }
    dst[0] = '\0';
    if (!src) {
        return;
    }

    while (*p && out < dstSize - 1) {
        if (maxVisible >= 0 && visible >= maxVisible) {
            break;
        }
        if (Q_IsColorString(p)) {
            if (out + 2 > dstSize - 1) {
                break;
            }
            dst[out++] = p[0];
            dst[out++] = p[1];
            p += 2;
            continue;
        }
        if ((unsigned char)*p < 0x20 || (unsigned char)*p == 0x7F) {
            p++;
            continue;
        }
        len = Q_UTF8_CharLen(p);
        if (len <= 0) {
            p++;
            continue;
        }
        if (out + len > dstSize - 1) {
            break;
        }
        memcpy(dst + out, p, len);
        out += len;
        p += len;
        visible++;
    }

    if (ellipsis) {
        q = p;
        hasMore = 0;
        while (*q) {
            if (Q_IsColorString(q)) {
                q += 2;
                continue;
            }
            if ((unsigned char)*q < 0x20 || (unsigned char)*q == 0x7F) {
                q++;
                continue;
            }
            hasMore = 1;
            break;
        }
        if (hasMore && out + 3 <= dstSize - 1) {
            dst[out++] = '.';
            dst[out++] = '.';
            dst[out++] = '.';
        }
    }
    dst[out] = '\0';
}

static void CG_SBFitNameWidth(char* dst, int dstSize, const char* src, float scale, int fontIndex, int maxWidth) {
    int count, keep;

    if (!dst || dstSize <= 0) {
        return;
    }
    dst[0] = '\0';
    if (!src || maxWidth <= 0) {
        return;
    }

    count = CG_SBNameVisibleCount(src);
    for (keep = count; keep >= 0; keep--) {
        CG_SBNamePrefix(dst, dstSize, src, keep, keep < count ? qtrue : qfalse);
        if (CG_DrawTextWidth(dst, scale, 0, fontIndex) <= maxWidth) {
            return;
        }
    }
    dst[0] = '\0';
}

static void CG_DrawClientScore(int y, score_t* score, float* color, float fade, qboolean largeFormat) {
    char string[1024];
    vec3_t headAngles;
    clientInfo_t* ci;
    int iconx, headx;

    if (score->client < 0 || score->client >= cgs.maxclients) {
        Com_Printf("Bad score->client: %i\n", score->client);
        return;
    }

    ci = &cgs.clientinfo[score->client];

    iconx = SB_BOTICON_X + (SB_RATING_WIDTH / 2);
    headx = SB_HEAD_X + (SB_RATING_WIDTH / 2);

    if (CG_ClientPowerups(score->client) & (1 << PW_NEUTRALFLAG)) {
        if (largeFormat) {
            CG_DrawFlagModel(iconx, y - (32 - BIGCHAR_HEIGHT) / 2, 32, 32, TEAM_FREE, qfalse);
        } else {
            CG_DrawFlagModel(iconx, y, 16, 16, TEAM_FREE, qfalse);
        }
    } else if (CG_ClientPowerups(score->client) & (1 << PW_REDFLAG)) {
        if (largeFormat) {
            CG_DrawFlagModel(iconx, y - (32 - BIGCHAR_HEIGHT) / 2, 32, 32, TEAM_RED, qfalse);
        } else {
            CG_DrawFlagModel(iconx, y, 16, 16, TEAM_RED, qfalse);
        }
    } else if (CG_ClientPowerups(score->client) & (1 << PW_BLUEFLAG)) {
        if (largeFormat) {
            CG_DrawFlagModel(iconx, y - (32 - BIGCHAR_HEIGHT) / 2, 32, 32, TEAM_BLUE, qfalse);
        } else {
            CG_DrawFlagModel(iconx, y, 16, 16, TEAM_BLUE, qfalse);
        }
    } else {
        if (ci->botSkill > 0 && ci->botSkill <= 5) {
            if (cg_drawIcons.integer) {
                if (largeFormat) {
                    CG_DrawPic(iconx, y - (32 - BIGCHAR_HEIGHT) / 2, 32, 32, cgs.media.botSkillShaders[ci->botSkill - 1]);
                } else {
                    CG_DrawPic(iconx, y, 16, 16, cgs.media.botSkillShaders[ci->botSkill - 1]);
                }
            }
        } else if (ci->handicap < 100) {
            Com_sprintf(string, sizeof(string), "%i", ci->handicap);
            if (cgs.gametype == GT_DUEL)
                CG_DrawSmallStringColor(iconx, y - SMALLCHAR_HEIGHT / 2, string, color);
            else
                CG_DrawSmallStringColor(iconx, y, string, color);
        }

        if (cgs.gametype == GT_DUEL) {
            Com_sprintf(string, sizeof(string), "%i/%i", ci->wins, ci->losses);
            if (ci->handicap < 100 && !ci->botSkill) {
                CG_DrawSmallStringColor(iconx, y + SMALLCHAR_HEIGHT / 2, string, color);
            } else {
                CG_DrawSmallStringColor(iconx, y, string, color);
            }
        }
    }

    VectorClear(headAngles);
    headAngles[YAW] = 180;
    if (largeFormat) {
        CG_DrawHead(headx, y - (ICON_SIZE - BIGCHAR_HEIGHT) / 2, ICON_SIZE, ICON_SIZE,
                    score->client, headAngles, NULL);
    } else {
        CG_DrawHead(headx, y, 16, 16, score->client, headAngles, NULL);
    }

    if (ci->teamTask != TEAMTASK_NONE) {
        if (ci->teamTask == TEAMTASK_OFFENSE) {
            CG_DrawPic(headx + 48, y, 16, 16, cgs.media.assaultShader);
        } else if (ci->teamTask == TEAMTASK_DEFENSE) {
            CG_DrawPic(headx + 48, y, 16, 16, cgs.media.defendShader);
        }
    }

    if (score->ping == -1) {
        Com_sprintf(string, sizeof(string),
                    " connecting    %s", ci->name);
    } else if (ci->team == TEAM_SPECTATOR) {
        Com_sprintf(string, sizeof(string),
                    " SPECT %3i %4i %s", score->ping, score->time, ci->name);
    } else {
        Com_sprintf(string, sizeof(string),
                    "%5i %4i %4i %s", score->score, score->ping, score->time, ci->name);
    }

    if (score->client == cg.snap->ps.clientNum) {
        float hcolor[4];
        int rank;

        localClient = qtrue;

        if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR || cgs.gametype >= GT_TEAM) {
            rank = -1;
        } else {
            rank = cg.snap->ps.persistant[PERS_RANK] & ~RANK_TIED_FLAG;
        }
        if (rank == 0) {
            hcolor[0] = 0;
            hcolor[1] = 0;
            hcolor[2] = 0.7f;
        } else if (rank == 1) {
            hcolor[0] = 0.7f;
            hcolor[1] = 0;
            hcolor[2] = 0;
        } else if (rank == 2) {
            hcolor[0] = 0.7f;
            hcolor[1] = 0.7f;
            hcolor[2] = 0;
        } else {
            hcolor[0] = 0.7f;
            hcolor[1] = 0.7f;
            hcolor[2] = 0.7f;
        }

        hcolor[3] = fade * 0.7;
        CG_FillRect(SB_SCORELINE_X + BIGCHAR_WIDTH + (SB_RATING_WIDTH / 2), y,
                    640 - SB_SCORELINE_X - BIGCHAR_WIDTH, BIGCHAR_HEIGHT + 1, hcolor);
    }

    CG_DrawBigString(SB_SCORELINE_X + (SB_RATING_WIDTH / 2), y, string, fade);

    if (cg.snap->ps.stats[STAT_CLIENTS_READY] & (1 << score->client)) {
        CG_DrawBigStringColor(iconx, y, "READY", color);
    }
}

static int CG_TeamScoreboard(int y, team_t team, float fade, int maxClients, int lineHeight) {
    int i;
    score_t* score;
    float color[4];
    int count;
    clientInfo_t* ci;

    color[0] = color[1] = color[2] = 1.0;
    color[3] = fade;

    count = 0;
    for (i = 0; i < cg.numScores && count < maxClients; i++) {
        score = &cg.scores[i];
        ci = &cgs.clientinfo[score->client];

        if (team != ci->team) {
            continue;
        }

        CG_DrawClientScore(y + lineHeight * count, score, color, fade, lineHeight == SB_NORMAL_HEIGHT);

        count++;
    }

    return count;
}

qboolean CG_DrawOldScoreboard(void) {
    int x, y, w, i, n1, n2;
    float fade;
    float* fadeColor;
    char* s;
    int maxClients;
    int lineHeight;
    int topBorderSize, bottomBorderSize;

    if (cg_paused.integer) {
        cg.deferredPlayerLoading = 0;
        return qfalse;
    }

    if (cg.warmup && !cg.showScores) {
        return qfalse;
    }

    if (cg.showScores || cg.predictedPlayerState.pm_type == PM_DEAD ||
        cg.predictedPlayerState.pm_type == PM_INTERMISSION) {
        fade = 1.0;
        fadeColor = colorWhite;
    } else {
        fadeColor = CG_FadeColor(cg.scoreFadeTime, FADE_TIME);

        if (!fadeColor) {
            cg.deferredPlayerLoading = 0;
            cg.killerName[0] = 0;
            return qfalse;
        }
        fade = *fadeColor;
    }

    if (cg.killerName[0]) {
        s = va("Fragged by %s", cg.killerName);
        w = CG_DrawStrlen(s) * BIGCHAR_WIDTH;
        x = (SCREEN_WIDTH - w) / 2;
        y = 40;
        CG_DrawBigString(x, y, s, fade);
    }

    if (cgs.gametype < GT_TEAM) {
        if (cg.snap->ps.persistant[PERS_TEAM] != TEAM_SPECTATOR) {
            s = va("%s place with %i",
                   CG_PlaceString(cg.snap->ps.persistant[PERS_RANK] + 1),
                   cg.snap->ps.persistant[PERS_SCORE]);
            w = CG_DrawStrlen(s) * BIGCHAR_WIDTH;
            x = (SCREEN_WIDTH - w) / 2;
            y = 60;
            CG_DrawBigString(x, y, s, fade);
        }
    } else {
        if (cg.teamScores[0] == cg.teamScores[1]) {
            s = va("Teams are tied at %i", cg.teamScores[0]);
        } else if (cg.teamScores[0] >= cg.teamScores[1]) {
            s = va("Red leads %i to %i", cg.teamScores[0], cg.teamScores[1]);
        } else {
            s = va("Blue leads %i to %i", cg.teamScores[1], cg.teamScores[0]);
        }

        w = CG_DrawStrlen(s) * BIGCHAR_WIDTH;
        x = (SCREEN_WIDTH - w) / 2;
        y = 60;
        CG_DrawBigString(x, y, s, fade);
    }

    y = SB_HEADER;

    CG_DrawPic(SB_SCORE_X + (SB_RATING_WIDTH / 2), y, 64, 32, cgs.media.scoreboardScore);
    CG_DrawPic(SB_PING_X - (SB_RATING_WIDTH / 2), y, 64, 32, cgs.media.scoreboardPing);
    CG_DrawPic(SB_TIME_X - (SB_RATING_WIDTH / 2), y, 64, 32, cgs.media.scoreboardTime);
    CG_DrawPic(SB_NAME_X - (SB_RATING_WIDTH / 2), y, 64, 32, cgs.media.scoreboardName);

    y = SB_TOP;

    if (cg.numScores > SB_MAXCLIENTS_NORMAL) {
        maxClients = SB_MAXCLIENTS_INTER;
        lineHeight = SB_INTER_HEIGHT;
        topBorderSize = 8;
        bottomBorderSize = 16;
    } else {
        maxClients = SB_MAXCLIENTS_NORMAL;
        lineHeight = SB_NORMAL_HEIGHT;
        topBorderSize = 16;
        bottomBorderSize = 16;
    }

    localClient = qfalse;

    if (cgs.gametype >= GT_TEAM) {
        y += lineHeight / 2;

        if (cg.teamScores[0] >= cg.teamScores[1]) {
            n1 = CG_TeamScoreboard(y, TEAM_RED, fade, maxClients, lineHeight);
            CG_DrawTeamBackground(0, y - topBorderSize, SCREEN_WIDTH, n1 * lineHeight + bottomBorderSize, 0.33f, TEAM_RED);
            y += (n1 * lineHeight) + BIGCHAR_HEIGHT;
            maxClients -= n1;
            n2 = CG_TeamScoreboard(y, TEAM_BLUE, fade, maxClients, lineHeight);
            CG_DrawTeamBackground(0, y - topBorderSize, SCREEN_WIDTH, n2 * lineHeight + bottomBorderSize, 0.33f, TEAM_BLUE);
            y += (n2 * lineHeight) + BIGCHAR_HEIGHT;
            maxClients -= n2;
        } else {
            n1 = CG_TeamScoreboard(y, TEAM_BLUE, fade, maxClients, lineHeight);
            CG_DrawTeamBackground(0, y - topBorderSize, SCREEN_WIDTH, n1 * lineHeight + bottomBorderSize, 0.33f, TEAM_BLUE);
            y += (n1 * lineHeight) + BIGCHAR_HEIGHT;
            maxClients -= n1;
            n2 = CG_TeamScoreboard(y, TEAM_RED, fade, maxClients, lineHeight);
            CG_DrawTeamBackground(0, y - topBorderSize, SCREEN_WIDTH, n2 * lineHeight + bottomBorderSize, 0.33f, TEAM_RED);
            y += (n2 * lineHeight) + BIGCHAR_HEIGHT;
            maxClients -= n2;
        }
        n1 = CG_TeamScoreboard(y, TEAM_SPECTATOR, fade, maxClients, lineHeight);
        y += (n1 * lineHeight) + BIGCHAR_HEIGHT;

    } else {
        n1 = CG_TeamScoreboard(y, TEAM_FREE, fade, maxClients, lineHeight);
        y += (n1 * lineHeight) + BIGCHAR_HEIGHT;
        n2 = CG_TeamScoreboard(y, TEAM_SPECTATOR, fade, maxClients - n1, lineHeight);
        y += (n2 * lineHeight) + BIGCHAR_HEIGHT;
    }

    if (!localClient) {
        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].client == cg.snap->ps.clientNum) {
                CG_DrawClientScore(y, &cg.scores[i], fadeColor, fade, lineHeight == SB_NORMAL_HEIGHT);
                break;
            }
        }
    }

    if (++cg.deferredPlayerLoading > 10) {
        CG_LoadDeferredPlayers();
    }

    return qtrue;
}

static void CG_CenterGiantLine(float y, const char* string) {
    float x;
    vec4_t color;

    color[0] = 1;
    color[1] = 1;
    color[2] = 1;
    color[3] = 1;

    x = 0.5 * (SCREEN_WIDTH - GIANT_WIDTH * CG_DrawStrlen(string));

    CG_DrawStringExt(x, y, string, color, qtrue, qtrue, GIANT_WIDTH, GIANT_HEIGHT, 0);
}

void CG_DrawTourneyScoreboard(void) {
    const char* s;
    vec4_t color;
    int min, tens, ones;
    clientInfo_t* ci;
    int y;
    int i;

    if (cg.scoresRequestTime + 2000 < cg.time) {
        cg.scoresRequestTime = cg.time;
        trap_SendClientCommand("score");
    }

    color[0] = color[1] = color[2] = 0;
    color[3] = 1;
    CG_FillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, color);

    color[0] = 1;
    color[1] = 1;
    color[2] = 1;
    color[3] = 1;

    s = CG_ConfigString(CS_MOTD);
    if (!s[0]) {
        s = "Scoreboard";
    }

    CG_CenterGiantLine(8, s);

    ones = cg.time / 1000;
    min = ones / 60;
    ones %= 60;
    tens = ones / 10;
    ones %= 10;
    s = va("%i:%i%i", min, tens, ones);

    CG_CenterGiantLine(64, s);

    y = 160;
    if (cgs.gametype >= GT_TEAM) {
        CG_DrawStringExt(8, y, "Red Team", color, qtrue, qtrue, GIANT_WIDTH, GIANT_HEIGHT, 0);
        s = va("%i", cg.teamScores[0]);
        CG_DrawStringExt(632 - GIANT_WIDTH * strlen(s), y, s, color, qtrue, qtrue, GIANT_WIDTH, GIANT_HEIGHT, 0);

        y += 64;

        CG_DrawStringExt(8, y, "Blue Team", color, qtrue, qtrue, GIANT_WIDTH, GIANT_HEIGHT, 0);
        s = va("%i", cg.teamScores[1]);
        CG_DrawStringExt(632 - GIANT_WIDTH * strlen(s), y, s, color, qtrue, qtrue, GIANT_WIDTH, GIANT_HEIGHT, 0);
    } else {
        for (i = 0; i < MAX_CLIENTS; i++) {
            ci = &cgs.clientinfo[i];
            if (!ci->infoValid) {
                continue;
            }
            if (ci->team != TEAM_FREE) {
                continue;
            }

            {
                char displayName[128];
                const float nameScale = 0.55f;
                float capH;
                int scoreX, maxWidth;

                s = va("%i", ci->score);
                scoreX = 632 - GIANT_WIDTH * (int)strlen(s);
                maxWidth = scoreX - 8 - 8;
                if (maxWidth < 0) {
                    maxWidth = 0;
                }
                CG_SBFitNameWidth(displayName, sizeof(displayName), ci->name, nameScale, 1, maxWidth);
                capH = CG_DrawTextCapHeight(nameScale, 1);
                CG_DrawText(8.0f, y + (GIANT_HEIGHT + capH) * 0.5f, 1, nameScale, color, displayName, 0, 0,
                            ITEM_TEXTSTYLE_SHADOWED);
                trap_R_SetColor(NULL);
                CG_DrawStringExt(scoreX, y, s, color, qtrue, qtrue, GIANT_WIDTH, GIANT_HEIGHT, 0);
            }
            y += 64;
        }
    }
}

void CG_ParseTeamStats_TDM(void) {
    int slot;
    int* row;

    slot = atoi(CG_Argv(1));
    row = cg.teamStats[slot].fields;

    row[0] = atoi(CG_Argv(2));
    row[1] = atoi(CG_Argv(3));
    row[2] = atoi(CG_Argv(4));
    row[7] = atoi(CG_Argv(5));
    row[8] = atoi(CG_Argv(6));
    row[9] = atoi(CG_Argv(7));
    row[11] = atoi(CG_Argv(8));
    row[13] = atoi(CG_Argv(9));
    row[15] = atoi(CG_Argv(10));
    row[17] = atoi(CG_Argv(11));
    row[18] = atoi(CG_Argv(12));
}

void CG_ParseTeamStats_CA(void) {
    int slot;
    int* row;
    int k;

    slot = atoi(CG_Argv(1));
    row = cg.teamStats[slot].fields;

    row[7] = atoi(CG_Argv(2));
    row[8] = atoi(CG_Argv(3));

    for (k = 0; k < 15; k++) {
        row[39 + k] = atoi(CG_Argv(4 + k * 2));
        row[23 + k] = atoi(CG_Argv(5 + k * 2));
    }
}

void CG_ParseTeamStats_CTF(void) {
    int slot;
    int* row;

    slot = atoi(CG_Argv(1));
    row = cg.teamStats[slot].fields;

    row[0] = atoi(CG_Argv(2));
    row[7] = atoi(CG_Argv(3));
    row[8] = atoi(CG_Argv(4));
    row[9] = atoi(CG_Argv(5));
    row[11] = atoi(CG_Argv(6));
    row[13] = atoi(CG_Argv(7));
    row[15] = atoi(CG_Argv(8));
    row[17] = atoi(CG_Argv(9));
    row[18] = atoi(CG_Argv(10));
    row[19] = atoi(CG_Argv(11));
    row[20] = atoi(CG_Argv(12));
    row[21] = atoi(CG_Argv(13));
}

/* IRON VEIL scoreboard: a self-contained, menu-free overlay. */
static vec4_t sbDim = {0.004f, 0.004f, 0.004f, 0.86f};
static vec4_t sbPanel = {0.065f, 0.065f, 0.066f, 0.97f};
static vec4_t sbRow = {0.095f, 0.095f, 0.097f, 0.92f};
static vec4_t sbRowLocal = {0.220f, 0.125f, 0.050f, 0.96f};
static vec4_t sbText = {0.925f, 0.91f, 0.88f, 1.0f};
static vec4_t sbMuted = {0.50f, 0.48f, 0.44f, 1.0f};
static vec4_t sbSubtle = {0.30f, 0.29f, 0.27f, 1.0f};
static vec4_t sbCyan = {0.84f, 0.37f, 0.11f, 1.0f};
static vec4_t sbMagenta = {0.91f, 0.66f, 0.14f, 1.0f};
static vec4_t sbRed = {0.82f, 0.18f, 0.16f, 1.0f};
static vec4_t sbBlue = {0.36f, 0.50f, 0.62f, 1.0f};
static vec4_t sbGreen = {0.35f, 0.85f, 0.42f, 1.0f};

static float sbS = 1.0f;
static float sbOffsetY = 0.0f;
static float sbAlpha = 1.0f;
static float sbRowH = 25.0f;
static float sbRowStep = 27.0f;
static qboolean sbShowTime = qtrue;
static qboolean sbShowHeads = qtrue;
static qboolean sbShowAcc = qtrue;
static qboolean sbShowBest = qtrue;
static qboolean sbShowReady = qtrue;
static qboolean sbShowDealt = qtrue;
static qboolean sbShowRecv = qtrue;
static qboolean sbShowQueue = qtrue;
static qboolean sbShowWeaponStats = qtrue;
static qboolean sbShowAllWeapons = qtrue;
static qboolean sbShowItems = qtrue;
static qboolean sbTeamLayout = qfalse;
static qboolean sbReadyPhase = qfalse;

#define SB_SPEC_SCALE 0.15f
#define SB_SPEC_LINE_H 10.0f
#define SB_SPEC_GAP 10.0f
#define SB_YOU_ROW_H 15.0f
#define SB_DUEL_ICON_SIZE 16.0f
#define SB_DUEL_ROW_STEP 16.0f

typedef struct {
    float accX;
    float bestX;
    float readyX;
    float dealtX;
    float recvX;
    float scoreX;
    float pingX;
    float timeX;
    float leftX;
} SB_Layout;

static void SB_ComputeLayout(float x, float w, SB_Layout* L) {
    float colTime = sbTeamLayout ? 28.0f : 44.0f;
    float colPing = sbTeamLayout ? 22.0f : 38.0f;
    float colScore = sbTeamLayout ? 27.0f : 46.0f;
    float colRecv = sbTeamLayout ? 24.0f : 40.0f;
    float colDealt = sbTeamLayout ? 28.0f : 44.0f;
    float colReady = sbTeamLayout ? 27.0f : 44.0f;
    float colBest = sbTeamLayout ? 22.0f : 64.0f;
    float colAcc = sbTeamLayout ? 22.0f : 40.0f;
    float right = x + w;

    L->accX = x;
    L->bestX = x;
    L->readyX = x;
    L->dealtX = x;
    L->recvX = x;
    L->scoreX = x;
    L->pingX = x;
    L->timeX = x;
    L->leftX = x;

    if (sbShowTime) {
        L->timeX = right - colTime;
        right -= colTime;
    }
    /* PING is a mandatory column so it is always visible in active rows. */
    L->pingX = right - colPing;
    right -= colPing;
    L->scoreX = right - colScore;
    right -= colScore;
    if (sbShowRecv) {
        L->recvX = right - colRecv;
        right -= colRecv;
    }
    if (sbShowDealt) {
        L->dealtX = right - colDealt;
        right -= colDealt;
    }
    if (sbShowReady && sbReadyPhase) {
        L->readyX = right - colReady;
        right -= colReady;
    }
    if (sbShowBest) {
        L->bestX = right - colBest;
        right -= colBest;
    }
    if (sbShowAcc) {
        L->accX = right - colAcc;
        right -= colAcc;
    }
    L->leftX = right;
}

static float SBX(float x) { return 320.0f + (x - 320.0f) * sbS; }
static float SBY(float y) { return 240.0f + (y - 240.0f) * sbS + sbOffsetY; }
static float SBW(float w) { return w * sbS; }

static void SB_Fill(float x, float y, float w, float h, const float* color) {
    CG_FillRect(SBX(x), SBY(y), SBW(w), h * sbS, color);
}

static void SB_Pic(float x, float y, float w, float h, qhandle_t shader) {
    CG_DrawPic(SBX(x), SBY(y), SBW(w), SBW(h), shader);
}

static void SB_Big(float x, float y, const char* text, vec4_t color) {
    CG_DrawStringExt((int)SBX(x), (int)SBY(y), text, color, qtrue, qtrue, (int)(BIGCHAR_WIDTH * sbS),
                     (int)(BIGCHAR_HEIGHT * sbS), 0);
}

static void SB_Small(float x, float y, const char* text, vec4_t color) {
    CG_DrawStringExt((int)SBX(x), (int)SBY(y), text, color, qtrue, qfalse, (int)(SMALLCHAR_WIDTH * sbS),
                     (int)(SMALLCHAR_HEIGHT * sbS), 0);
}

static void SB_SmallRight(float right, float y, const char* text, vec4_t color) {
    int cw = (int)(SMALLCHAR_WIDTH * sbS);
    int len = text ? (int)strlen(text) : 0;

    CG_DrawStringExt((int)(SBX(right) - (float)(len * cw)), (int)SBY(y), text, color, qtrue, qfalse,
                     cw, (int)(SMALLCHAR_HEIGHT * sbS), 0);
}
static int SB_ScoreCmp(const void* a, const void* b) {
    const score_t* sa = *(const score_t* const*)a;
    const score_t* sb = *(const score_t* const*)b;

    if (sa->score != sb->score) {
        return sb->score - sa->score;
    }
    return sb->ping - sa->ping;
}

static void SB_SmallLimit(float x, float y, const char* text, vec4_t color, int limit) {
    CG_DrawStringExt((int)SBX(x), (int)SBY(y), text, color, qtrue, qfalse, (int)(SMALLCHAR_WIDTH * sbS),
                     (int)(SMALLCHAR_HEIGHT * sbS), limit);
}

static const char* SB_WeaponShortName(int weapon) {
    switch (weapon) {
    case WP_GAUNTLET: return "GAUNT";
    case WP_MACHINEGUN: return "MG";
    case WP_SHOTGUN: return "SG";
    case WP_GRENADE_LAUNCHER: return "GL";
    case WP_ROCKET_LAUNCHER: return "RL";
    case WP_LIGHTNING: return "LG";
    case WP_RAILGUN: return "RG";
    case WP_PLASMAGUN: return "PG";
    case WP_BFG: return "BFG";
    case WP_NAILGUN: return "NG";
    case WP_PROX_LAUNCHER: return "PL";
    case WP_CHAINGUN: return "CG";
    case WP_HMG: return "HMG";
    default: return NULL;
    }
}

static qboolean SB_ReadyPhase(void) {
    if (cg.warmup != 0) return qtrue;
    if (cg.snap && cg.snap->ps.pm_type == PM_INTERMISSION) return qtrue;
    if (cg.snap && cg.snap->ps.stats[STAT_CLIENTS_READY] != 0) return qtrue;
    if (cgs.allReadyTime > 0) return qtrue;
    return qfalse;
}

static qboolean SB_PlayerReady(const score_t* score) {
    int client;

    if (!score) return qfalse;
    client = score->client;
    if (client < 0) return qfalse;
    if (client < 16) {
        if (cg.snap) {
            return (cg.snap->ps.stats[STAT_CLIENTS_READY] & (1 << client)) ? qtrue : qfalse;
        }
        if (client < cgs.maxclients) {
            return cgs.clientinfo[client].ready ? qtrue : qfalse;
        }
        return qfalse;
    }
    if (client < cgs.maxclients) {
        return cgs.clientinfo[client].ready ? qtrue : qfalse;
    }
    return qfalse;
}

static void SB_Cell(float x, float y, const char* text, vec4_t color) {
    if (sbTeamLayout) {
        int cw = (int)(5.0f * sbS);
        int ch = (int)(13.0f * sbS);
        if (cw < 4) cw = 4;
        if (ch < 9) ch = 9;
        CG_DrawStringExt((int)SBX(x), (int)SBY(y), text, color, qtrue, qfalse, cw, ch, 0);
    } else {
        SB_Small(x, y, text, color);
    }
}

static void SB_CellLimit(float x, float y, const char* text, vec4_t color, int limit) {
    if (sbTeamLayout) {
        int cw = (int)(5.0f * sbS);
        int ch = (int)(13.0f * sbS);
        if (cw < 4) cw = 4;
        if (ch < 9) ch = 9;
        CG_DrawStringExt((int)SBX(x), (int)SBY(y), text, color, qtrue, qfalse, cw, ch, limit);
    } else {
        SB_SmallLimit(x, y, text, color, limit);
    }
}

static float SB_CellWidth(const char* text) {
    int cw;

    if (!text) return 0.0f;
    if (sbTeamLayout) {
        cw = (int)(5.0f * sbS);
        if (cw < 4) cw = 4;
    } else {
        cw = (int)(SMALLCHAR_WIDTH * sbS);
    }
    if (cw < 1) cw = 1;
    return (float)((int)strlen(text) * cw) / (sbS > 0.0f ? sbS : 1.0f);
}

static float SB_PlayerIconSize(void) {
    float size = sbRowH - 2.0f;

    if (size > 25.0f) size = 25.0f;
    if (size < 11.0f) size = 11.0f;
    return size;
}

static float SB_PlayerNameOffset(qboolean teamLayout) {
    if (!sbShowHeads) {
        return teamLayout ? 6.0f : 8.0f;
    }
    return (teamLayout ? 16.0f : 18.0f) + SB_PlayerIconSize() + 3.0f;
}

static int SB_ScoreDamageDone(const score_t* score) {
    int value;

    if (!score) return 0;
    if (score->damageDone > 0) return score->damageDone;
    if (score->client >= 0 && score->client < MAX_CLIENTS) {
        value = cg.scoreDamageDone[score->client];
        if (value > 0) return value;
    }
    return 0;
}

static int SB_ScoreDamageReceived(const score_t* score) {
    int value;

    if (!score) return 0;
    if (score->damageReceived > 0) return score->damageReceived;
    if (score->client >= 0 && score->client < MAX_CLIENTS) {
        value = cg.scoreDamageTaken[score->client];
        if (value > 0) return value;
    }
    return 0;
}

static void SB_DrawColumnHeaders(const SB_Layout* L, float y) {
    if (sbShowAcc) {
        SB_Cell(L->accX, y, "ACC", sbSubtle);
    }
    if (sbShowBest) {
        SB_Cell(L->bestX, y, "BEST", sbSubtle);
    }
    if (sbShowReady && sbReadyPhase) {
        SB_Cell(L->readyX, y, "RDY", sbSubtle);
    }
    if (sbShowDealt) {
        SB_Cell(L->dealtX, y, "DEALT", sbSubtle);
    }
    if (sbShowRecv) {
        SB_Cell(L->recvX, y, "RECV", sbSubtle);
    }
    SB_Cell(L->scoreX, y, "SCORE", sbSubtle);
    SB_Cell(L->pingX, y, "PING", sbSubtle);
    if (sbShowTime) {
        SB_Cell(L->timeX, y, "TIME", sbSubtle);
    }
}

static void SB_DrawPlayer(float x, float y, float w, int rank, const score_t* score, vec4_t accent, const SB_Layout* L) {
    const clientInfo_t* ci;
    const char* weaponLabel;
    char value[64];
    char displayName[128];
    float nameX, iconSize, iconX, rankX;
    float nameScale, nameCap, nameBaseline;
    int textY, nameMaxWidth, weapon;
    qboolean local;
    qboolean showBest, ready;
    qhandle_t weaponIcon;

    if (score->client < 0 || score->client >= cgs.maxclients) return;
    ci = &cgs.clientinfo[score->client];
    if (!ci->infoValid && score->client != cg.snap->ps.clientNum) return;
    local = (qboolean)(score->client == cg.snap->ps.clientNum);

    SB_Fill(x, y, w, sbRowH, local ? sbRowLocal : sbRow);
    SB_Fill(x, y, 2.0f, sbRowH, accent);
    if (sbTeamLayout) {
        textY = (int)(y + (sbRowH - 13.0f) * 0.5f + 0.5f);
    } else {
        textY = (int)(y + (sbRowH - SMALLCHAR_HEIGHT) * 0.5f + 0.5f);
    }
    rankX = x + (sbTeamLayout ? 4.0f : 5.0f);
    Com_sprintf(value, sizeof(value), "%d", rank);
    SB_Cell(rankX, (float)textY, value, local ? sbCyan : sbMuted);

    iconSize = SB_PlayerIconSize();
    iconX = x + (sbTeamLayout ? 16.0f : 18.0f);
    if (sbShowHeads && ci->modelIcon) {
        SB_Pic(iconX, y + (sbRowH - iconSize) * 0.5f, iconSize, iconSize, ci->modelIcon);
    }

    nameX = x + SB_PlayerNameOffset(sbTeamLayout);
    if (local) {
        SB_Cell(nameX, (float)textY, "YOU", sbCyan);
        nameX += SB_CellWidth("YOU") + 3.0f;
    }
    nameScale = 0.16f * sbS;
    nameMaxWidth = (int)((L->leftX - nameX - 2.0f) * sbS);
    if (nameMaxWidth < 0) {
        nameMaxWidth = 0;
    }
    CG_SBFitNameWidth(displayName, sizeof(displayName), ci->name, nameScale, 1, nameMaxWidth);
    nameCap = CG_DrawTextCapHeight(nameScale, 1);
    nameBaseline = SBY(y) + (sbRowH * sbS + nameCap) * 0.5f;
    CG_DrawText(SBX(nameX), nameBaseline, 1, nameScale, local ? sbCyan : sbText, displayName, 0, 0,
                ITEM_TEXTSTYLE_SHADOWED);
    trap_R_SetColor(NULL);

    /* ACC */
    if (sbShowAcc) {
        if (cgs.gametype != GT_RACE && score->ping >= 0) {
            int acc = score->accuracy;
            if (acc < 0) acc = 0;
            if (acc > 100) acc = 100;
            Com_sprintf(value, sizeof(value), "%d%%", acc);
            SB_Cell(L->accX, (float)textY, value, sbText);
        } else {
            SB_Cell(L->accX, (float)textY, "--", sbMuted);
        }
    }

    /* BEST */
    if (sbShowBest) {
        weapon = score->bestWeapon;
        weaponLabel = NULL;
        weaponIcon = 0;
        showBest = (qboolean)(cgs.gametype != GT_RACE && score->ping >= 0 &&
                              weapon > WP_NONE && weapon < WP_NUM_WEAPONS);
        if (showBest) {
            weaponLabel = SB_WeaponShortName(weapon);
            weaponIcon = cg_weapons[weapon].weaponIcon;
            if (!weaponLabel && !weaponIcon) {
                showBest = qfalse;
            }
        }
        if (showBest) {
            if (sbTeamLayout) {
                if (weaponIcon) {
                    float wi = sbRowH - 3.0f;
                    if (wi > 12.0f) wi = 12.0f;
                    if (wi < 8.0f) wi = 8.0f;
                    SB_Pic(L->bestX, y + (sbRowH - wi) * 0.5f, wi, wi, weaponIcon);
                } else if (weaponLabel) {
                    SB_CellLimit(L->bestX, (float)textY, weaponLabel, sbText, 4);
                }
            } else {
                float labelX = L->bestX;

                if (weaponIcon) {
                    float wi = sbRowH - 3.0f;
                    if (wi > 14.0f) wi = 14.0f;
                    if (wi < 8.0f) wi = 8.0f;
                    SB_Pic(L->bestX, y + (sbRowH - wi) * 0.5f, wi, wi, weaponIcon);
                    labelX = L->bestX + wi + 3.0f;
                }
                if (weaponLabel) {
                    SB_Cell(labelX, (float)textY, weaponLabel, sbText);
                }
            }
        } else {
            SB_Cell(L->bestX, (float)textY, "--", sbMuted);
        }
    }

    /* RDY */
    if (sbShowReady && sbReadyPhase) {
        ready = SB_PlayerReady(score);
        if (ready) {
            SB_Cell(L->readyX, (float)textY, "READY", sbGreen);
        } else {
            SB_Cell(L->readyX, (float)textY, "NOT", sbRed);
        }
    }

    /* DEALT */
    if (sbShowDealt) {
        if (score->ping < 0) {
            SB_Cell(L->dealtX, (float)textY, "--", sbMuted);
        } else {
            int dealt = SB_ScoreDamageDone(score);
            if (dealt < 0) dealt = 0;
            Com_sprintf(value, sizeof(value), "%d", dealt);
            SB_Cell(L->dealtX, (float)textY, value, sbText);
        }
    }

    /* RECV */
    if (sbShowRecv) {
        if (score->ping < 0) {
            SB_Cell(L->recvX, (float)textY, "--", sbMuted);
        } else {
            int recv = SB_ScoreDamageReceived(score);
            if (recv < 0) recv = 0;
            Com_sprintf(value, sizeof(value), "%d", recv);
            SB_Cell(L->recvX, (float)textY, value, sbText);
        }
    }

    Com_sprintf(value, sizeof(value), "%d", score->score);
    SB_Cell(L->scoreX, (float)textY, value, sbText);
    if (score->ping >= 0) {
        Com_sprintf(value, sizeof(value), "%d", score->ping);
        SB_Cell(L->pingX, (float)textY, value, sbMuted);
    } else {
        SB_Cell(L->pingX, (float)textY, "--", sbMuted);
    }
    if (sbShowTime) {
        Com_sprintf(value, sizeof(value), "%d:%02d", score->time / 60, score->time % 60);
        SB_Cell(L->timeX, (float)textY, value, sbMuted);
    }
}

static int QDECL SB_SpecCmp(const void* a, const void* b) {
    const clientInfo_t* ca = &cgs.clientinfo[*(const int*)a];
    const clientInfo_t* cb = &cgs.clientinfo[*(const int*)b];

    if (ca->specOnly != cb->specOnly) {
        return (ca->specOnly > cb->specOnly) ? 1 : -1;
    }
    if (ca->playQueue > cb->playQueue) {
        return 1;
    }
    return (ca->playQueue == cb->playQueue) ? 0 : -1;
}

static void SB_SpecEntryText(char* dst, int dstSize, const char* marker, const char* name) {
    char raw[256];

    if (!dst || dstSize <= 0) return;
    Com_sprintf(raw, sizeof(raw), "%s %s", (marker && marker[0]) ? marker : "S",
                (name && name[0]) ? name : "OPERATOR");
    Q_UTF8_TruncateBytes(dst, raw, dstSize);
}

static int SB_DrawSpecList(float x, float w, float y, const int* list, const char marker[][16], int count, int local, qboolean draw) {
    int i;
    int lines = 0;
    float curX = 0.0f;
    float avail = w;
    float lineH = SB_SPEC_LINE_H;
    float scale = SB_SPEC_SCALE * sbS;
    float cap = 0.0f;

    if (count <= 0 || w <= 1.0f) return 0;
    if (draw) cap = CG_DrawTextCapHeight(scale, 1);

    for (i = 0; i < count; i++) {
        char raw[256];
        char fitted[256];
        int client = list[i];
        float ew;

        if (client < 0 || client >= MAX_CLIENTS) continue;
        SB_SpecEntryText(raw, sizeof(raw), marker[i], cgs.clientinfo[client].name);
        if (!raw[0]) continue;
        if (CG_DrawTextWidth(raw, SB_SPEC_SCALE, 0, 1) > (int)avail) {
            CG_SBFitNameWidth(fitted, sizeof(fitted), raw, SB_SPEC_SCALE, 1, (int)avail);
        } else {
            Q_strncpyz(fitted, raw, sizeof(fitted));
        }
        if (!fitted[0]) continue;
        ew = (float)CG_DrawTextWidth(fitted, SB_SPEC_SCALE, 0, 1);
        if (ew < 1.0f) ew = 1.0f;
        if (curX > 0.0f && curX + SB_SPEC_GAP + ew > avail) {
            curX = 0.0f;
            lines++;
        }
        if (draw) {
            float lineTop = y + lines * lineH;
            float tx = SBX(x + curX);
            float baseline = SBY(lineTop) + (lineH * sbS + cap) * 0.5f;

            if (client == local) {
                SB_Fill(x + curX - 2.0f, lineTop, ew + 4.0f, lineH, sbRowLocal);
            }
            CG_DrawText(tx, baseline, 1, scale, (client == local) ? sbCyan : sbMuted, fitted, 0, 0,
                        ITEM_TEXTSTYLE_SHADOWED);
            trap_R_SetColor(NULL);
        }
        curX += ew + SB_SPEC_GAP;
    }
    return lines + 1;
}

static qboolean SB_DuelWeaponRowVisible(const duelWeaponStats_t* st, int w) {
    if (!sbShowWeaponStats) {
        return qfalse;
    }
    if (st && (st->hits > 0 || st->atts > 0 || st->damage > 0 || st->kills > 0)) {
        return qtrue;
    }
    if (sbShowAllWeapons && (cg.weaponAvailability & (1 << w))) {
        return qtrue;
    }
    return qfalse;
}

static int SB_DuelWeaponRows(const duelScore_t* ds) {
    int w, rows = 0;

    if (!ds || !sbShowWeaponStats) return 0;
    for (w = WP_GAUNTLET; w < WP_NUM_WEAPONS && w < MAX_WEAPONS; w++) {
        const duelWeaponStats_t* st = &ds->weaponStats[w];
        if (SB_DuelWeaponRowVisible(st, w)) {
            rows++;
        }
    }
    return rows;
}

static qhandle_t SB_DuelItemIcon(const char* classname) {
    int i, idx = -1;

    if (!classname || !classname[0]) {
        return 0;
    }
    for (i = 1; i < bg_numItems; i++) {
        if (bg_itemlist[i].classname && !Q_stricmp(bg_itemlist[i].classname, classname)) {
            idx = i;
            break;
        }
    }
    if (idx <= 0 || idx >= MAX_ITEMS) {
        return 0;
    }
    if (!cg_items[idx].registered) {
        CG_RegisterItemVisuals(idx);
    }
    return cg_items[idx].icon;
}

static void SB_DrawDuelItemRow(const duelScore_t* ds, float x, float y) {
    static const char* const classes[4] = {
        "item_armor_body", "item_armor_combat", "item_armor_jacket", "item_health_mega"
    };
    int counts[4];
    int i;

    if (!ds || !sbShowItems) {
        return;
    }
    counts[0] = ds->redArmorPickups;
    counts[1] = ds->yellowArmorPickups;
    counts[2] = ds->greenArmorPickups;
    counts[3] = ds->megaHealthPickups;

    for (i = 0; i < 4; i++) {
        float ix = x + 8.0f + i * 46.0f;
        qhandle_t icon = SB_DuelItemIcon(classes[i]);
        char value[16];

        if (icon) {
            SB_Pic(ix, y + 1.5f, SB_DUEL_ICON_SIZE, SB_DUEL_ICON_SIZE, icon);
        }
        Com_sprintf(value, sizeof(value), "%d", counts[i]);
        SB_Small(ix + (icon ? SB_DUEL_ICON_SIZE + 3.0f : 0.0f), y + 1.5f, value, sbText);
    }
}

static void SB_DrawDuelFighter(float x, float y, float w, int side, const duelScore_t* ds, vec4_t corner, int maxRows) {
    const clientInfo_t* ci = NULL;
    const char* name = NULL;
    char bannerName[160];
    char statLine[128];
    char value[96];
    char pingValue[24];
    int client = -1;
    int ww, row = 0;
    float bannerScale, bannerCap, bannerBase, statScale, statCap;
    int bannerMaxPx;
    float textX = x + 8.0f;
    float textRight = x + w - 8.0f;
    float portraitSize = 44.0f;
    qboolean local = qfalse;
    qboolean mirror = (qboolean)(side != 0);
    qboolean hasPortrait = qfalse;
    qhandle_t portrait = 0;

    /* Corner banner. The right fighter mirrors the banner to its outer edge. */
    SB_Fill(x, y, w, 22.0f, sbRow);
    SB_Fill(mirror ? x + w - 3.0f : x, y, 3.0f, 22.0f, corner);

    if (ds) {
        client = ds->clientNum;
        if (client >= 0 && client < MAX_CLIENTS && cgs.clientinfo[client].infoValid) {
            ci = &cgs.clientinfo[client];
            name = ci->name;
            local = (qboolean)(client == cg.snap->ps.clientNum);
            if (ci->modelIcon) {
                hasPortrait = qtrue;
                portrait = ci->modelIcon;
            }
        }
    }

    if (ds && name) {
        bannerScale = 0.17f * sbS;
        bannerCap = CG_DrawTextCapHeight(bannerScale, 1);
        bannerMaxPx = (int)((w - 16.0f - (local ? 28.0f : 0.0f)) * sbS);
        if (bannerMaxPx < 30) bannerMaxPx = 30;
        CG_SBFitNameWidth(bannerName, sizeof(bannerName), name, bannerScale, 1, bannerMaxPx);
        bannerBase = SBY(y) + (22.0f * sbS + bannerCap) * 0.5f;
        if (mirror) {
            float bannerX = SBX(x + w - 8.0f) - CG_DrawTextWidth(bannerName, bannerScale, 0, 1);
            CG_DrawText(bannerX, bannerBase, 1, bannerScale, corner, bannerName, 0, 0,
                        ITEM_TEXTSTYLE_SHADOWED);
            if (local) SB_Small(x + 8.0f, y + 5.0f, "YOU", sbCyan);
        } else {
            CG_DrawText(SBX(x + 8.0f), bannerBase, 1, bannerScale, corner, bannerName, 0, 0,
                        ITEM_TEXTSTYLE_SHADOWED);
            if (local) SB_Small(x + w - 28.0f, y + 5.0f, "YOU", sbCyan);
        }
        if (hasPortrait) {
            if (mirror) {
                SB_Pic(x + w - 10.0f - portraitSize, y + 24.0f, portraitSize, portraitSize, portrait);
                textRight = x + w - 10.0f - portraitSize - 8.0f;
            } else {
                SB_Pic(x + 10.0f, y + 24.0f, portraitSize, portraitSize, portrait);
                textX = x + 10.0f + portraitSize + 8.0f;
            }
        }
        trap_R_SetColor(NULL);
        statScale = 0.165f * sbS;
        statCap = CG_DrawTextCapHeight(statScale, 1);
        Com_sprintf(statLine, sizeof(statLine), "K/D %d/%d", ds->kills, ds->deaths);
        CG_DrawText(mirror ? SBX(textRight) - CG_DrawTextWidth(statLine, statScale, 0, 1) : SBX(textX),
                    SBY(y + 44.0f) + (10.5f * sbS + statCap) * 0.5f, 1, statScale, sbText,
                    statLine, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
        if (ds->ping >= 0) {
            Com_sprintf(pingValue, sizeof(pingValue), "PING %d", ds->ping);
        } else {
            Q_strncpyz(pingValue, "PING --", sizeof(pingValue));
        }
        Com_sprintf(statLine, sizeof(statLine), "ACC %d%%  DMG %d  %s", ds->accuracy, ds->damage, pingValue);
        CG_DrawText(mirror ? SBX(textRight) - CG_DrawTextWidth(statLine, statScale, 0, 1) : SBX(textX),
                    SBY(y + 56.5f) + (10.5f * sbS + statCap) * 0.5f, 1, statScale, sbText,
                    statLine, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
        {
            float fragCapBase = CG_DrawTextCapHeight(1.0f, 1);
            float fragScale = fragCapBase > 0.0f ? (portraitSize * sbS) / fragCapBase : bannerScale;
            float fragCap = CG_DrawTextCapHeight(fragScale, 1);
            float fragBase = SBY(y + 24.0f) + (portraitSize * sbS + fragCap) * 0.5f;
            float fragX;

            Com_sprintf(value, sizeof(value), "%d", ds->score);
            fragX = mirror ? SBX(x + 12.0f) : SBX(x + w - 12.0f) - CG_DrawTextWidth(value, fragScale, 0, 1);
            CG_DrawText(fragX, fragBase, 1, fragScale, corner, value, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
        }
    } else {
        if (mirror) {
            SB_SmallRight(x + w - 8.0f, y + 5.0f, side == 0 ? "RED CORNER" : "BLUE CORNER", corner);
            SB_SmallRight(x + w - 8.0f, y + 30.0f, "OPEN SLOT", sbSubtle);
            SB_SmallRight(x + w - 8.0f, y + 49.0f, "WAITING FOR FIGHTER", sbSubtle);
        } else {
            SB_Small(x + 8.0f, y + 5.0f, side == 0 ? "RED CORNER" : "BLUE CORNER", corner);
            SB_Small(x + 8.0f, y + 30.0f, "OPEN SLOT", sbSubtle);
            SB_Small(x + 8.0f, y + 49.0f, "WAITING FOR FIGHTER", sbSubtle);
        }
    }

    if (sbShowWeaponStats) {
        float tableY = y + 72.0f;

        /* Weapon table header. */
        SB_Fill(x + 8.0f, tableY, w - 16.0f, 1.0f, sbSubtle);
        SB_Small(x + 8.0f, tableY + 4.0f, "WPN", sbSubtle);
        SB_Small(x + 70.0f, tableY + 4.0f, "H/A", sbSubtle);
        SB_Small(x + 132.0f, tableY + 4.0f, "ACC", sbSubtle);
        SB_Small(x + 182.0f, tableY + 4.0f, "DMG", sbSubtle);
        SB_Small(x + 250.0f, tableY + 4.0f, "K", sbSubtle);

        if (ds) {
            for (ww = WP_GAUNTLET; ww < WP_NUM_WEAPONS && ww < MAX_WEAPONS; ww++) {
                const duelWeaponStats_t* st = &ds->weaponStats[ww];
                const char* label;
                int acc;
                float ry;

                if (!SB_DuelWeaponRowVisible(st, ww)) continue;
                if (row >= maxRows) break;
                ry = tableY + 18.0f + row * SB_DUEL_ROW_STEP;
                label = SB_WeaponShortName(ww);
                if (!label) {
                    Com_sprintf(value, sizeof(value), "W%d", ww);
                    label = value;
                }
                if (cg_weapons[ww].weaponIcon) {
                    SB_Pic(x + 8.0f, ry, SB_DUEL_ICON_SIZE, SB_DUEL_ICON_SIZE, cg_weapons[ww].weaponIcon);
                }
                SB_Small(x + 28.0f, ry, label, sbText);
                Com_sprintf(value, sizeof(value), "%d/%d", st->hits, st->atts);
                SB_Small(x + 70.0f, ry, value, sbMuted);
                acc = st->accuracy;
                if (acc <= 0 && st->atts > 0) acc = (st->hits * 100) / st->atts;
                if (acc < 0) acc = 0;
                if (acc > 100) acc = 100;
                Com_sprintf(value, sizeof(value), "%d%%", acc);
                SB_Small(x + 132.0f, ry, value, sbText);
                Com_sprintf(value, sizeof(value), "%d", st->damage);
                SB_Small(x + 182.0f, ry, value, sbText);
                Com_sprintf(value, sizeof(value), "%d", st->kills);
                SB_Small(x + 250.0f, ry, value, corner);
                row++;
            }
        }
        if (row == 0) {
            SB_Small(x + 28.0f, tableY + 20.0f, "NO WEAPON DATA", sbSubtle);
        }
    }

    if (sbShowItems && ds) {
        float itemY = y + (sbShowWeaponStats ? (104.0f + maxRows * SB_DUEL_ROW_STEP) : 78.0f) + 1.0f;

        SB_DrawDuelItemRow(ds, x, itemY);
    }
}

static void SB_DrawDuelScoreboard(const int* specList, char specMarker[][16], int nspec, int local,
                                   qboolean showLocalStatus, const char* localMarker, float panelW, float panelX) {
    const duelScore_t* d0 = cg.duelScoresValid ? &cg.duelScores[0] : NULL;
    const duelScore_t* d1 = cg.duelScoresValid ? &cg.duelScores[1] : NULL;
    const clientInfo_t* localCi = (local >= 0 && local < MAX_CLIENTS) ? &cgs.clientinfo[local] : NULL;
    const char* map = Info_ValueForKey(CG_ConfigString(CS_SERVERINFO), "mapname");
    char header[128];
    char value[96];
    char displayName[128];
    float panelY, sideY, halfW, midX, sideH;
    float nameScale, nameCap, nameBase;
    int weaponRows0 = SB_DuelWeaponRows(d0);
    int weaponRows1 = SB_DuelWeaponRows(d1);
    int weaponRows = weaponRows0 > weaponRows1 ? weaponRows0 : weaponRows1;
    int rows, panelH, extraH = 0, specRows = 0;
    int nextraRows = 0;
    qboolean showSpecList = (qboolean)(sbShowQueue && nspec > 0);
    float cornerY, curBottom, rowTop;

    if (sbShowWeaponStats && weaponRows < 1) weaponRows = 1;
    sideH = (sbShowWeaponStats ? (104.0f + weaponRows * SB_DUEL_ROW_STEP) : 78.0f) + (sbShowItems ? 14.0f : 0.0f);
    if (showSpecList) {
        specRows = SB_DrawSpecList(panelX + 8.0f, panelW - 16.0f, 0.0f, specList, specMarker, nspec, local, qfalse);
        if (specRows < 1) specRows = 1;
        extraH += 12 + specRows * SB_SPEC_LINE_H + 2;
    }
    if (showLocalStatus) {
        extraH += 2 + SB_YOU_ROW_H;
    }
    rows = 42 + (int)(sideH + 0.5f) + extraH + 8;
    panelH = rows;
    {
        float maxPanelH = CG_MapVoteActive() ? 336.0f : 472.0f;
        if (panelH * sbS > maxPanelH) {
            sbS = maxPanelH / panelH;
        }
    }
    panelY = 240.0f - panelH * 0.5f;
    sideY = panelY + 42.0f;
    halfW = (panelW - 36.0f) * 0.5f;
    midX = panelX + 8.0f + halfW + 10.0f;

    /* Fight-card shell: dark glass, split corner accents and center divider. */
    SB_Fill(panelX - 2.0f, panelY - 2.0f, panelW + 4.0f, panelH + 4.0f, sbDim);
    SB_Fill(panelX, panelY, panelW, panelH, sbPanel);
    SB_Fill(panelX, panelY, halfW + 2.0f, 3.0f, sbCyan);
    SB_Fill(panelX + halfW + 6.0f, panelY, panelW - halfW - 6.0f, 3.0f, sbBlue);
    SB_Fill(panelX, panelY + panelH - 2.0f, panelW, 2.0f, sbCyan);
    SB_Big(panelX + 8.0f, panelY + 6.0f, "IRON VEIL", sbCyan);
    SB_Small(panelX + 160.0f, panelY + 9.0f, "// DUEL FIGHT CARD", sbText);
    Com_sprintf(header, sizeof(header), "%s // %s", CG_GameTypeString(), map ? map : "arena");
    SB_Small(panelX + 8.0f, panelY + 23.0f, header, sbMuted);
    {
        const char* mapWinsInfo = CG_ConfigString(CS_DUEL_MAPSCORE);
        char mapWinsText[48];
        int slotA = 0, winsA = 0, slotB = 0, winsB = 0;
        int wins0 = 0, wins1 = 0;

        if (mapWinsInfo && mapWinsInfo[0] &&
            sscanf(mapWinsInfo, "%d:%d;%d:%d", &slotA, &winsA, &slotB, &winsB) == 4) {
            if (d0) wins0 = d0->clientNum == slotA ? winsA : (d0->clientNum == slotB ? winsB : 0);
            if (d1) wins1 = d1->clientNum == slotA ? winsA : (d1->clientNum == slotB ? winsB : 0);
        }
        Com_sprintf(mapWinsText, sizeof(mapWinsText), "MAP WINS  %d - %d", wins0, wins1);
        SB_Small(panelX + panelW - 152.0f, panelY + 9.0f, mapWinsText, sbCyan);
    }
    SB_Small(panelX + panelW - 112.0f, panelY + 23.0f, "TAB / RELEASE", sbSubtle);

    SB_DrawDuelFighter(panelX + 8.0f, sideY, halfW, 0, d0, sbCyan, weaponRows);
    SB_DrawDuelFighter(panelX + 8.0f + halfW + 20.0f, sideY, halfW, 1, d1, sbBlue, weaponRows);
    SB_Fill(midX - 1.0f, sideY + 26.0f, 2.0f, sideH - 26.0f, sbSubtle);
    SB_Small(midX - 2.0f, sideY + 5.0f, "VS", sbSubtle);

    curBottom = sideY + sideH;
    if (showSpecList) {
        SB_Small(panelX + 8.0f, curBottom + 2.0f, "SPECTATORS / QUEUE:", sbSubtle);
        SB_DrawSpecList(panelX + 8.0f, panelW - 16.0f, curBottom + 12.0f, specList, specMarker, nspec, local, qtrue);
        curBottom += 12.0f + specRows * SB_SPEC_LINE_H + 2.0f;
    }
    if (showLocalStatus) {
        float youY = curBottom + 2.0f;
        float lx = panelX + 8.0f;
        float lw = panelW - 16.0f;
        const char* youName = (localCi && localCi->infoValid) ? localCi->name : "OPERATOR";
        float tagX;

        SB_Fill(lx, youY, lw, SB_YOU_ROW_H, sbRowLocal);
        SB_Fill(lx, youY, 2.0f, SB_YOU_ROW_H, sbCyan);
        rowTop = youY + (SB_YOU_ROW_H - SMALLCHAR_HEIGHT) * 0.5f + 0.5f;
        SB_Cell(lx + 8.0f, rowTop, "YOU", sbCyan);
        tagX = lx + 8.0f + SB_CellWidth("YOU") + 8.0f;
        SB_Cell(tagX, rowTop, localMarker ? localMarker : "S", sbText);
        tagX += SB_CellWidth(localMarker ? localMarker : "S") + 8.0f;
        nameScale = 0.15f * sbS;
        CG_SBFitNameWidth(displayName, sizeof(displayName), youName, nameScale, 1,
                          (int)((lx + lw - tagX - 6.0f) * sbS));
        nameCap = CG_DrawTextCapHeight(nameScale, 1);
        nameBase = SBY(youY) + (SB_YOU_ROW_H * sbS + nameCap) * 0.5f;
        CG_DrawText(SBX(tagX), nameBase, 1, nameScale, sbText, displayName, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
        trap_R_SetColor(NULL);
    }
    (void)value;
    (void)cornerY;
    (void)nextraRows;
}

static char sbPreviewCache[3][MAX_QPATH];
static qhandle_t sbPreviewShaders[3];
static qboolean sbPreviewTried[3];

qhandle_t CG_MapPreviewShader(const char* mapname) {
    int i;
    int slot = -1;
    qhandle_t shader;

    if (!mapname || !mapname[0]) {
        return 0;
    }
    if (strstr(mapname, "..") || strchr(mapname, '/') || strchr(mapname, '\\')) {
        return 0;
    }

    for (i = 0; i < 3; i++) {
        if (sbPreviewTried[i] && !Q_stricmp(sbPreviewCache[i], mapname)) {
            return sbPreviewShaders[i];
        }
        if (slot < 0 && !sbPreviewTried[i]) {
            slot = i;
        }
    }
    if (slot < 0) {
        slot = 0;
    }

    Q_strncpyz(sbPreviewCache[slot], mapname, sizeof(sbPreviewCache[slot]));
    sbPreviewTried[slot] = qtrue;

    shader = trap_R_RegisterShaderNoMip(va("levelshots/preview/%s", mapname));
    if (!shader) {
        shader = trap_R_RegisterShaderNoMip(va("levelshots/%s", mapname));
    }
    if (!shader) {
        shader = trap_R_RegisterShaderNoMip(va("levelshots/%s.tga", mapname));
    }
    if (!shader) {
        shader = trap_R_RegisterShaderNoMip("levelshots/preview/default");
    }
    if (!shader) {
        shader = trap_R_RegisterShaderNoMip("levelshots/default");
    }
    if (!shader) {
        shader = trap_R_RegisterShaderNoMip("levelshots/default.tga");
    }

    sbPreviewShaders[slot] = shader;
    return shader;
}

qboolean CG_MapVoteActive(void) {
    int i;

    if (!cg.mapVoteActive) {
        return qfalse;
    }
    if (!cg.intermissionStarted &&
        !(cg.snap && cg.snap->ps.pm_type == PM_INTERMISSION) &&
        cg.predictedPlayerState.pm_type != PM_INTERMISSION) {
        return qfalse;
    }
    for (i = 0; i < 3; i++) {
        if (cg.voteMapNames[i][0]) {
            return qtrue;
        }
    }
    return qfalse;
}

static int MV_SecondsLeft(void) {
    int sec;

    if (!cgs.voteTime) {
        return 0;
    }
    sec = (cgs.voteTime - cg.time + 20000) / 1000;
    if (sec < 0) {
        sec = 0;
    }
    if (sec > 99) {
        sec = 99;
    }
    return sec;
}

static qboolean MV_VotingOpen(void) {
    if (cgs.voteFlags & VF_ENDMAP_VOTING) {
        return qfalse;
    }
    if (cg.mapVoteUiDisabled) {
        return qfalse;
    }
    if (!cgs.voteTime) {
        return qfalse;
    }
    return (MV_SecondsLeft() > 0) ? qtrue : qfalse;
}

static void MV_Text(float x, float baseline, float size, const float* color, const char* text, int align) {
    float px;

    if (!text || !text[0]) {
        return;
    }
    px = x;
    if (align == 1) {
        px -= CG_DrawTextWidth(text, size / 60.0f, 0, 1) * 0.5f;
    } else if (align == 2) {
        px -= CG_DrawTextWidth(text, size / 60.0f, 0, 1);
    }
    CG_DrawText(px, baseline, 1, size / 60.0f, (float*)color, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
}

static int MV_CardAtCursor(float mx, float my) {
    const float cardStartX = 24.0f;
    const float cardY = 376.0f;
    const float cardW = 192.0f;
    const float cardH = 92.0f;
    const float cardGap = 8.0f;
    int i;

    for (i = 0; i < 3; i++) {
        float cx;

        if (!cg.voteMapNames[i][0]) {
            continue;
        }
        cx = cardStartX + i * (cardW + cardGap);
        if (mx >= cx && mx <= cx + cardW && my >= cardY && my <= cardY + cardH) {
            return i;
        }
    }
    return -1;
}

static qboolean MV_SubmitVote(int choice) {
    if (choice < 1 || choice > 3 || !cg.voteMapNames[choice - 1][0]) {
        return qfalse;
    }
    if (choice == cg.mapVoteLocalChoice) {
        return qtrue;
    }
    if (cg.mapVoteLocalTime && cg.time - cg.mapVoteLocalTime < 2250) {
        return qtrue;
    }

    cg.mapVoteLocalChoice = choice;
    cg.mapVoteLocalTime = cg.time;
    trap_SendClientCommand(va("vote %i\n", choice));
    return qtrue;
}

qboolean CG_MapVoteKeyEvent(int key, qboolean down) {
    int choice = 0;

    if (!down || cg.demoPlayback) {
        return qfalse;
    }
    if (!CG_MapVoteActive() || !MV_VotingOpen()) {
        return qfalse;
    }
    if (key == K_MOUSE1) {
        int hit = MV_CardAtCursor((float)cgs.cursorX, (float)cgs.cursorY);

        if (hit < 0) {
            return qfalse;
        }
        MV_SubmitVote(hit + 1);
        return qtrue;
    }

    switch (key) {
        case '1':
        case K_KP_END:
            choice = 1;
            break;
        case '2':
        case K_KP_DOWNARROW:
            choice = 2;
            break;
        case '3':
        case K_KP_PGDN:
            choice = 3;
            break;
        default:
            return qfalse;
    }

    if (choice < 1 || choice > 3 || !cg.voteMapNames[choice - 1][0]) {
        return qtrue;
    }
    MV_SubmitVote(choice);
    return qtrue;
}

static void MV_CopyColor(vec4_t dst, const vec4_t src) {
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = 1.0f;
}

void CG_DrawMapVotePanel(void) {
    const float panelX = 16.0f;
    const float panelY = 358.0f;
    const float panelW = 608.0f;
    const float panelH = 116.0f;
    const float cardY = 376.0f;
    const float cardW = 192.0f;
    const float cardH = 92.0f;
    const float cardGap = 8.0f;
    const float cardStartX = panelX + 8.0f;
    vec4_t accent[3];
    vec4_t mvWhite = {1.0f, 1.0f, 1.0f, 1.0f};
    vec4_t colorPanel = {0.045f, 0.045f, 0.050f, 0.96f};
    vec4_t colorCard = {0.095f, 0.095f, 0.097f, 0.96f};
    vec4_t colorCardLocal = {0.220f, 0.125f, 0.050f, 0.98f};
    vec4_t colorDim = {0.004f, 0.004f, 0.004f, 0.62f};
    vec4_t colorBadge = {0.004f, 0.004f, 0.004f, 0.80f};
    vec4_t colorTrack = {0.020f, 0.020f, 0.020f, 0.90f};
    vec4_t colorText = {0.925f, 0.910f, 0.880f, 1.0f};
    vec4_t colorMuted = {0.62f, 0.58f, 0.52f, 1.0f};
    vec4_t colorWarn = {0.95f, 0.72f, 0.20f, 1.0f};
    qboolean votingOpen;
    int secondsLeft;
    int maxVotes = 0;
    int leaders = 0;
    int i;

    if (!CG_MapVoteActive()) {
        return;
    }

    MV_CopyColor(accent[0], sbCyan);
    MV_CopyColor(accent[1], sbMagenta);
    MV_CopyColor(accent[2], sbBlue);

    votingOpen = MV_VotingOpen();
    secondsLeft = MV_SecondsLeft();

    for (i = 0; i < 3; i++) {
        if (!cg.voteMapNames[i][0]) {
            continue;
        }
        if (cg.voteCounts[i] > maxVotes) {
            maxVotes = cg.voteCounts[i];
            leaders = 1;
        } else if (cg.voteCounts[i] == maxVotes && maxVotes > 0) {
            leaders++;
        }
    }

    CG_FillRect(panelX - 2.0f, panelY - 2.0f, panelW + 4.0f, panelH + 4.0f, colorDim);
    CG_FillRect(panelX, panelY, panelW, panelH, colorPanel);
    for (i = 0; i < 3; i++) {
        CG_FillRect(cardStartX + i * (cardW + cardGap), panelY, cardW, 2.0f, accent[i]);
    }
    CG_FillRect(panelX, panelY + panelH - 2.0f, panelW, 2.0f, accent[0]);

    if (votingOpen) {
        char status[48];

        MV_Text(panelX + 8.0f, panelY + 15.0f, 8.8f, accent[0], "NEXT MAP // VOTE WITH 1-3", 0);
        Com_sprintf(status, sizeof(status), "VOTING CLOSES IN %iS", secondsLeft);
        MV_Text(panelX + panelW - 8.0f, panelY + 15.0f, 8.8f, secondsLeft <= 5 ? colorWarn : colorText, status, 2);
    } else if (cg.mapVoteUiDisabled || (cgs.voteTime && secondsLeft <= 0)) {
        MV_Text(panelX + 8.0f, panelY + 15.0f, 8.8f, colorMuted, "NEXT MAP // FINAL VOTE", 0);
        MV_Text(panelX + panelW - 8.0f, panelY + 15.0f, 8.8f, accent[0], "VOTING ENDED", 2);
    } else {
        MV_Text(panelX + 8.0f, panelY + 15.0f, 8.8f, accent[0], "NEXT MAP // ROTATION", 0);
        MV_Text(panelX + panelW - 8.0f, panelY + 15.0f, 8.8f, colorMuted, "MAP CHOICE", 2);
    }

    for (i = 0; i < 3; i++) {
        const char* mapname = cg.voteMapNames[i];
        const char* title = cg.voteMapTitles[i][0] ? cg.voteMapTitles[i] : mapname;
        const char* gametype = cg.voteGameTypes[i];
        const float* accentColor = accent[i];
        float cx;
        float previewX, previewY, previewW, previewH;
        float titleScale, pillW, pillX, pillY, barX, barW;
        char fitTitle[128];
        char fitMap[64];
        char fitGt[64];
        char votesText[32];
        char keyText[2];
        qhandle_t preview;
        qboolean local;
        qboolean leader;
        int votes;

        if (!mapname[0]) {
            continue;
        }

        cx = cardStartX + i * (cardW + cardGap);
        previewX = cx + 4.0f;
        previewY = cardY + 4.0f;
        previewW = 80.0f;
        previewH = 56.0f;
        local = (qboolean)(cg.mapVoteLocalChoice == i + 1);
        votes = cg.voteCounts[i];
        leader = (qboolean)(maxVotes > 0 && votes == maxVotes);

        CG_FillRect(cx, cardY, cardW, cardH, local ? colorCardLocal : colorCard);
        CG_FillRect(cx, cardY, cardW, local ? 3.0f : 2.0f, accentColor);
        if (local) {
            CG_FillRect(cx, cardY, cardW, 1.0f, accentColor);
            CG_FillRect(cx, cardY + cardH - 1.0f, cardW, 1.0f, accentColor);
            CG_FillRect(cx, cardY, 1.0f, cardH, accentColor);
            CG_FillRect(cx + cardW - 1.0f, cardY, 1.0f, cardH, accentColor);
        }

        preview = CG_MapPreviewShader(mapname);
        if (preview) {
            trap_R_SetColor(NULL);
            CG_DrawPic(previewX, previewY, previewW, previewH, preview);
        } else {
            vec4_t fallbackBg;

            fallbackBg[0] = accentColor[0] * 0.16f;
            fallbackBg[1] = accentColor[1] * 0.16f;
            fallbackBg[2] = accentColor[2] * 0.16f;
            fallbackBg[3] = 1.0f;
            CG_FillRect(previewX, previewY, previewW, previewH, fallbackBg);
            CG_FillRect(previewX, previewY, previewW, 2.0f, accentColor);
            CG_FillRect(previewX, previewY + previewH - 2.0f, previewW, 2.0f, accentColor);
            MV_Text(previewX + previewW * 0.5f, previewY + previewH * 0.5f + 3.0f, 7.4f, colorText,
                    "NO PREVIEW", 1);
        }

        CG_FillRect(previewX + 4.0f, previewY + 4.0f, 15.0f, 15.0f, colorBadge);
        CG_FillRect(previewX + 4.0f, previewY + 4.0f, 15.0f, 1.0f, accentColor);
        keyText[0] = (char)('1' + i);
        keyText[1] = '\0';
        MV_Text(previewX + 4.0f + 7.5f, previewY + 4.0f + 11.2f, 9.2f,
                votingOpen ? mvWhite : colorMuted, keyText, 1);

        Com_sprintf(votesText, sizeof(votesText), "%d VOTE%s", votes, votes == 1 ? "" : "S");
        pillW = CG_DrawTextWidth(votesText, 6.8f / 60.0f, 0, 1) + 8.0f;
        if (pillW < 34.0f) {
            pillW = 34.0f;
        }
        if (pillW > previewW - 26.0f) {
            pillW = previewW - 26.0f;
        }
        pillX = previewX + previewW - 4.0f - pillW;
        pillY = previewY + 4.0f;
        CG_FillRect(pillX, pillY, pillW, 13.0f, colorBadge);
        if (leader) {
            CG_FillRect(pillX, pillY + 11.0f, pillW, 2.0f, accentColor);
        }
        MV_Text(pillX + pillW * 0.5f, pillY + 10.0f, 6.8f, leader ? accentColor : colorText, votesText, 1);

        titleScale = 9.0f / 60.0f;
        CG_SBFitNameWidth(fitTitle, sizeof(fitTitle), title, titleScale, 1, 100);
        MV_Text(cx + 88.0f, cardY + 18.0f, 9.0f, local ? accentColor : colorText, fitTitle, 0);

        CG_SBFitNameWidth(fitGt, sizeof(fitGt), gametype, 6.6f / 60.0f, 1, 100);
        MV_Text(cx + 88.0f, cardY + 33.0f, 6.6f, accentColor, fitGt, 0);

        CG_SBFitNameWidth(fitMap, sizeof(fitMap), mapname, 6.2f / 60.0f, 1, 100);
        MV_Text(cx + 88.0f, cardY + 48.0f, 6.2f, colorMuted, fitMap, 0);

        if (local) {
            MV_Text(cx + 6.0f, cardY + 72.0f, 6.6f, accentColor, "YOUR VOTE", 0);
        } else if (leader) {
            const char* label = votingOpen ? "LEADING" : (leaders == 1 ? "WINNER" : "TIED");
            MV_Text(cx + 6.0f, cardY + 72.0f, 6.6f, accentColor, label, 0);
        }

        barX = cx + 6.0f;
        barW = cardW - 12.0f;
        CG_FillRect(barX, cardY + 77.0f, barW, 4.0f, colorTrack);
        if (maxVotes > 0 && votes > 0) {
            float frac = (float)votes / (float)maxVotes;
            if (frac < 0.04f) {
                frac = 0.04f;
            }
            if (frac > 1.0f) {
                frac = 1.0f;
            }
            CG_FillRect(barX, cardY + 77.0f, barW * frac, 4.0f, accentColor);
        }
    }
}

void CG_DrawNovaScoreboard(void) {
    score_t* ffa[MAX_CLIENTS];
    score_t* red[MAX_CLIENTS];
    score_t* blue[MAX_CLIENTS];
    score_t localScore;
    int nffa = 0, nred = 0, nblue = 0, nspec = 0;
    int specList[MAX_CLIENTS];
    char specMarker[MAX_CLIENTS][16];
    int i, rows, rowStep, panelH, headerH, basePanelH, extraH, specRows = 0;
    int local = -1, localTeam = TEAM_SPECTATOR;
    int queued, place, client, team;
    float panelW, panelX, panelY, rowY, colW;
    float rowYOff, rowBottomRel, extraBottomRel, curBottom;
    float specHeaderY = 0.0f, specListY = 0.0f, localYouY = 0.0f;
    qboolean teamMode = (qboolean)(cgs.gametype >= GT_TEAM);
    qboolean seen[MAX_CLIENTS];
    qboolean localActive = qfalse, localInActive = qfalse;
    qboolean showLocalStatus = qfalse, showSpecList = qfalse, foundLocalSpec = qfalse;
    char header[128], localMarker[16];
    qboolean mapVote;
    const char* map = Info_ValueForKey(CG_ConfigString(CS_SERVERINFO), "mapname");
    const char* youName;
    clientInfo_t* localCi;
    clientInfo_t* ci;
    score_t* s;
    SB_Layout layoutMain, layoutRed, layoutBlue;

    mapVote = CG_MapVoteActive();
    sbOffsetY = mapVote ? -70.0f : 0.0f;
    sbS = cg_scoreboardScale.value;
    if (sbS < 0.80f) sbS = 0.80f;
    if (sbS > 1.05f) sbS = 1.05f;
    sbAlpha = cg_scoreboardAlpha.value;
    if (sbAlpha < 0.25f) sbAlpha = 0.25f;
    if (sbAlpha > 1.0f) sbAlpha = 1.0f;
    sbShowTime = (qboolean)(cg_scoreboardShowTime.integer != 0);
    sbShowHeads = (qboolean)(cg_scoreboardShowHeads.integer != 0);
    sbShowAcc = (qboolean)(cg_scoreboardShowAccuracy.integer != 0);
    sbShowBest = (qboolean)(cg_scoreboardShowBestWeapon.integer != 0);
    sbShowReady = (qboolean)(cg_scoreboardShowReady.integer != 0);
    sbShowDealt = (qboolean)(cg_scoreboardShowDamageDealt.integer != 0);
    sbShowRecv = (qboolean)(cg_scoreboardShowDamageReceived.integer != 0);
    sbShowQueue = (qboolean)(cg_scoreboardShowQueue.integer != 0);
    sbShowWeaponStats = (qboolean)(cg_scoreboardShowWeaponStats.integer != 0);
    sbShowAllWeapons = (qboolean)(cg_scoreboardShowAllWeapons.integer != 0);
    sbShowItems = (qboolean)(cg_scoreboardShowItems.integer != 0);
    sbTeamLayout = teamMode;
    sbReadyPhase = SB_ReadyPhase();

    panelW = teamMode ? 608.0f : 560.0f;
    panelX = teamMode ? 16.0f : 40.0f;

    if (cg_scoreboardTheme.integer == 1) {
        sbCyan[0] = 0.00f; sbCyan[1] = 0.86f; sbCyan[2] = 1.00f;
        sbMagenta[0] = 1.00f; sbMagenta[1] = 0.22f; sbMagenta[2] = 0.62f;
    } else if (cg_scoreboardTheme.integer == 2) {
        sbCyan[0] = 0.90f; sbCyan[1] = 0.10f; sbCyan[2] = 0.10f;
        sbMagenta[0] = 0.94f; sbMagenta[1] = 0.48f; sbMagenta[2] = 0.10f;
    } else {
        sbCyan[0] = 0.74f; sbCyan[1] = 0.12f; sbCyan[2] = 0.14f;
        sbMagenta[0] = 0.86f; sbMagenta[1] = 0.36f; sbMagenta[2] = 0.16f;
    }
    sbDim[3] = 0.45f * sbAlpha;
    sbPanel[3] = 0.97f * sbAlpha;
    sbRow[3] = 0.92f * sbAlpha;
    sbRowLocal[3] = 0.96f * sbAlpha;
    sbText[3] = sbAlpha;
    sbMuted[3] = sbAlpha;
    sbSubtle[3] = sbAlpha;
    sbGreen[3] = sbAlpha;

    if (cg.snap && cg.snap->ps.clientNum >= 0 && cg.snap->ps.clientNum < MAX_CLIENTS) {
        local = cg.snap->ps.clientNum;
    } else if (cg.clientNum >= 0 && cg.clientNum < MAX_CLIENTS) {
        local = cg.clientNum;
    }
    localCi = (local >= 0) ? &cgs.clientinfo[local] : NULL;
    if (local >= 0) {
        if (localCi->infoValid) {
            localTeam = localCi->team;
        } else if (cg.snap) {
            localTeam = cg.snap->ps.persistant[PERS_TEAM];
        }
        if (cg.snap && localTeam != TEAM_SPECTATOR) {
            localActive = qtrue;
        }
    }
    showLocalStatus = (qboolean)(local >= 0 && !localActive);

    memset(seen, 0, sizeof(seen));
    for (i = 0; i < cg.numScores; i++) {
        s = &cg.scores[i];
        if (s->client < 0 || s->client >= cgs.maxclients || s->client >= MAX_CLIENTS ||
            !cgs.clientinfo[s->client].infoValid || seen[s->client]) {
            continue;
        }
        seen[s->client] = qtrue;
        if (s->team == TEAM_SPECTATOR) {
            continue;
        }
        team = s->team;
        if (teamMode) {
            if (team != TEAM_RED && team != TEAM_BLUE) {
                team = cgs.clientinfo[s->client].team;
            }
            if (team == TEAM_SPECTATOR) {
                continue;
            }
            if (team == TEAM_RED) {
                if (nred < MAX_CLIENTS) red[nred++] = s;
            } else if (team == TEAM_BLUE) {
                if (nblue < MAX_CLIENTS) blue[nblue++] = s;
            } else {
                continue;
            }
        } else {
            if (nffa < MAX_CLIENTS) ffa[nffa++] = s;
        }
        if (s->client == local) {
            localInActive = qtrue;
        }
    }

    if (localActive && !localInActive && local >= 0) {
        memset(&localScore, 0, sizeof(localScore));
        localScore.client = local;
        localScore.team = localTeam;
        if (cg.snap) {
            localScore.score = cg.snap->ps.persistant[PERS_SCORE];
            localScore.ping = cg.snap->ps.ping;
            localScore.deaths = cg.snap->ps.persistant[PERS_KILLED];
        }
        if (localScore.ping < 0) localScore.ping = 0;
        if (localScore.ping > 999) localScore.ping = 999;
        if (localScore.deaths < 0) localScore.deaths = 0;
        if (local < MAX_CLIENTS) {
            localScore.damageDone = cg.scoreDamageDone[local];
            localScore.damageReceived = cg.scoreDamageTaken[local];
        }
        if (localScore.damageDone < 0) localScore.damageDone = 0;
        if (localScore.damageReceived < 0) localScore.damageReceived = 0;
        localScore.accuracy = 0;
        localScore.bestWeapon = 0;
        localScore.time = 0;
        if (teamMode) {
            if (localTeam == TEAM_BLUE && nblue < MAX_CLIENTS) {
                blue[nblue++] = &localScore;
            } else if (nred < MAX_CLIENTS) {
                red[nred++] = &localScore;
            }
        } else {
            if (nffa < MAX_CLIENTS) ffa[nffa++] = &localScore;
        }
    }

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (cgs.clientinfo[i].infoValid && cgs.clientinfo[i].team == TEAM_SPECTATOR) {
            specList[nspec++] = i;
        }
    }
    qsort(specList, nspec, sizeof(specList[0]), SB_SpecCmp);
    queued = 0;
    localMarker[0] = 'S';
    localMarker[1] = '\0';
    for (i = 0; i < nspec; i++) {
        client = specList[i];
        ci = &cgs.clientinfo[client];
        Q_strncpyz(specMarker[i], "S", sizeof(specMarker[i]));
        if (cgs.gametype == GT_DUEL && !ci->specOnly && ci->playQueue > 0) {
            place = ci->playQueue;
            if (queued != place - 1) {
                place = queued + 1;
            }
            Com_sprintf(specMarker[i], sizeof(specMarker[i]), "(%d)", place);
            queued++;
        }
        if (client == local) {
            foundLocalSpec = qtrue;
            Q_strncpyz(localMarker, specMarker[i], sizeof(localMarker));
        }
    }
    if (showLocalStatus && !foundLocalSpec && cgs.gametype == GT_DUEL && localCi && localCi->infoValid &&
        !localCi->specOnly && localCi->playQueue > 0) {
        Com_sprintf(localMarker, sizeof(localMarker), "(%d)", localCi->playQueue);
    }

    if (cgs.gametype == GT_DUEL) {
        SB_DrawDuelScoreboard(specList, specMarker, nspec, local, showLocalStatus, localMarker, 600.0f, 20.0f);
        return;
    }

    qsort(ffa, nffa, sizeof(ffa[0]), SB_ScoreCmp);
    qsort(red, nred, sizeof(red[0]), SB_ScoreCmp);
    qsort(blue, nblue, sizeof(blue[0]), SB_ScoreCmp);

    rows = teamMode ? (nred > nblue ? nred : nblue) : nffa;
    if (rows < 1) rows = 1;
    if (cg_scoreboardCompact.integer) {
        rowStep = rows > 16 ? 19 : 21;
    } else if (rows <= 5) {
        rowStep = 29;
    } else if (rows <= 10) {
        rowStep = 28;
    } else if (rows <= 16) {
        rowStep = 26;
    } else {
        rowStep = 22;
    }
    sbRowStep = (float)rowStep;
    sbRowH = (float)(rowStep - 2);
    headerH = teamMode ? 52 : 48;
    rowYOff = teamMode ? (float)(headerH + 2) : (float)headerH;
    basePanelH = 8 + headerH + rows * rowStep + 14 + 6;
    rowBottomRel = rowYOff + rows * rowStep;
    extraBottomRel = rowBottomRel;
    showSpecList = (qboolean)((sbShowQueue && nspec > 0) ? qtrue : qfalse);
    if (showSpecList) {
        float specTop = extraBottomRel + 2.0f;
        float specListTop = specTop + 10.0f;
        specRows = SB_DrawSpecList(panelX + 8.0f, panelW - 16.0f, 0.0f, specList, specMarker, nspec, local, qfalse);
        if (specRows < 1) specRows = 1;
        extraBottomRel = specListTop + specRows * SB_SPEC_LINE_H + 1.0f;
    }
    if (showLocalStatus) {
        float youTop = extraBottomRel + (showSpecList ? 3.0f : 2.0f);
        extraBottomRel = youTop + SB_YOU_ROW_H + 1.0f;
    }
    extraH = (int)(extraBottomRel - rowBottomRel + 0.5f);
    if (extraH < 0) extraH = 0;
    panelH = basePanelH + extraH;
    {
        float maxPanelH = mapVote ? 336.0f : 472.0f;
        if (panelH * sbS > maxPanelH) sbS = maxPanelH / panelH;
    }
    panelY = 240.0f - panelH * 0.5f;

    SB_Fill(panelX - 2.0f, panelY - 2.0f, panelW + 4.0f, panelH + 4.0f, sbDim);
    SB_Fill(panelX, panelY, panelW, panelH, sbPanel);
    SB_Fill(panelX, panelY, panelW, 2.0f, sbCyan);
    SB_Fill(panelX, panelY + panelH - 2.0f, panelW, 2.0f, sbMagenta);

    SB_Big(panelX + 8.0f, panelY + 6.0f, "IRON VEIL", sbCyan);
    Com_sprintf(header, sizeof(header), "%s // %s", CG_GameTypeString(), map ? map : "arena");
    SB_Small(panelX + 8.0f, panelY + 24.0f, header, sbMuted);
    SB_Small(panelX + panelW - 112.0f, panelY + 24.0f, "TAB / RELEASE", sbSubtle);

    if (teamMode) {
        colW = (panelW - 24.0f) * 0.5f;
        SB_Big(panelX + 8.0f, panelY + 34.0f, "RED", sbRed);
        Com_sprintf(header, sizeof(header), "%d", cg.teamScores[0]);
        SB_Big(panelX + 64.0f, panelY + 34.0f, header, sbRed);
        SB_Big(panelX + 8.0f + colW + 8.0f, panelY + 34.0f, "BLUE", sbBlue);
        Com_sprintf(header, sizeof(header), "%d", cg.teamScores[1]);
        SB_Big(panelX + 8.0f + colW + 72.0f, panelY + 34.0f, header, sbBlue);
        SB_ComputeLayout(panelX + 8.0f, colW, &layoutRed);
        SB_ComputeLayout(panelX + 8.0f + colW + 8.0f, colW, &layoutBlue);
        SB_DrawColumnHeaders(&layoutRed, panelY + 36.0f);
        SB_DrawColumnHeaders(&layoutBlue, panelY + 36.0f);
        rowY = panelY + rowYOff;
        for (i = 0; i < nred; i++) {
            SB_DrawPlayer(panelX + 8.0f, rowY + i * rowStep, colW, i + 1, red[i], sbRed, &layoutRed);
        }
        for (i = 0; i < nblue; i++) {
            SB_DrawPlayer(panelX + 8.0f + colW + 8.0f, rowY + i * rowStep, colW, i + 1, blue[i], sbBlue, &layoutBlue);
        }
    } else {
        SB_ComputeLayout(panelX + 8.0f, panelW - 16.0f, &layoutMain);
        SB_Cell(panelX + 8.0f, panelY + 34.0f, "#", sbSubtle);
        SB_Cell(panelX + 8.0f + (sbShowHeads ? SB_PlayerNameOffset(qfalse) : 8.0f), panelY + 34.0f,
                "OPERATOR", sbSubtle);
        SB_DrawColumnHeaders(&layoutMain, panelY + 34.0f);
        rowY = panelY + rowYOff;
        for (i = 0; i < nffa; i++) {
            SB_DrawPlayer(panelX + 8.0f, rowY + i * rowStep, panelW - 16.0f, i + 1, ffa[i],
                          (i & 1) ? sbMagenta : sbCyan, &layoutMain);
        }
        if (!nffa) {
            SB_Small(panelX + 8.0f, rowY + 4.0f, "No active players.", sbMuted);
        }
    }

    curBottom = rowY + rows * rowStep;
    if (showSpecList) {
        specHeaderY = curBottom + 2.0f;
        specListY = specHeaderY + 10.0f;
        SB_Small(panelX + 8.0f, specHeaderY, "SPECTATORS / QUEUE:", sbSubtle);
        SB_DrawSpecList(panelX + 8.0f, panelW - 16.0f, specListY, specList, specMarker, nspec, local, qtrue);
        curBottom = specListY + specRows * SB_SPEC_LINE_H + 1.0f;
    }
    if (showLocalStatus) {
        float lx = panelX + 8.0f;
        float lw = panelW - 16.0f;
        float textY;
        float tagX;
        float nameScale, nameCap, nameBaseline;
        int nameMaxWidth;
        char displayName[128];

        localYouY = curBottom + (showSpecList ? 3.0f : 2.0f);
        SB_Fill(lx, localYouY, lw, SB_YOU_ROW_H, sbRowLocal);
        SB_Fill(lx, localYouY, 2.0f, SB_YOU_ROW_H, sbCyan);
        if (sbTeamLayout) {
            textY = localYouY + (SB_YOU_ROW_H - 13.0f) * 0.5f + 0.5f;
        } else {
            textY = localYouY + (SB_YOU_ROW_H - SMALLCHAR_HEIGHT) * 0.5f + 0.5f;
        }
        tagX = lx + 8.0f;
        SB_Cell(tagX, textY, "YOU", sbCyan);
        tagX += SB_CellWidth("YOU") + 8.0f;
        SB_Cell(tagX, textY, localMarker, sbText);
        tagX += SB_CellWidth(localMarker) + 8.0f;
        youName = "OPERATOR";
        if (local >= 0 && local < MAX_CLIENTS) {
            if (cgs.clientinfo[local].name[0]) {
                youName = cgs.clientinfo[local].name;
            }
        }
        nameScale = 0.16f * sbS;
        nameMaxWidth = (int)((lx + lw - 8.0f - tagX) * sbS);
        if (nameMaxWidth < 0) nameMaxWidth = 0;
        CG_SBFitNameWidth(displayName, sizeof(displayName), youName, nameScale, 1, nameMaxWidth);
        nameCap = CG_DrawTextCapHeight(nameScale, 1);
        nameBaseline = SBY(localYouY) + (SB_YOU_ROW_H * sbS + nameCap) * 0.5f;
        CG_DrawText(SBX(tagX), nameBaseline, 1, nameScale, sbText, displayName, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
        trap_R_SetColor(NULL);
    }

    SB_Small(panelX + panelW - 72.0f, panelY + panelH - 12.0f, va("%d PLAYERS", cg.numScores), sbSubtle);
}
