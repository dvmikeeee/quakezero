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
#include "../qcommon/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define QR_MODES 6
#define QR_RULESETS 2
#define QR_RULESET_QL 0
#define QR_RULESET_QC 1
#define QR_MAX_LADDER 64
#define QR_FILE_MAX 0x8000
#define QR_REPORT_MAX 0x80000
#define QR_INDEX_MAX 0x10000
#define QR_MAX_GUIDS 128

#define QR_IDLE 0
#define QR_SEARCHING 1
#define QR_FOUND 2

typedef struct {
    const char* name;
    const char* shortName;
    const char* tag;
    const char* factory;
    const char* map;
    const char* sub;
    const char* desc;
    int bots;
    int gametype;
} qrMode_t;

static const qrMode_t qrModes[QR_MODES] = {
    {"Duel", "1v1", "DUEL", "duel", "bloodrun", "1 versus 1",
     "Classic one-on-one. Control the map, win the aim duels, and never give up a free frag.", 1, GT_DUEL},
    {"Team Deathmatch", "4v4", "TDM", "tdm", "campgrounds", "4 versus 4",
     "Four players per team. Stack together, control the items, and break the enemy setup.", 7, GT_TEAM},
    {"Free For All", "FFA", "FFA", "ffa", "campgrounds", "8 players",
     "Everyone is an enemy. Keep moving, track the spawns, and finish every fight you start.", 7, GT_FFA},
    {"Clan Arena", "CA", "CA", "ca", "repent", "4 versus 4",
     "Full loadouts, team elimination, no item pickups. Pure aim, movement, and team pushes.", 7, GT_CA},
    {"Wipeout", "WO", "WIPEOUT", "wipeout", "repent", "3 versus 3",
     "Team wipe rounds, first to 4. Auto-respawn with rising delay and last-player lifesteal.", 5, GT_WIPEOUT},
    {"Slipgate", "SG", "SLIPGATE", "slipgate", "stonekeep", "4 versus 4",
     "Attack or defend the Slipgate with one life per round. Seal it before 2:00 or hold the line.", 7, GT_SLIPGATE},
};

typedef struct {
    int rating;
    int peak;
    int wins;
    int losses;
    int streak;
    int matches;
} qrModeStat_t;

typedef struct {
    char name[36];
    int mode;
    int ruleset;
    int rating;
    int wins;
    int losses;
} qrLadder_t;

typedef struct {
    char name[36];
    int rating;
    int wins;
    int losses;
    qboolean self;
} qrRow_t;

static struct {
    qboolean loaded;
    qrModeStat_t mode[QR_MODES][QR_RULESETS];
    int selected;
    qboolean live;
    char lastGuid[64];
    qrLadder_t ladder[QR_MAX_LADDER];
    int numLadder;
    int state;
    int queueMode;
    int queueStart;
    int foundAt;
    int resultMode;
    int resultDelta;
    int resultOld;
    int resultNew;
    int resultTime;
    int lastCheck;
    qboolean dirty;
} qr;

static const char* QR_RulesetName(int ruleset) {
    return ruleset == QR_RULESET_QL ? "ql" : "qc";
}

static qboolean QR_CentralEnabled(void) {
    char value[16];

    trap_Cvar_VariableStringBuffer("cl_centralEnable", value, sizeof(value));
    return (qboolean)(atoi(value) > 0);
}

static int QR_RulesetFromName(const char* name, int fallback) {
    if (!name || !name[0]) {
        return fallback;
    }
    if (!Q_stricmp(name, "ql")) {
        return QR_RULESET_QL;
    }
    if (!Q_stricmp(name, "qc")) {
        return QR_RULESET_QC;
    }
    return fallback;
}

static int QR_ActiveRuleset(void) {
    return qr.live ? QR_RULESET_QC : QR_RULESET_QL;
}

static int QR_ModeRuleset(int mode) {
    if (mode >= 0 && mode < QR_MODES &&
        (qrModes[mode].gametype == GT_WIPEOUT || qrModes[mode].gametype == GT_SLIPGATE)) {
        return QR_RULESET_QC;
    }
    return QR_ActiveRuleset();
}

static qrModeStat_t* QR_ModeStat(int mode, int ruleset) {
    if (mode < 0 || mode >= QR_MODES) {
        mode = 0;
    }
    if (ruleset < 0 || ruleset >= QR_RULESETS) {
        ruleset = QR_RULESET_QL;
    }
    return &qr.mode[mode][ruleset];
}

typedef enum {
    QR_HIT_MODE = SM_HIT_SHARED + 200,
    QR_HIT_FIND,
    QR_HIT_LIVE,
    QR_HIT_CANCEL,
    QR_HIT_RESULT_CLOSE,
    QR_HIT_INVITE
} qrHitType_t;

static const vec4_t qrPage = {0.020f, 0.028f, 0.040f, 0.18f};
static const vec4_t qrCard = {0.030f, 0.040f, 0.055f, 0.54f};
static const vec4_t qrCardHover = {0.066f, 0.086f, 0.114f, 0.72f};
static const vec4_t qrCardSelected = {0.085f, 0.118f, 0.160f, 0.82f};
static const vec4_t qrText = {0.945f, 0.960f, 0.980f, 1.0f};
static const vec4_t qrMuted = {0.55f, 0.61f, 0.69f, 1.0f};
static const vec4_t qrSubtle = {0.31f, 0.37f, 0.45f, 1.0f};
static const vec4_t qrGold = {124 / 255.0f, 190 / 255.0f, 1.0f, 1.0f};
static const vec4_t qrOnGold = {0.030f, 0.050f, 0.080f, 1.0f};
static const vec4_t qrGreen = {104 / 255.0f, 196 / 255.0f, 150 / 255.0f, 1.0f};
static const vec4_t qrRed = {226 / 255.0f, 102 / 255.0f, 112 / 255.0f, 1.0f};
static const vec4_t qrBlack = {0.0f, 0.0f, 0.0f, 1.0f};
static const vec4_t qrDim = {0.0f, 0.0f, 0.0f, 0.62f};
static const vec4_t qrTierColor[6] = {
    {0.55f, 0.38f, 0.22f, 1.0f}, {0.62f, 0.62f, 0.58f, 1.0f}, {0.84f, 0.60f, 0.18f, 1.0f},
    {0.84f, 0.42f, 0.16f, 1.0f}, {0.78f, 0.22f, 0.18f, 1.0f}, {0.92f, 0.84f, 0.70f, 1.0f},
};

static void QR_MixColor(vec4_t out, const vec4_t a, const vec4_t b, float t) {
    int k;

    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    for (k = 0; k < 4; k++) {
        out[k] = a[k] + (b[k] - a[k]) * t;
    }
}

static char qrReport[QR_REPORT_MAX];
static char qrPlayers[QR_REPORT_MAX];
static char qrIndex[QR_INDEX_MAX];
static char qrSaveBuf[QR_FILE_MAX];

static int QR_Tier(int rating) {
    if (rating < 1200) {
        return 0;
    }
    if (rating < 1400) {
        return 1;
    }
    if (rating < 1600) {
        return 2;
    }
    if (rating < 1800) {
        return 3;
    }
    if (rating < 2000) {
        return 4;
    }
    return 5;
}

static int QR_TierFloor(int tier) {
    static const int floors[6] = {800, 1200, 1400, 1600, 1800, 2000};
    return floors[tier];
}

static int QR_TierNext(int tier) {
    static const int next[6] = {1200, 1400, 1600, 1800, 2000, 2200};
    return next[tier];
}

static const char* QR_TierName(int tier) {
    static const char* const names[6] = {"Bronze", "Silver", "Gold", "Platinum", "Diamond", "Elite"};
    if (tier < 0) {
        tier = 0;
    }
    if (tier > 5) {
        tier = 5;
    }
    return names[tier];
}

static const float* QR_TierColor(int tier) {
    if (tier < 0) {
        tier = 0;
    }
    if (tier > 5) {
        tier = 5;
    }
    return qrTierColor[tier];
}

static void QR_TierLabel(int rating, char* out, int size) {
    static const char* const roman[3] = {"III", "II", "I"};
    int tier = QR_Tier(rating);
    int floor = QR_TierFloor(tier);
    int next = QR_TierNext(tier);
    int sub = 0;

    if (next > floor) {
        sub = (rating - floor) * 3 / (next - floor);
    }
    if (sub < 0) {
        sub = 0;
    }
    if (sub > 2) {
        sub = 2;
    }
    Com_sprintf(out, size, "%s %s", QR_TierName(tier), roman[sub]);
}

