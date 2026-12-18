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

typedef enum {
    IG_HIT_RESUME = SM_HIT_SHARED + 240,
    IG_HIT_OPERATOR,
    IG_HIT_SETTINGS,
    IG_HIT_LEAVE,
    IG_HIT_MAINMENU,
    IG_HIT_ADDBOT,
    IG_HIT_CALLVOTE,
    IG_HIT_JOINMATCH,
    IG_HIT_RED,
    IG_HIT_BLUE,
    IG_HIT_SPECTATE,
    IG_HIT_ADMIN,
    IG_HIT_PLAYER = SM_HIT_SHARED + 260,
    IG_HIT_FRIEND,
    IG_HIT_CTX,
    IG_HIT_CTX_BACK
} igHit_t;

static const vec4_t igDim = {0.006f, 0.008f, 0.012f, 0.72f};
static const vec4_t igPanel = {0.022f, 0.030f, 0.042f, 0.58f};
static const vec4_t igPanelDeep = {0.018f, 0.025f, 0.036f, 0.54f};
static const vec4_t igRaised = {0.036f, 0.048f, 0.064f, 0.62f};
static const vec4_t igRaisedHover = {0.072f, 0.092f, 0.122f, 0.78f};
static const vec4_t igText = {0.945f, 0.96f, 0.98f, 1.0f};
static const vec4_t igMuted = {0.55f, 0.61f, 0.69f, 1.0f};
static const vec4_t igSubtle = {0.31f, 0.37f, 0.45f, 1.0f};
static const vec4_t igCyan = {0.486f, 0.745f, 1.0f, 1.0f};
static const vec4_t igMagenta = {0.486f, 0.745f, 1.0f, 1.0f};
static const vec4_t igOnCyan = {0.030f, 0.050f, 0.080f, 1.0f};
static const vec4_t igBlack = {0.0f, 0.0f, 0.0f, 1.0f};