static int QR_Utf8Len(const char* s) {
    unsigned char c = (unsigned char)*s;
    int n, i;

    if (c < 0x80) {
        return 1;
    }
    if ((c & 0xe0) == 0xc0) {
        n = 2;
    } else if ((c & 0xf0) == 0xe0) {
        n = 3;
    } else if ((c & 0xf8) == 0xf0) {
        n = 4;
    } else {
        return 0;
    }
    for (i = 1; i < n; i++) {
        unsigned char cc = (unsigned char)s[i];

        if (cc == 0 || (cc & 0xc0) != 0x80) {
            return 0;
        }
    }
    return n;
}

static void QR_SafeCopy(const char* in, char* out, int size) {
    int n = 0;

    if (!out || size <= 0) {
        return;
    }
    while (in && *in) {
        int len;

        if (Q_IsColorString(in)) {
            if (n + 2 >= size) {
                break;
            }
            out[n++] = in[0];
            out[n++] = in[1];
            in += 2;
            continue;
        }
        len = QR_Utf8Len(in);
        if (len <= 0) {
            break;
        }
        if (n + len >= size) {
            break;
        }
        memcpy(out + n, in, len);
        n += len;
        in += len;
    }
    out[n] = '\0';
}

static void QR_Clean(const char* in, char* out, int size) {
    int n = 0;

    if (!out || size <= 0) {
        return;
    }
    if (!in) {
        in = "";
    }
    while (*in) {
        int len;

        if (Q_IsColorString(in)) {
            in += 2;
            continue;
        }
        if (*in == '|' || *in == '\n' || *in == '\r') {
            if (n + 1 >= size) {
                break;
            }
            out[n++] = ' ';
            in++;
            continue;
        }
        if ((unsigned char)*in < 0x20) {
            in++;
            continue;
        }
        len = QR_Utf8Len(in);
        if (len <= 0) {
            break;
        }
        if (n + len >= size) {
            break;
        }
        memcpy(out + n, in, len);
        n += len;
        in += len;
    }
    out[n] = '\0';
}

static void QR_PlayerName(char* out, int size) {
    char full[MAX_CVAR_VALUE_STRING];

    if (!out || size <= 0) {
        return;
    }
    trap_Cvar_VariableStringBuffer("name", full, sizeof(full));
    if (!full[0]) {
        Q_strncpyz(out, "Player", size);
        return;
    }
    QR_SafeCopy(full, out, size);
    if (!out[0]) {
        Q_strncpyz(out, "Player", size);
    }
}

static int QR_ReadFS(const char* name, char* buf, int size) {
    fileHandle_t f;
    int len;

    len = trap_FS_FOpenFile(name, &f, FS_READ);
    if (len <= 0) {
        if (len == 0) {
            trap_FS_FCloseFile(f);
        }
        return -1;
    }
    if (len >= size) {
        trap_FS_FCloseFile(f);
        return -1;
    }
    trap_FS_Read(buf, len, f);
    trap_FS_FCloseFile(f);
    buf[len] = '\0';
    return len;
}

static void QR_WriteFS(const char* name, const char* buf, int len) {
    fileHandle_t f;

    if (trap_FS_FOpenFile(name, &f, FS_WRITE) >= 0) {
        trap_FS_Write(buf, len, f);
        trap_FS_FCloseFile(f);
    }
}

static int QR_Split(char* line, char** field, int max) {
    int n = 0;
    char* p = line;

    if (!line || !*line) {
        return 0;
    }
    field[n++] = p;
    while (*p && n < max) {
        if (*p == '|') {
            *p = '\0';
            field[n++] = p + 1;
        }
        p++;
    }
    return n;
}

static void QR_AddLadder(int mode, int ruleset, const char* name, int rating) {
    char clean[36];
    int i;
    int worst = -1;

    QR_Clean(name, clean, sizeof(clean));
    if (!clean[0] || mode < 0 || mode >= QR_MODES) {
        return;
    }
    if (ruleset < 0 || ruleset >= QR_RULESETS) {
        ruleset = QR_RULESET_QL;
    }
    if (rating < 600) {
        rating = 600;
    }
    if (rating > 3000) {
        rating = 3000;
    }
    for (i = 0; i < qr.numLadder; i++) {
        if (qr.ladder[i].mode == mode && qr.ladder[i].ruleset == ruleset &&
            !Q_stricmp(qr.ladder[i].name, clean)) {
            qr.ladder[i].rating = rating;
            qr.dirty = qtrue;
            return;
        }
    }
    if (qr.numLadder >= QR_MAX_LADDER) {
        for (i = 0; i < qr.numLadder; i++) {
            if (worst < 0 || qr.ladder[i].rating < qr.ladder[worst].rating) {
                worst = i;
            }
        }
        if (worst >= 0 && qr.ladder[worst].rating >= rating) {
            return;
        }
        i = worst;
    } else {
        i = qr.numLadder++;
    }
    Q_strncpyz(qr.ladder[i].name, clean, sizeof(qr.ladder[i].name));
    qr.ladder[i].mode = mode;
    qr.ladder[i].ruleset = ruleset;
    qr.ladder[i].rating = rating;
    qr.ladder[i].wins = 0;
    qr.ladder[i].losses = 0;
    qr.dirty = qtrue;
}

static int QR_ModeForType(const char* type) {
    int i;

    for (i = 0; i < QR_MODES; i++) {
        if (!Q_stricmp(type, qrModes[i].tag)) {
            return i;
        }
    }
    return -1;
}

static const char* QR_JsonString(const char* obj, const char* end, const char* name, char* out, int size) {
    const char* v = JSON_ObjectGetNamedValue(obj, end, name);
    char temp[512];

    if (!out || size <= 0) {
        return out;
    }
    out[0] = '\0';
    if (v && JSON_ValueGetType(v, end) == JSONTYPE_STRING) {
        JSON_ValueGetString(v, end, temp, sizeof(temp));
        QR_SafeCopy(temp, out, size);
    }
    return out;
}

static int QR_JsonInt(const char* obj, const char* end, const char* name) {
    const char* v = JSON_ObjectGetNamedValue(obj, end, name);

    if (!v) {
        return 0;
    }
    return JSON_ValueGetInt(v, end);
}

static void QR_ProcessReport(const char* guid) {
    char gameType[32];
    char status[16];
    char map[64];
    char rulesetName[16];
    char selfName[36];
    char selfClean[36];
    char selfSteam[32];
    const char* personal;
    const char* players;
    const char* p;
    const char* end;
    qrModeStat_t* st;
    int mode;
    int ruleset;
    int ranked;
    int selfScore = 0;
    int oldRating;
    int newRating;
    int delta = 0;
    int len;

    len = trap_MatchFile(va("%s.json", guid), qrReport, sizeof(qrReport));
    if (len <= 0) {
        return;
    }
    end = qrReport + len;
    ranked = QR_JsonInt(qrReport, end, "RANKED");
    if (!ranked) {
        return;
    }
    if (QR_JsonInt(qrReport, end, "TRAINING") || QR_JsonInt(qrReport, end, "ABORTED") ||
        QR_JsonInt(qrReport, end, "RESTARTED")) {
        return;
    }
    QR_JsonString(qrReport, end, "GAME_TYPE", gameType, sizeof(gameType));
    QR_JsonString(qrReport, end, "STATUS", status, sizeof(status));
    QR_JsonString(qrReport, end, "MAP", map, sizeof(map));
    QR_JsonString(qrReport, end, "RULESET", rulesetName, sizeof(rulesetName));
    (void)map;
    mode = QR_ModeForType(gameType);
    if (mode < 0) {
        return;
    }
    ruleset = QR_RulesetFromName(rulesetName, QR_ModeRuleset(mode));
    st = QR_ModeStat(mode, ruleset);

    personal = JSON_ObjectGetNamedValue(qrReport, end, "PERSONAL_STATS");
    if (personal && *personal == '{') {
        selfScore = QR_JsonInt(personal, end, "SCORE");
        QR_JsonString(personal, end, "NAME", selfName, sizeof(selfName));
    } else {
        selfName[0] = '\0';
    }
    QR_Clean(selfName, selfClean, sizeof(selfClean));
    Q_strncpyz(selfName, selfClean, sizeof(selfName));
    trap_Cvar_VariableStringBuffer("cl_steamId", selfSteam, sizeof(selfSteam));
    if (!Q_stricmp(selfSteam, "0")) {
        selfSteam[0] = '\0';
    }

    oldRating = st->rating;
    if (!strcmp(status, "WIN")) {
        delta = 20 + (st->streak > 0 ? MIN(st->streak, 3) * 2 : 0);
        st->streak = st->streak > 0 ? st->streak + 1 : 1;
    } else if (!strcmp(status, "LOSE")) {
        delta = -20 - (st->streak < 0 ? MIN(-st->streak, 3) * 2 : 0);
        st->streak = st->streak < 0 ? st->streak - 1 : -1;
    }

    if (delta) {
        newRating = oldRating + delta;
        if (newRating < 800) {
            newRating = 800;
        }
        if (newRating > 3000) {
            newRating = 3000;
        }
        st->rating = newRating;
        if (newRating > st->peak) {
            st->peak = newRating;
        }
        if (delta > 0) {
            st->wins++;
        } else {
            st->losses++;
        }
        st->matches++;
        qr.resultMode = mode;
        qr.resultOld = oldRating;
        qr.resultNew = newRating;
        qr.resultDelta = newRating - oldRating;
        qr.resultTime = uiInfo.uiDC.realTime;
        qr.dirty = qtrue;
    }

    len = trap_MatchFile(va("%s.players.json", guid), qrPlayers, sizeof(qrPlayers));
    if (len <= 0) {
        return;
    }
    end = qrPlayers + len;
    players = JSON_ObjectGetNamedValue(qrPlayers, end, "PLYR_STATS");
    for (p = JSON_ArrayGetFirstValue(players, end); p; p = JSON_ArrayGetNextValue(p, end)) {
        char name[36];
        char steam[32];
        char clean[36];
        int score;
        int oppRating;

        QR_JsonString(p, end, "NAME", name, sizeof(name));
        QR_JsonString(p, end, "STEAM_ID", steam, sizeof(steam));
        score = QR_JsonInt(p, end, "SCORE");
        if (!name[0]) {
            continue;
        }
        QR_Clean(name, clean, sizeof(clean));
        if ((selfName[0] && !Q_stricmp(clean, selfName)) ||
            (selfSteam[0] && !Q_stricmp(steam, selfSteam))) {
            continue;
        }
        if (!strcmp(status, "WIN")) {
            oppRating = oldRating - 60 - (selfScore - score) * 2;
        } else if (!strcmp(status, "LOSE")) {
            oppRating = oldRating + 60 + (score - selfScore) * 2;
        } else {
            oppRating = oldRating;
        }
        if (oppRating < 600) {
            oppRating = 600;
        }
        if (oppRating > 3000) {
            oppRating = 3000;
        }
        QR_AddLadder(mode, ruleset, clean, oppRating);
    }
}

static void QR_Save(void) {
    char line[256];
    int i, r;

    Q_strncpyz(qrSaveBuf, "QZRANK 1\n", sizeof(qrSaveBuf));
    Com_sprintf(line, sizeof(line), "S|%d|%d\n", qr.selected, qr.live ? 1 : 0);
    Q_strcat(qrSaveBuf, sizeof(qrSaveBuf), line);
    for (i = 0; i < QR_MODES; i++) {
        for (r = 0; r < QR_RULESETS; r++) {
            const qrModeStat_t* st = &qr.mode[i][r];

            Com_sprintf(line, sizeof(line), "M|%d|%s|%d|%d|%d|%d|%d|%d\n", i, QR_RulesetName(r), st->rating,
                        st->peak, st->wins, st->losses, st->streak, st->matches);
            Q_strcat(qrSaveBuf, sizeof(qrSaveBuf), line);
        }
    }
    if (qr.lastGuid[0]) {
        Com_sprintf(line, sizeof(line), "G|%s\n", qr.lastGuid);
        Q_strcat(qrSaveBuf, sizeof(qrSaveBuf), line);
    }
    for (i = 0; i < qr.numLadder; i++) {
        Com_sprintf(line, sizeof(line), "L|%d|%s|%d|%d|%d|%s\n", qr.ladder[i].mode,
                    QR_RulesetName(qr.ladder[i].ruleset), qr.ladder[i].rating, qr.ladder[i].wins,
                    qr.ladder[i].losses, qr.ladder[i].name);
        Q_strcat(qrSaveBuf, sizeof(qrSaveBuf), line);
    }
    QR_WriteFS("ranked.dat", qrSaveBuf, (int)strlen(qrSaveBuf));
    qr.dirty = qfalse;
}

static void QR_Load(void) {
    char buf[QR_FILE_MAX];
    char line[256];
    char* field[10];
    char* p;
    int len;
    int i, r;

    if (qr.loaded) {
        return;
    }
    Com_Memset(&qr, 0, sizeof(qr));
    for (i = 0; i < QR_MODES; i++) {
        for (r = 0; r < QR_RULESETS; r++) {
            qr.mode[i][r].rating = 1500;
            qr.mode[i][r].peak = 1500;
        }
    }
    qr.selected = 0;
    qr.live = qtrue;
    qr.resultMode = -1;
    qr.state = QR_IDLE;

    len = QR_ReadFS("ranked.dat", buf, sizeof(buf));
    if (len > 0) {
        p = buf;
        while (*p) {
            char* eol = strchr(p, '\n');
            int n;

            if (eol) {
                *eol = '\0';
            }
            Q_strncpyz(line, p, sizeof(line));
            n = QR_Split(line, field, 10);
            if (n >= 2) {
                if (!strcmp(field[0], "S") && n >= 3) {
                    qr.selected = atoi(field[1]);
                    qr.live = (qboolean)atoi(field[2]);
                } else if (!strcmp(field[0], "M") && n >= 8) {
                    int m = atoi(field[1]);
                    int rr;
                    int base;

                    if (n >= 9 && (!Q_stricmp(field[2], "ql") || !Q_stricmp(field[2], "qc"))) {
                        rr = QR_RulesetFromName(field[2], -1);
                        base = 3;
                    } else {
                        rr = qr.live ? QR_RULESET_QC : QR_RULESET_QL;
                        base = 2;
                    }
                    if (m >= 0 && m < QR_MODES && rr >= 0) {
                        qrModeStat_t* st = &qr.mode[m][rr];

                        st->rating = atoi(field[base]);
                        st->peak = atoi(field[base + 1]);
                        st->wins = atoi(field[base + 2]);
                        st->losses = atoi(field[base + 3]);
                        st->streak = atoi(field[base + 4]);
                        st->matches = atoi(field[base + 5]);
                    }
                } else if (!strcmp(field[0], "G") && n >= 2) {
                    Q_strncpyz(qr.lastGuid, field[1], sizeof(qr.lastGuid));
                } else if (!strcmp(field[0], "L") && n >= 6) {
                    char clean[36];
                    int m = atoi(field[1]);
                    int rr;
                    int base;

                    if (n >= 7 && (!Q_stricmp(field[2], "ql") || !Q_stricmp(field[2], "qc"))) {
                        rr = QR_RulesetFromName(field[2], -1);
                        base = 3;
                    } else {
                        rr = qr.live ? QR_RULESET_QC : QR_RULESET_QL;
                        base = 2;
                    }
                    if (m >= 0 && m < QR_MODES && rr >= 0 && qr.numLadder < QR_MAX_LADDER) {
                        QR_Clean(field[base + 3], clean, sizeof(clean));
                        if (clean[0]) {
                            Q_strncpyz(qr.ladder[qr.numLadder].name, clean,
                                       sizeof(qr.ladder[qr.numLadder].name));
                            qr.ladder[qr.numLadder].mode = m;
                            qr.ladder[qr.numLadder].ruleset = rr;
                            qr.ladder[qr.numLadder].rating = atoi(field[base]);
                            qr.ladder[qr.numLadder].wins = atoi(field[base + 1]);
                            qr.ladder[qr.numLadder].losses = atoi(field[base + 2]);
                            qr.numLadder++;
                        }
                    }
                }
            }
            p = eol ? eol + 1 : NULL;
            if (!p) {
                break;
            }
        }
    }
    if (qr.selected < 0 || qr.selected >= QR_MODES) {
        qr.selected = 0;
    }
    for (i = 0; i < QR_MODES; i++) {
        for (r = 0; r < QR_RULESETS; r++) {
            qrModeStat_t* st = &qr.mode[i][r];

            if (st->rating < 800) {
                st->rating = 800;
            }
            if (st->rating > 3000) {
                st->rating = 3000;
            }
            if (st->peak < st->rating) {
                st->peak = st->rating;
            }
        }
    }
    qr.loaded = qtrue;
}

static int QR_CollectGuids(char guids[][80], int max) {
    char* p;
    int n = 0;
    int len;

    len = trap_MatchFile("index.txt", qrIndex, sizeof(qrIndex));
    if (len <= 0) {
        return 0;
    }
    p = qrIndex;
    while (*p && n < max) {
        char* eol = strchr(p, '\n');
        int l;

        if (eol) {
            *eol = '\0';
        }
        l = (int)strlen(p);
        while (l > 0 && (p[l - 1] == '\r' || p[l - 1] == ' ')) {
            p[--l] = '\0';
        }
        if (l > 0 && l < 80) {
            Q_strncpyz(guids[n++], p, 80);
        }
        p = eol ? eol + 1 : NULL;
        if (!p) {
            break;
        }
    }
    return n;
}