static void IG_MixColor(vec4_t out, const vec4_t a, const vec4_t b, float t) {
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

static void IG_ControlKey(const char* command, const char* fallback, char* out, int outSize) {
    int k;
    char* p;

    if (!out || outSize <= 0) {
        return;
    }
    for (k = 0; k < K_LAST_KEY; k++) {
        char binding[MAX_STRING_CHARS];

        trap_Key_GetBindingBuf(k, binding, sizeof(binding));
        if (binding[0] && !Q_stricmp(binding, command)) {
            trap_Key_KeynumToStringBuf(k, out, outSize);
            for (p = out; *p; p++) {
                if (*p >= 'a' && *p <= 'z') {
                    *p = (char)(*p - 'a' + 'A');
                }
            }
            return;
        }
    }
    Q_strncpyz(out, fallback, outSize);
}

static void IG_ControlTip(float x, float y, const char* command, const char* fallback, const char* label) {
    char key[32];

    IG_ControlKey(command, fallback, key, sizeof(key));
    SM_Text(x, y, FONT_SANS, 11.0f, igText, key, -1, qfalse);
    SM_Text(x + SM_Len(72.0f), y, FONT_SANS, 11.0f, igMuted, label, -1, qfalse);
}

static const vec4_t igRed = {1.0f, 0.48f, 0.50f, 1.0f};
static const vec4_t igBlue = {0.50f, 0.72f, 1.0f, 1.0f};
static const vec4_t igSpec = {0.62f, 0.67f, 0.74f, 1.0f};
static const vec4_t igGold = {1.0f, 0.92f, 0.35f, 1.0f};
static const vec4_t igGreen = {0.56f, 0.73f, 0.23f, 1.0f};
static const vec4_t igOnline = {0.33f, 0.64f, 0.77f, 1.0f};
static const vec4_t igNickGrey = {0.42f, 0.42f, 0.42f, 1.0f};
static const vec4_t igRowHover = {0.072f, 0.092f, 0.122f, 0.62f};
static const vec4_t igCtxWhite = {1.0f, 1.0f, 1.0f, 1.0f};
static const vec4_t igCtxBlack = {0.0f, 0.0f, 0.0f, 1.0f};
static const vec4_t igCtxDim = {0.0f, 0.0f, 0.0f, 0.20f};

#define IG_MAX_PLAYERS 6
#define IG_MAX_FRIENDS 9
#define IG_PLAYER_ROW_H 28.0f
#define IG_FRIEND_ROW_H 42.0f

typedef struct {
    int clientNum;
    int team;
    char name[MAX_NAME_LENGTH];
} igPlayerRow_t;

typedef struct {
    uiFriend_t fr;
    int index;
} igFriendRow_t;

typedef enum {
    IG_CTX_FRIEND,
    IG_CTX_PLAYER
} igCtxKind_t;

typedef enum {
    IG_CI_JOIN,
    IG_CI_MESSAGE,
    IG_CI_INVITE,
    IG_CI_STATS,
    IG_CI_ACHIEVEMENTS,
    IG_CI_PROFILE,
    IG_CI_PLAYER_PROFILE,
    IG_CI_PLAYER_FRIEND,
    IG_CI_PLAYER_MUTE,
    IG_CI_PLAYER_KICK,
    IG_CI_COUNT
} igCtxItem_t;

static const char* const igCtxLabels[IG_CI_COUNT] = {
    "Join Match", "Send Message", "Send Invite", "View Statistics",
    "View Achievements", "Show Steam Profile",
    "View Profile", "Add Friend", "Toggle Mute", "Vote Kick"
};

static struct {
    igPlayerRow_t players[MAX_CLIENTS];
    igFriendRow_t friends[IG_MAX_FRIENDS];
    int playerCount;
    int friendCount;
    int friendOnline;
    int playersUpdated;
    int friendsUpdated;
    int selfClient;
} igList;

static struct {
    qboolean open;
    int kind;
    int friendIndex;
    uiFriend_t fr;
    int clientNum;
    int items[8];
    int numItems;
    float x, y;
} igCtx;

static int IG_FriendRank(const uiFriend_t* f) {
    return f->sameGame ? 0 : f->playing ? 1 : 2;
}

static qboolean IG_FriendBefore(const uiFriend_t* a, const uiFriend_t* b) {
    int ra = IG_FriendRank(a);
    int rb = IG_FriendRank(b);

    if (ra != rb) {
        return (qboolean)(ra < rb);
    }
    return (qboolean)(Q_stricmp(a->name, b->name) < 0);
}

static const char* IG_FriendDoing(const uiFriend_t* f) {
    if (f->server) {
        return f->status[0] ? f->status : "In a match";
    }
    if (f->sameGame && f->lobby) {
        return "In a lobby";
    }
    if (f->playing) {
        if (f->sameGame) {
            return f->status[0] ? f->status : "Playing " NOVA_CLIENT_NAME;
        }
        return "Playing other game";
    }
    switch (f->state) {
        case 2: return "Busy";
        case 3: return "Away";
        case 4: return "Snooze";
        case 5: return "Looking to Trade";
        case 6: return "Looking to Play";
        default: return "Online";
    }
}

static void IG_RefreshPlayerList(int now) {
    char info[MAX_INFO_STRING];
    uiClientState_t cs;
    int count, n, out = 0;

    if (igList.playersUpdated > 0 && now >= igList.playersUpdated &&
        now - igList.playersUpdated < 1500) {
        return;
    }
    igList.playersUpdated = now > 0 ? now : 1;
    igList.playerCount = 0;
    trap_GetClientState(&cs);
    igList.selfClient = cs.clientNum;
    trap_GetConfigString(CS_SERVERINFO, info, sizeof(info));
    count = atoi(Info_ValueForKey(info, "sv_maxclients"));
    if (count < 0 || count > MAX_CLIENTS) {
        count = MAX_CLIENTS;
    }
    for (n = 0; n < count && out < MAX_CLIENTS; n++) {
        const char* name;
        igPlayerRow_t* row = &igList.players[out];

        trap_GetConfigString(CS_PLAYERS + n, info, sizeof(info));
        if (!info[0]) {
            continue;
        }
        name = Info_ValueForKey(info, "n");
        if (!name || !name[0]) {
            continue;
        }
        memset(row, 0, sizeof(*row));
        row->clientNum = n;
        row->team = atoi(Info_ValueForKey(info, "t"));
        Q_strncpyz(row->name, name, sizeof(row->name));
        Q_CleanStr(row->name);
        if (!row->name[0]) {
            continue;
        }
        out++;
    }
    igList.playerCount = out;
}

static void IG_RefreshFriendList(int now) {
    int total, i, j;

    if (igList.friendsUpdated > 0 && now >= igList.friendsUpdated &&
        now - igList.friendsUpdated < 2000) {
        return;
    }
    igList.friendsUpdated = now > 0 ? now : 1;
    igList.friendCount = 0;
    igList.friendOnline = 0;
    total = trap_SteamFriendCount();
    for (i = 0; i < total; i++) {
        uiFriend_t fr;

        if (!trap_SteamFriendGet(i, &fr) || fr.state == 0) {
            continue;
        }
        igList.friendOnline++;
        if (igList.friendCount == IG_MAX_FRIENDS) {
            if (!IG_FriendBefore(&fr, &igList.friends[IG_MAX_FRIENDS - 1].fr)) {
                continue;
            }
            igList.friendCount--;
        }
        for (j = igList.friendCount; j > 0 && IG_FriendBefore(&fr, &igList.friends[j - 1].fr); j--) {
            igList.friends[j] = igList.friends[j - 1];
        }
        igList.friends[j].fr = fr;
        igList.friends[j].index = i;
        igList.friendCount++;
    }
}

static void IG_RefreshLists(void) {
    int now = uiInfo.uiDC.realTime;

    IG_RefreshPlayerList(now);
    IG_RefreshFriendList(now);
}

static void IG_DrawInitial(float x, float y, float size, const char* name) {
    char ch[2];

    ch[0] = (name && name[0] && (unsigned char)name[0] >= 0x20) ? name[0] : '?';
    if ((unsigned char)ch[0] >= 0x80) {
        ch[0] = '?';
    }
    ch[1] = '\0';
    SM_Text(x + (size - SM_Advance(FONT_SANS, 13.0f, ch, -1)) * 0.5f, SM_Baseline(FONT_SANS, 13.0f, y, size),
            FONT_SANS, 13.0f, igText, ch, -1, qtrue);
}

static void IG_DrawPlayerRow(float x, float y, float w, float h, const igPlayerRow_t* p) {
    const vec4_t* team = &igSpec;
    const char* tag;
    char tagBuf[16];
    float pic = h - SM_Len(8.0f);
    float px = x + SM_Len(8.0f);
    float py = y + (h - pic) * 0.5f;
    float tx = x + SM_Len(36.0f);
    float tagW;
    float room;

    if (p->team == TEAM_RED) {
        team = &igRed;
    } else if (p->team == TEAM_BLUE) {
        team = &igBlue;
    }
    if (SM_Over(IG_HIT_PLAYER, p->clientNum)) {
        SM_Fill(x, y, w, h, igRowHover, NULL);
    }
    SM_Fill(x, y, SM_Len(2.0f), h, *team, NULL);
    SM_Fill(px, py, pic, pic, igPanel, NULL);
    SM_Border(px, py, pic, pic, SM_LenBorder(1.0f), igSubtle, NULL);
    IG_DrawInitial(px, py, pic, p->name);
    if (p->clientNum == igList.selfClient) {
        Q_strncpyz(tagBuf, "YOU", sizeof(tagBuf));
    } else if (p->team == TEAM_RED) {
        Q_strncpyz(tagBuf, "RED", sizeof(tagBuf));
    } else if (p->team == TEAM_BLUE) {
        Q_strncpyz(tagBuf, "BLUE", sizeof(tagBuf));
    } else if (p->team == TEAM_SPECTATOR) {
        Q_strncpyz(tagBuf, "SPEC", sizeof(tagBuf));
    } else {
        Q_strncpyz(tagBuf, "PLAYER", sizeof(tagBuf));
    }
    tag = tagBuf;
    tagW = SM_Advance(FONT_SANS, 8.5f, tag, -1);
    room = w - SM_Len(36.0f) - tagW - SM_Len(14.0f);
    SM_Text(tx, SM_Baseline(FONT_SANS, 11.0f, y, h), FONT_SANS, 11.0f, igText, p->name,
            SM_Fit(FONT_SANS, 11.0f, p->name, room), qfalse);
    SM_Text(x + w - tagW - SM_Len(4.0f), SM_Baseline(FONT_SANS, 8.5f, y, h), FONT_SANS, 8.5f, *team,
            tag, -1, qtrue);
    SM_Hit(x, y, w, h, IG_HIT_PLAYER, p->clientNum, NULL);
}

static void IG_DrawFriendRow(float x, float y, float w, float h, const igFriendRow_t* f) {
    const vec4_t* color = f->fr.playing ? (f->fr.sameGame ? &igGold : &igGreen) : &igOnline;
    float pic = SM_Len(28.0f);
    float px = x + SM_Len(4.0f);
    float py = y + (h - pic) * 0.5f;
    float tx = px + pic + SM_Len(8.0f);
    float room = x + w - SM_Len(4.0f) - tx;
    qhandle_t avatar = SM_Avatar(f->fr.steamId);
    char disp[160];
    const char* doing = IG_FriendDoing(&f->fr);

    if (SM_Over(IG_HIT_FRIEND, f->index)) {
        SM_Fill(x, y, w, h, igRowHover, NULL);
    }
    SM_Fill(px, py, pic, pic, igPanel, NULL);
    if (avatar) {
        SM_Pic(px, py, pic, pic, avatar, NULL);
    } else {
        IG_DrawInitial(px, py, pic, f->fr.name);
    }
    if (f->fr.nickname[0]) {
        Com_sprintf(disp, sizeof(disp), "%s (%s)", f->fr.name, f->fr.nickname);
    } else {
        Q_strncpyz(disp, f->fr.name, sizeof(disp));
    }
    SM_Text(tx, SM_Baseline(FONT_SANS, 11.0f, y + SM_Len(4.0f), SM_Len(15.0f)), FONT_SANS, 11.0f, *color,
            disp, SM_Fit(FONT_SANS, 11.0f, disp, room), qfalse);
    SM_Text(tx, SM_Baseline(FONT_SANS, 9.0f, y + SM_Len(21.0f), SM_Len(13.0f)), FONT_SANS, 9.0f, igMuted,
            doing, SM_Fit(FONT_SANS, 9.0f, doing, room), qfalse);
    SM_Hit(x, y, w, h, IG_HIT_FRIEND, f->index, NULL);
}

static void IG_DrawLists(float x, float y, float w) {
    char count[24];
    float py = y;
    const float playerH = SM_Len(IG_PLAYER_ROW_H);
    const float friendH = SM_Len(IG_FRIEND_ROW_H);
    int i, max;

    SM_Text(x, py, FONT_SANS, 10.0f, igSubtle, "PLAYING ON SERVER", -1, qtrue);
    Com_sprintf(count, sizeof(count), "%d", igList.playerCount);
    SM_Text(x + w - SM_Advance(FONT_SANS, 10.0f, count, -1), py, FONT_SANS, 10.0f, igSubtle, count, -1, qtrue);
    py += SM_Len(20.0f);
    if (igList.playerCount == 0) {
        SM_Text(x, SM_Baseline(FONT_SANS, 10.0f, py, playerH), FONT_SANS, 10.0f, igMuted, "NO PLAYERS", -1,
                qfalse);
        py += SM_Len(24.0f);
    } else {
        max = igList.playerCount < IG_MAX_PLAYERS ? igList.playerCount : IG_MAX_PLAYERS;
        for (i = 0; i < max; i++) {
            IG_DrawPlayerRow(x, py, w, playerH, &igList.players[i]);
            py += playerH;
        }
        if (igList.playerCount > max) {
            Com_sprintf(count, sizeof(count), "+%d more", igList.playerCount - max);
            SM_Text(x, SM_Baseline(FONT_SANS, 9.0f, py, SM_Len(16.0f)), FONT_SANS, 9.0f, igMuted, count, -1,
                    qfalse);
            py += SM_Len(16.0f);
        }
    }

    py += SM_Len(8.0f);
    SM_Text(x, py, FONT_SANS, 10.0f, igSubtle, "STEAM FRIENDS ONLINE", -1, qtrue);
    Com_sprintf(count, sizeof(count), "%d", igList.friendOnline);
    SM_Text(x + w - SM_Advance(FONT_SANS, 10.0f, count, -1), py, FONT_SANS, 10.0f, igSubtle, count, -1, qtrue);
    py += SM_Len(20.0f);
    if (igList.friendCount == 0) {
        SM_Text(x, SM_Baseline(FONT_SANS, 10.0f, py, friendH), FONT_SANS, 10.0f, igMuted, "NO FRIENDS ONLINE", -1,
                qfalse);
        return;
    }
    for (i = 0; i < igList.friendCount; i++) {
        IG_DrawFriendRow(x, py, w, friendH, &igList.friends[i]);
        py += friendH;
    }
}

static void IG_ContextOpenFriend(int index) {
    int i;

    for (i = 0; i < igList.friendCount; i++) {
        if (igList.friends[i].index == index) {
            break;
        }
    }
    if (i >= igList.friendCount) {
        return;
    }
    igCtx.open = qtrue;
    igCtx.kind = IG_CTX_FRIEND;
    igCtx.friendIndex = index;
    igCtx.fr = igList.friends[i].fr;
    igCtx.numItems = 0;
    if (igCtx.fr.server && igCtx.fr.address[0]) {
        igCtx.items[igCtx.numItems++] = IG_CI_JOIN;
    }
    igCtx.items[igCtx.numItems++] = IG_CI_MESSAGE;
    igCtx.items[igCtx.numItems++] = IG_CI_INVITE;
    igCtx.items[igCtx.numItems++] = IG_CI_STATS;
    igCtx.items[igCtx.numItems++] = IG_CI_ACHIEVEMENTS;
    igCtx.items[igCtx.numItems++] = IG_CI_PROFILE;
    igCtx.x = smMX + 5.0f;
    igCtx.y = smMY + 5.0f;
}

static void IG_ContextOpenPlayer(int clientNum) {
    int i;

    for (i = 0; i < igList.playerCount; i++) {
        if (igList.players[i].clientNum == clientNum) {
            break;
        }
    }
    if (i >= igList.playerCount) {
        return;
    }
    igCtx.open = qtrue;
    igCtx.kind = IG_CTX_PLAYER;
    igCtx.clientNum = clientNum;
    igCtx.numItems = 0;
    igCtx.items[igCtx.numItems++] = IG_CI_PLAYER_PROFILE;
    if (clientNum != igList.selfClient) {
        igCtx.items[igCtx.numItems++] = IG_CI_PLAYER_FRIEND;
        igCtx.items[igCtx.numItems++] = IG_CI_PLAYER_MUTE;
        igCtx.items[igCtx.numItems++] = IG_CI_PLAYER_KICK;
    }
    igCtx.x = smMX + 5.0f;
    igCtx.y = smMY + 5.0f;
}

static void IG_ContextDo(int item) {
    switch (item) {
        case IG_CI_JOIN:
            UI_Browser_ShowGameInfo(igCtx.fr.address, igCtx.fr.name);
            break;
        case IG_CI_MESSAGE:
            trap_SteamFriendAction(igCtx.friendIndex, UI_FRIEND_MESSAGE);
            break;
        case IG_CI_INVITE:
            trap_SteamFriendAction(igCtx.friendIndex, UI_FRIEND_INVITE);
            break;
        case IG_CI_STATS:
            UI_Stats_Show(igCtx.fr.steamId);
            break;
        case IG_CI_ACHIEVEMENTS:
            trap_SteamFriendAction(igCtx.friendIndex, UI_FRIEND_ACHIEVEMENTS);
            break;
        case IG_CI_PROFILE:
            trap_SteamFriendAction(igCtx.friendIndex, UI_FRIEND_PROFILE);
            break;
        case IG_CI_PLAYER_PROFILE:
            trap_Cmd_ExecuteText(EXEC_APPEND, va("clientviewprofile %i\n", igCtx.clientNum));
            break;
        case IG_CI_PLAYER_FRIEND:
            trap_Cmd_ExecuteText(EXEC_APPEND, va("clientfriendinvite %i\n", igCtx.clientNum));
            break;
        case IG_CI_PLAYER_MUTE:
            trap_Cmd_ExecuteText(EXEC_APPEND, va("clientmute %i\n", igCtx.clientNum));
            break;
        case IG_CI_PLAYER_KICK:
            trap_Cmd_ExecuteText(EXEC_APPEND, va("callvote clientkick %i\n", igCtx.clientNum));
            break;
        default:
            break;
    }
}

static void IG_DrawContext(void) {
    float top = -smTop / smScale;
    float rowH = 24.0f + 7.5f;
    float w = 0.0f;
    float x, y;
    int i;

    if (!igCtx.open) {
        return;
    }
    for (i = 0; i < igCtx.numItems; i++) {
        float tw = SM_Advance(FONT_SANS, 15.0f, igCtxLabels[igCtx.items[i]], -1) + 30.0f;

        if (tw > w) {
            w = tw;
        }
    }
    x = igCtx.x;
    y = igCtx.y;
    if (x + w > smVW - 4.0f) {
        x = smVW - w - 4.0f;
    }
    if (y + rowH * igCtx.numItems > smBottom - 4.0f) {
        y = smBottom - rowH * igCtx.numItems - 4.0f;
    }
    if (x < 4.0f) {
        x = 4.0f;
    }
    if (y < top + 4.0f) {
        y = top + 4.0f;
    }
    SM_Fill(-1.0f, top, smVW + 2.0f, smBottom - top + 1.0f, igCtxDim, NULL);
    SM_Hit(0.0f, top, smVW, smBottom - top, IG_HIT_CTX_BACK, 0, NULL);
    SM_Fill(x, y, w, rowH * igCtx.numItems, igCtxWhite, NULL);
    for (i = 0; i < igCtx.numItems; i++) {
        float ry = y + i * rowH;

        if (SM_Over(IG_HIT_CTX, i)) {
            SM_Fill(x, ry, w, rowH, smGold, NULL);
        }
        SM_Text(x + 15.0f, SM_Baseline(FONT_SANS, 15.0f, ry + 3.75f, 24.0f), FONT_SANS, 15.0f, igCtxBlack,
                igCtxLabels[igCtx.items[i]], -1, qfalse);
        SM_Hit(x, ry, w, rowH, IG_HIT_CTX, i, NULL);
    }
}

static void IG_Resume(void) {
    trap_Key_SetCatcher(trap_Key_GetCatcher() & ~KEYCATCH_UI);
    trap_Key_ClearStates();
    trap_Cvar_Set("cl_paused", "0");
    Menus_CloseAll();
}

static void IG_Action(int action) {
    switch (action) {
        case IG_HIT_RESUME:
            IG_Resume();
            break;
        case IG_HIT_OPERATOR:
            Menus_CloseAll();
            trap_Key_SetCatcher(trap_Key_GetCatcher() & ~KEYCATCH_UI);
            trap_Cvar_Set("cl_paused", "0");
            trap_Cmd_ExecuteText(EXEC_APPEND, "champmenu\n");
            break;
        case IG_HIT_SETTINGS:
            Menus_CloseAll();
            if (!Menus_FindByName("settings_ingame")) {
                UI_ParseMenu("ui/qz/settings_ingame.menu");
            }
            trap_Key_SetCatcher(KEYCATCH_UI);
            trap_Cvar_Set("cl_paused", "1");
            Menus_ActivateByName("settings_ingame");
            break;
        case IG_HIT_LEAVE:
            IG_Resume();
            trap_Cmd_ExecuteText(EXEC_APPEND, "disconnect\n");
            break;
        case IG_HIT_MAINMENU:
            IG_Resume();
            trap_Cmd_ExecuteText(EXEC_APPEND, "disconnect\n");
            break;
        case IG_HIT_ADDBOT:
            Menus_CloseAll();
            trap_Key_SetCatcher(KEYCATCH_UI);
            trap_Cvar_Set("cl_paused", "1");
            Menus_ActivateByName("ingame_addbot");
            break;
        case IG_HIT_CALLVOTE:
            Menus_CloseAll();
            trap_Key_SetCatcher(KEYCATCH_UI);
            trap_Cvar_Set("cl_paused", "1");
            Menus_ActivateByName("ingame_callvote");
            break;
        case IG_HIT_JOINMATCH:
            IG_Resume();
            trap_Cmd_ExecuteText(EXEC_APPEND, "team free\n");
            break;
        case IG_HIT_RED:
            IG_Resume();
            trap_Cmd_ExecuteText(EXEC_APPEND, "team red\n");
            break;
        case IG_HIT_BLUE:
            IG_Resume();
            trap_Cmd_ExecuteText(EXEC_APPEND, "team blue\n");
            break;
        case IG_HIT_SPECTATE:
            IG_Resume();
            trap_Cmd_ExecuteText(EXEC_APPEND, "team spectator\n");
            break;
        case IG_HIT_ADMIN:
            Menus_CloseAll();
            trap_Key_SetCatcher(KEYCATCH_UI);
            trap_Cvar_Set("cl_paused", "1");
            Menus_ActivateByName("ingame_admin");
            break;
        default:
            break;
    }
}

static void IG_Button(float x, float y, float w, float h, const char* label, const char* sub, int action,
                      qboolean primary) {
    qboolean over = SM_Over(action, 0);
    float hf = SM_Hover(action, 0);
    vec4_t fill;
    vec4_t border;

    (void)over;
    if (hf > 0.01f) {
        vec4_t glow = {igCyan[0], igCyan[1], igCyan[2], 0.26f * hf};

        SM_Border(x - SM_Len(2.0f), y - SM_Len(2.0f), w + SM_Len(4.0f), h + SM_Len(4.0f), SM_LenBorder(1.0f), glow,
                  NULL);
    }
    if (primary) {
        IG_MixColor(fill, igCyan, igText, hf);
    } else {
        IG_MixColor(fill, igRaised, igRaisedHover, hf);
    }
    SM_Round(x, y, w, h, SM_RADIUS_SM, fill, NULL);
    if (!primary) {
        IG_MixColor(border, smBorder, igCyan, hf);
        SM_Border(x, y, w, h, SM_LenBorder(1.0f), border, NULL);
        if (hf > 0.01f) {
            vec4_t bar = {igCyan[0], igCyan[1], igCyan[2], igCyan[3] * hf};

            SM_Fill(x, y, SM_Len(2.0f), h, bar, NULL);
        }
    }
    SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_DEFAULT, primary ? 17.0f : 15.0f, y + SM_Len(6.0f),
                                            SM_LineHeight(primary ? 17.0f : 15.0f, 1.2f)),
            FONT_DEFAULT, primary ? 17.0f : 15.0f, primary ? igOnCyan : igText, label, -1, qtrue);
    if (sub) {
        SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_SANS, 10.0f, y + h - SM_Len(18.0f), SM_LineHeight(10.0f, 1.2f)),
                FONT_SANS, 10.0f, primary ? igOnCyan : igMuted, sub, -1, qfalse);
    }
    SM_Hit(x, y, w, h, action, 0, NULL);
}