static void QR_MarkLast(void) {
    char guids[QR_MAX_GUIDS][80];
    int n = QR_CollectGuids(guids, QR_MAX_GUIDS);

    if (n > 0) {
        Q_strncpyz(qr.lastGuid, guids[n - 1], sizeof(qr.lastGuid));
    } else {
        Q_strncpyz(qr.lastGuid, "pending", sizeof(qr.lastGuid));
    }
    qr.dirty = qtrue;
    QR_Save();
}

static void QR_Update(void) {
    char guids[QR_MAX_GUIDS][80];
    char oldLast[64];
    int now = uiInfo.uiDC.realTime;
    int n;
    int i;
    int found = -1;
    int start;

    QR_Load();
    if (now < qr.lastCheck) {
        qr.lastCheck = 0;
    }
    if (qr.lastCheck && now - qr.lastCheck < 1500) {
        return;
    }
    qr.lastCheck = now;

    n = QR_CollectGuids(guids, QR_MAX_GUIDS);
    if (n <= 0) {
        return;
    }
    if (!qr.lastGuid[0]) {
        Q_strncpyz(qr.lastGuid, guids[n - 1], sizeof(qr.lastGuid));
        qr.dirty = qtrue;
        QR_Save();
        return;
    }
    if (!Q_stricmp(qr.lastGuid, "pending")) {
        QR_ProcessReport(guids[n - 1]);
        Q_strncpyz(qr.lastGuid, guids[n - 1], sizeof(qr.lastGuid));
        qr.dirty = qtrue;
        QR_Save();
        return;
    }
    for (i = 0; i < n; i++) {
        if (!Q_stricmp(qr.lastGuid, guids[i])) {
            found = i;
            break;
        }
    }
    Q_strncpyz(oldLast, qr.lastGuid, sizeof(oldLast));
    if (found < 0) {
        Q_strncpyz(qr.lastGuid, guids[n - 1], sizeof(qr.lastGuid));
        if (Q_stricmp(oldLast, qr.lastGuid)) {
            qr.dirty = qtrue;
        }
        if (qr.dirty) {
            QR_Save();
        }
        return;
    }
    start = found + 1;
    for (i = start; i < n; i++) {
        QR_ProcessReport(guids[i]);
    }
    Q_strncpyz(qr.lastGuid, guids[n - 1], sizeof(qr.lastGuid));
    if (Q_stricmp(oldLast, qr.lastGuid)) {
        qr.dirty = qtrue;
    }
    if (qr.dirty) {
        QR_Save();
    }
}

static int QR_BotSkill(int rating) {
    if (rating < 1200) {
        return 0;
    }
    if (rating < 1400) {
        return 1;
    }
    if (rating < 1600) {
        return 2;
    }
    if (rating < 1800) {
        return 3;
    }
    return 4;
}

static void QR_Launch(void) {
    const qrMode_t* mode;
    const char* ruleset;
    int rulesetIdx;
    int skill;

    QR_Load();
    QR_MarkLast();
    mode = &qrModes[qr.queueMode];
    rulesetIdx = QR_ModeRuleset(qr.queueMode);
    ruleset = QR_RulesetName(rulesetIdx);
    skill = QR_BotSkill(QR_ModeStat(qr.queueMode, rulesetIdx)->rating);
    trap_Cvar_Set("sv_serverType", "0");
    trap_Cvar_Set("sv_hostname", va("IRON VEIL :: Ranked %s", mode->name));
    trap_Cvar_Set("sv_maxclients", va("%d", mode->bots + 1));
    if (mode->gametype == GT_WIPEOUT) {
        trap_Cvar_Set("teamsize", "3");
    } else if (mode->gametype == GT_TEAM || mode->gametype == GT_CA || mode->gametype == GT_SLIPGATE) {
        trap_Cvar_Set("teamsize", "4");
    } else {
        trap_Cvar_Set("teamsize", "0");
    }
    trap_Cvar_Set("bot_minplayers", va("%d", mode->bots));
    trap_Cvar_Set("g_password", "");
    trap_Cvar_Set("sv_warmupreadypercentage", "0");
    trap_Cvar_Set("g_spskill", va("%d", skill));
    {
        qboolean champions = (qboolean)(rulesetIdx == QR_RULESET_QC);

        trap_Cvar_Set("g_champions", champions ? "1" : "0");
        trap_Cvar_Set("g_characterAbilities", champions ? "1" : "0");
    }
    trap_Cvar_Set("g_ranked", "1");
    trap_Cmd_ExecuteText(EXEC_APPEND, va("map %s %s %s\n", mode->map, mode->factory, ruleset));
    qr.state = QR_IDLE;
}

static void QR_UpdateQueue(void) {
    int now = uiInfo.uiDC.realTime;

    if (QR_CentralEnabled()) {
        return;
    }
    if (now < qr.queueStart) {
        qr.queueStart = now;
    }
    if (now < qr.foundAt) {
        qr.foundAt = now;
    }
    if (qr.state == QR_SEARCHING) {
        if (now - qr.queueStart >= 3000) {
            qr.state = QR_FOUND;
            qr.foundAt = now;
        }
    } else if (qr.state == QR_FOUND) {
        if (now - qr.foundAt >= 1200) {
            QR_Launch();
        }
    }
}

static int QR_BuildRows(qrRow_t* rows, int max) {
    int n = 0;
    int i;
    int j;
    int ruleset;
    const qrModeStat_t* st;
    char name[36];

    QR_Load();
    QR_PlayerName(name, sizeof(name));
    ruleset = QR_ModeRuleset(qr.selected);
    st = QR_ModeStat(qr.selected, ruleset);
    if (max > 0) {
        Q_strncpyz(rows[n].name, name, sizeof(rows[n].name));
        rows[n].rating = st->rating;
        rows[n].wins = st->wins;
        rows[n].losses = st->losses;
        rows[n].self = qtrue;
        n++;
    }
    for (i = 0; i < qr.numLadder && n < max; i++) {
        if (qr.ladder[i].mode != qr.selected || qr.ladder[i].ruleset != ruleset) {
            continue;
        }
        Q_strncpyz(rows[n].name, qr.ladder[i].name, sizeof(rows[n].name));
        rows[n].rating = qr.ladder[i].rating;
        rows[n].wins = qr.ladder[i].wins;
        rows[n].losses = qr.ladder[i].losses;
        rows[n].self = qfalse;
        n++;
    }
    for (i = 1; i < n; i++) {
        qrRow_t hold = rows[i];
        for (j = i; j > 0 && rows[j - 1].rating < hold.rating; j--) {
            rows[j] = rows[j - 1];
        }
        rows[j] = hold;
    }
    return n;
}

static void QR_DrawModeCard(int i, float x, float y, float w, float h) {
    const qrModeStat_t* st = QR_ModeStat(i, QR_ModeRuleset(i));
    int tier = QR_Tier(st->rating);
    qboolean sel = (qboolean)(qr.selected == i);
    qboolean over = SM_Over(QR_HIT_MODE, i);
    float hf = SM_Hover(QR_HIT_MODE, i);
    const float* color = QR_TierColor(tier);
    float badge = SM_Len(40.0f);
    float bx = x + SM_Len(10.0f);
    float by = y + (h - badge) * 0.5f;
    float tx = bx + badge + SM_Len(10.0f);
    float line = SM_LineHeight(18.0f, 1.25f);
    char value[16];
    char tierLabel[24];
    int fit;
    vec4_t cardFill;
    vec4_t borderColor;

    (void)over;
    if (sel) {
        QR_MixColor(cardFill, qrCardSelected, qrCardHover, 0.35f * hf);
    } else {
        QR_MixColor(cardFill, qrCard, qrCardHover, hf);
    }
    QR_MixColor(borderColor, smBorder, qrGold, sel ? 1.0f : 0.55f * hf);
    if (!sel && hf > 0.01f) {
        vec4_t glow = {qrGold[0], qrGold[1], qrGold[2], 0.10f * hf};

        SM_Round(x - SM_Len(2.0f), y - SM_Len(2.0f), w + SM_Len(4.0f), h + SM_Len(4.0f), SM_RADIUS_MD, glow, NULL);
    }
    SM_Round(x, y, w, h, SM_RADIUS_MD, cardFill, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), borderColor, NULL);
    if (sel) {
        SM_Fill(x, y, SM_Len(2.0f), h, qrGold, NULL);
    } else if (hf > 0.01f) {
        vec4_t bar = {qrGold[0], qrGold[1], qrGold[2], 0.55f * hf};

        SM_Fill(x, y, SM_Len(2.0f), h, bar, NULL);
    }
    SM_Round(bx, by, badge, badge, SM_RADIUS_SM, color, NULL);
    SM_Centered(bx + badge * 0.5f, SM_Baseline(FONT_DEFAULT, 15.0f, by, badge), 15.0f, qrBlack,
                qrModes[i].shortName, qtrue);

    SM_Text(tx, SM_Baseline(FONT_DEFAULT, 18.0f, y + SM_Len(9.0f), line), FONT_DEFAULT, 18.0f, qrText,
            qrModes[i].name, -1, qfalse);
    SM_Text(tx, SM_Baseline(FONT_SANS, 12.0f, y + SM_Len(32.0f), SM_LineHeight(12.0f, 1.4f)), FONT_SANS, 12.0f,
            qrMuted, qrModes[i].sub, -1, qfalse);

    Com_sprintf(value, sizeof(value), "%d", st->rating);
    fit = SM_Fit(FONT_DEFAULT, 20.0f, value, w - (tx - x) - SM_Len(10.0f));
    SM_Text(x + w - SM_Len(10.0f) - SM_Advance(FONT_DEFAULT, 20.0f, value, fit),
            SM_Baseline(FONT_DEFAULT, 20.0f, y + SM_Len(8.0f), line), FONT_DEFAULT, 20.0f, sel ? qrGold : qrText,
            value, fit, qfalse);

    QR_TierLabel(st->rating, tierLabel, sizeof(tierLabel));
    fit = SM_Fit(FONT_SANS, 11.0f, tierLabel, w - (tx - x) - SM_Len(10.0f));
    SM_Text(x + w - SM_Len(10.0f) - SM_Advance(FONT_SANS, 11.0f, tierLabel, fit),
            SM_Baseline(FONT_SANS, 11.0f, y + SM_Len(31.0f), SM_LineHeight(11.0f, 1.4f)), FONT_SANS, 11.0f, color,
            tierLabel, fit, qfalse);

    SM_Hit(x, y, w, h, QR_HIT_MODE, i, NULL);
}

static void QR_DrawHero(float x, float y, float w) {
    const qrMode_t* mode = &qrModes[qr.selected];
    const qrModeStat_t* st = QR_ModeStat(qr.selected, QR_ModeRuleset(qr.selected));
    int tier = QR_Tier(st->rating);
    int floor = QR_TierFloor(tier);
    int next = QR_TierNext(tier);
    float h = SM_Len(305.0f);
    float pad = SM_Len(14.0f);
    float inner = w - 2.0f * pad;
    float line;
    float frac;
    float ratingW;
    char label[32];
    char value[32];
    int starts[8];
    int lens[8];
    int lines;
    int i;

    SM_Round(x, y, w, h, SM_RADIUS_MD, qrCard, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 11.0f, y + pad, SM_LineHeight(11.0f, 1.2f)), FONT_SANS, 11.0f, qrGold,
            "SELECTED MODE", -1, qtrue);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 30.0f, y + pad + SM_Len(16.0f), SM_LineHeight(30.0f, 1.15f)),
            FONT_DEFAULT, 30.0f, qrText, mode->name, -1, qfalse);
    SM_SetSpacing(0);

    line = SM_LineHeight(14.0f, 1.45f);
    lines = SM_Wrap(FONT_SANS, 14.0f, mode->desc, inner, starts, lens);
    if (lines > 3) {
        lines = 3;
    }
    for (i = 0; i < lines; i++) {
        SM_Text(x + pad, SM_Baseline(FONT_SANS, 14.0f, y + pad + SM_Len(58.0f) + i * line, line), FONT_SANS, 14.0f,
                qrMuted, mode->desc + starts[i], lens[i], qfalse);
    }

    SM_Fill(x + pad, y + pad + SM_Len(122.0f), inner, 1.0f / smScale, qrSubtle, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 10.0f, y + pad + SM_Len(132.0f), SM_LineHeight(10.0f, 1.2f)),
            FONT_SANS, 10.0f, qrMuted, "YOUR RANK", -1, qtrue);

    QR_TierLabel(st->rating, label, sizeof(label));
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 24.0f, y + pad + SM_Len(146.0f), SM_LineHeight(24.0f, 1.2f)),
            FONT_DEFAULT, 24.0f, QR_TierColor(tier), label, -1, qfalse);

    Com_sprintf(value, sizeof(value), "%d", st->rating);
    ratingW = SM_Advance(FONT_DEFAULT, 46.0f, value, -1);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 46.0f, y + pad + SM_Len(174.0f), SM_LineHeight(46.0f, 1.0f)),
            FONT_DEFAULT, 46.0f, qrText, value, -1, qtrue);
    Com_sprintf(value, sizeof(value), "PEAK %d", st->peak);
    SM_Text(x + pad + ratingW + SM_Len(14.0f),
            SM_Baseline(FONT_SANS, 11.0f, y + pad + SM_Len(202.0f), SM_LineHeight(11.0f, 1.2f)), FONT_SANS, 11.0f,
            qrMuted, value, -1, qfalse);

    frac = next > floor ? (float)(st->rating - floor) / (float)(next - floor) : 1.0f;
    if (frac < 0) {
        frac = 0;
    }
    if (frac > 1) {
        frac = 1;
    }
    SM_Pill(x + pad, y + pad + SM_Len(214.0f), inner, SM_Len(6.0f), qrPage, NULL);
    if (frac > 0) {
        SM_Pill(x + pad, y + pad + SM_Len(214.0f), inner * frac, SM_Len(6.0f), QR_TierColor(tier), NULL);
        if (frac > 0.06f) {
            float barW = inner * frac;
            float phase = SM_AnimTime() * 0.45f;
            float glintW = SM_Len(28.0f);
            smRect_t barClip = SM_R(x + pad, y + pad + SM_Len(214.0f), barW, SM_Len(6.0f));
            vec4_t glint = {1.0f, 1.0f, 1.0f, 0.30f};
            float gx;

            phase = phase - (float)(int)phase;
            gx = x + pad - glintW + (barW + glintW) * phase;
            SM_Fill(gx, y + pad + SM_Len(214.0f), glintW, SM_Len(6.0f), glint, &barClip);
        }
    }
    Com_sprintf(value, sizeof(value), "%d / %d to %s", st->rating, next, QR_TierName(QR_Tier(next)));
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 10.0f, y + pad + SM_Len(224.0f), SM_LineHeight(10.0f, 1.2f)),
            FONT_SANS, 10.0f, qrMuted, value, -1, qfalse);

    /* Right hand stat block. */
    {
        float sx = x + w - pad - SM_Len(150.0f);
        float sy = y + pad + SM_Len(134.0f);
        static const char* const names[4] = {"WINS", "LOSSES", "STREAK", "MATCHES"};
        int vals[4];

        vals[0] = st->wins;
        vals[1] = st->losses;
        vals[2] = st->streak;
        vals[3] = st->matches;
        for (i = 0; i < 4; i++) {
            float cx = sx + (i % 2) * SM_Len(78.0f);
            float cy = sy + (i / 2) * SM_Len(42.0f);

            Com_sprintf(value, sizeof(value), "%d", vals[i]);
            SM_Text(cx, SM_Baseline(FONT_DEFAULT, 18.0f, cy, SM_LineHeight(18.0f, 1.2f)), FONT_DEFAULT, 18.0f,
                    i == 2 && vals[i] < 0 ? qrRed : qrText, value, -1, qtrue);
            SM_Text(cx, SM_Baseline(FONT_SANS, 9.5f, cy + SM_Len(18.0f), SM_LineHeight(9.5f, 1.2f)), FONT_SANS,
                    9.5f, qrMuted, names[i], -1, qtrue);
        }
    }

    /* Find match button. */
    {
        float bw = SM_Len(178.0f);
        float bh = SM_Len(40.0f);
        float bx = x + pad;
        float by = y + h - pad - bh;
        qboolean over = SM_Over(QR_HIT_FIND, 0);
        float findHf = SM_Hover(QR_HIT_FIND, 0);
        vec4_t findFill;

        (void)over;
        if (findHf > 0.01f) {
            vec4_t glow = {qrGold[0], qrGold[1], qrGold[2], 0.30f * findHf};

            SM_Round(bx - SM_Len(3.0f), by - SM_Len(3.0f), bw + SM_Len(6.0f), bh + SM_Len(6.0f), SM_RADIUS_SM,
                     glow, NULL);
        }
        QR_MixColor(findFill, qrGold, qrText, findHf);
        SM_Round(bx, by, bw, bh, SM_RADIUS_SM, findFill, NULL);
        SM_Centered(bx + bw * 0.5f, SM_Baseline(FONT_DEFAULT, 17.0f, by, bh), 17.0f, qrOnGold, "QUEUE MATCH", qtrue);
        SM_Hit(bx, by, bw, bh, QR_HIT_FIND, 0, NULL);
    }

    /* Champions toggle. */
    {
        float sw = SM_Len(34.0f);
        float sh = SM_Len(20.0f);
        float sx = x + w - pad - sw;
        float sy = y + h - pad - sh - SM_Len(6.0f);
        qboolean liveOver = SM_Over(QR_HIT_LIVE, 0);
        float liveHf = SM_Hover(QR_HIT_LIVE, 0);
        vec4_t liveText;
        const char* liveLabel = "LIVE CHAMPIONS";
        float liveLabelX = sx - SM_Len(8.0f) - SM_Advance(FONT_SANS, 12.0f, liveLabel, -1);

        if (liveHf > 0.01f) {
            vec4_t glow = {qrGold[0], qrGold[1], qrGold[2], 0.20f * liveHf};

            SM_Round(sx - SM_Len(3.0f), sy - SM_Len(3.0f), sw + SM_Len(6.0f), sh + SM_Len(6.0f), SM_RADIUS_SM,
                     glow, NULL);
        }
        SM_Switch(sx, sy, qr.live, liveOver);
        if (qr.live) {
            QR_MixColor(liveText, qrGold, qrText, liveHf * 0.5f);
        } else {
            QR_MixColor(liveText, qrMuted, qrGold, liveHf);
        }
        SM_Text(liveLabelX, SM_Baseline(FONT_SANS, 12.0f, sy, sh), FONT_SANS, 12.0f, liveText,
                liveLabel, -1, qtrue);
        SM_Hit(sx - SM_Len(130.0f), sy - SM_Len(4.0f), SM_Len(138.0f), sh + SM_Len(8.0f), QR_HIT_LIVE, 0, NULL);
        SM_Text(x + w - pad - SM_Len(160.0f), SM_Baseline(FONT_SANS, 9.5f, sy + SM_Len(22.0f), SM_LineHeight(9.5f, 1.2f)),
                FONT_SANS, 9.5f, qrSubtle, "QC ruleset: abilities + passives", -1, qfalse);
    }
}