static void IG_ActionCard(float x, float y, float w, float h, const char* title, const char* sub, int action) {
    qboolean over = SM_Over(action, 0);
    float hf = SM_Hover(action, 0);
    vec4_t fill;
    vec4_t border;

    (void)over;
    if (hf > 0.01f) {
        vec4_t glow = {igCyan[0], igCyan[1], igCyan[2], 0.24f * hf};

        SM_Border(x - SM_Len(2.0f), y - SM_Len(2.0f), w + SM_Len(4.0f), h + SM_Len(4.0f), SM_LenBorder(1.0f), glow,
                  NULL);
    }
    IG_MixColor(fill, igPanelDeep, igRaisedHover, hf);
    IG_MixColor(border, smBorder, igCyan, hf);
    SM_Round(x, y, w, h, SM_RADIUS_MD, fill, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), border, NULL);
    if (hf > 0.01f) {
        vec4_t bar = {igCyan[0], igCyan[1], igCyan[2], igCyan[3] * hf};

        SM_Fill(x, y, SM_Len(2.0f), h, bar, NULL);
    }
    SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_DEFAULT, 15.0f, y + SM_Len(10.0f), SM_LineHeight(15.0f, 1.2f)),
            FONT_DEFAULT, 15.0f, igText, title, -1, qtrue);
    SM_Text(x + SM_Len(14.0f), SM_Baseline(FONT_SANS, 10.0f, y + h - SM_Len(25.0f), SM_LineHeight(10.0f, 1.35f)),
            FONT_SANS, 10.0f, igMuted, sub, -1, qfalse);
    SM_Hit(x, y, w, h, action, 0, NULL);
}