static void QR_DrawLadder(float x, float y, float w, float h) {
    qrRow_t rows[QR_MAX_LADDER + 1];
    int count;
    int maxRows;
    int selfRank = 0;
    int i;
    float pad = SM_Len(12.0f);
    float header = SM_Len(28.0f);
    float rowH = SM_Len(28.0f);
    float footer = SM_Len(30.0f);
    float top;
    char label[64];
    char clean[36];

    SM_Round(x, y, w, h, SM_RADIUS_MD, qrCard, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 15.0f, y + SM_Len(8.0f), header), FONT_DEFAULT, 15.0f, smText,
            "Ladder", -1, qtrue);
    SM_Text(x + pad + SM_Advance(FONT_DEFAULT, 15.0f, "LADDER", -1) + SM_Len(12.0f),
            SM_Baseline(FONT_SANS, 12.0f, y + SM_Len(10.0f), header), FONT_SANS, 12.0f, qrMuted,
            qrModes[qr.selected].name, -1, qfalse);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 10.0f, "LOCAL", -1), SM_Baseline(FONT_SANS, 10.0f, y + SM_Len(11.0f), header),
            FONT_SANS, 10.0f, qrSubtle, "LOCAL", -1, qtrue);
    SM_Fill(x + pad, y + header, w - 2.0f * pad, 1.0f / smScale, qrSubtle, NULL);

    count = QR_BuildRows(rows, QR_MAX_LADDER + 1);
    for (i = 0; i < count; i++) {
        if (rows[i].self) {
            selfRank = i + 1;
            break;
        }
    }
    maxRows = (int)((h - header - footer - pad) / rowH);
    if (maxRows < 1) {
        maxRows = 1;
    }
    top = y + header + SM_Len(4.0f);
    for (i = 0; i < count && i < maxRows; i++) {
        const qrRow_t* row = &rows[i];
        int tier = QR_Tier(row->rating);
        float ry = top + i * rowH;
        int fit;

        if (row->self) {
            SM_Fill(x + pad * 0.5f, ry, w - pad, rowH, qrCardSelected, NULL);
            SM_Fill(x, ry, SM_Len(3.0f), rowH, qrGold, NULL);
        }
        Com_sprintf(label, sizeof(label), "%d", i + 1);
        SM_Text(x + pad, SM_Baseline(FONT_SANS, 12.0f, ry, rowH), FONT_SANS, 12.0f, row->self ? qrGold : qrSubtle,
                label, -1, qtrue);
        QR_Clean(row->name, clean, sizeof(clean));
        fit = SM_Fit(FONT_SANS, 13.0f, clean, w - pad * 2.0f - SM_Len(74.0f));
        SM_Text(x + pad + SM_Len(24.0f), SM_Baseline(FONT_SANS, 13.0f, ry, rowH), FONT_SANS, 13.0f,
                row->self ? qrGold : qrText, clean, fit, row->self);
        Com_sprintf(label, sizeof(label), "%d", row->rating);
        SM_Text(x + w - pad - SM_Advance(FONT_SANS, 12.0f, label, -1), SM_Baseline(FONT_SANS, 12.0f, ry, rowH),
                FONT_SANS, 12.0f, QR_TierColor(tier), label, -1, qtrue);
    }
    if (count <= 1) {
        SM_Text(x + pad, SM_Baseline(FONT_SANS, 12.0f, top + rowH + SM_Len(10.0f), SM_LineHeight(12.0f, 1.5f)),
                FONT_SANS, 12.0f, qrMuted, "Play a ranked match to", -1, qfalse);
        SM_Text(x + pad, SM_Baseline(FONT_SANS, 12.0f, top + rowH + SM_Len(28.0f), SM_LineHeight(12.0f, 1.5f)),
                FONT_SANS, 12.0f, qrMuted, "populate your ladder.", -1, qfalse);
    }
    if (selfRank > maxRows) {
        Com_sprintf(label, sizeof(label), "You are #%d of %d", selfRank, count);
        SM_Text(x + pad, y + h - footer, FONT_SANS, 10.0f, qrGold, label, -1, qfalse);
    }
    SM_Text(x + pad, y + h - SM_Len(18.0f), FONT_SANS, 9.0f, qrSubtle,
            "Estimated from ranked match reports on this PC.", -1, qfalse);
}

static void QR_DrawSeason(float x, float y, float w, float h) {
    const qrModeStat_t* st = QR_ModeStat(qr.selected, QR_ModeRuleset(qr.selected));
    float pad = SM_Len(12.0f);
    float header = SM_Len(28.0f);
    float rowH = SM_Len(24.0f);
    char value[64];
    int i;

    SM_Round(x, y, w, h, SM_RADIUS_MD, qrCard, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 14.0f, y + SM_Len(6.0f), header), FONT_DEFAULT, 14.0f, smText,
            "Season 01 // Iron Veil", -1, qtrue);
    SM_Fill(x + pad, y + header, w - 2.0f * pad, 1.0f / smScale, qrSubtle, NULL);
    SM_Text(x + pad, y + header + SM_Len(10.0f), FONT_SANS, 10.0f, qrMuted, "SKILL TIERS", -1, qtrue);

    for (i = 0; i < 6; i++) {
        float ry = y + header + SM_Len(30.0f) + i * rowH;

        SM_Circle(x + pad + SM_Len(4.0f), ry + SM_Len(7.0f), SM_Len(3.0f), QR_TierColor(i), NULL);
        SM_Text(x + pad + SM_Len(15.0f), SM_Baseline(FONT_SANS, 11.0f, ry, rowH), FONT_SANS, 11.0f,
                i == QR_Tier(st->rating) ? qrGold : qrMuted, QR_TierName(i), -1, i == QR_Tier(st->rating));
        Com_sprintf(value, sizeof(value), "%d+", QR_TierFloor(i));
        SM_Text(x + w - pad - SM_Advance(FONT_SANS, 10.0f, value, -1), SM_Baseline(FONT_SANS, 10.0f, ry, rowH),
                FONT_SANS, 10.0f, qrSubtle, value, -1, qfalse);
    }

    if (h > SM_Len(260.0f)) {
        SM_Fill(x + pad, y + h - SM_Len(54.0f), w - 2.0f * pad, 1.0f / smScale, qrSubtle, NULL);
        SM_Text(x + pad, y + h - SM_Len(44.0f), FONT_SANS, 10.0f, qrMuted, "YOUR PLACEMENT", -1, qtrue);
        QR_TierLabel(st->rating, value, sizeof(value));
        SM_Text(x + pad, y + h - SM_Len(27.0f), FONT_SANS, 13.0f, QR_TierColor(QR_Tier(st->rating)), value, -1,
                qtrue);
    }
}

static void QR_DrawPartyPanel(float x, float y, float w, float h) {
    const qrModeStat_t* st = QR_ModeStat(qr.selected, QR_ModeRuleset(qr.selected));
    float pad = SM_Len(12.0f);
    float header = SM_Len(28.0f);
    float rowH = SM_Len(44.0f);
    float rowGap = SM_Len(5.0f);
    float rowY;
    float face;
    qboolean ready;
    char name[MAX_CVAR_VALUE_STRING];
    const char* display;
    char rank[64];
    char value[128];
    int i;

    SM_Round(x, y, w, h, SM_RADIUS_MD, qrCard, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 14.0f, y + SM_Len(6.0f), header), FONT_DEFAULT, 14.0f, smText,
            "Your Squad", -1, qtrue);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 10.0f, "1 / 4", -1),
            SM_Baseline(FONT_SANS, 10.0f, y + SM_Len(8.0f), header), FONT_SANS, 10.0f, qrMuted, "1 / 4", -1, qtrue);
    SM_Fill(x + pad, y + header, w - 2.0f * pad, 1.0f / smScale, qrSubtle, NULL);

    rowY = y + header + SM_Len(4.0f);
    SM_Fill(x + pad, rowY, w - 2.0f * pad, rowH, qrCardSelected, NULL);
    SM_Fill(x + pad, rowY, SM_Len(3.0f), rowH, qrGold, NULL);
    face = rowH - SM_Len(12.0f);
    if (UI_Home_Face()) {
        SM_Pic(x + pad + SM_Len(7.0f), rowY + SM_Len(6.0f), face, face, UI_Home_Face(), NULL);
    }
    trap_Cvar_VariableStringBuffer("name", name, sizeof(name));
    display = name[0] ? name : "Player";
    ready = UI_Home_PartyReady();
    QR_TierLabel(st->rating, rank, sizeof(rank));
    Com_sprintf(value, sizeof(value), "%s  %d", rank, st->rating);
    SM_Text(x + pad + face + SM_Len(14.0f), SM_Baseline(FONT_SANS, 14.0f, rowY + SM_Len(6.0f), SM_Len(22.0f)),
            FONT_SANS, 14.0f, qrText, display, SM_Fit(FONT_SANS, 14.0f, display, w - face - SM_Len(150.0f)), qtrue);
    SM_Text(x + pad + face + SM_Len(14.0f), SM_Baseline(FONT_SANS, 10.0f, rowY + SM_Len(25.0f), SM_Len(16.0f)),
            FONT_SANS, 10.0f, qrMuted, "Party leader", -1, qfalse);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 10.0f, value, -1),
            SM_Baseline(FONT_SANS, 10.0f, rowY + SM_Len(25.0f), SM_Len(16.0f)), FONT_SANS, 10.0f, qrGold, value, -1,
            qtrue);
    SM_Text(x + w - pad - SM_Len(56.0f), SM_Baseline(FONT_SANS, 9.0f, rowY + SM_Len(6.0f), SM_Len(16.0f)),
            FONT_SANS, 9.0f, ready ? qrGreen : qrMuted, ready ? "READY" : "NOT READY", -1, qtrue);

    rowY += rowH + rowGap;
    for (i = 0; i < 3; i++) {
        if (rowY + rowH > y + h - SM_Len(74.0f)) {
            break;
        }
        SM_Fill(x + pad, rowY, w - 2.0f * pad, 1.0f / smScale, qrSubtle, NULL);
        SM_Fill(x + pad, rowY + rowH, w - 2.0f * pad, 1.0f / smScale, qrSubtle, NULL);
        SM_Fill(x + pad, rowY, 1.0f / smScale, rowH, qrSubtle, NULL);
        SM_Fill(x + w - pad, rowY, 1.0f / smScale, rowH, qrSubtle, NULL);
        SM_Centered(x + w * 0.5f, SM_Baseline(FONT_SANS, 11.0f, rowY, rowH), 11.0f, qrMuted, "+ INVITE FRIEND",
                    qtrue);
        SM_Hit(x + pad, rowY, w - 2.0f * pad, rowH, QR_HIT_INVITE, 0, NULL);
        rowY += rowH + rowGap;
    }

    SM_Text(x + pad, y + h - SM_Len(50.0f), FONT_SANS, 10.0f, qrSubtle,
            "Invite friends through Steam. Party matchmaking is local in this build.", -1, qfalse);
    Com_sprintf(value, sizeof(value), "MAP POOL  %s", qrModes[qr.selected].map);
    SM_Text(x + pad, y + h - SM_Len(30.0f), FONT_SANS, 10.0f, qrMuted, value, -1, qtrue);
}

static void QR_DrawQueue(float left, float top, float w, float h) {
    const qrModeStat_t* st = QR_ModeStat(qr.queueMode, QR_ModeRuleset(qr.queueMode));
    float cw = SM_Len(460.0f);
    float ch = SM_Len(252.0f);
    float cx = left + (w - cw) * 0.5f;
    float cy = top + (h - ch) * 0.5f;
    float spin = SM_Len(9.0f);
    float now = uiInfo.uiDC.realTime / 1000.0f;
    float elapsed;
    char value[256];
    char cstatus[128];
    char cticket[160];
    const char* title;
    const char* cancelLabel;
    qboolean central;
    qboolean matched = qfalse;
    qboolean failed = qfalse;
    int i;

    central = QR_CentralEnabled();
    cstatus[0] = '\0';
    cticket[0] = '\0';
    if (central) {
        trap_Cvar_VariableStringBuffer("cl_centralStatus", cstatus, sizeof(cstatus));
        trap_Cvar_VariableStringBuffer("cl_centralTicket", cticket, sizeof(cticket));
        matched = (qboolean)(!Q_strncmp(cstatus, "matched", 7) || !Q_strncmp(cstatus, "connecting", 10));
        failed = (qboolean)(!Q_strncmp(cstatus, "error", 5) || !Q_strncmp(cstatus, "timeout", 7) ||
                            !Q_strncmp(cstatus, "cancelled", 9) || !Q_strncmp(cstatus, "left", 4) ||
                            !Q_strncmp(cstatus, "idle", 4));
    }
    title = (qr.state == QR_FOUND || matched) ? "MATCH FOUND" : "SEARCHING FOR MATCH";
    if (central && !matched && failed) {
        title = "QUEUE STATUS";
    }
    cancelLabel = (central && failed) ? "CLOSE" : "CANCEL SEARCH";

    SM_Fill(left, top, w, h, qrDim, NULL);
    SM_Round(cx, cy, cw, ch, SM_RADIUS_LG, qrCard, NULL);
    SM_Round(cx, cy, cw, SM_Len(4.0f), 2.0f, qrGold, NULL);

    for (i = 0; i < 8; i++) {
        float a = now * 5.0f + i * 0.785398f;
        float d = SM_Len(22.0f);
        const float* color = (i % 8) == ((int)(now * 8.0f) % 8) ? qrGold : qrSubtle;

        SM_Circle(cx + cw * 0.5f + cosf(a) * d, cy + SM_Len(54.0f) + sinf(a) * d, spin * 0.35f, color, NULL);
    }
    SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_DEFAULT, 20.0f, cy + SM_Len(82.0f), SM_LineHeight(20.0f, 1.2f)),
                20.0f, qrText, title, qtrue);
    SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_SANS, 13.0f, cy + SM_Len(110.0f), SM_LineHeight(13.0f, 1.3f)),
                13.0f, qrMuted, qrModes[qr.queueMode].name, qfalse);

    if (central) {
        Com_sprintf(value, sizeof(value), "%s", cstatus[0] ? cstatus : "contacting central server...");
        SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_SANS, 11.0f, cy + SM_Len(132.0f), SM_LineHeight(11.0f, 1.3f)),
                    11.0f, failed ? qrRed : qrMuted, value, qfalse);
        if (cticket[0]) {
            Com_sprintf(value, sizeof(value), "Ticket %s", cticket);
        } else {
            Q_strncpyz(value, "Central matchmaking", sizeof(value));
        }
        SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_SANS, 10.0f, cy + SM_Len(150.0f), SM_LineHeight(10.0f, 1.3f)),
                    10.0f, qrSubtle, value, qfalse);
    } else {
        elapsed = (uiInfo.uiDC.realTime - qr.queueStart) / 1000.0f;
        if (elapsed < 0) {
            elapsed = 0;
        }
        Com_sprintf(value, sizeof(value), "Skill range %d - %d   |   %.1fs", st->rating - 100, st->rating + 100,
                    elapsed);
        SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_SANS, 11.0f, cy + SM_Len(132.0f), SM_LineHeight(11.0f, 1.3f)),
                    11.0f, qrSubtle, value, qfalse);
        SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_SANS, 10.0f, cy + SM_Len(150.0f), SM_LineHeight(10.0f, 1.3f)),
                    10.0f, qrSubtle, "Skill-matched local arena", qfalse);
    }

    if (qr.state == QR_FOUND || matched) {
        SM_Centered(cx + cw * 0.5f, SM_Baseline(FONT_SANS, 12.0f, cy + SM_Len(174.0f), SM_LineHeight(12.0f, 1.3f)),
                    12.0f, qrGreen, "Match ready. Deploying to the arena...", qfalse);
    } else {
        float bw = SM_Len(150.0f);
        float bh = SM_Len(34.0f);
        float bx = cx + (cw - bw) * 0.5f;
        float by = cy + ch - SM_Len(48.0f);
        qboolean over = SM_Over(QR_HIT_CANCEL, 0);

        SM_Round(bx, by, bw, bh, SM_RADIUS_SM, over ? qrRed : qrCardHover, NULL);
        SM_Centered(bx + bw * 0.5f, SM_Baseline(FONT_SANS, 13.0f, by, bh), 13.0f, over ? qrText : qrMuted,
                    cancelLabel, qtrue);
        SM_Hit(bx, by, bw, bh, QR_HIT_CANCEL, 0, NULL);
    }
}