void UI_Ingame_Open(void) {
    menuDef_t* menu = Menus_FindByName("ingame_nova");
    itemDef_t* item = menu ? Menu_FindItemByName(menu, "ingame_nova") : NULL;

    igCtx.open = qfalse;
    igList.playersUpdated = 0;
    igList.friendsUpdated = 0;
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Ingame_Paint(void) {
    char mapname[MAX_QPATH];
    char hostname[MAX_CVAR_VALUE_STRING];
    char player[MAX_CVAR_VALUE_STRING];
    float top = -smTop / smScale;
    float x;
    float y;
    float leftW = SM_Len(300.0f);
    float centerX = SM_Len(360.0f);
    float centerW = SM_Len(920.0f);
    float rightX = SM_Len(1320.0f);
    float rightW = SM_Len(520.0f);

    SM_BeginFrame();
    SM_Fill(-1, top, smVW + 2, smBottom - top + 2, igDim, NULL);

    /* Brand rail. */
    x = SM_Len(48.0f);
    y = SM_Len(48.0f);
    SM_Round(x, y, leftW, smBottom - y - SM_Len(48.0f), SM_RADIUS_LG, igPanel, NULL);
    SM_Border(x, y, leftW, smBottom - y - SM_Len(48.0f), SM_LenBorder(1.0f), smBorder, NULL);
    {
        const float brandSize = 36.0f;
        const float brandLine = SM_LineHeight(brandSize, 1.0f);
        float brandTop = y + SM_Len(22.0f);

        SM_Text(x + SM_Len(22.0f), SM_Baseline(FONT_DEFAULT, brandSize, brandTop, brandLine),
                FONT_DEFAULT, brandSize, igText, "IRON", -1, qtrue);
        SM_Text(x + SM_Len(22.0f), SM_Baseline(FONT_DEFAULT, brandSize, brandTop + brandLine, brandLine),
                FONT_DEFAULT, brandSize, igCyan, "VEIL", -1, qtrue);
    }
    SM_Text(x + SM_Len(24.0f), y + SM_Len(108.0f), FONT_SANS, 9.5f, igMuted, "MATCH MENU", -1, qtrue);
    SM_Fill(x + SM_Len(22.0f), y + SM_Len(130.0f), leftW - SM_Len(44.0f), 1.0f / smScale, smBorder, NULL);

    IG_Button(x + SM_Len(18.0f), y + SM_Len(152.0f), leftW - SM_Len(36.0f), SM_Len(50.0f), "RESUME", "Return to the arena",
              IG_HIT_RESUME, qtrue);
    IG_Button(x + SM_Len(18.0f), y + SM_Len(214.0f), leftW - SM_Len(36.0f), SM_Len(46.0f), "OPERATOR", "Champion quick select",
              IG_HIT_OPERATOR, qfalse);
    IG_Button(x + SM_Len(18.0f), y + SM_Len(272.0f), leftW - SM_Len(36.0f), SM_Len(46.0f), "SETTINGS", "Video, audio, game",
              IG_HIT_SETTINGS, qfalse);
    IG_Button(x + SM_Len(18.0f), y + SM_Len(330.0f), leftW - SM_Len(36.0f), SM_Len(46.0f), "LEAVE MATCH", "Disconnect from server",
              IG_HIT_LEAVE, qfalse);
    IG_Button(x + SM_Len(18.0f), y + SM_Len(388.0f), leftW - SM_Len(36.0f), SM_Len(46.0f), "MAIN MENU", "Back to lobby",
              IG_HIT_MAINMENU, qfalse);

    trap_Cvar_VariableStringBuffer("name", player, sizeof(player));
    trap_Cvar_VariableStringBuffer("mapname", mapname, sizeof(mapname));
    trap_Cvar_VariableStringBuffer("sv_hostname", hostname, sizeof(hostname));

    SM_Text(x + SM_Len(22.0f), smBottom - SM_Len(74.0f), FONT_SANS, 11.0f, igMuted, player[0] ? player : "Player",
            SM_Fit(FONT_SANS, 11.0f, player[0] ? player : "Player", leftW - SM_Len(44.0f)), qfalse);
    SM_Text(x + SM_Len(22.0f), smBottom - SM_Len(54.0f), FONT_SANS, 9.0f, igSubtle, NOVA_CLIENT_NAME " " NOVA_CLIENT_VERSION,
            -1, qfalse);

    /* Main command deck. */
    SM_Round(centerX, SM_Len(48.0f), centerW, smBottom - SM_Len(96.0f), SM_RADIUS_LG, igPanel, NULL);
    SM_Border(centerX, SM_Len(48.0f), centerW, smBottom - SM_Len(96.0f), SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(centerX + SM_Len(28.0f),
            SM_Baseline(FONT_SANS, 12.0f, SM_Len(70.0f), SM_LineHeight(12.0f, 1.2f)),
            FONT_SANS, 12.0f, igCyan, "MATCH CONTROL", -1, qtrue);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(centerX + SM_Len(28.0f),
            SM_Baseline(FONT_DEFAULT, 40.0f, SM_Len(86.0f), SM_LineHeight(40.0f, 1.05f)),
            FONT_DEFAULT, 40.0f, igText, "PAUSED", -1, qtrue);
    SM_SetSpacing(0);

    SM_Text(centerX + SM_Len(30.0f), SM_Len(150.0f), FONT_SANS, 14.0f, igMuted, hostname[0] ? hostname : mapname,
            SM_Fit(FONT_SANS, 14.0f, hostname[0] ? hostname : mapname, centerW - SM_Len(60.0f)), qfalse);
    SM_Text(centerX + SM_Len(30.0f), SM_Len(172.0f), FONT_SANS, 11.0f, igSubtle, mapname,
            SM_Fit(FONT_SANS, 11.0f, mapname, centerW - SM_Len(60.0f)), qtrue);

    SM_Fill(centerX + SM_Len(28.0f), SM_Len(198.0f), centerW - SM_Len(56.0f), 1.0f / smScale, igSubtle, NULL);

    IG_Button(centerX + SM_Len(28.0f), SM_Len(220.0f), centerW - SM_Len(56.0f), SM_Len(62.0f), "RESUME MATCH",
              "ESC also returns to the game", IG_HIT_RESUME, qtrue);

    SM_Text(centerX + SM_Len(28.0f), SM_Len(310.0f), FONT_SANS, 11.0f, igCyan, "QUICK ACTIONS", -1, qtrue);
    {
        const float gap = SM_Len(14.0f);
        const float innerW = centerW - SM_Len(56.0f);
        const float cardX = centerX + SM_Len(28.0f);
        const float w4 = (innerW - gap * 3.0f) * 0.25f;
        const float w3 = (innerW - gap * 2.0f) / 3.0f;
        const float row1 = SM_Len(332.0f);
        const float row2 = SM_Len(452.0f);

        IG_ActionCard(cardX, row1, w4, SM_Len(104.0f), "JOIN MATCH", "Join the active match", IG_HIT_JOINMATCH);
        IG_ActionCard(cardX + (w4 + gap), row1, w4, SM_Len(104.0f), "RED", "Join the red team", IG_HIT_RED);
        IG_ActionCard(cardX + (w4 + gap) * 2.0f, row1, w4, SM_Len(104.0f), "BLUE", "Join the blue team", IG_HIT_BLUE);
        IG_ActionCard(cardX + (w4 + gap) * 3.0f, row1, w4, SM_Len(104.0f), "SPECTATE", "Watch as a spectator",
                      IG_HIT_SPECTATE);
        IG_ActionCard(cardX, row2, w3, SM_Len(104.0f), "ADD BOT", "Open the bot setup panel", IG_HIT_ADDBOT);
        IG_ActionCard(cardX + (w3 + gap), row2, w3, SM_Len(104.0f), "CALL VOTE", "Start a map or rule vote",
                      IG_HIT_CALLVOTE);
        IG_ActionCard(cardX + (w3 + gap) * 2.0f, row2, w3, SM_Len(104.0f), "ADMIN", "Player and server controls",
                      IG_HIT_ADMIN);
    }

    /* Right info rail. */
    SM_Round(rightX, SM_Len(48.0f), rightW, smBottom - SM_Len(96.0f), SM_RADIUS_LG, igPanelDeep, NULL);
    SM_Border(rightX, SM_Len(48.0f), rightW, smBottom - SM_Len(96.0f), SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(rightX + SM_Len(22.0f), SM_Len(74.0f), FONT_SANS, 12.0f, igMuted, "SESSION", -1, qtrue);
    SM_Text(rightX + SM_Len(22.0f), SM_Len(104.0f), FONT_DEFAULT, 24.0f, igText, "RANKED READY", -1, qtrue);
    SM_Text(rightX + SM_Len(22.0f), SM_Len(140.0f), FONT_SANS, 11.0f, igMuted,
            "One identity. One loadout. Every match counts.", -1, qfalse);
    SM_Fill(rightX + SM_Len(22.0f), SM_Len(166.0f), rightW - SM_Len(44.0f), 1.0f / smScale, igSubtle, NULL);

    SM_Text(rightX + SM_Len(22.0f), SM_Len(188.0f), FONT_SANS, 10.0f, igSubtle, "CONTROL TIPS", -1, qtrue);
    IG_ControlTip(rightX + SM_Len(22.0f), SM_Len(210.0f), "+scores", "UNBOUND", "scoreboard");
    IG_ControlTip(rightX + SM_Len(22.0f), SM_Len(230.0f), "champmenu", "UNBOUND", "operator quick select");
    IG_ControlTip(rightX + SM_Len(22.0f), SM_Len(250.0f), "ability", "UNBOUND", "active ability");
    IG_ControlTip(rightX + SM_Len(22.0f), SM_Len(270.0f), "togglemenu", "ESC", "close this panel");

    IG_RefreshLists();
    IG_DrawLists(rightX + SM_Len(22.0f), SM_Len(304.0f), rightW - SM_Len(44.0f));

    SM_Text(rightX + SM_Len(22.0f), smBottom - SM_Len(74.0f), FONT_SANS, 10.0f, igSubtle,
            "IRON VEIL // CLIENT", -1, qtrue);
    SM_Text(rightX + SM_Len(22.0f), smBottom - SM_Len(54.0f), FONT_SANS, 9.0f, igSubtle,
            "built for ranked online play", -1, qfalse);

    IG_DrawContext();

    SM_EndFrame();
}

qboolean UI_Ingame_HandleKey(int key) {
    const smHit_t* hit;

    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    if (igCtx.open) {
        if (key == K_ESCAPE || key == K_MOUSE2) {
            igCtx.open = qfalse;
            return qtrue;
        }
        if (key == K_MOUSE1) {
            hit = SM_HitAt(smMX, smMY);
            igCtx.open = qfalse;
            if (hit && hit->type == IG_HIT_CTX) {
                IG_ContextDo(igCtx.items[hit->index]);
            }
            return qtrue;
        }
        return qtrue;
    }
    if (key == K_ESCAPE) {
        IG_Resume();
        return qtrue;
    }
    if (key == K_MOUSE2) {
        hit = SM_HitAt(smMX, smMY);
        if (hit) {
            if (hit->type == IG_HIT_FRIEND) {
                IG_ContextOpenFriend(hit->index);
            } else if (hit->type == IG_HIT_PLAYER) {
                IG_ContextOpenPlayer(hit->index);
            }
        }
        return qtrue;
    }
    if (key != K_MOUSE1) {
        return qfalse;
    }
    hit = SM_HitAt(smMX, smMY);
    if (hit) {
        if (hit->type == IG_HIT_FRIEND) {
            int i;

            for (i = 0; i < igList.friendCount; i++) {
                if (igList.friends[i].index == hit->index) {
                    trap_SteamFriendAction(hit->index,
                                           igList.friends[i].fr.server ? UI_FRIEND_JOIN : UI_FRIEND_PROFILE);
                    break;
                }
            }
        } else if (hit->type == IG_HIT_PLAYER) {
            trap_Cmd_ExecuteText(EXEC_APPEND, va("clientviewprofile %i\n", hit->index));
        } else {
            IG_Action(hit->type);
        }
    }
    return qtrue;
}