static void QR_DrawResult(float left, float top, float width) {
    float w = SM_Len(280.0f);
    float h = SM_Len(88.0f);
    float x = left + width - w - SM_Len(10.0f);
    float y = top + SM_Len(10.0f);
    const float* color;
    char value[64];

    if (qr.resultTime > uiInfo.uiDC.realTime) {
        qr.resultTime = uiInfo.uiDC.realTime;
    }
    if (qr.resultMode < 0 || uiInfo.uiDC.realTime - qr.resultTime > 60000) {
        return;
    }
    if (qr.state != QR_IDLE) {
        return;
    }
    color = qr.resultDelta >= 0 ? qrGreen : qrRed;
    SM_Round(x, y, w, h, SM_RADIUS_MD, qrCard, NULL);
    SM_Fill(x, y, SM_Len(4.0f), h, color, NULL);
    Com_sprintf(value, sizeof(value), "%+d", qr.resultDelta);
    if (!qr.resultDelta) {
        Q_strncpyz(value, "0", sizeof(value));
    }
    SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_DEFAULT, 28.0f, y + SM_Len(10.0f), SM_LineHeight(28.0f, 1.1f)),
            FONT_DEFAULT, 28.0f, color, value, -1, qtrue);
    Com_sprintf(value, sizeof(value), "%s  %d  ->  %d", qrModes[qr.resultMode].name, qr.resultOld, qr.resultNew);
    SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_SANS, 11.0f, y + SM_Len(47.0f), SM_LineHeight(11.0f, 1.3f)),
            FONT_SANS, 11.0f, qrMuted, value, -1, qfalse);
    SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_SANS, 10.0f, y + SM_Len(63.0f), SM_LineHeight(10.0f, 1.3f)),
            FONT_SANS, 10.0f, qrSubtle, "RATING UPDATED", -1, qtrue);
    SM_WebButton(x + w - SM_Len(28.0f), y + SM_Len(6.0f), SM_Len(22.0f), "x", qfalse,
                 SM_Over(QR_HIT_RESULT_CLOSE, 0), NULL);
    SM_Hit(x + w - SM_Len(30.0f), y + SM_Len(4.0f), SM_Len(26.0f), SM_Len(26.0f), QR_HIT_RESULT_CLOSE, 0, NULL);
}

void UI_Ranked_Open(void) {
    menuDef_t* menu;
    itemDef_t* item;

    QR_Load();
    qr.state = QR_IDLE;
    qr.lastCheck = 0;
    QR_Update();
    menu = Menus_FindByName("ranked");
    item = menu ? Menu_FindItemByName(menu, "ranked") : NULL;
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Ranked_Paint(void) {
    float left;
    float top;
    float bottom;
    float width;
    float pad = SM_Len(8.0f);
    float gap = SM_Len(8.0f);
    float avail;
    float railW;
    float centerW;
    float ladderW;
    float x;
    float y;
    float cardH;
    int i;

    SM_BeginFrame();
    QR_Load();
    QR_Update();
    QR_UpdateQueue();

    UI_Home_Backdrop();
    UI_Home_PageTop(HM_NAV_RANKED);
    top = UI_Home_Header(HM_NAV_H, NULL, "Ranked");
    bottom = UI_Home_FrameBottom();
    left = UI_Home_Left();
    width = HM_CONTAINER_W;

    avail = width - 2.0f * pad - 2.0f * gap;
    railW = avail * 0.27f;
    centerW = avail * 0.40f;
    ladderW = avail * 0.33f;
    x = left + pad;
    y = top + pad;
    cardH = SM_Len(68.0f);

    for (i = 0; i < QR_MODES; i++) {
        QR_DrawModeCard(i, x, y + i * (cardH + gap), railW, cardH);
    }
    {
        float seasonY = y + QR_MODES * (cardH + gap);
        float seasonH = bottom - seasonY - pad;
        if (seasonH > SM_Len(200.0f)) {
            QR_DrawSeason(x, seasonY, railW, seasonH);
        }
    }
    QR_DrawHero(x + railW + gap, y, centerW);
    QR_DrawLadder(x + railW + gap + centerW + gap, y, ladderW, bottom - y - pad);

    {
        float noteY = y + SM_Len(305.0f) + gap;
        float noteH = bottom - noteY - pad;
        if (noteH > SM_Len(60.0f)) {
            if (noteH > SM_Len(300.0f)) {
                noteH = SM_Len(300.0f);
            }
            QR_DrawPartyPanel(x + railW + gap, noteY, centerW, noteH);
        }
        if (noteY + SM_Len(300.0f) + SM_Len(26.0f) < bottom) {
            SM_Text(x + railW + gap + SM_Len(2.0f), bottom - SM_Len(18.0f), FONT_SANS, 9.5f, qrSubtle,
                    "Ratings are stored per mode and ruleset (QL/QC). Champions toggle applies to the next match.",
                    -1, qfalse);
        }
    }

    QR_DrawResult(left, top, width);
    if (qr.state != QR_IDLE) {
        QR_DrawQueue(left, top, width, bottom - top);
    }
    UI_Home_Banner();
    SM_EndFrame();
}

qboolean UI_Ranked_HandleKey(int key) {
    const smHit_t* hit;

    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    if (key == K_ESCAPE) {
        if (qr.state != QR_IDLE) {
            if (QR_CentralEnabled()) {
                trap_Cmd_ExecuteText(EXEC_APPEND, "central_cancel\n");
            }
            qr.state = QR_IDLE;
            return qtrue;
        }
        return qfalse;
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
        case QR_HIT_MODE:
            if (hit->index >= 0 && hit->index < QR_MODES) {
                qr.selected = hit->index;
                qr.dirty = qtrue;
                QR_Save();
            }
            break;
        case QR_HIT_FIND:
            if (qr.state == QR_IDLE) {
                qr.queueMode = qr.selected;
                qr.queueStart = uiInfo.uiDC.realTime;
                qr.state = QR_SEARCHING;
                if (QR_CentralEnabled()) {
                    trap_Cmd_ExecuteText(EXEC_APPEND, va("central_queue %s %s\n", qrModes[qr.selected].factory,
                                                         QR_RulesetName(QR_ModeRuleset(qr.selected))));
                }
            }
            break;
        case QR_HIT_LIVE:
            qr.live = qr.live ? qfalse : qtrue;
            qr.dirty = qtrue;
            QR_Save();
            break;
        case QR_HIT_INVITE:
            trap_Sys_OpenURL("steam://friends/");
            break;
        case QR_HIT_CANCEL:
            if (QR_CentralEnabled()) {
                trap_Cmd_ExecuteText(EXEC_APPEND, "central_cancel\n");
            }
            qr.state = QR_IDLE;
            break;
        case QR_HIT_RESULT_CLOSE:
            qr.resultMode = -1;
            break;
        default:
            break;
    }
    return qtrue;
}

const char* UI_Ranked_PlayerTier(void) {
    static char label[32];
    int i, r;
    int best = 0;

    QR_Load();
    QR_Update();
    for (i = 0; i < QR_MODES; i++) {
        for (r = 0; r < QR_RULESETS; r++) {
            if (qr.mode[i][r].rating > best) {
                best = qr.mode[i][r].rating;
            }
        }
    }
    QR_TierLabel(best, label, sizeof(label));
    return label;
}

int UI_Ranked_PlayerRating(void) {
    int i, r;
    int best = 0;

    QR_Load();
    QR_Update();
    for (i = 0; i < QR_MODES; i++) {
        for (r = 0; r < QR_RULESETS; r++) {
            if (qr.mode[i][r].rating > best) {
                best = qr.mode[i][r].rating;
            }
        }
    }
    return best;
}
