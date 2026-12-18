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
    HM_HIT_NONE = SM_HIT_SHARED,
    HM_HIT_NAV,
    HM_HIT_BANNER,
    HM_HIT_ITEM,
    HM_HIT_CARD,
    HM_HIT_QUIT,
    HM_HIT_TAB,
    HM_HIT_SOCIAL,
    HM_HIT_FRIEND,
    HM_HIT_CONTEXT,
    HM_HIT_LEGAL,
    HM_HIT_CONTEXT_BACK,
    HM_HIT_MENU,
    HM_HIT_ERROR,
    HM_HIT_ERROR_OK,
    HM_HIT_NOTES,
    HM_HIT_NOTES_LATER,
    HM_HIT_NOTES_UPDATE,
    HM_HIT_PARTY_INVITE,
    HM_HIT_PARTY_READY,
    HM_HIT_PARTY_RANKED,
    HM_HIT_PARTY_CHAMPION,
    HM_HIT_SIDE_TAB,
    HM_HIT_OW_TAB,
    HM_HIT_CHAMP_PREV,
    HM_HIT_CHAMP_NEXT,
    HM_HIT_CHAMP_CARD
} hmHitType_t;

#define HM_MENU_MAIN 0
#define HM_MENU_PLAY 1
#define HM_MENU_STATS 2
#define HM_MENU_COMMUNITY 3
#define HM_NUM_MENUS 4
#define HM_MAX_ITEMS 7
#define HM_TOPBAR_TAB_COUNT 7
#define HM_SIDE_TAB_COUNT 2

typedef struct {
    int activeNav;
    int lastActivePage;
    float tabHover[HM_TOPBAR_TAB_COUNT];
    float tabPress[HM_TOPBAR_TAB_COUNT];
    float underlineX;
    float underlineW;
    qboolean underlineInit;
    float dropOpen;
    int dropMenu;
    float pageReveal;
    float railHover[HM_NUM_NAV];
    float ctaHover[3];
    float sideHover[HM_SIDE_TAB_COUNT];
    float sideReveal;
    float sideUnderX;
    float sideUnderW;
    qboolean sideUnderInit;
    float champPulse;
    int lastChampId;
} hmChrome_t;

static hmChrome_t hmChrome;

static struct {
    qboolean loadedMenu;
    int menu;
    qboolean partyReady;
    qhandle_t face;
    char faceModel[MAX_QPATH];
} hm2;

static void UI_Home_LoadMenu(void) {
    if (hm2.loadedMenu) {
        return;
    }
    hm2.loadedMenu = qtrue;
    hm2.menu = HM_MENU_MAIN;
}

void UI_Home_RetailBackdrop(void);

void UI_Home_Backdrop(void) {
    UI_Home_RetailBackdrop();
    UI_Theme_Vignette();
}

#define HV_MAX_FRIENDS 32

static struct {
    uiFriend_t list[HV_MAX_FRIENDS];
    int index[HV_MAX_FRIENDS];
    int count;
    int updated;
} hvf;

#define HM_FRIEND_PAD SM_Len(5.0f)
#define HM_FRIEND_EDGE SM_LenBorder(2.0f)
#define HM_FRIEND_PIC SM_Len(48.0f)
#define HM_FRIEND_H (2 * HM_FRIEND_PAD + 2 * HM_FRIEND_EDGE + HM_FRIEND_PIC)

static void UI_Home_LoadRetail(void);
static void UI_Home_FriendRefresh(void);
static void UI_Home_DrawFriends(float x, float y, float w, float h);
static int UI_Home_ChampionCurrent(void);

static void UI_Home_ColorBlend(vec4_t out, const float* a, const float* b, float t) {
    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    out[0] = a[0] + (b[0] - a[0]) * t;
    out[1] = a[1] + (b[1] - a[1]) * t;
    out[2] = a[2] + (b[2] - a[2]) * t;
    out[3] = a[3] + (b[3] - a[3]) * t;
}

static void UI_Home_ColorAlpha(vec4_t out, const float* a, float alpha) {
    out[0] = a[0];
    out[1] = a[1];
    out[2] = a[2];
    out[3] = a[3] * alpha;
}

#define HF_BAR_H SM_Len(75.0f)
#define HF_ITEM_W SM_Len(75.0f)
#define HF_WIDE_W SM_Len(250.0f)
#define HF_FIRST_X (HF_COL_X + HF_COL_W + SM_Len(35.0f))
#define HF_NAV_SIZE 24.0f
#define HF_MENU_SIZE (14.0f * 4.0f / 3.0f)
#define HF_MENU_ROW 48.5f
#define HF_COL_X SM_Len(30.0f)
#define HF_COL_W SM_Len(370.0f)
#define HF_SCROLL_W SM_Len(8.0f)
#define HF_LIST_W (HF_COL_W - HF_SCROLL_W)

static const vec4_t hfBlack80 = {0.0f, 0.0f, 0.0f, 0.8f};
static const vec4_t hfBlack75 = {0.0f, 0.0f, 0.0f, 0.75f};
static const vec4_t hfBlack30 = {0.0f, 0.0f, 0.0f, 0.3f};
static const vec4_t hfBlack20 = {0.0f, 0.0f, 0.0f, 0.2f};
static const vec4_t hfWhite = {1.0f, 1.0f, 1.0f, 1.0f};
static const vec4_t hfMenuHoverText = {17 / 255.0f, 17 / 255.0f, 17 / 255.0f, 1.0f};
static const vec4_t hfButtonBorder = {77 / 255.0f, 77 / 255.0f, 77 / 255.0f, 1.0f};

typedef struct {
    const char* title;
    int nav;
    const char* url;
} hfMenuItem_t;

static const hfMenuItem_t hfMenus[3][5] = {
    {{"RANKED QUEUE", HM_NAV_RANKED, NULL}, {"OPERATOR SELECT", HM_NAV_CHAMPIONS, NULL},
     {"SERVER GRID", HM_NAV_BROWSER, NULL}, {"CREATE ARENA", HM_NAV_PLAY, NULL}, {"TRAINING SIM", HM_NAV_TRAINING, NULL}},
    {{"CAREER", HM_NAV_STATS, NULL}, {"MATCH HISTORY", HM_NAV_MATCHES, NULL}, {"REPLAYS", HM_NAV_REPLAYS, NULL}},
    {{"WORKSHOP", -1, "http://steamcommunity.com/app/282440/workshop"},
     {"NETWORK", -1, "http://steamcommunity.com/app/282440"}},
};
static const char* const hfTabs[3] = {"DEPLOY", "PROFILE", "NETWORK"};

static int hfOpen = -1;

float UI_Home_Left(void) {
    return SM_Len(40.0f);
}

float UI_Home_ContentW(void) {
    return smVW - SM_Len(80.0f);
}

static void UI_Home_NavIcon(float x, float top, int glyph, const float* color) {
    float w = SM_IconWidth(HF_NAV_SIZE, glyph);

    SM_Icon(x + SM_Center(HF_ITEM_W, w), SM_IconBaseline(HF_NAV_SIZE, top, HF_BAR_H), HF_NAV_SIZE, color, glyph);
}

static const float* UI_Home_NavBox(float x, float top, float w, qboolean chosen, qboolean over) {
    if (chosen || over) {
        SM_Fill(x, top, w, HF_BAR_H, hfBlack30, NULL);
    }
    if (chosen) {
        SM_Fill(x, top + HF_BAR_H - SM_LenBorder(3.0f), w, SM_LenBorder(3.0f), smGold, NULL);
    }
    return (chosen || over) ? smGold : hfWhite;
}

typedef enum {
    HC_JOIN,
    HC_MESSAGE,
    HC_INVITE,
    HC_STATS,
    HC_ACHIEVEMENTS,
    HC_PROFILE
} hcItem_t;

static const char* const hcNames[] = {"Join Match", "Send Message", "Send Invite", "View Statistics",
                                      "View Achievements", "Show Steam Profile"};

static struct {
    qboolean open;
    float x, y;
    int index;
    uiFriend_t fr;
    int items[6];
    int numItems;
} hfc;

static const vec4_t hcWhite = {1.0f, 1.0f, 1.0f, 1.0f};
static const vec4_t hcBlack = {0.0f, 0.0f, 0.0f, 1.0f};

static void UI_Home_CloseMenus(void) {
    hm2.menu = HM_MENU_MAIN;
    hfOpen = -1;
    hfc.open = qfalse;
}

static int UI_Home_TopTabActive(int nav) {
    switch (nav) {
        case HM_NAV_PLAY:
        case HM_NAV_BROWSER:
        case HM_NAV_TRAINING:
        case HM_NAV_HOME:
        case HM_NAV_CHAMPIONS:
            return 0;
        case HM_NAV_RANKED:
            return 1;
        case HM_NAV_STATS:
        case HM_NAV_MATCHES:
        case HM_NAV_REPLAYS:
            return 2;
        case HM_NAV_SETTINGS:
            return 5;
        default:
            return -1;
    }
}

static void UI_Home_ChromeReset(int nav) {
    memset(&hmChrome, 0, sizeof(hmChrome));
    hmChrome.activeNav = nav;
    hmChrome.lastActivePage = nav;
    hmChrome.dropMenu = -1;
    hmChrome.pageReveal = 1.0f;
    hmChrome.sideReveal = 0.0f;
    hmChrome.lastChampId = UI_Home_ChampionCurrent();
}

static void UI_Home_ContextOpen(int index) {
    int i;

    for (i = 0; i < hvf.count; i++) {
        if (hvf.index[i] == index) {
            break;
        }
    }
    if (i == hvf.count) {
        return;
    }
    hfc.open = qtrue;
    hfc.index = index;
    hfc.fr = hvf.list[i];
    hfc.x = smMX + 5;
    hfc.y = smMY + 5;
    hfc.numItems = 0;
    if (hfc.fr.server && hfc.fr.address[0]) {
        hfc.items[hfc.numItems++] = HC_JOIN;
    }
    hfc.items[hfc.numItems++] = HC_MESSAGE;
    hfc.items[hfc.numItems++] = HC_INVITE;
    hfc.items[hfc.numItems++] = HC_STATS;
    hfc.items[hfc.numItems++] = HC_ACHIEVEMENTS;
    hfc.items[hfc.numItems++] = HC_PROFILE;
}

static void UI_Home_ContextDo(int item) {
    switch (item) {
        case HC_JOIN:
            UI_Browser_ShowGameInfo(hfc.fr.address, hfc.fr.name);
            break;
        case HC_MESSAGE:
            trap_SteamFriendAction(hfc.index, UI_FRIEND_MESSAGE);
            break;
        case HC_INVITE:
            trap_SteamFriendAction(hfc.index, UI_FRIEND_INVITE);
            break;
        case HC_STATS:
            UI_Stats_Show(hfc.fr.steamId);
            break;
        case HC_ACHIEVEMENTS:
            trap_SteamFriendAction(hfc.index, UI_FRIEND_ACHIEVEMENTS);
            break;
        case HC_PROFILE:
            trap_SteamFriendAction(hfc.index, UI_FRIEND_PROFILE);
            break;
        default:
            break;
    }
}

static void UI_Home_DrawContext(void) {
    float top = -smTop / smScale;
    float w = 0, rowH = 24 + 7.5f;
    int i;

    if (!hfc.open) {
        return;
    }
    SM_Fill(-1, top, smVW + 2, smBottom - top + 1, hfBlack20, NULL);
    SM_Hit(0, top, smVW, smBottom - top, HM_HIT_CONTEXT_BACK, 0, NULL);
    for (i = 0; i < hfc.numItems; i++) {
        float tw = SM_Advance(FONT_SANS, 15, hcNames[hfc.items[i]], -1) + 30;

        w = tw > w ? tw : w;
    }
    SM_Fill(hfc.x, hfc.y, w, rowH * hfc.numItems, hcWhite, NULL);
    for (i = 0; i < hfc.numItems; i++) {
        float ry = hfc.y + i * rowH;

        if (SM_Over(HM_HIT_CONTEXT, i)) {
            SM_Fill(hfc.x, ry, w, rowH, smGold, NULL);
        }
        SM_Text(hfc.x + 15, SM_Baseline(FONT_SANS, 15, ry + 3.75f, 24), FONT_SANS, 15, hcBlack, hcNames[hfc.items[i]],
                -1, qfalse);
        SM_Hit(hfc.x, ry, w, rowH, HM_HIT_CONTEXT, i, NULL);
    }
}

static void UI_Home_DrawColumn(void);
static void UI_Home_DrawDropdown(void);

void UI_Home_PageTop(int active) {
    UI_Home_LoadMenu();
    if (active != hmChrome.lastActivePage) {
        UI_Home_ChromeReset(active);
        SM_AnimPageChanged();
        UI_Home_CloseMenus();
    }
    UI_Home_LoadRetail();
}

static void UI_Home_DrawNavMenu(void) {
    float top = -smTop / smScale;
    float x = HF_FIRST_X + HF_ITEM_W + hfOpen * HF_WIDE_W;
    float y = top + HF_BAR_H;
    int i;

    if (hfOpen < 0) {
        return;
    }
    SM_Fill(-1, top, smVW + 2, smBottom - top + 1, hfBlack20, NULL);
    SM_Hit(0, top, smVW, smBottom - top, HM_HIT_SOCIAL, 0, NULL);
    for (i = 0; i < 5 && hfMenus[hfOpen][i].title; i++) {
        qboolean over = SM_Over(HM_HIT_MENU, i);

        SM_Fill(x, y, HF_WIDE_W, HF_MENU_ROW, over ? smGold : smRaised, NULL);
        SM_Text(x + HF_MENU_SIZE, SM_Baseline(FONT_DEFAULT, HF_MENU_SIZE, y, HF_MENU_ROW), FONT_DEFAULT, HF_MENU_SIZE,
                over ? hfMenuHoverText : smText, hfMenus[hfOpen][i].title, -1, qfalse);
        SM_Hit(x, y, HF_WIDE_W, HF_MENU_ROW, HM_HIT_MENU, i, NULL);
        y += HF_MENU_ROW;
    }
}

float UI_Home_Header(float y, const char* eyebrow, const char* title) {
    static const vec4_t rule = {0.18f, 0.23f, 0.30f, 0.32f};
    float left = UI_Home_Left();
    float ruleY = y + SM_TITLE_H - SM_Len(2.0f);
    float ruleH = SM_LenBorder(1.0f);
    float glintW = SM_Len(140.0f);
    float sweep = fmodf(SM_AnimTime() * 0.22f, 1.0f);
    float gx = left - glintW + sweep * (HM_CONTAINER_W + glintW * 2.0f);
    smRect_t clip;
    vec4_t gc;
    int i;

    (void)eyebrow;
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(left + SM_Len(6.4f), SM_Baseline(FONT_DEFAULT, 32.0f, y + SM_H1_PAD, SM_H1_LINE), FONT_DEFAULT, 32.0f,
            smText, title, -1, qfalse);
    SM_SetSpacing(0);
    SM_Fill(left, ruleY, HM_CONTAINER_W, ruleH, rule, NULL);
    clip = SM_R(left, ruleY - 1.0f, HM_CONTAINER_W, ruleH + 2.0f);
    for (i = 0; i < 3; i++) {
        gc[0] = 0.486f;
        gc[1] = 0.745f;
        gc[2] = 1.0f;
        gc[3] = i == 1 ? 0.36f : 0.10f;
        SM_Fill(gx + (i - 1) * glintW * 0.30f, ruleY, glintW * (i == 1 ? 0.34f : 0.28f), ruleH, gc, &clip);
    }
    return y + SM_TITLE_H + SM_Len(2.0f);
}

float UI_Home_FrameBottom(void) {
    return smBottom - 30.0f;
}

float UI_Home_BlockTop(float blockHeight) {
    float first = HM_NAV_H;
    float screenTop = -smTop / smScale;
    float bottom = smBottom - (UI_Home_InMatch() ? 38.0f : 0.0f);
    float y = screenTop + (bottom - screenTop - blockHeight) * 0.5f;

    if (y + blockHeight > bottom - 20.0f) {
        y = bottom - 20.0f - blockHeight;
    }
    return y < first ? first : y;
}

void UI_Home_Go(int nav) {
    UI_Home_CloseMenus();
    switch (nav) {
        case HM_NAV_HOME:
            Menus_CloseAll();
            Menus_ActivateByName("main");
            break;
        case HM_NAV_PLAY:
            Menus_CloseAll();
            Menus_ActivateByName("startmatch");
            break;
        case HM_NAV_RANKED:
            Menus_CloseAll();
            Menus_ActivateByName("ranked");
            break;
        case HM_NAV_CHAMPIONS:
            Menus_CloseAll();
            Menus_ActivateByName("champions");
            break;
        case HM_NAV_TRAINING:
            Menus_CloseAll();
            Menus_ActivateByName("training");
            break;
        case HM_NAV_BROWSER:
            Menus_CloseAll();
            Menus_ActivateByName("browser");
            break;
        case HM_NAV_REPLAYS:
            Menus_CloseAll();
            Menus_ActivateByName("demo");
            break;
        case HM_NAV_STATS:
            UI_Stats_Show("");
            break;
        case HM_NAV_MATCHES:
            Menus_CloseAll();
            Menus_ActivateByName("matches");
            break;
        case HM_NAV_SETTINGS:
            Menus_CloseAll();
            Menus_ActivateByName("settings");
            break;
        case HM_NAV_QUIT:
            trap_Cmd_ExecuteText(EXEC_APPEND, "quit\n");
            break;
        default:
            break;
    }
}

qboolean UI_Home_InMatch(void) {
    uiClientState_t cs;

    trap_GetClientState(&cs);
    return cs.connState == CA_ACTIVE;
}

qboolean UI_Home_FriendRightClick(void) {
    const smHit_t* hit = SM_HitAt(smMX, smMY);

    if (!hit || hit->type != HM_HIT_FRIEND) {
        return qfalse;
    }
    UI_Home_ContextOpen(hit->index);
    return qtrue;
}

static void UI_Home_TopTab(int index);
static void UI_Home_ItemActivate(int index);

qboolean UI_Home_NavClick(void) {
    const smHit_t* hit = SM_HitAt(smMX, smMY);

    if (hm2.menu != HM_MENU_MAIN) {
        if (hit && hit->type == HM_HIT_ITEM) {
            UI_Home_ItemActivate(hit->index);
            UI_Home_CloseMenus();
            return qtrue;
        }
        if (hit && hit->type == HM_HIT_OW_TAB) {
            if (hit->index >= 0 && hit->index < HM_TOPBAR_TAB_COUNT) {
                hmChrome.tabPress[hit->index] = 1.0f;
            }
            UI_Home_TopTab(hit->index);
            return qtrue;
        }
        UI_Home_CloseMenus();
        return qtrue;
    }
    if (hfc.open) {
        hfc.open = qfalse;
        if (hit && hit->type == HM_HIT_CONTEXT) {
            UI_Home_ContextDo(hfc.items[hit->index]);
        }
        return qtrue;
    }
    if (hit && hit->type == HM_HIT_FRIEND) {
        UI_Home_ContextOpen(hit->index);
        return qtrue;
    }

    if (hfOpen >= 0) {
        int open = hfOpen;

        hfOpen = -1;
        if (hit && hit->type == HM_HIT_MENU) {
            const hfMenuItem_t* item = &hfMenus[open][hit->index];

            if (item->nav >= 0) {
                UI_Home_Go(item->nav);
            } else if (item->url) {
                trap_Sys_OpenURL(item->url);
            }
        }
        return qtrue;
    }
    if (!hit) {
        return qfalse;
    }
    if (hit->type == HM_HIT_OW_TAB) {
        if (hit->index >= 0 && hit->index < HM_TOPBAR_TAB_COUNT) {
            hmChrome.tabPress[hit->index] = 1.0f;
        }
        UI_Home_TopTab(hit->index);
        return qtrue;
    }
    if (hit->type == HM_HIT_PARTY_RANKED) {
        UI_Home_Go(HM_NAV_RANKED);
        return qtrue;
    }
    if (hit->type == HM_HIT_PARTY_CHAMPION) {
        UI_Home_Go(HM_NAV_CHAMPIONS);
        return qtrue;
    }
    if (hit->type == HM_HIT_PARTY_INVITE) {
        trap_Sys_OpenURL("steam://friends/");
        return qtrue;
    }
    if (hit->type == HM_HIT_PARTY_READY) {
        hm2.partyReady = hm2.partyReady ? qfalse : qtrue;
        return qtrue;
    }
    if (hit->type == HM_HIT_TAB) {
        hfOpen = hit->index;
        return qtrue;
    }
    if (hit->type == HM_HIT_NAV) {
        UI_Home_Go(hit->index);
        return qtrue;
    }
    if (hit->type == HM_HIT_BANNER) {
        if (hit->index == 1) {
            trap_Cmd_ExecuteText(EXEC_APPEND, trap_Cvar_VariableValue("cl_updateAuto") ? "updatedownload\n" : "openupdate\n");
        } else if (hit->index == 2) {
            trap_Cmd_ExecuteText(EXEC_APPEND, "updaterestart\n");
        } else if (hit->index == 3) {
            trap_Cmd_ExecuteText(EXEC_APPEND, "openupdate\n");
        } else {
            trap_Cmd_ExecuteText(EXEC_APPEND, "web_hideBrowser\n");
        }
        return qtrue;
    }
    return qfalse;
}

static void UI_Home_VersionColor(vec4_t color) {
    char hex[16];
    unsigned int rgb = 0xFFCC33;
    int i, n = 0;

    trap_Cvar_VariableStringBuffer("con_colBorder", hex, sizeof(hex));
    for (i = 0; i < 6 && hex[i]; i++) {
        int c = tolower((unsigned char)hex[i]);
        if (c >= '0' && c <= '9') {
            n = n * 16 + (c - '0');
        } else if (c >= 'a' && c <= 'f') {
            n = n * 16 + (c - 'a' + 10);
        } else {
            break;
        }
    }
    if (i == 6) {
        rgb = (unsigned int)n;
    }
    color[0] = ((rgb >> 16) & 0xFF) / 255.0f;
    color[1] = ((rgb >> 8) & 0xFF) / 255.0f;
    color[2] = (rgb & 0xFF) / 255.0f;
    color[3] = 0.45f;
}

static void UI_Home_AnimTick(void) {
    float dt = SM_AnimDt();
    float decay;
    int i;

    if (hmChrome.pageReveal > 0.0f) {
        hmChrome.pageReveal *= expf(-dt * 12.0f);
        if (hmChrome.pageReveal < 0.004f) {
            hmChrome.pageReveal = 0.0f;
        }
    }
    decay = expf(-dt * 6.5f);
    for (i = 0; i < HM_TOPBAR_TAB_COUNT; i++) {
        hmChrome.tabPress[i] *= decay;
        if (hmChrome.tabPress[i] < 0.008f) {
            hmChrome.tabPress[i] = 0.0f;
        }
    }
    hmChrome.champPulse = SM_Approach(hmChrome.champPulse, 0.0f, 3.2f);
    if (hmChrome.champPulse < 0.004f) {
        hmChrome.champPulse = 0.0f;
    }
    hmChrome.sideReveal = SM_Approach(hmChrome.sideReveal, 1.0f, 8.0f);
}

void UI_Home_Banner(void) {
    static const char* const text = "You are currently in-game. Click here to return to your match.";
    float h = 31.5f;
    float y = smBottom - h;
    char version[32];
    char status[16];
    vec4_t fill;
    int index = 0;

    UI_Home_LoadMenu();
    UI_Home_LoadRetail();
    UI_Home_AnimTick();
    if (hmChrome.pageReveal > 0.0f) {
        float top = -smTop / smScale;
        vec4_t fade = {0.0f, 0.0f, 0.0f, 0.45f * SM_Ease(hmChrome.pageReveal)};

        SM_Fill(-1, top, smVW + 2, smBottom - top + 1, fade, NULL);
    }
    UI_Home_DrawColumn();
    UI_Home_DrawDropdown();
    UI_Home_DrawNavMenu();
    UI_Home_DrawContext();
    if (UI_Home_InMatch()) {
        SM_Fill(-1, y, smVW + 2, h, smPrimary, NULL);
        SM_Centered(smVW * 0.5f, SM_Baseline(FONT_SANS, 15, y + 3.75f, 24.0f), 15, smOnPrimary, text, qfalse);
        SM_Hit(0, y, smVW, h, HM_HIT_BANNER, index, NULL);
        return;
    }
    trap_Cvar_VariableStringBuffer("cl_updateVersion", version, sizeof(version));
    trap_Cvar_VariableStringBuffer("cl_updateStatus", status, sizeof(status));
    if (!version[0] || !status[0]) {
        return;
    }
    UI_Home_VersionColor(fill);
    if (!Q_stricmp(status, "latest")) {
        static const vec4_t novaBar = {0.020f, 0.028f, 0.040f, 0.88f};
        SM_Fill(-1, y, smVW + 2, h, novaBar, NULL);
        SM_Fill(-1, y, smVW + 2, 1.0f / smScale, smBorder, NULL);
        SM_Centered(smVW * 0.5f, SM_Baseline(FONT_SANS, 15, y + 4.0f, 24.0f), 15, smText,
                    "IRON VEIL // SYSTEM READY // CLIENT " NOVA_CLIENT_VERSION, qfalse);
        return;
    }
    if (!Q_stricmp(status, "downloading") || !Q_stricmp(status, "installing")) {
        static const vec4_t grey = {0.5f, 0.5f, 0.5f, 0.45f};
        int percent = (int)trap_Cvar_VariableValue("cl_updateProgress");

        percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
        SM_Fill(-1, y, smVW + 2, h, grey, NULL);
        SM_Fill(-1, y, (smVW + 2) * percent / 100.0f, h, fill, NULL);
        SM_Centered(smVW * 0.5f, SM_Baseline(FONT_SANS, 18, y + 3.75f, 24.0f), 18, smText,
                    Q_stricmp(status, "installing") ? va("Downloading " NOVA_CLIENT_NAME " %s... %i%%", version, percent)
                                                    : va("Installing " NOVA_CLIENT_NAME " %s...", version),
                    qfalse);
        return;
    }
    SM_Fill(-1, y, smVW + 2, h, fill, NULL);
    if (!Q_stricmp(status, "LOCKED IN")) {
        index = 2;
        SM_Centered(smVW * 0.5f, SM_Baseline(FONT_SANS, 18, y + 3.75f, 24.0f), 18, smText,
                    va(NOVA_CLIENT_NAME " %s is installed. Click here to restart the game.", version), qfalse);
    } else if (!Q_stricmp(status, "failed")) {
        index = 3;
        SM_Centered(smVW * 0.5f, SM_Baseline(FONT_SANS, 18, y + 3.75f, 24.0f), 18, smText,
                    "The update could not be installed. Click here to download it.", qfalse);
    } else {
        index = 1;
        SM_Centered(smVW * 0.5f, SM_Baseline(FONT_SANS, 18, y + 3.75f, 24.0f), 18, smText,
                    va(NOVA_CLIENT_NAME " %s is available. Click here to %s.", version,
                       trap_Cvar_VariableValue("cl_updateAuto") ? "update" : "download it"),
                    qfalse);
    }
    SM_Hit(0, y, smVW, h, HM_HIT_BANNER, index, NULL);
}

#define HM_ITEM_FONT (SM_Narrow() ? 24.0f : 32.0f)
#define HM_ITEM_PAD SM_Len(HM_ITEM_FONT * 0.5f)
#define HM_ITEM_LINE SM_LineHeight(HM_ITEM_FONT, 1.6f)
#define HM_ITEM_H (HM_ITEM_LINE + 2.0f * HM_ITEM_PAD)
#define HM_ITEM_BORDER SM_LenBorder(3.0f)
#define HM_BACK_GAP SM_Len(HM_ITEM_FONT)
#define HM_LOGO_GAP SM_Len(6.0f)
#define HM_CARD_TOP SM_Len(75.0f)
#define HM_CARD_H SM_Len(75.0f)
#define HM_CARD_PAD SM_Len(7.5f)
#define HM_SELECTOR_TOP SM_Len(155.0f)
#define HM_SELECTOR_H SM_Len(25.0f)
#define HM_LIST_TOP SM_Len(183.0f)
#define HM_TEXT 15.0f

static const vec4_t hmBlack80 = {0.0f, 0.0f, 0.0f, 0.8f};
static const vec4_t hmBlack30 = {0.0f, 0.0f, 0.0f, 0.3f};
static const vec4_t hmWhite = {1.0f, 1.0f, 1.0f, 1.0f};
static const vec4_t hmNameGrey = {106 / 255.0f, 106 / 255.0f, 106 / 255.0f, 1.0f};

typedef struct {
    const char* title;
    int nav;
    int submenu;
    const char* url;
    qboolean back;
} hmItem_t;

static const hmItem_t hmMenus[HM_NUM_MENUS][HM_MAX_ITEMS] = {
    {
        {"DEPLOY", -1, HM_MENU_PLAY, NULL, qfalse},
        {"RANKED", HM_NAV_RANKED, -1, NULL, qfalse},
        {"PROFILE", -1, HM_MENU_STATS, NULL, qfalse},
        {"WORKSHOP", -1, -1, "http://steamcommunity.com/app/282440/workshop", qfalse},
        {"NETWORK", -1, -1, "http://steamcommunity.com/app/282440", qfalse},
        {"SETTINGS", HM_NAV_SETTINGS, -1, NULL, qfalse},
        {"EXIT", HM_NAV_QUIT, -1, NULL, qfalse},
    },
    {
        {"RANKED QUEUE", HM_NAV_RANKED, -1, NULL, qfalse},
        {"OPERATOR SELECT", HM_NAV_CHAMPIONS, -1, NULL, qfalse},
        {"SERVER GRID", HM_NAV_BROWSER, -1, NULL, qfalse},
        {"CREATE ARENA", HM_NAV_PLAY, -1, NULL, qfalse},
        {"TRAINING SIM", HM_NAV_TRAINING, -1, NULL, qfalse},
        {"BACK", -1, HM_MENU_MAIN, NULL, qtrue},
    },
    {
        {"CAREER", HM_NAV_STATS, -1, NULL, qfalse},
        {"MATCH HISTORY", HM_NAV_MATCHES, -1, NULL, qfalse},
        {"REPLAYS", HM_NAV_REPLAYS, -1, NULL, qfalse},
        {"BACK", -1, HM_MENU_MAIN, NULL, qtrue},
    },
};

static void UI_Home_ItemActivate(int index) {
    const hmItem_t* item;
    int menu = hm2.menu;

    if (index < 0 || index >= HM_MAX_ITEMS) {
        UI_Home_CloseMenus();
        return;
    }
    item = &hmMenus[menu][index];
    if (item->submenu >= 0) {
        UI_Home_CloseMenus();
        hm2.menu = item->submenu;
    } else if (item->nav >= 0) {
        UI_Home_Go(item->nav);
    } else if (item->url) {
        UI_Home_CloseMenus();
        trap_Sys_OpenURL(item->url);
    } else {
        UI_Home_CloseMenus();
    }
}

static void UI_Home_TopTab(int index) {
    const hmItem_t* item;
    int target;

    if (index < 0 || index >= HM_MAX_ITEMS) {
        return;
    }
    item = &hmMenus[HM_MENU_MAIN][index];
    if (item->submenu >= 0) {
        target = (hm2.menu == item->submenu) ? HM_MENU_MAIN : item->submenu;
        UI_Home_CloseMenus();
        hm2.menu = target;
    } else if (item->nav >= 0) {
        UI_Home_Go(item->nav);
    } else if (item->url) {
        UI_Home_CloseMenus();
        trap_Sys_OpenURL(item->url);
    }
}

#define HM_GRADIENT_SIDE 256
#define HM_GRADIENT_CACHE 16
static struct {
    qboolean loaded;
    qhandle_t bg, gradient, logo, ranger;
    char bgColor[MAX_CVAR_VALUE_STRING];
    int numGradients;
    byte gradientColor[HM_GRADIENT_CACHE][4];
    qhandle_t gradients[HM_GRADIENT_CACHE];
    int panel;
} hr;

static qboolean UI_Home_ParseBgColor(const char* s, byte* out) {
    float v[4];
    char* end;
    int i;

    for (i = 0; i < 4; i++) {
        while (*s == ' ') {
            s++;
        }
        v[i] = (float)strtod(s, &end);
        if (end == s) {
            return qfalse;
        }
        s = end;
        while (*s == ' ') {
            s++;
        }
        if (i < 3 && *s == '%') {
            v[i] *= 2.55f;
            s++;
            while (*s == ' ') {
                s++;
            }
        }
        if (i < 3) {
            if (*s != ',') {
                return qfalse;
            }
            s++;
        }
    }
    if (*s) {
        return qfalse;
    }
    for (i = 0; i < 3; i++) {
        out[i] = (byte)Com_Clamp(0, 255, floorf(v[i] + 0.5f));
    }
    out[3] = (byte)floorf(Com_Clamp(0, 1, v[3]) * 255.0f + 0.5f);
    return qtrue;
}

static qhandle_t UI_Home_Gradient(const byte* inner) {
    static byte rgba[HM_GRADIENT_SIDE * HM_GRADIENT_SIDE * 4];
    const float outerAlpha = 0.8f;
    float innerAlpha = inner[3] / 255.0f;
    int i, x, y;

    for (i = 0; i < hr.numGradients; i++) {
        if (!memcmp(hr.gradientColor[i], inner, 4)) {
            return hr.gradients[i];
        }
    }
    if (hr.numGradients == HM_GRADIENT_CACHE) {
        return hr.gradient;
    }

    for (y = 0; y < HM_GRADIENT_SIDE; y++) {
        for (x = 0; x < HM_GRADIENT_SIDE; x++) {
            float u = ((x + 0.5f) / HM_GRADIENT_SIDE * 2.0f - 1.0f) / 1.41421356f;
            float v = ((y + 0.5f) / HM_GRADIENT_SIDE * 2.0f - 1.0f) / 1.41421356f;
            float t = sqrtf(u * u + v * v);
            float f = t <= 0.1f ? 0.0f : MIN(1.0f, (t - 0.1f) / 0.9f);
            byte* p = &rgba[(y * HM_GRADIENT_SIDE + x) * 4];

            p[0] = (byte)(inner[0] * (1.0f - f) + 0.5f);
            p[1] = (byte)(inner[1] * (1.0f - f) + 0.5f);
            p[2] = (byte)(inner[2] * (1.0f - f) + 0.5f);
            p[3] = (byte)((innerAlpha + (outerAlpha - innerAlpha) * f) * 255.0f + 0.5f);
        }
    }

    i = hr.numGradients++;
    memcpy(hr.gradientColor[i], inner, 4);
    hr.gradients[i] = trap_R_RegisterShaderFromRaw(va("*uibg_%d_%d_%d_%d", inner[0], inner[1], inner[2], inner[3]), rgba,
                                                   HM_GRADIENT_SIDE, HM_GRADIENT_SIDE);
    return hr.gradients[i];
}

static void UI_Home_UpdateGradient(void) {
    static const byte retail[4] = {210, 96, 30, 36};
    char color[MAX_CVAR_VALUE_STRING];
    byte inner[4];

    trap_Cvar_VariableStringBuffer("ui_bgcolor", color, sizeof(color));
    if (hr.gradient && !strcmp(color, hr.bgColor)) {
        return;
    }
    Q_strncpyz(hr.bgColor, color, sizeof(hr.bgColor));
    if (!color[0]) {
        hr.gradient = UI_Home_Gradient(retail);
    } else if (UI_Home_ParseBgColor(color, inner)) {
        hr.gradient = UI_Home_Gradient(inner);
    } else if (!hr.gradient) {
        hr.gradient = UI_Home_Gradient(retail);
    }
}

static void UI_Home_LoadRetail(void) {
    if (hr.loaded) {
        return;
    }
    hr.loaded = qtrue;
    hr.bg = trap_R_RegisterShaderNoMip("ui/assets/iron_bg.png");
    hr.logo = trap_R_RegisterShaderNoMip("ui/assets/iron_logo.png");
    hr.ranger = 0;
    hr.panel = 1;

    trap_Cvar_Register(NULL, "ui_updateNotesSeen", "", CVAR_TEMP | CVAR_NORESTART);
}

static qhandle_t UI_Home_CustomBackground(void) {
    static char name[MAX_QPATH];
    static qhandle_t pic;

    if (strcmp(name, ui_background.string)) {
        Q_strncpyz(name, ui_background.string, sizeof(name));
        pic = (name[0] && Q_stricmp(name, "retail")) ? trap_R_RegisterShaderNoMip(name) : 0;
    }
    return pic;
}

static void UI_Home_AmbientBackdrop(void) {
    static const struct {
        float x, y, size, phase, speed;
        int color;
    } seeds[14] = {
        {0.07f, 0.16f, 2.2f, 0.3f, 0.21f, 0}, {0.18f, 0.72f, 1.8f, 1.4f, 0.17f, 2},
        {0.31f, 0.24f, 2.6f, 2.2f, 0.25f, 1}, {0.39f, 0.86f, 2.0f, 3.1f, 0.14f, 0},
        {0.46f, 0.12f, 1.6f, 4.0f, 0.19f, 2}, {0.53f, 0.58f, 2.4f, 5.2f, 0.23f, 0},
        {0.61f, 0.31f, 1.9f, 0.9f, 0.16f, 1}, {0.67f, 0.78f, 2.8f, 2.7f, 0.20f, 2},
        {0.74f, 0.19f, 2.0f, 3.8f, 0.24f, 0}, {0.81f, 0.64f, 2.3f, 4.6f, 0.15f, 1},
        {0.88f, 0.37f, 1.7f, 5.8f, 0.22f, 2}, {0.93f, 0.82f, 2.5f, 1.9f, 0.18f, 0},
        {0.24f, 0.47f, 1.5f, 3.4f, 0.13f, 1}, {0.58f, 0.92f, 2.1f, 0.6f, 0.26f, 2}
    };
    static const vec4_t palette[3] = {
        {0.486f, 0.745f, 1.000f, 1.0f},
        {104 / 255.0f, 196 / 255.0f, 150 / 255.0f, 1.0f},
        {0.30f, 0.40f, 0.58f, 1.0f}
    };
    float top = -smTop / smScale;
    float h = smBottom - top;
    float t = SM_AnimTime();
    float px = 1.0f / smScale;
    vec4_t c;
    int i, j, g;

    c[0] = 0.20f;
    c[1] = 0.26f;
    c[2] = 0.34f;
    c[3] = 0.035f;
    for (i = 0; i < 5; i++) {
        float gx = smVW * (i + 1) / 6.0f;

        SM_Fill(gx, top, px, h, c, NULL);
    }
    for (i = 0; i < 4; i++) {
        float gy = top + h * (i + 1) / 5.0f;

        SM_Fill(0, gy, smVW, px, c, NULL);
    }

    for (g = 0; g < 2; g++) {
        const float* pal = palette[g == 0 ? 0 : 2];
        float gx = smVW * (g == 0 ? 0.26f : 0.74f) + sinf(t * (0.11f + 0.04f * g) + g * 2.1f) * smVW * 0.035f;
        float gy = top + h * (g == 0 ? 0.40f : 0.62f) + cosf(t * 0.09f + g * 1.7f) * h * 0.04f;
        float base = smVW * 0.065f;
        float breathe = 0.75f + 0.25f * sinf(t * (0.7f + 0.2f * g) + g * 1.3f);

        c[0] = pal[0];
        c[1] = pal[1];
        c[2] = pal[2];
        for (j = 0; j < 3; j++) {
            float half = base * (1.0f + 0.55f * j);

            c[3] = (0.035f - 0.010f * j) * breathe;
            SM_Fill(gx - half, gy - half, half * 2.0f, half * 2.0f, c, NULL);
        }
    }

    for (i = 0; i < 14; i++) {
        const float* pal = palette[seeds[i].color % 3];
        float x = seeds[i].x * smVW + sinf(t * seeds[i].speed + seeds[i].phase) * SM_Len(24.0f);
        float y = top + seeds[i].y * h + cosf(t * seeds[i].speed * 0.7f + seeds[i].phase * 1.9f) * SM_Len(16.0f);
        float tw = 0.5f + 0.5f * sinf(t * (0.8f + seeds[i].speed * 0.6f) + seeds[i].phase);
        float size = SM_Len(seeds[i].size);

        c[0] = pal[0];
        c[1] = pal[1];
        c[2] = pal[2];
        c[3] = 0.03f + 0.09f * tw;
        if (c[3] > 0.12f) {
            c[3] = 0.12f;
        }
        SM_Fill(x - size * 0.5f, y - size * 0.5f, size, size, c, NULL);
    }

    {
        float sweep = fmodf(t * 0.035f + 0.15f, 1.0f);
        float bx = -SM_Len(160.0f) + sweep * (smVW + SM_Len(320.0f));
        float bw = SM_Len(150.0f);

        c[0] = 0.62f;
        c[1] = 0.80f;
        c[2] = 1.0f;
        for (i = 0; i < 3; i++) {
            c[3] = i == 1 ? 0.040f : 0.018f;
            SM_Fill(bx + (i - 1) * bw * 0.34f, top, bw, h, c, NULL);
        }
    }
}

void UI_Home_RetailBackdrop(void) {
    static const vec4_t ingame = {19 / 255.0f, 68 / 255.0f, 92 / 255.0f, 0.7f};
    float top = -smTop / smScale;
    float x, y, w, h, crop;
    qhandle_t custom;

    UI_Home_LoadRetail();
    if (UI_Home_InMatch()) {
        SM_Fill(-1, top, smVW + 2, smBottom - top + 1, ingame, NULL);
        return;
    }
    SM_FillScreen(smPage);
    custom = UI_Home_CustomBackground();
    if (custom) {
        w = smVW;
        h = smBottom - top;
        if (w / h > 16.0f / 9.0f) {
            crop = (1.0f - (16.0f / 9.0f) / (w / h)) * 0.5f;
            SM_PicPart(0, top, w, h, 0, crop, 1, 1.0f - crop, custom);
        } else {
            crop = (1.0f - (w / h) / (16.0f / 9.0f)) * 0.5f;
            SM_PicPart(0, top, w, h, crop, 0, 1.0f - crop, 1, custom);
        }
        UI_Home_AmbientBackdrop();
        return;
    }
    (void)y;
    (void)x;
    UI_Home_UpdateGradient();
    if (hr.gradient) {
        SM_Pic(0, top, smVW, smBottom - top, hr.gradient, NULL);
    }
    UI_Home_AmbientBackdrop();
}

#define HM_TOPBAR_H SM_Len(88.0f)
#define HM_TOPBAR_TAB_X SM_Len(300.0f)
#define HM_TOPBAR_TAB_Y SM_Len(18.0f)
#define HM_TOPBAR_TAB_W SM_Len(142.0f)
#define HM_TOPBAR_TAB_H SM_Len(48.0f)
#define HM_TOPBAR_TAB_GAP SM_Len(2.0f)

static void UI_Home_TopTabRect(int i, float* x, float* y, float* w, float* h) {
    float gap = HM_TOPBAR_TAB_GAP;
    float tabW = HM_TOPBAR_TAB_W;
    float avail = smVW - HM_TOPBAR_TAB_X - SM_Len(230.0f);
    float fit = (avail - gap * (HM_TOPBAR_TAB_COUNT - 1)) / HM_TOPBAR_TAB_COUNT;

    if (fit < tabW) {
        tabW = fit;
    }
    if (tabW < SM_Len(72.0f)) {
        tabW = SM_Len(72.0f);
    }
    if (x) {
        *x = HM_TOPBAR_TAB_X + (float)i * (tabW + gap);
    }
    if (y) {
        *y = -smTop / smScale + HM_TOPBAR_TAB_Y;
    }
    if (w) {
        *w = tabW;
    }
    if (h) {
        *h = HM_TOPBAR_TAB_H;
    }
}

static const vec4_t lkCyan = {124 / 255.0f, 190 / 255.0f, 1.0f, 1.0f};
static const vec4_t lkPanel = {0.024f, 0.032f, 0.045f, 0.36f};
static const vec4_t lkPanelHi = {0.050f, 0.064f, 0.086f, 0.52f};
static const vec4_t lkTile = {0.032f, 0.042f, 0.058f, 0.34f};
static const vec4_t lkHover = {0.060f, 0.078f, 0.105f, 0.62f};
static const vec4_t lkLine = {0.22f, 0.28f, 0.36f, 0.52f};
static const vec4_t lkLineSoft = {0.18f, 0.23f, 0.30f, 0.32f};
static const vec4_t lkInk = {0.030f, 0.045f, 0.065f, 1.0f};
static const vec4_t lkInkSoft = {0.060f, 0.085f, 0.115f, 1.0f};
static const vec4_t lkMuted = {0.52f, 0.58f, 0.66f, 1.0f};

typedef struct {
    float top;
    float contentTop;
    float bottom;
    float margin;
    float gap;
    float railX;
    float railY;
    float railW;
    float railH;
    float centerX;
    float centerW;
    float rightX;
    float rightW;
} hmLayout_t;

static hmLayout_t UI_Home_Layout(void) {
    hmLayout_t l;

    l.top = -smTop / smScale;
    l.margin = SM_Len(24.0f);
    l.gap = SM_Len(16.0f);
    l.contentTop = l.top + SM_Len(104.0f);
    l.bottom = smBottom - SM_Len(52.0f);
    l.railX = l.margin;
    l.railY = l.contentTop;
    l.railW = smVW * 0.132f;
    l.railH = l.bottom - l.contentTop;
    l.rightW = smVW * 0.212f;
    l.rightX = smVW - l.margin - l.rightW;
    l.centerX = l.railX + l.railW + l.gap;
    l.centerW = l.rightX - l.gap - l.centerX;
    return l;
}

static void UI_Home_DrawLockerBackdrop(void) {
    UI_Theme_Vignette();
}

static void UI_Home_TextCentered(float cx, float baseline, int font, float size, const float* color, const char* text,
                                 qboolean bold) {
    float tw = SM_AdvanceBold(font, size, text, -1, bold);

    SM_Text(cx - tw * 0.5f, baseline, font, size, color, text, -1, bold);
}

static void UI_Home_DrawColumn(void) {
    static const vec4_t bar = {0.010f, 0.014f, 0.020f, 0.78f};
    static const vec4_t tabActive = {0.070f, 0.088f, 0.114f, 0.70f};
    static const vec4_t tabHover = {0.040f, 0.052f, 0.070f, 0.46f};
    static const vec4_t tabPress = {0.486f, 0.745f, 1.000f, 0.16f};
    static const vec4_t sheen = {0.70f, 0.86f, 1.000f, 1.0f};
    float top = -smTop / smScale;
    float barH = HM_TOPBAR_H;
    float logoW = SM_Len(210.0f);
    float logoH = logoW * (240.0f / 1024.0f);
    float tabX, tabY, tabW, tabH;
    float clockW;
    float seasonW;
    float right;
    float t = SM_AnimTime();
    float targetX = 0.0f;
    float targetW = 0.0f;
    int highlight = UI_Home_TopTabActive(hmChrome.activeNav);
    vec4_t c;
    char clockTxt[16];
    char versionLine[64];
    qtime_t ct;
    int i;

    SM_Fill(-1, top, smVW + 2, barH, bar, NULL);
    UI_Home_ColorAlpha(c, tabPress, 1.0f);
    c[3] = 0.14f;
    SM_Fill(-1, top, smVW + 2, SM_Len(1.0f), c, NULL);
    SM_Fill(-1, top + barH - SM_LenBorder(1.0f), smVW + 2, SM_LenBorder(1.0f), lkLine, NULL);
    SM_Fill(-1, top + barH, smVW + 2, SM_LenBorder(1.0f), lkLineSoft, NULL);

    {
        float sweep = fmodf(t * 0.04f + 0.08f, 1.0f);
        float sw = SM_Len(170.0f);
        float sx = -sw + sweep * (smVW + sw * 2.0f);
        smRect_t clip = SM_R(0.0f, top, smVW, barH);

        for (i = 0; i < 3; i++) {
            c[0] = sheen[0];
            c[1] = sheen[1];
            c[2] = sheen[2];
            c[3] = i == 1 ? 0.038f : 0.016f;
            SM_Fill(sx + (i - 1) * sw * 0.32f, top, sw * (i == 1 ? 0.36f : 0.28f), barH, c, &clip);
        }
    }

    {
        float pulse = 0.5f + 0.5f * sinf(t * 1.9f);
        float ax = SM_Len(27.0f);

        c[0] = 0.486f;
        c[1] = 0.745f;
        c[2] = 1.0f;
        c[3] = 0.10f + 0.06f * pulse;
        SM_Fill(ax - SM_Len(5.0f), top + SM_Len(18.0f), SM_Len(12.0f), barH - SM_Len(36.0f), c, NULL);
        SM_Fill(ax, top + SM_Len(22.0f), SM_LenBorder(2.0f), barH - SM_Len(44.0f), smPrimary, NULL);
    }

    if (hr.logo) {
        SM_Pic(SM_Len(36.0f), top + (barH - logoH) * 0.5f - SM_Len(7.0f), logoW, logoH, hr.logo, NULL);
    } else {
        SM_SetSpacing(SM_SPACING_H1);
        SM_Text(SM_Len(42.0f), SM_Baseline(FONT_DEFAULT, 26.0f, top + SM_Len(18.0f), SM_Len(30.0f)), FONT_DEFAULT, 26.0f,
                smText, "IRON VEIL", -1, qtrue);
        SM_SetSpacing(0);
    }
    Com_sprintf(versionLine, sizeof(versionLine), "IRON VEIL // " NOVA_CLIENT_VERSION);
    SM_Text(SM_Len(38.0f), SM_Baseline(FONT_SANS, 7.5f, top + SM_Len(66.0f), SM_Len(12.0f)), FONT_SANS, 7.5f,
            smSubtle, versionLine, -1, qtrue);

    for (i = 0; i < HM_MAX_ITEMS && hmMenus[HM_MENU_MAIN][i].title; i++) {
        if (hmMenus[HM_MENU_MAIN][i].submenu >= 0 && hm2.menu == hmMenus[HM_MENU_MAIN][i].submenu) {
            highlight = i;
            break;
        }
    }
    if (highlight >= 0 && highlight < HM_TOPBAR_TAB_COUNT) {
        UI_Home_TopTabRect(highlight, &targetX, NULL, &targetW, NULL);
    }
    if (!hmChrome.underlineInit) {
        hmChrome.underlineX = targetX;
        hmChrome.underlineW = targetW;
        hmChrome.underlineInit = qtrue;
    } else {
        hmChrome.underlineX = SM_Approach(hmChrome.underlineX, targetX, 18.0f);
        hmChrome.underlineW = SM_Approach(hmChrome.underlineW, targetW, 18.0f);
    }

    for (i = 0; i < HM_MAX_ITEMS; i++) {
        const hmItem_t* item = &hmMenus[HM_MENU_MAIN][i];
        qboolean active;
        float hv;
        float press;
        float inset;

        if (!item->title) {
            break;
        }
        UI_Home_TopTabRect(i, &tabX, &tabY, &tabW, &tabH);
        active = (qboolean)(i == highlight);
        hv = SM_Hover(HM_HIT_OW_TAB, i);
        hmChrome.tabHover[i] = hv;
        press = hmChrome.tabPress[i];
        inset = SM_Len(3.0f) + SM_Len(1.5f) * press;

        if (hv > 0.005f) {
            UI_Home_ColorAlpha(c, tabHover, hv);
            SM_Round(tabX + SM_Len(2.0f), tabY + inset, tabW - SM_Len(4.0f), tabH - inset * 2.0f, SM_RADIUS_SM, c,
                     NULL);
        }
        if (active) {
            UI_Home_ColorAlpha(c, tabActive, 1.0f);
            UI_Home_ColorBlend(c, c, smPrimary, 0.06f + 0.10f * hv);
            SM_Round(tabX + SM_Len(2.0f), tabY + inset, tabW - SM_Len(4.0f), tabH - inset * 2.0f, SM_RADIUS_SM, c,
                     NULL);
            c[0] = 0.486f;
            c[1] = 0.745f;
            c[2] = 1.0f;
            c[3] = 0.08f + 0.10f * hv;
            SM_Fill(tabX + SM_Len(14.0f), tabY + tabH - SM_Len(3.0f), tabW - SM_Len(28.0f), SM_Len(3.0f), c, NULL);
        }
        if (press > 0.01f) {
            UI_Home_ColorAlpha(c, tabPress, press);
            SM_Round(tabX + SM_Len(2.0f), tabY + inset, tabW - SM_Len(4.0f), tabH - inset * 2.0f, SM_RADIUS_SM, c,
                     NULL);
        }

        UI_Home_ColorBlend(c, smMuted, smTextSoft, hv);
        if (active) {
            UI_Home_ColorBlend(c, c, smText, 1.0f);
        }
        SM_Centered(tabX + tabW * 0.5f, SM_Baseline(FONT_DEFAULT, 14.0f, tabY, tabH), 14.0f, c, item->title, qtrue);
        SM_Hit(tabX, tabY, tabW, tabH, HM_HIT_OW_TAB, i, NULL);
    }

    for (i = 0; i < HM_TOPBAR_TAB_COUNT; i++) {
        if (i == highlight || hmChrome.tabHover[i] <= 0.01f || !hmMenus[HM_MENU_MAIN][i].title) {
            continue;
        }
        UI_Home_TopTabRect(i, &tabX, &tabY, &tabW, &tabH);
        c[0] = 0.486f;
        c[1] = 0.745f;
        c[2] = 1.0f;
        c[3] = 0.35f * hmChrome.tabHover[i];
        SM_Fill(tabX + tabW * 0.28f, tabY + tabH - SM_Len(2.0f), tabW * 0.44f, SM_LenBorder(1.0f), c, NULL);
    }

    if (highlight >= 0 && hmChrome.underlineW > 1.0f) {
        UI_Home_TopTabRect(highlight, NULL, &tabY, NULL, &tabH);
        c[0] = 0.486f;
        c[1] = 0.745f;
        c[2] = 1.0f;
        c[3] = 0.16f;
        SM_Fill(hmChrome.underlineX - SM_Len(6.0f), tabY + tabH - SM_Len(5.0f), hmChrome.underlineW + SM_Len(12.0f),
                SM_Len(5.0f), c, NULL);
        SM_Fill(hmChrome.underlineX, tabY + tabH - SM_Len(2.0f), hmChrome.underlineW, SM_Len(2.0f), smPrimary, NULL);
    }

    trap_RealTime(&ct);
    Com_sprintf(clockTxt, sizeof(clockTxt), "%02d:%02d", ct.tm_hour, ct.tm_min);
    clockW = SM_Advance(FONT_SANS, 10.0f, clockTxt, -1);
    seasonW = SM_Advance(FONT_SANS, 10.0f, "ONLINE", -1);
    right = smVW - SM_Len(42.0f);
    {
        float pulse = 0.5f + 0.5f * sinf(t * 2.6f);

        c[0] = smSuccess[0];
        c[1] = smSuccess[1];
        c[2] = smSuccess[2];
        c[3] = 0.10f + 0.12f * pulse;
        SM_Circle(right - SM_Len(5.0f), top + barH * 0.5f, SM_Len(1.5f) + SM_Len(3.5f) * pulse + SM_Len(3.0f), c,
                  NULL);
    }
    SM_Circle(right - SM_Len(5.0f), top + barH * 0.5f, SM_Len(3.0f), smSuccess, NULL);
    SM_Text(right - SM_Len(16.0f) - seasonW, SM_Baseline(FONT_SANS, 10.0f, top, barH), FONT_SANS, 10.0f, smTextSoft,
            "ONLINE", -1, qtrue);
    SM_Text(right - SM_Len(34.0f) - seasonW - clockW, SM_Baseline(FONT_SANS, 10.0f, top, barH), FONT_SANS, 10.0f,
            smMuted, clockTxt, -1, qtrue);
}

static void UI_Home_DrawDropdown(void) {
    float top = -smTop / smScale;
    float dropX = 0.0f;
    int dropTab = -1;
    int menu;
    int n = 0;
    int i;
    qboolean open;
    float alpha, slide, dx, dy, dw, rh;
    vec4_t c;

    open = (qboolean)(hm2.menu != HM_MENU_MAIN);
    if (open) {
        menu = hm2.menu;
        hmChrome.dropMenu = menu;
    } else if (hmChrome.dropMenu >= 0 && hmChrome.dropOpen > 0.001f) {
        menu = hmChrome.dropMenu;
    } else {
        hmChrome.dropOpen = 0.0f;
        hmChrome.dropMenu = -1;
        return;
    }
    if (menu <= HM_MENU_MAIN || menu >= HM_NUM_MENUS) {
        hmChrome.dropOpen = 0.0f;
        hmChrome.dropMenu = -1;
        return;
    }
    hmChrome.dropOpen = SM_Approach(hmChrome.dropOpen, open ? 1.0f : 0.0f, open ? 16.0f : 42.0f);
    if (!open && hmChrome.dropOpen < 0.002f) {
        hmChrome.dropOpen = 0.0f;
        hmChrome.dropMenu = -1;
        return;
    }

    for (i = 0; i < HM_MAX_ITEMS && hmMenus[HM_MENU_MAIN][i].title; i++) {
        if (hmMenus[HM_MENU_MAIN][i].submenu >= 0 && hmMenus[HM_MENU_MAIN][i].submenu == menu) {
            UI_Home_TopTabRect(i, &dropX, NULL, NULL, NULL);
            dropTab = i;
            break;
        }
    }
    if (dropTab < 0) {
        return;
    }
    for (i = 0; i < HM_MAX_ITEMS && hmMenus[menu][i].title; i++) {
        n++;
    }
    if (n <= 0) {
        return;
    }

    alpha = SM_Ease(hmChrome.dropOpen);
    slide = -SM_Len(6.0f) * (1.0f - alpha);
    dx = dropX;
    dy = top + HM_TOPBAR_H + SM_Len(4.0f);
    dw = SM_Len(270.0f);
    rh = SM_Len(34.0f);

    {
        float pdy = dy + slide;

        c[0] = 0.0f;
        c[1] = 0.0f;
        c[2] = 0.0f;
        c[3] = 0.78f * alpha;
        SM_Fill(dx - SM_Len(4.0f), pdy - SM_Len(2.0f) + SM_Len(4.0f), dw + SM_Len(8.0f), n * rh + SM_Len(10.0f), c,
                NULL);
        SM_Fill(dx - SM_Len(2.0f), pdy - SM_Len(2.0f), dw + SM_Len(4.0f), n * rh + SM_Len(8.0f), c, NULL);
        UI_Home_ColorAlpha(c, lkPanel, alpha);
        SM_Fill(dx, pdy, dw, n * rh, c, NULL);
        c[0] = 0.486f;
        c[1] = 0.745f;
        c[2] = 1.0f;
        c[3] = 0.70f * alpha;
        SM_Fill(dx, pdy, dw, SM_LenBorder(1.0f), c, NULL);
        UI_Home_ColorAlpha(c, smBorder, 0.85f * alpha);
        SM_Border(dx, pdy, dw, n * rh, SM_LenBorder(1.0f), c, NULL);

        for (i = 0; i < n; i++) {
            const hmItem_t* item = &hmMenus[menu][i];
            float hv = SM_Hover(HM_HIT_ITEM, i);
            float rowY = pdy + i * rh;
            float finalY = dy + i * rh;

            if (hv > 0.01f) {
                UI_Home_ColorAlpha(c, lkPanelHi, hv);
                SM_Fill(dx, rowY, dw, rh, c, NULL);
                c[0] = 0.486f;
                c[1] = 0.745f;
                c[2] = 1.0f;
                c[3] = hv;
                SM_Fill(dx, rowY, SM_Len(2.0f), rh, c, NULL);
            }
            UI_Home_ColorBlend(c, smTextSoft, smText, hv);
            c[3] *= alpha;
            SM_Text(dx + SM_Len(16.0f), SM_Baseline(FONT_DEFAULT, 13.0f, rowY, rh), FONT_DEFAULT, 13.0f, c, item->title,
                    -1, qtrue);
            if (open) {
                SM_Hit(dx, finalY, dw, rh, HM_HIT_ITEM, i, NULL);
            }
        }
    }
}

qhandle_t UI_Home_Face(void) {
    char model[MAX_QPATH];
    char* slash;
    qhandle_t avatar = SM_Avatar("");

    if (avatar) {
        return avatar;
    }
    trap_Cvar_VariableStringBuffer("model", model, sizeof(model));
    slash = strchr(model, '/');
    if (slash) {
        *slash = '\0';
    }
    if (!model[0]) {
        Q_strncpyz(model, "sarge", sizeof(model));
    }
    if (Q_stricmp(model, hm2.faceModel)) {
        Q_strncpyz(hm2.faceModel, model, sizeof(hm2.faceModel));
        hm2.face = trap_R_RegisterShaderNoMip(va("models/players/%s/icon_default", model));
    }
    return hm2.face;
}

static int UI_Home_ChampionCurrent(void) {
    char value[16];
    char model[MAX_QPATH];
    int id;

    trap_Cvar_VariableStringBuffer("champion", value, sizeof(value));
    id = atoi(value);
    if (id > CHAMPION_NONE && id < CHAMPION_COUNT) {
        return id;
    }
    trap_Cvar_VariableStringBuffer("model", model, sizeof(model));
    return BG_ChampionForModel(model);
}

static void UI_Home_ChampionApply(int id) {
    const championDef_t* def;
    const char* model;
    const char* head;
    int prev = UI_Home_ChampionCurrent();

    if (id < CHAMPION_NONE || id >= CHAMPION_COUNT) {
        id = CHAMPION_NONE;
    }
    def = BG_Champion(id);
    if (id == CHAMPION_NONE || !def->model || !def->model[0]) {
        model = "bitterman/default";
        head = "bitterman";
    } else {
        model = def->model;
        head = def->model;
    }
    trap_Cvar_Set("champion", va("%d", id));
    trap_Cvar_Set("model", model);
    trap_Cvar_Set("headmodel", head);
    trap_Cvar_Set("team_model", model);
    trap_Cvar_Set("team_headmodel", head);
    if (prev != id) {
        hmChrome.champPulse = 1.0f;
        hmChrome.lastChampId = id;
    }
}

static void UI_Home_ChampionStep(int delta) {
    int id = UI_Home_ChampionCurrent() + delta;

    if (id < 0) {
        id = CHAMPION_COUNT - 1;
    } else if (id >= CHAMPION_COUNT) {
        id = 0;
    }
    UI_Home_ChampionApply(id);
}

static void UI_Home_ChampionTag(int id, char* out, int size) {
    const char* name = BG_Champion(id)->name;
    int n = 0;
    int letters = 0;

    if (!out || size <= 0) {
        return;
    }
    while (name && *name && n < size - 1 && letters < 3) {
        char c = *name++;

        if (c >= 'a' && c <= 'z') {
            out[n++] = (char)(c - 'a' + 'A');
            letters++;
        } else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            out[n++] = c;
            letters++;
        }
    }
    if (!n) {
        out[n++] = 'C';
        out[n++] = 'H';
    }
    out[n] = '\0';
}

static qhandle_t UI_Home_ChampionIcon(int id) {
    static struct {
        qhandle_t icon[CHAMPION_COUNT];
        qboolean tried[CHAMPION_COUNT];
    } cache;
    const championDef_t* def;
    const char* model;
    char path[MAX_QPATH];

    if (id < 0 || id >= CHAMPION_COUNT) {
        return 0;
    }
    if (!cache.tried[id]) {
        cache.tried[id] = qtrue;
        def = BG_Champion(id);
        model = (def && def->model && def->model[0]) ? def->model : "bitterman";
        Com_sprintf(path, sizeof(path), "models/players/%s/icon_default", model);
        cache.icon[id] = trap_R_RegisterShaderNoMip(path);
    }
    return cache.icon[id];
}

static float UI_Home_FitSize(int font, float preferred, float minimum, const char* text, float width, qboolean bold) {
    float adv = SM_AdvanceBold(font, preferred, text, -1, bold);
    float size = preferred;

    if (adv > width && adv > 0.0f) {
        size = preferred * width / adv;
        if (size < minimum) {
            size = minimum;
        }
    }
    return size;
}

static int UI_Home_DrawWrapped(const char* text, float x, float y, float width, int font, float size,
                               const float* color, int maxLines, float lineH) {
    int starts[SM_MAX_LINES];
    int lens[SM_MAX_LINES];
    int lines;
    int i;

    if (!text || !text[0]) {
        return 0;
    }
    lines = SM_Wrap(font, size, text, width, starts, lens);
    if (lines > maxLines) {
        lines = maxLines;
    }
    if (lines > SM_MAX_LINES) {
        lines = SM_MAX_LINES;
    }
    for (i = 0; i < lines; i++) {
        SM_Text(x, SM_Baseline(font, size, y + i * lineH, lineH), font, size, color, text + starts[i], lens[i], qfalse);
    }
    return lines;
}

static const char* UI_Home_ChampionClass(int id) {
    const championDef_t* def = BG_Champion(id);

    if (def->ability == CHAMPION_ABILITY_NONE) {
        return "CLASS // RECRUIT FRAME";
    }
    if (BG_ChampionStartArmor(id) >= 100 || def->speedScale <= 0.93f) {
        return "CLASS // HEAVY ASSAULT";
    }
    if (def->speedScale >= 1.08f) {
        return "CLASS // RECON STRIKER";
    }
    return "CLASS // VANGUARD";
}

static void UI_Home_ChampionSilhouette(float cx, float top, float size, const float* color, const float* accent) {
    float headW = size * 0.27f;
    float headH = size * 0.30f;
    float shoulderTop = top + headH + size * 0.07f;
    float shoulderH = size * 0.43f;
    int i;

    for (i = 0; i < 8; i++) {
        float t = (i + 0.5f) / 8.0f;
        float k = (t - 0.5f) * 2.0f;
        float w = headW * sqrtf(1.0f - k * k);

        SM_Fill(cx - w * 0.5f, top + headH * i / 8.0f, w, headH / 8.0f + 0.5f, color, NULL);
    }
    SM_Fill(cx - size * 0.065f, top + headH * 0.88f, size * 0.13f, size * 0.10f, color, NULL);
    for (i = 0; i < 14; i++) {
        float t = (i + 0.5f) / 14.0f;
        float w = size * (0.32f + 0.44f * t);

        SM_Fill(cx - w * 0.5f, shoulderTop + shoulderH * i / 14.0f, w, shoulderH / 14.0f + 0.5f, color, NULL);
    }
    SM_Fill(cx - size * 0.20f, shoulderTop + shoulderH * 0.42f, size * 0.40f, SM_LenBorder(2.0f), accent, NULL);
    SM_Fill(cx - size * 0.12f, shoulderTop + shoulderH * 0.58f, size * 0.24f, SM_LenBorder(2.0f), accent, NULL);
}

static void UI_Home_DrawChampionPortrait(float x, float y, float w, float h, int id) {
    static const vec4_t sil = {0.075f, 0.10f, 0.14f, 0.90f};
    static const vec4_t strip = {0.010f, 0.014f, 0.020f, 0.62f};
    const championDef_t* def = BG_Champion(id);
    qhandle_t icon = UI_Home_ChampionIcon(id);
    char tag[8];
    char idxTxt[24];
    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float iconSize;
    float ix;
    float iy;

    UI_Home_ChampionTag(id, tag, sizeof(tag));
    SM_Fill(x, y, w, h, lkTile, NULL);
    iconSize = (w < h ? w : h) * 0.84f;
    if (iconSize > w * 0.80f) {
        iconSize = w * 0.80f;
    }
    ix = cx - iconSize * 0.5f;
    iy = cy - iconSize * 0.5f - SM_Len(4.0f);
    if (icon) {
        SM_Pic(ix, iy, iconSize, iconSize, icon, NULL);
    } else {
        float tagSize = iconSize * 0.28f;

        UI_Home_ChampionSilhouette(cx, cy - iconSize * 0.52f, iconSize, sil, smPrimary);
        if (tagSize < 28.0f) {
            tagSize = 28.0f;
        }
        UI_Home_TextCentered(cx, SM_Baseline(FONT_DEFAULT, tagSize, cy - tagSize * 0.30f, tagSize * 1.05f), FONT_DEFAULT,
                             tagSize, smText, tag, qtrue);
    }

    SM_Text(x + SM_Len(12.0f), SM_Baseline(FONT_SANS, 8.5f, y + SM_Len(10.0f), SM_Len(14.0f)), FONT_SANS, 8.5f,
            smPrimary, "LIVE CHAMPION", -1, qtrue);
    Com_sprintf(idxTxt, sizeof(idxTxt), "%02d / %02d", id + 1, CHAMPION_COUNT);
    SM_Text(x + w - SM_Len(12.0f) - SM_Advance(FONT_SANS, 8.5f, idxTxt, -1),
            SM_Baseline(FONT_SANS, 8.5f, y + SM_Len(10.0f), SM_Len(14.0f)), FONT_SANS, 8.5f, smMuted, idxTxt, -1, qtrue);

    SM_Fill(x, y + h - SM_Len(42.0f), w, SM_Len(42.0f), strip, NULL);
    SM_Text(x + SM_Len(12.0f), SM_Baseline(FONT_DEFAULT, 16.0f, y + h - SM_Len(42.0f), SM_Len(42.0f)), FONT_DEFAULT,
            16.0f, smText, def->name, SM_Fit(FONT_DEFAULT, 16.0f, def->name, w - SM_Len(82.0f)), qtrue);
    SM_Text(x + w - SM_Len(12.0f) - SM_Advance(FONT_SANS, 8.5f, "EQUIPPED", -1),
            SM_Baseline(FONT_SANS, 8.5f, y + h - SM_Len(42.0f), SM_Len(42.0f)), FONT_SANS, 8.5f, smSuccess, "EQUIPPED",
            -1, qtrue);
}

static void UI_Home_DrawChampionSelector(float x, float y, float w, float h, int cur) {
    static const vec4_t card = {0.038f, 0.048f, 0.064f, 0.30f};
    static const vec4_t cardHover = {0.075f, 0.095f, 0.125f, 0.48f};
    static const vec4_t cardActive = {0.115f, 0.145f, 0.185f, 0.62f};
    static const vec4_t arrowBg = {0.040f, 0.052f, 0.070f, 0.26f};
    static const vec4_t arrowHover = {0.090f, 0.115f, 0.150f, 0.46f};
    float pad = SM_Len(14.0f);
    float headerH = SM_Len(28.0f);
    float cardsY = y + headerH;
    float cardsH = h - headerH - SM_Len(10.0f);
    float arrowW = SM_Len(38.0f);
    float listX = x + pad + arrowW + SM_Len(8.0f);
    float listW = w - 2.0f * pad - 2.0f * arrowW - SM_Len(16.0f);
    float cardGap = SM_Len(8.0f);
    float cardW = (listW - 4.0f * cardGap) / 5.0f;
    float arrowY = cardsY;
    float prevHv = SM_Ease(SM_Hover(HM_HIT_CHAMP_PREV, 0));
    float nextHv = SM_Ease(SM_Hover(HM_HIT_CHAMP_NEXT, 0));
    int count = 5;
    int start = cur - count / 2;
    int i;
    vec4_t c;
    char idxTxt[24];

    if (start < 0) {
        start = 0;
    }
    if (start > CHAMPION_COUNT - count) {
        start = CHAMPION_COUNT - count;
    }

    SM_Text(x + pad, SM_Baseline(FONT_SANS, 9.0f, y, headerH), FONT_SANS, 9.0f, smMuted,
            "CHAMPION ROSTER // SELECT ACTIVE", -1, qtrue);
    Com_sprintf(idxTxt, sizeof(idxTxt), "%02d / %02d", cur + 1, CHAMPION_COUNT);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 9.0f, idxTxt, -1), SM_Baseline(FONT_SANS, 9.0f, y, headerH), FONT_SANS,
            9.0f, smMuted, idxTxt, -1, qtrue);

    UI_Home_ColorBlend(c, arrowBg, arrowHover, prevHv);
    SM_Fill(x + pad, arrowY, arrowW, cardsH, c, NULL);
    if (prevHv > 0.01f) {
        UI_Home_ColorAlpha(c, smPrimary, prevHv);
        SM_Fill(x + pad, arrowY, SM_Len(2.0f), cardsH, c, NULL);
    }
    UI_Home_ColorBlend(c, smMuted, smText, prevHv);
    UI_Home_TextCentered(x + pad + arrowW * 0.5f - SM_Len(2.0f) * prevHv,
                         SM_Baseline(FONT_DEFAULT, 22.0f, arrowY, cardsH), FONT_DEFAULT, 22.0f, c, "<", qtrue);
    SM_Hit(x + pad, arrowY, arrowW, cardsH, HM_HIT_CHAMP_PREV, 0, NULL);

    UI_Home_ColorBlend(c, arrowBg, arrowHover, nextHv);
    SM_Fill(x + w - pad - arrowW, arrowY, arrowW, cardsH, c, NULL);
    if (nextHv > 0.01f) {
        UI_Home_ColorAlpha(c, smPrimary, nextHv);
        SM_Fill(x + w - pad - SM_Len(2.0f), arrowY, SM_Len(2.0f), cardsH, c, NULL);
    }
    UI_Home_ColorBlend(c, smMuted, smText, nextHv);
    UI_Home_TextCentered(x + w - pad - arrowW * 0.5f + SM_Len(2.0f) * nextHv,
                         SM_Baseline(FONT_DEFAULT, 22.0f, arrowY, cardsH), FONT_DEFAULT, 22.0f, c, ">", qtrue);
    SM_Hit(x + w - pad - arrowW, arrowY, arrowW, cardsH, HM_HIT_CHAMP_NEXT, 0, NULL);

    for (i = 0; i < count; i++) {
        int id = start + i;
        const championDef_t* def = BG_Champion(id);
        qhandle_t icon = UI_Home_ChampionIcon(id);
        qboolean active = (qboolean)(id == cur);
        float hv = SM_Ease(SM_Hover(HM_HIT_CHAMP_CARD, id));
        float cx = listX + i * (cardW + cardGap);
        float ic = SM_Len(42.0f);
        float icx = cx + SM_Len(10.0f);
        float icy = cardsY + SM_Len(26.0f);
        float tx = icx + ic + SM_Len(8.0f);
        float tw = cx + cardW - tx - SM_Len(8.0f);
        float fs;
        char tag[8];

        UI_Home_ColorBlend(c, card, cardHover, hv);
        if (active) {
            UI_Home_ColorBlend(c, c, cardActive, 0.82f);
        }
        SM_Fill(cx, cardsY, cardW, cardsH, c, NULL);
        if (active) {
            UI_Home_ColorBlend(c, smPrimary, smText, hv * 0.4f);
            SM_Border(cx, cardsY, cardW, cardsH, SM_LenBorder(1.0f), c, NULL);
            c[0] = 0.486f;
            c[1] = 0.745f;
            c[2] = 1.0f;
            c[3] = 0.80f + 0.20f * hv;
            SM_Fill(cx, cardsY, SM_Len(2.0f), cardsH, c, NULL);
        } else if (hv > 0.01f) {
            UI_Home_ColorAlpha(c, lkLine, hv);
            SM_Border(cx, cardsY, cardW, cardsH, SM_LenBorder(1.0f), c, NULL);
            c[0] = 0.486f;
            c[1] = 0.745f;
            c[2] = 1.0f;
            c[3] = 0.55f * hv;
            SM_Fill(cx, cardsY, SM_Len(2.0f), cardsH, c, NULL);
            c[3] = 0.12f * hv;
            SM_Fill(cx, cardsY, cardW, SM_Len(2.0f), c, NULL);
        }
        Com_sprintf(idxTxt, sizeof(idxTxt), "%02d", id + 1);
        SM_Text(cx + SM_Len(10.0f), SM_Baseline(FONT_SANS, 8.0f, cardsY + SM_Len(5.0f), SM_Len(12.0f)), FONT_SANS, 8.0f,
                active ? smGold : smSubtle, idxTxt, -1, qtrue);
        if (active) {
            SM_Text(cx + cardW - SM_Len(10.0f) - SM_Advance(FONT_SANS, 7.5f, "ACTIVE", -1),
                    SM_Baseline(FONT_SANS, 7.5f, cardsY + SM_Len(5.0f), SM_Len(12.0f)), FONT_SANS, 7.5f, lkCyan, "ACTIVE",
                    -1, qtrue);
        }

        if (icon) {
            SM_Pic(icx, icy, ic, ic, icon, NULL);
        } else {
            UI_Home_ChampionTag(id, tag, sizeof(tag));
            SM_Fill(icx, icy, ic, ic, lkPanel, NULL);
            SM_Fill(icx, icy, ic, 2.0f, active ? smPrimary : lkLine, NULL);
            UI_Home_TextCentered(icx + ic * 0.5f, SM_Baseline(FONT_DEFAULT, 15.0f, icy, ic), FONT_DEFAULT, 15.0f,
                                 active ? smText : lkMuted, tag, qtrue);
        }

        fs = UI_Home_FitSize(FONT_DEFAULT, 13.0f, 9.0f, def->name, tw, qtrue);
        SM_Text(tx, SM_Baseline(FONT_DEFAULT, fs, icy - SM_Len(2.0f), SM_Len(18.0f)), FONT_DEFAULT, fs,
                active ? smText : smTextSoft, def->name, SM_Fit(FONT_DEFAULT, fs, def->name, tw), qtrue);
        SM_Text(tx, SM_Baseline(FONT_SANS, 8.0f, icy + SM_Len(18.0f), SM_Len(12.0f)), FONT_SANS, 8.0f,
                active ? smGold : lkMuted, def->abilityName, SM_Fit(FONT_SANS, 8.0f, def->abilityName, tw), qfalse);

        Com_sprintf(idxTxt, sizeof(idxTxt), "%d HP // %d AP", BG_ChampionStartHealth(id), BG_ChampionStartArmor(id));
        SM_Text(cx + SM_Len(10.0f), SM_Baseline(FONT_SANS, 8.0f, cardsY + cardsH - SM_Len(21.0f), SM_Len(14.0f)),
                FONT_SANS, 8.0f, active ? lkCyan : smSubtle, idxTxt, SM_Fit(FONT_SANS, 8.0f, idxTxt, cardW - SM_Len(20.0f)),
                qtrue);
        SM_Hit(cx, cardsY, cardW, cardsH, HM_HIT_CHAMP_CARD, id, NULL);
    }
}

static void UI_Home_DrawCta(float x, float y, float w, float h) {
    static const vec4_t accent = {0.486f, 0.745f, 1.000f, 1.0f};
    static const vec4_t accentHover = {0.620f, 0.820f, 1.000f, 1.0f};
    static const vec4_t btnDark = {0.038f, 0.050f, 0.068f, 0.38f};
    static const vec4_t btnHover = {0.080f, 0.102f, 0.135f, 0.56f};
    float gap = SM_Len(12.0f);
    float avail = w - 2.0f * gap;
    float pw = avail * 0.54f;
    float rw = avail * 0.28f;
    float cw = avail - pw - rw;
    float px = x;
    float rx = px + pw + gap;
    float cx = rx + rw + gap;
    float hvPlay = SM_Hover(HM_HIT_NAV, HM_NAV_PLAY);
    float hvRank = SM_Hover(HM_HIT_NAV, HM_NAV_RANKED);
    float hvChamp = SM_Hover(HM_HIT_PARTY_CHAMPION, 0);
    float ePlay = SM_Ease(hvPlay);
    float eRank = SM_Ease(hvRank);
    float eChamp = SM_Ease(hvChamp);
    float arrowNudge = SM_Len(4.0f) * ePlay;
    float sweep = fmodf(SM_AnimTime() * 0.55f + 0.1f, 1.0f);
    float sheenX = px - SM_Len(120.0f) + sweep * (pw + SM_Len(240.0f));
    float rankSheenX = rx - SM_Len(90.0f) + sweep * (rw + SM_Len(180.0f));
    float champSheenX = cx - SM_Len(80.0f) + sweep * (cw + SM_Len(160.0f));
    smRect_t clip;
    vec4_t c;
    char sub[96];

    hmChrome.ctaHover[0] = hvPlay;
    hmChrome.ctaHover[1] = hvRank;
    hmChrome.ctaHover[2] = hvChamp;

    UI_Home_ColorBlend(c, accent, accentHover, ePlay);
    SM_Fill(px, y, pw, h, c, NULL);
    clip = SM_R(px, y, pw, h);
    if (ePlay > 0.01f) {
        c[0] = 1.0f;
        c[1] = 1.0f;
        c[2] = 1.0f;
        c[3] = 0.18f * ePlay;
        SM_Fill(sheenX, y, SM_Len(42.0f), h, c, &clip);
        SM_Fill(sheenX + SM_Len(48.0f), y, SM_Len(8.0f), h, c, &clip);
    }
    SM_Text(px + SM_Len(22.0f), SM_Baseline(FONT_DEFAULT, 30.0f, y + SM_Len(7.0f), SM_Len(36.0f)), FONT_DEFAULT, 30.0f,
            lkInk, "DEPLOY", -1, qtrue);
    SM_Text(px + SM_Len(22.0f), SM_Baseline(FONT_SANS, 9.0f, y + SM_Len(44.0f), SM_Len(16.0f)), FONT_SANS, 9.0f,
            lkInkSoft, "QUICK MATCH // START ARENA", -1, qtrue);
    SM_Text(px + pw - SM_Len(28.0f) - SM_Advance(FONT_DEFAULT, 20.0f, ">", -1) + arrowNudge,
            SM_Baseline(FONT_DEFAULT, 20.0f, y, h), FONT_DEFAULT, 20.0f, lkInk, ">", -1, qtrue);
    SM_Hit(px, y, pw, h, HM_HIT_NAV, HM_NAV_PLAY, NULL);

    UI_Home_ColorBlend(c, btnDark, btnHover, eRank);
    SM_Fill(rx, y, rw, h, c, NULL);
    clip = SM_R(rx, y, rw, h);
    if (eRank > 0.01f) {
        c[0] = 0.62f;
        c[1] = 0.82f;
        c[2] = 1.0f;
        c[3] = 0.12f * eRank;
        SM_Fill(rankSheenX, y, SM_Len(40.0f), h, c, &clip);
        UI_Home_ColorAlpha(c, smPrimary, eRank);
        SM_Fill(rx, y, SM_Len(2.0f), h, c, NULL);
    }
    UI_Home_ColorBlend(c, smText, smPrimary, eRank);
    SM_Text(rx + SM_Len(18.0f), SM_Baseline(FONT_DEFAULT, 22.0f, y + SM_Len(7.0f), SM_Len(30.0f)), FONT_DEFAULT, 22.0f,
            c, "RANKED", -1, qtrue);
    SM_Text(rx + SM_Len(18.0f), SM_Baseline(FONT_SANS, 8.5f, y + SM_Len(43.0f), SM_Len(15.0f)), FONT_SANS, 8.5f, smMuted,
            "SEASON 01 // SKILL LADDER", SM_Fit(FONT_SANS, 8.5f, "SEASON 01 // SKILL LADDER", rw - SM_Len(46.0f)), qtrue);
    UI_Home_ColorBlend(c, smMuted, smPrimary, eRank);
    SM_Text(rx + rw - SM_Len(16.0f) - SM_Advance(FONT_DEFAULT, 18.0f, ">", -1) + SM_Len(3.0f) * eRank,
            SM_Baseline(FONT_DEFAULT, 18.0f, y, h), FONT_DEFAULT, 18.0f, c, ">", -1, qtrue);
    SM_Hit(rx, y, rw, h, HM_HIT_NAV, HM_NAV_RANKED, NULL);

    UI_Home_ColorBlend(c, btnDark, btnHover, eChamp);
    SM_Fill(cx, y, cw, h, c, NULL);
    clip = SM_R(cx, y, cw, h);
    if (eChamp > 0.01f) {
        c[0] = 0.62f;
        c[1] = 0.82f;
        c[2] = 1.0f;
        c[3] = 0.12f * eChamp;
        SM_Fill(champSheenX, y, SM_Len(36.0f), h, c, &clip);
        UI_Home_ColorAlpha(c, smPrimary, eChamp);
        SM_Fill(cx, y, SM_Len(2.0f), h, c, NULL);
    }
    UI_Home_ColorBlend(c, smText, smPrimary, eChamp);
    SM_Text(cx + SM_Len(16.0f), SM_Baseline(FONT_DEFAULT, 17.0f, y + SM_Len(9.0f), SM_Len(24.0f)), FONT_DEFAULT, 17.0f,
            c, "ROSTER", -1, qtrue);
    Com_sprintf(sub, sizeof(sub), "%s", UI_Champion_CurrentName());
    SM_Text(cx + SM_Len(12.0f), SM_Baseline(FONT_SANS, 8.0f, y + SM_Len(41.0f), SM_Len(15.0f)), FONT_SANS, 8.0f, lkMuted,
            sub, SM_Fit(FONT_SANS, 8.0f, sub, cw - SM_Len(24.0f)), qfalse);
    SM_Hit(cx, y, cw, h, HM_HIT_PARTY_CHAMPION, 0, NULL);
}

static void UI_Home_DrawCard(float x, float y, float w, float h) {
    static const vec4_t cardBg = {0.028f, 0.036f, 0.050f, 0.34f};
    static const vec4_t inner = {0.040f, 0.052f, 0.070f, 0.34f};
    char name[MAX_CVAR_VALUE_STRING];
    const char* display;
    char rank[96];
    char initial[8];
    float pad = SM_Len(14.0f);
    float av = SM_Len(70.0f);
    float ax = x + pad;
    float ay = y + SM_Len(32.0f);
    float tx = ax + av + SM_Len(12.0f);
    float tw = x + w - pad - tx;
    float stripY = y + h - SM_Len(42.0f);
    float nameSize;
    const char* status;
    const float* statusColor;
    qhandle_t face;

    SM_Fill(x, y, w, h, cardBg, NULL);
    SM_Fill(x + pad, y + SM_Len(28.0f), w - 2.0f * pad, 1.0f / smScale, lkLineSoft, NULL);

    SM_Text(x + pad, SM_Baseline(FONT_SANS, 9.5f, y + SM_Len(11.0f), SM_Len(14.0f)), FONT_SANS, 9.5f, smPrimary,
            "OPERATOR PROFILE", -1, qtrue);

    SM_Fill(ax - 2.0f, ay - 2.0f, av + 4.0f, av + 4.0f, lkLine, NULL);
    SM_Fill(ax, ay, av, av, smField, NULL);
    face = UI_Home_Face();
    trap_Cvar_VariableStringBuffer("name", name, sizeof(name));
    display = name[0] ? name : "Player";
    if (face) {
        SM_Pic(ax, ay, av, av, face, NULL);
    } else {
        unsigned char c = (unsigned char)name[0];

        if (c >= 32 && c < 128) {
            initial[0] = (char)c;
            initial[1] = '\0';
        } else {
            Q_strncpyz(initial, "P", sizeof(initial));
        }
        UI_Home_TextCentered(ax + av * 0.5f, SM_Baseline(FONT_DEFAULT, 28.0f, ay, av), FONT_DEFAULT, 28.0f, smText, initial,
                             qtrue);
    }

    nameSize = UI_Home_FitSize(FONT_DEFAULT, 21.0f, 13.0f, display, tw, qtrue);
    SM_Text(tx, SM_Baseline(FONT_DEFAULT, nameSize, ay, SM_LineHeight(nameSize, 1.15f)), FONT_DEFAULT, nameSize, smText,
            display, SM_Fit(FONT_DEFAULT, nameSize, display, tw), qtrue);

    Com_sprintf(rank, sizeof(rank), "%s  //  %d", UI_Ranked_PlayerTier(), UI_Ranked_PlayerRating());
    SM_Text(tx, SM_Baseline(FONT_SANS, 10.5f, ay + SM_Len(30.0f), SM_Len(18.0f)), FONT_SANS, 10.5f, smGold, rank,
            SM_Fit(FONT_SANS, 10.5f, rank, tw), qtrue);
    SM_Circle(tx + SM_Len(4.0f), ay + SM_Len(58.0f), SM_Len(2.5f), smSuccess, NULL);
    SM_Text(tx + SM_Len(12.0f), SM_Baseline(FONT_SANS, 9.0f, ay + SM_Len(50.0f), SM_Len(16.0f)), FONT_SANS, 9.0f,
            smTextSoft, "SEASON 01 // ONLINE", -1, qtrue);

    SM_Fill(x + pad, stripY, w - 2.0f * pad, SM_Len(30.0f), inner, NULL);
    SM_Fill(x + pad, stripY, 2.0f, SM_Len(30.0f), hm2.partyReady ? smSuccess : lkCyan, NULL);
    SM_Text(x + pad + SM_Len(10.0f), SM_Baseline(FONT_SANS, 8.5f, stripY + SM_Len(2.0f), SM_Len(26.0f)), FONT_SANS, 8.5f,
            lkMuted, "QUEUE STATUS", -1, qtrue);
    status = hm2.partyReady ? "LOCKED IN // READY" : "STANDBY // SOLO";
    statusColor = hm2.partyReady ? smSuccess : smTextSoft;
    SM_Text(x + w - pad - SM_Len(10.0f) - SM_Advance(FONT_SANS, 9.0f, status, -1),
            SM_Baseline(FONT_SANS, 9.0f, stripY + SM_Len(2.0f), SM_Len(26.0f)), FONT_SANS, 9.0f, statusColor, status, -1,
            qtrue);
}

static int UI_Home_FriendRank(const uiFriend_t* f) {
    return f->sameGame ? 0 : f->playing ? 1 : 2;
}

static qboolean UI_Home_FriendBefore(const uiFriend_t* a, const uiFriend_t* b) {
    int ra = UI_Home_FriendRank(a);
    int rb = UI_Home_FriendRank(b);

    if (ra != rb) {
        return (qboolean)(ra < rb);
    }
    return (qboolean)(Q_stricmp(a->name, b->name) < 0);
}

static void UI_Home_FriendRefresh(void) {
    int total;
    int i;

    if (hvf.updated && uiInfo.uiDC.realTime - hvf.updated < 2000) {
        return;
    }
    hvf.updated = uiInfo.uiDC.realTime ? uiInfo.uiDC.realTime : 1;
    hvf.count = 0;

    total = trap_SteamFriendCount();
    for (i = 0; i < total; i++) {
        uiFriend_t fr;
        int j;

        if (!trap_SteamFriendGet(i, &fr) || fr.state == 0) {
            continue;
        }
        if (hvf.count == HV_MAX_FRIENDS) {
            if (!UI_Home_FriendBefore(&fr, &hvf.list[hvf.count - 1])) {
                continue;
            }
            hvf.count--;
        }
        for (j = hvf.count; j > 0 && UI_Home_FriendBefore(&fr, &hvf.list[j - 1]); j--) {
            hvf.list[j] = hvf.list[j - 1];
            hvf.index[j] = hvf.index[j - 1];
        }
        hvf.list[j] = fr;
        hvf.index[j] = i;
        hvf.count++;
    }
}

static const char* UI_Home_FriendDoing(const uiFriend_t* f) {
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
        case 2:
            return "Busy";
        case 3:
            return "Away";
        case 4:
            return "Snooze";
        case 5:
            return "Looking to Trade";
        case 6:
            return "Looking to Play";
        default:
            return "Online";
    }
}

static void UI_Home_DrawFriends(float x, float y, float w, float h) {
    static const vec4_t rowOver = {30 / 255.0f, 30 / 255.0f, 30 / 255.0f, 1.0f};
    static const vec4_t inQuake = {1.0f, 1.0f, 0.0f, 1.0f};
    static const vec4_t inOther = {0x8f / 255.0f, 0xb9 / 255.0f, 0x3b / 255.0f, 1.0f};
    static const vec4_t online = {0x53 / 255.0f, 0xa4 / 255.0f, 0xc4 / 255.0f, 1.0f};
    static const vec4_t nickGrey = {0x6a / 255.0f, 0x6a / 255.0f, 0x6a / 255.0f, 1.0f};
    int max = (int)(h / HM_FRIEND_H);
    int i;

    UI_Home_FriendRefresh();
    if (max > hvf.count) {
        max = hvf.count;
    }
    for (i = 0; i < max; i++) {
        const uiFriend_t* f = &hvf.list[i];
        const float* color = f->playing ? (f->sameGame ? inQuake : inOther) : online;
        float ry = y + i * HM_FRIEND_H;
        float pic = x + HM_FRIEND_PAD + HM_FRIEND_EDGE;
        float picY = ry + HM_FRIEND_PAD + HM_FRIEND_EDGE;
        float tx = pic + HM_FRIEND_PIC + HM_FRIEND_EDGE + SM_Len(8.0f);
        float room = x + w - HM_FRIEND_PAD - tx;
        qboolean over = SM_Over(HM_HIT_FRIEND, hvf.index[i]);
        int nameLen;
        float nameW;

        if (over) {
            SM_Fill(x, ry, w, HM_FRIEND_H, rowOver, NULL);
        }
        SM_Fill(x + HM_FRIEND_PAD, ry + HM_FRIEND_PAD, HM_FRIEND_PIC + 2 * HM_FRIEND_EDGE,
                HM_FRIEND_PIC + 2 * HM_FRIEND_EDGE, color, NULL);
        SM_Fill(pic, picY, HM_FRIEND_PIC, HM_FRIEND_PIC, smField, NULL);
        if (SM_Avatar(f->steamId)) {
            SM_Pic(pic, picY, HM_FRIEND_PIC, HM_FRIEND_PIC, SM_Avatar(f->steamId), NULL);
        } else {
            char initial[8];
            unsigned char c = (unsigned char)f->name[0];
            int len = 0;

            if (c) {
                if (c < 0x80) {
                    len = 1;
                } else if ((c & 0xe0) == 0xc0) {
                    len = 2;
                } else if ((c & 0xf0) == 0xe0) {
                    len = 3;
                } else if ((c & 0xf8) == 0xf0) {
                    len = 4;
                }
                if (len > 1) {
                    int k;

                    for (k = 1; k < len; k++) {
                        unsigned char cc = (unsigned char)f->name[k];

                        if (cc == 0 || (cc & 0xc0) != 0x80) {
                            len = 0;
                            break;
                        }
                    }
                }
            }
            if (len > 0) {
                memcpy(initial, f->name, len);
                initial[len] = '\0';
            } else {
                Q_strncpyz(initial, "?", sizeof(initial));
            }
            SM_Text(pic + (HM_FRIEND_PIC - SM_Advance(FONT_SANS, HM_TEXT, initial, -1)) * 0.5f,
                    SM_Baseline(FONT_SANS, HM_TEXT, picY, HM_FRIEND_PIC), FONT_SANS, HM_TEXT, smText, initial, -1,
                    qtrue);
        }

        nameLen = SM_Fit(FONT_SANS, HM_TEXT, f->name, room);
        nameW = SM_Advance(FONT_SANS, HM_TEXT, f->name, nameLen);
        SM_Text(tx, SM_Baseline(FONT_SANS, HM_TEXT, ry + HM_FRIEND_PAD, SM_LINE_NORMAL), FONT_SANS, HM_TEXT, color,
                f->name, nameLen, qfalse);
        if (f->nickname[0]) {
            const char* nick = va(" (%s)", f->nickname);
            float nx = tx + nameW;

            SM_Text(nx, SM_Baseline(FONT_SANS, HM_TEXT, ry + HM_FRIEND_PAD, SM_LINE_NORMAL), FONT_SANS, HM_TEXT,
                    nickGrey, nick, SM_Fit(FONT_SANS, HM_TEXT, nick, x + w - HM_FRIEND_PAD - nx), qfalse);
        }
        SM_Text(tx,
                SM_Baseline(FONT_SANS, HM_TEXT, ry + HM_FRIEND_PAD + SM_NormalLine(FONT_SANS, HM_TEXT), SM_LINE_NORMAL),
                FONT_SANS, HM_TEXT, color,
                UI_Home_FriendDoing(f), SM_Fit(FONT_SANS, HM_TEXT, UI_Home_FriendDoing(f), room), qfalse);
        SM_Hit(x, ry, w, HM_FRIEND_H, HM_HIT_FRIEND, hvf.index[i], NULL);
    }
    if (max == 0) {
        SM_Text(x + SM_Len(10.0f), SM_Baseline(FONT_SANS, 10.0f, y + SM_Len(14.0f), SM_Len(18.0f)), FONT_SANS, 10.0f,
                lkMuted, "NO FRIENDS ONLINE", -1, qtrue);
        SM_Text(x + SM_Len(10.0f), SM_Baseline(FONT_SANS, 9.0f, y + SM_Len(36.0f), SM_Len(16.0f)), FONT_SANS, 9.0f,
                smSubtle, "INVITE OPERATORS FROM THE SQUAD TAB", -1, qfalse);
    }
}

qboolean UI_Home_PartyReady(void) {
    return hm2.partyReady;
}

static void UI_Home_DrawParty(float x, float y, float w, float h) {
    static const vec4_t slotBg = {0.036f, 0.046f, 0.062f, 0.46f};
    static const vec4_t accent = {0.486f, 0.745f, 1.000f, 1.0f};
    static const vec4_t accentHover = {0.620f, 0.820f, 1.000f, 1.0f};
    float pad = SM_Len(14.0f);
    float innerW = w - 2.0f * pad;
    float leaderY = y + SM_Len(46.0f);
    float leaderH = SM_Len(62.0f);
    float slotH = SM_Len(34.0f);
    float slotGap = SM_Len(6.0f);
    float slotY = leaderY + leaderH + SM_Len(12.0f);
    float ctrlY = slotY + 3.0f * slotH + 2.0f * slotGap + SM_Len(16.0f);
    float readyY = ctrlY + SM_Len(20.0f);
    float readyH = SM_Len(46.0f);
    float champY = readyY + readyH + SM_Len(8.0f);
    float champH = SM_Len(48.0f);
    float queueY = champY + champH + SM_Len(10.0f);
    float queueH = SM_Len(58.0f);
    float enterH = SM_Len(54.0f);
    float enterY = y + h - pad - enterH;
    float faceSize = SM_Len(46.0f);
    float fx = x + pad + SM_Len(8.0f);
    float fy = leaderY + (leaderH - faceSize) * 0.5f;
    float tx = fx + faceSize + SM_Len(10.0f);
    float tw = x + w - pad - SM_Len(10.0f) - tx - SM_Len(54.0f);
    char name[MAX_CVAR_VALUE_STRING];
    char rank[80];
    char champ[96];
    const char* display;
    const char* status;
    qhandle_t face;
    qboolean over;
    int i;

    SM_Fill(x, y, w, h, lkPanel, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), lkLineSoft, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 18.0f, y + SM_Len(10.0f), SM_Len(24.0f)), FONT_DEFAULT, 18.0f, smText,
            "Squad", -1, qtrue);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 10.0f, "1 / 4", -1),
            SM_Baseline(FONT_SANS, 10.0f, y + SM_Len(13.0f), SM_Len(18.0f)), FONT_SANS, 10.0f, smTextSoft, "1 / 4", -1,
            qtrue);
    SM_Fill(x + pad, y + SM_Len(38.0f), innerW, 1.0f / smScale, lkLineSoft, NULL);

    SM_Fill(x + pad, leaderY, innerW, leaderH, lkPanelHi, NULL);
    SM_Fill(x + pad, leaderY, 3.0f, leaderH, smPrimary, NULL);
    SM_Fill(fx, fy, faceSize, faceSize, smField, NULL);
    face = UI_Home_Face();
    if (face) {
        SM_Pic(fx, fy, faceSize, faceSize, face, NULL);
    }
    trap_Cvar_VariableStringBuffer("name", name, sizeof(name));
    display = name[0] ? name : "Player";
    SM_Text(tx, SM_Baseline(FONT_DEFAULT, 14.0f, leaderY + SM_Len(8.0f), SM_Len(19.0f)), FONT_DEFAULT, 14.0f, smText,
            display, SM_Fit(FONT_DEFAULT, 14.0f, display, tw), qtrue);
    Com_sprintf(rank, sizeof(rank), "%s // %d", UI_Ranked_PlayerTier(), UI_Ranked_PlayerRating());
    SM_Text(tx, SM_Baseline(FONT_SANS, 9.0f, leaderY + SM_Len(31.0f), SM_Len(16.0f)), FONT_SANS, 9.0f, smGold, rank,
            SM_Fit(FONT_SANS, 9.0f, rank, tw), qtrue);
    SM_Text(x + w - pad - SM_Len(10.0f) - SM_Advance(FONT_SANS, 7.5f, "SQUAD LEADER", -1),
            SM_Baseline(FONT_SANS, 7.5f, leaderY + SM_Len(8.0f), SM_Len(14.0f)), FONT_SANS, 7.5f, lkCyan, "SQUAD LEADER",
            -1, qtrue);

    for (i = 0; i < 3; i++) {
        float sy = slotY + i * (slotH + slotGap);

        over = SM_Over(HM_HIT_PARTY_INVITE, i);
        SM_Fill(x + pad, sy, innerW, slotH, over ? lkHover : slotBg, NULL);
        SM_Fill(x + pad, sy, 2.0f, slotH, over ? smPrimary : lkLineSoft, NULL);
        SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_SANS, 9.5f, sy, slotH), FONT_SANS, 9.5f,
                over ? smText : lkMuted, "+ INVITE OPERATOR", -1, qtrue);
        SM_Text(x + pad + innerW - SM_Len(12.0f) - SM_Advance(FONT_DEFAULT, 14.0f, "+", -1),
                SM_Baseline(FONT_DEFAULT, 14.0f, sy, slotH), FONT_DEFAULT, 14.0f, over ? smGold : smSubtle, "+", -1, qtrue);
        SM_Hit(x + pad, sy, innerW, slotH, HM_HIT_PARTY_INVITE, i, NULL);
    }

    SM_Text(x + pad, SM_Baseline(FONT_SANS, 8.5f, ctrlY, SM_Len(14.0f)), FONT_SANS, 8.5f, lkMuted, "SQUAD CONTROLS",
            -1, qtrue);

    SM_Fill(x + pad, readyY, innerW, readyH, lkTile, NULL);
    SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_DEFAULT, 14.0f, readyY + SM_Len(7.0f), SM_Len(19.0f)),
            FONT_DEFAULT, 14.0f, smText, "Squad Ready", -1, qtrue);
    SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_SANS, 8.5f, readyY + SM_Len(26.0f), SM_Len(14.0f)), FONT_SANS, 8.5f,
            hm2.partyReady ? smSuccess : lkMuted, hm2.partyReady ? "LOCKED IN // READY TO QUEUE" : "STANDBY // NOT READY",
            -1, qtrue);
    SM_Switch(x + w - pad - SM_Len(12.0f) - SM_SWITCH_W, readyY + (readyH - SM_SWITCH_H) * 0.5f, hm2.partyReady,
              SM_Over(HM_HIT_PARTY_READY, 0));
    SM_Hit(x + pad, readyY, innerW, readyH, HM_HIT_PARTY_READY, 0, NULL);

    over = SM_Over(HM_HIT_PARTY_CHAMPION, 0);
    SM_Fill(x + pad, champY, innerW, champH, over ? lkHover : lkTile, NULL);
    SM_Fill(x + pad, champY, 3.0f, champH, lkCyan, NULL);
    SM_Fill(x + pad, champY, innerW, 1.0f / smScale, over ? lkCyan : lkLineSoft, NULL);
    SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_SANS, 8.0f, champY + SM_Len(5.0f), SM_Len(12.0f)), FONT_SANS,
            8.0f, lkCyan, "ACTIVE CHAMPION", -1, qtrue);
    Com_sprintf(champ, sizeof(champ), "%s", BG_Champion(UI_Home_ChampionCurrent())->name);
    SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_DEFAULT, 15.0f, champY + SM_Len(20.0f), SM_Len(22.0f)),
            FONT_DEFAULT, 15.0f, smText, champ, SM_Fit(FONT_DEFAULT, 15.0f, champ, innerW - SM_Len(44.0f)), qtrue);
    SM_Text(x + pad + innerW - SM_Len(12.0f) - SM_Advance(FONT_DEFAULT, 16.0f, ">", -1),
            SM_Baseline(FONT_DEFAULT, 16.0f, champY, champH), FONT_DEFAULT, 16.0f, over ? smGold : lkMuted, ">", -1, qtrue);
    SM_Hit(x + pad, champY, innerW, champH, HM_HIT_PARTY_CHAMPION, 0, NULL);

    SM_Fill(x + pad, queueY, innerW, queueH, lkTile, NULL);
    SM_Fill(x + pad, queueY, 2.0f, queueH, hm2.partyReady ? smSuccess : lkLine, NULL);
    SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_SANS, 8.5f, queueY + SM_Len(8.0f), SM_Len(14.0f)), FONT_SANS, 8.5f,
            lkMuted, "QUEUE STATUS", -1, qtrue);
    status = hm2.partyReady ? "READY FOR RANKED" : "STANDBY";
    SM_Text(x + pad + SM_Len(12.0f), SM_Baseline(FONT_DEFAULT, 16.0f, queueY + SM_Len(25.0f), SM_Len(22.0f)),
            FONT_DEFAULT, 16.0f, hm2.partyReady ? smSuccess : smText, status, -1, qtrue);
    SM_Text(x + pad + innerW - SM_Len(12.0f) - SM_Advance(FONT_SANS, 8.5f, "SEASON 01 // RANKED", -1),
            SM_Baseline(FONT_SANS, 8.5f, queueY + SM_Len(12.0f), SM_Len(14.0f)), FONT_SANS, 8.5f, smGold,
            "SEASON 01 // RANKED", -1, qtrue);

    SM_Text(x + pad, SM_Baseline(FONT_SANS, 8.0f, enterY - SM_Len(22.0f), SM_Len(14.0f)), FONT_SANS, 8.0f, smSubtle,
            "PARTY LINK VIA STEAM // CLICK READY TO LOCK IN", SM_Fit(FONT_SANS, 8.0f, "PARTY LINK VIA STEAM // CLICK READY TO LOCK IN", innerW),
            qtrue);

    over = SM_Over(HM_HIT_PARTY_RANKED, 0);
    SM_Fill(x + pad, enterY, innerW, enterH, over ? accentHover : accent, NULL);
    SM_Text(x + pad + SM_Len(16.0f), SM_Baseline(FONT_DEFAULT, 18.0f, enterY + SM_Len(7.0f), SM_Len(24.0f)),
            FONT_DEFAULT, 18.0f, lkInk, "Enter Ranked Queue", -1, qtrue);
    SM_Text(x + pad + SM_Len(16.0f), SM_Baseline(FONT_SANS, 8.5f, enterY + SM_Len(31.0f), SM_Len(14.0f)), FONT_SANS, 8.5f,
            lkInkSoft, "SKILL-MATCHED // SEASON 01", -1, qtrue);
    SM_Text(x + pad + innerW - SM_Len(16.0f) - SM_Advance(FONT_DEFAULT, 18.0f, ">", -1),
            SM_Baseline(FONT_DEFAULT, 18.0f, enterY, enterH), FONT_DEFAULT, 18.0f, lkInk, ">", -1, qtrue);
    SM_Hit(x + pad, enterY, innerW, enterH, HM_HIT_PARTY_RANKED, 0, NULL);
}

static qboolean UI_Home_RailActive(int nav) {
    int a = hmChrome.activeNav;

    switch (nav) {
        case HM_NAV_PLAY:
            return (qboolean)(a == HM_NAV_PLAY || a == HM_NAV_BROWSER || a == HM_NAV_HOME);
        case HM_NAV_RANKED:
            return (qboolean)(a == HM_NAV_RANKED);
        case HM_NAV_CHAMPIONS:
            return (qboolean)(a == HM_NAV_CHAMPIONS);
        case HM_NAV_TRAINING:
            return (qboolean)(a == HM_NAV_TRAINING);
        case HM_NAV_SETTINGS:
            return (qboolean)(a == HM_NAV_SETTINGS);
        default:
            return qfalse;
    }
}

static void UI_Home_DrawRail(void) {
    static const struct {
        const char* label;
        const char* desc;
        int nav;
    } items[5] = {
        {"Deploy", "Arena matchmaking", HM_NAV_PLAY},
        {"Ranked", "Competitive ladder", HM_NAV_RANKED},
        {"Champions", "Roster & abilities", HM_NAV_CHAMPIONS},
        {"Training", "Solo simulation", HM_NAV_TRAINING},
        {"Settings", "System & controls", HM_NAV_SETTINGS},
    };
    static const vec4_t navHover = {0.055f, 0.072f, 0.098f, 0.42f};
    static const vec4_t navActive = {0.085f, 0.112f, 0.150f, 0.56f};
    hmLayout_t l = UI_Home_Layout();
    float x = l.railX;
    float y = l.railY;
    float w = l.railW;
    float h = l.railH;
    float pad = SM_Len(14.0f);
    float navW = w - 2.0f * pad;
    float navY = y + SM_Len(172.0f);
    float navH = SM_Len(68.0f);
    float navGap = SM_Len(8.0f);
    float champY = navY + 5.0f * (navH + navGap) + SM_Len(14.0f);
    float champH = SM_Len(124.0f);
    float linkY = y + h - pad - SM_Len(96.0f);
    int cur = UI_Home_ChampionCurrent();
    const championDef_t* def = BG_Champion(cur);
    qhandle_t icon = UI_Home_ChampionIcon(cur);
    char tag[8];
    char line[96];
    float ic;
    int i;

    SM_Text(x + pad, SM_Baseline(FONT_SANS, 9.0f, y + SM_Len(14.0f), SM_Len(14.0f)), FONT_SANS, 9.0f, smMuted,
            "IRON VEIL // SEASON 01", -1, qtrue);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 40.0f, y + SM_Len(36.0f), SM_Len(42.0f)), FONT_DEFAULT, 40.0f, smText,
            "IRON", -1, qtrue);
    SM_Text(x + pad, SM_Baseline(FONT_DEFAULT, 40.0f, y + SM_Len(76.0f), SM_Len(42.0f)), FONT_DEFAULT, 40.0f, smPrimary,
            "VEIL", -1, qtrue);
    SM_SetSpacing(0);

    for (i = 0; i < 5; i++) {
        int nav = items[i].nav;
        qboolean active = UI_Home_RailActive(nav);
        float hv = SM_Hover(HM_HIT_NAV, nav);
        float e = SM_Ease(hv);
        float ny = navY + i * (navH + navGap);
        float labelW = navW - SM_Len(44.0f);
        float descW = navW - SM_Len(38.0f);
        float breathe = 0.5f + 0.5f * sinf(SM_AnimTime() * 2.1f + i * 0.65f);
        vec4_t c;

        hmChrome.railHover[nav] = hv;
        if (active) {
            UI_Home_ColorBlend(c, navActive, navHover, e * 0.5f);
            SM_Fill(x + pad, ny, navW, navH, c, NULL);
        } else if (e > 0.01f) {
            UI_Home_ColorAlpha(c, navHover, e);
            SM_Fill(x + pad, ny, navW, navH, c, NULL);
        }
        if (active) {
            c[0] = 0.486f;
            c[1] = 0.745f;
            c[2] = 1.0f;
            c[3] = 0.08f + 0.10f * breathe;
            SM_Fill(x + pad - SM_Len(3.0f), ny + SM_Len(3.0f), SM_Len(8.0f), navH - SM_Len(6.0f), c, NULL);
            SM_Fill(x + pad, ny, SM_Len(2.0f), navH, smPrimary, NULL);
        } else if (e > 0.01f) {
            UI_Home_ColorAlpha(c, smPrimary, 0.55f * e);
            SM_Fill(x + pad, ny + SM_Len(8.0f), SM_Len(2.0f), navH - SM_Len(16.0f), c, NULL);
        }
        UI_Home_ColorBlend(c, smMuted, smTextSoft, e);
        if (active) {
            UI_Home_ColorBlend(c, c, smText, 1.0f);
        }
        SM_Text(x + pad + SM_Len(16.0f), SM_Baseline(FONT_DEFAULT, 21.0f, ny + SM_Len(8.0f), SM_Len(26.0f)), FONT_DEFAULT,
                21.0f, c, items[i].label, SM_Fit(FONT_DEFAULT, 21.0f, items[i].label, labelW), active);
        UI_Home_ColorBlend(c, smSubtle, smMuted, e);
        if (active) {
            UI_Home_ColorBlend(c, c, smTextSoft, 1.0f);
        }
        SM_Text(x + pad + SM_Len(16.0f), SM_Baseline(FONT_SANS, 9.5f, ny + SM_Len(36.0f), SM_Len(14.0f)), FONT_SANS, 9.5f,
                c, items[i].desc, SM_Fit(FONT_SANS, 9.5f, items[i].desc, descW), qfalse);
        if (active || e > 0.01f) {
            float ae = active ? 1.0f : e;
            float arrowSlide = SM_Len(6.0f) * (1.0f - ae);

            UI_Home_ColorBlend(c, smMuted, smPrimary, active ? 1.0f : e);
            c[3] *= ae;
            SM_Text(x + pad + navW - SM_Len(14.0f) - SM_Advance(FONT_DEFAULT, 14.0f, ">", -1) - arrowSlide,
                    SM_Baseline(FONT_DEFAULT, 14.0f, ny, navH), FONT_DEFAULT, 14.0f, c, ">", -1, qtrue);
        }
        SM_Hit(x + pad, ny, navW, navH, HM_HIT_NAV, nav, NULL);
    }

    SM_Fill(x + pad, champY, navW, SM_LenBorder(1.0f), lkLineSoft, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 8.5f, champY + SM_Len(12.0f), SM_Len(14.0f)), FONT_SANS, 8.5f, smMuted,
            "EQUIPPED CHAMPION", -1, qtrue);
    ic = SM_Len(48.0f);
    if (icon) {
        SM_Pic(x + pad, champY + SM_Len(32.0f), ic, ic, icon, NULL);
    } else {
        UI_Home_ChampionTag(cur, tag, sizeof(tag));
        SM_Fill(x + pad, champY + SM_Len(32.0f), ic, ic, lkTile, NULL);
        UI_Home_TextCentered(x + pad + ic * 0.5f, SM_Baseline(FONT_DEFAULT, 15.0f, champY + SM_Len(32.0f), ic),
                             FONT_DEFAULT, 15.0f, smText, tag, qtrue);
    }
    {
        float tx = x + pad + ic + SM_Len(12.0f);
        float tw = x + pad + navW - tx;

        SM_Text(tx, SM_Baseline(FONT_DEFAULT, 17.0f, champY + SM_Len(30.0f), SM_Len(22.0f)), FONT_DEFAULT, 17.0f, smText,
                def->name, SM_Fit(FONT_DEFAULT, 17.0f, def->name, tw), qtrue);
        SM_Text(tx, SM_Baseline(FONT_SANS, 9.0f, champY + SM_Len(54.0f), SM_Len(14.0f)), FONT_SANS, 9.0f, smMuted,
                def->abilityName, SM_Fit(FONT_SANS, 9.0f, def->abilityName, tw), qfalse);
    }
    Com_sprintf(line, sizeof(line), "%d HP  /  %d AP  /  %d%% SPEED", BG_ChampionStartHealth(cur),
                BG_ChampionStartArmor(cur), (int)(def->speedScale * 100.0f + 0.5f));
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 8.5f, champY + SM_Len(90.0f), SM_Len(14.0f)), FONT_SANS, 8.5f, smSubtle, line,
            SM_Fit(FONT_SANS, 8.5f, line, navW), qtrue);

    SM_Fill(x + pad, linkY, navW, SM_LenBorder(1.0f), lkLineSoft, NULL);
    SM_Circle(x + pad + SM_Len(4.0f), linkY + SM_Len(24.0f), SM_Len(2.5f), smSuccess, NULL);
    SM_Text(x + pad + SM_Len(14.0f), SM_Baseline(FONT_SANS, 9.5f, linkY + SM_Len(16.0f), SM_Len(16.0f)), FONT_SANS, 9.5f,
            smTextSoft, "Online // Season 01", -1, qtrue);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 9.0f, linkY + SM_Len(42.0f), SM_Len(14.0f)), FONT_SANS, 9.0f, smMuted,
            "Live Champions", -1, qfalse);
    SM_Text(x + pad + navW - SM_Advance(FONT_SANS, 9.0f, "Enabled", -1),
            SM_Baseline(FONT_SANS, 9.0f, linkY + SM_Len(42.0f), SM_Len(14.0f)), FONT_SANS, 9.0f, smSuccess, "Enabled", -1,
            qfalse);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 9.0f, linkY + SM_Len(62.0f), SM_Len(14.0f)), FONT_SANS, 9.0f, smMuted,
            "Squad state", -1, qfalse);
    SM_Text(x + pad + navW - SM_Advance(FONT_SANS, 9.0f, hm2.partyReady ? "Locked in" : "Standby", -1),
            SM_Baseline(FONT_SANS, 9.0f, linkY + SM_Len(62.0f), SM_Len(14.0f)), FONT_SANS, 9.0f,
            hm2.partyReady ? smSuccess : smTextSoft, hm2.partyReady ? "Locked in" : "Standby", -1, qfalse);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 8.0f, linkY + SM_Len(86.0f), SM_Len(12.0f)), FONT_SANS, 8.0f, smSubtle,
            "IRON VEIL // " NOVA_CLIENT_VERSION,
            SM_Fit(FONT_SANS, 8.0f, "IRON VEIL // " NOVA_CLIENT_VERSION, navW), qtrue);
}

static void UI_Home_DrawHero(void) {
    static const vec4_t stageBg = {0.022f, 0.030f, 0.042f, 0.20f};
    static const vec4_t statTile = {0.035f, 0.046f, 0.062f, 0.22f};
    static const char* const labels[4] = {"HEALTH", "ARMOR", "SPEED", "COOLDOWN"};
    hmLayout_t l = UI_Home_Layout();
    float gap = SM_Len(12.0f);
    float selectorH = SM_Len(148.0f);
    float ctaH = SM_Len(78.0f);
    float x = l.centerX;
    float y = l.railY;
    float w = l.centerW;
    float stageH = l.railH - selectorH - ctaH - 2.0f * gap;
    float selY = y + stageH + gap;
    float ctaY = selY + selectorH + gap;
    float pad = SM_Len(22.0f);
    float innerW = w - 2.0f * pad;
    float footerH = SM_Len(42.0f);
    float footerTop = y + stageH - footerH;
    float headerY = y + SM_Len(16.0f);
    float bodyY = y + SM_Len(42.0f);
    float bodyH = footerTop - SM_Len(10.0f) - bodyY;
    float portraitW = innerW * 0.40f;
    float infoX = x + pad + portraitW + SM_Len(22.0f);
    float infoW = x + w - pad - infoX;
    float ix = infoX;
    float iy = bodyY;
    int cur = UI_Home_ChampionCurrent();
    const championDef_t* def = BG_Champion(cur);
    int charges = BG_ChampionAbilityCharges(cur);
    char slotTxt[32];
    char statVal[4][32];
    char cd[48];
    const char* hint = "CLICK A ROSTER CARD TO EQUIP // ABILITIES REQUIRE LIVE CHAMPIONS";
    const char* rightHint = "29 CHAMPIONS // SEASON 01";
    float nameSize;
    float nameTop;
    float nameH;
    float afterName;
    float statsY;
    float tileGap;
    float tileW;
    float tileH;
    float ay;
    float adY;
    float py;
    float breathe = 0.5f + 0.5f * sinf(SM_AnimTime() * 2.4f);
    float pulse = hmChrome.champPulse;
    int alines;
    int i;

    SM_Fill(x, y, w, stageH, stageBg, NULL);

    SM_Text(x + pad, SM_Baseline(FONT_SANS, 9.5f, headerY, SM_Len(16.0f)), FONT_SANS, 9.5f, smPrimary,
            "ACTIVE CHAMPION", -1, qtrue);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 8.5f, "LIVE CHAMPIONS ENABLED", -1),
            SM_Baseline(FONT_SANS, 8.5f, headerY, SM_Len(16.0f)), FONT_SANS, 8.5f, smMuted, "LIVE CHAMPIONS ENABLED", -1,
            qtrue);

    {
        float px0 = x + pad;
        float py0 = bodyY;
        float pw0 = portraitW;
        float ph0 = bodyH;
        float edge = 0.16f + 0.10f * breathe + 0.55f * pulse * (0.65f + 0.35f * breathe);
        vec4_t ac = {0.486f, 0.745f, 1.0f, 1.0f};

        if (pulse > 0.005f) {
            ac[3] = 0.14f * pulse * (0.6f + 0.4f * breathe);
            SM_Fill(px0 - SM_Len(6.0f), py0 - SM_Len(6.0f), pw0 + SM_Len(12.0f), ph0 + SM_Len(12.0f), ac, NULL);
        }
        ac[3] = edge * 0.55f;
        SM_Fill(px0 - SM_Len(1.0f), py0 - SM_Len(1.0f), pw0 + SM_Len(2.0f), SM_LenBorder(2.0f), ac, NULL);
        SM_Fill(px0 - SM_Len(1.0f), py0 + ph0 - SM_LenBorder(1.0f), pw0 + SM_Len(2.0f), SM_LenBorder(2.0f), ac, NULL);
        SM_Fill(px0 - SM_Len(1.0f), py0, SM_LenBorder(2.0f), ph0, ac, NULL);
        SM_Fill(px0 + pw0 - SM_LenBorder(1.0f), py0, SM_LenBorder(2.0f), ph0, ac, NULL);
    }

    UI_Home_DrawChampionPortrait(x + pad, bodyY, portraitW, bodyH, cur);

    SM_Text(ix, SM_Baseline(FONT_SANS, 9.0f, iy, SM_Len(14.0f)), FONT_SANS, 9.0f, smMuted, "CHAMPION PROFILE", -1, qtrue);
    Com_sprintf(slotTxt, sizeof(slotTxt), "ROSTER SLOT %02d", cur + 1);
    SM_Text(ix + infoW - SM_Advance(FONT_SANS, 8.5f, slotTxt, -1),
            SM_Baseline(FONT_SANS, 8.5f, iy, SM_Len(14.0f)), FONT_SANS, 8.5f, smSubtle, slotTxt, -1, qtrue);

    nameSize = UI_Home_FitSize(FONT_DEFAULT, 58.0f, 30.0f, def->name, infoW, qtrue);
    nameTop = iy + SM_Len(18.0f);
    nameH = SM_LineHeight(nameSize, 1.05f);
    if (pulse > 0.005f) {
        vec4_t nc = {0.486f, 0.745f, 1.0f, 0.12f * pulse * (0.6f + 0.4f * breathe)};

        SM_Fill(ix - SM_Len(8.0f), nameTop, infoW + SM_Len(16.0f), nameH, nc, NULL);
    }
    SM_Text(ix, SM_Baseline(FONT_DEFAULT, nameSize, nameTop, nameH), FONT_DEFAULT, nameSize, smText, def->name,
            SM_Fit(FONT_DEFAULT, nameSize, def->name, infoW), qtrue);
    afterName = nameTop + nameH + SM_Len(11.0f);
    {
        float lineW = SM_Len(42.0f) + SM_Len(46.0f) * pulse * (0.65f + 0.35f * breathe);
        vec4_t pc = {0.486f, 0.745f, 1.0f, 0.16f + 0.34f * pulse};

        SM_Fill(ix - SM_Len(2.0f), afterName - SM_Len(2.0f), lineW + SM_Len(4.0f), SM_Len(6.0f), pc, NULL);
        SM_Fill(ix, afterName, lineW, SM_Len(2.0f), smPrimary, NULL);
    }
    SM_Text(ix + SM_Len(54.0f), SM_Baseline(FONT_SANS, 8.5f, afterName - SM_Len(4.0f), SM_Len(14.0f)), FONT_SANS, 8.5f,
            smMuted, UI_Home_ChampionClass(cur), -1, qtrue);

    statsY = afterName + SM_Len(20.0f);
    tileGap = SM_Len(8.0f);
    tileW = (infoW - 3.0f * tileGap) / 4.0f;
    tileH = SM_Len(62.0f);
    Com_sprintf(statVal[0], sizeof(statVal[0]), "%d", BG_ChampionStartHealth(cur));
    Com_sprintf(statVal[1], sizeof(statVal[1]), "%d", BG_ChampionStartArmor(cur));
    Com_sprintf(statVal[2], sizeof(statVal[2]), "%d%%", (int)(def->speedScale * 100.0f + 0.5f));
    if (def->ability == CHAMPION_ABILITY_NONE) {
        Q_strncpyz(statVal[3], "--", sizeof(statVal[3]));
    } else {
        Com_sprintf(statVal[3], sizeof(statVal[3]), "%ds", def->abilityCooldown / 1000);
    }
    for (i = 0; i < 4; i++) {
        float tx = ix + i * (tileW + tileGap);

        SM_Fill(tx, statsY, tileW, tileH, statTile, NULL);
        SM_Text(tx + SM_Len(12.0f), SM_Baseline(FONT_SANS, 8.0f, statsY + SM_Len(8.0f), SM_Len(12.0f)), FONT_SANS, 8.0f,
                smMuted, labels[i], -1, qtrue);
        SM_Text(tx + SM_Len(12.0f), SM_Baseline(FONT_DEFAULT, 22.0f, statsY + SM_Len(23.0f), SM_Len(30.0f)),
                FONT_DEFAULT, 22.0f, smText, statVal[i],
                SM_Fit(FONT_DEFAULT, 22.0f, statVal[i], tileW - SM_Len(24.0f)), qtrue);
    }

    ay = statsY + tileH + SM_Len(20.0f);
    SM_Text(ix, SM_Baseline(FONT_SANS, 9.0f, ay, SM_Len(16.0f)), FONT_SANS, 9.0f, smPrimary,
            "ACTIVE ABILITY", -1, qtrue);
    if (def->ability == CHAMPION_ABILITY_NONE) {
        Q_strncpyz(cd, "PASSIVE FRAME", sizeof(cd));
    } else if (charges > 1) {
        Com_sprintf(cd, sizeof(cd), "%d CHARGES // %ds CD", charges, def->abilityCooldown / 1000);
    } else {
        Com_sprintf(cd, sizeof(cd), "%ds COOLDOWN", def->abilityCooldown / 1000);
    }
    SM_Text(ix + infoW - SM_Advance(FONT_SANS, 8.5f, cd, -1), SM_Baseline(FONT_SANS, 8.5f, ay, SM_Len(16.0f)),
            FONT_SANS, 8.5f, smGold, cd, -1, qtrue);
    SM_Text(ix, SM_Baseline(FONT_DEFAULT, 24.0f, ay + SM_Len(20.0f), SM_Len(28.0f)), FONT_DEFAULT, 24.0f, smText,
            def->abilityName, SM_Fit(FONT_DEFAULT, 24.0f, def->abilityName, infoW), qtrue);
    adY = ay + SM_Len(53.0f);
    alines = UI_Home_DrawWrapped(def->abilityDesc, ix, adY, infoW, FONT_SANS, 11.5f, smTextSoft, 2, SM_Len(16.0f));
    if (alines < 1) {
        alines = 1;
    }
    py = adY + alines * SM_Len(16.0f) + SM_Len(14.0f);
    SM_Text(ix, SM_Baseline(FONT_SANS, 9.0f, py, SM_Len(16.0f)), FONT_SANS, 9.0f, smMuted, "PASSIVE",
            -1, qtrue);
    SM_Text(ix, SM_Baseline(FONT_DEFAULT, 17.0f, py + SM_Len(20.0f), SM_Len(22.0f)), FONT_DEFAULT, 17.0f, smText,
            def->passiveName, SM_Fit(FONT_DEFAULT, 17.0f, def->passiveName, infoW), qtrue);
    UI_Home_DrawWrapped(def->passiveDesc, ix, py + SM_Len(46.0f), infoW, FONT_SANS, 10.5f, smMuted, 2, SM_Len(15.0f));

    SM_Fill(x + pad, footerTop, innerW, 1.0f / smScale, lkLineSoft, NULL);
    SM_Text(x + pad, SM_Baseline(FONT_SANS, 8.5f, footerTop + SM_Len(10.0f), SM_Len(20.0f)), FONT_SANS, 8.5f, smSubtle,
            hint, SM_Fit(FONT_SANS, 8.5f, hint, innerW * 0.68f), qfalse);
    SM_Text(x + w - pad - SM_Advance(FONT_SANS, 8.0f, rightHint, -1),
            SM_Baseline(FONT_SANS, 8.0f, footerTop + SM_Len(11.0f), SM_Len(20.0f)), FONT_SANS, 8.0f, smSubtle, rightHint,
            -1, qtrue);

    UI_Home_DrawChampionSelector(x, selY, w, selectorH, cur);
    UI_Home_DrawCta(x, ctaY, w, ctaH);
}

static void UI_Home_DrawSide(void) {
    static const char* const tabs[2] = {"Friends", "Squad"};
    static const vec4_t tabBg = {0.032f, 0.042f, 0.058f, 0.38f};
    static const vec4_t tabActive = {0.072f, 0.094f, 0.126f, 0.58f};
    static const vec4_t tabHover = {0.052f, 0.066f, 0.088f, 0.46f};
    hmLayout_t l = UI_Home_Layout();
    float x = l.rightX;
    float y = l.railY;
    float w = l.rightW;
    float h = l.railH;
    float profileH = SM_Len(164.0f);
    float gap = SM_Len(12.0f);
    float tabH = SM_Len(34.0f);
    float tabY = y + profileH + gap;
    float contentY = tabY + tabH + SM_Len(10.0f);
    float contentH = y + h - contentY;
    float tw = (w - SM_Len(2.0f)) * 0.5f;
    float targetX = x + (hr.panel == 1 ? (tw + SM_Len(2.0f)) : 0.0f);
    float reveal = SM_Ease(hmChrome.sideReveal);
    vec4_t c;
    int i;

    UI_Home_DrawCard(x, y, w, profileH);

    if (!hmChrome.sideUnderInit) {
        hmChrome.sideUnderX = targetX;
        hmChrome.sideUnderW = tw;
        hmChrome.sideUnderInit = qtrue;
    } else {
        hmChrome.sideUnderX = SM_Approach(hmChrome.sideUnderX, targetX, 18.0f);
        hmChrome.sideUnderW = SM_Approach(hmChrome.sideUnderW, tw, 18.0f);
    }

    for (i = 0; i < 2; i++) {
        qboolean active = (qboolean)(hr.panel == i);
        float hv = SM_Hover(HM_HIT_SIDE_TAB, i);
        float e = SM_Ease(hv);
        float tx = x + i * (tw + SM_Len(2.0f));

        hmChrome.sideHover[i] = hv;
        if (active) {
            UI_Home_ColorBlend(c, tabActive, tabHover, e * 0.5f);
            SM_Fill(tx, tabY, tw, tabH, c, NULL);
        } else if (e > 0.01f) {
            UI_Home_ColorBlend(c, tabBg, tabHover, e);
            SM_Fill(tx, tabY, tw, tabH, c, NULL);
        }
        if (!active && e > 0.01f) {
            c[0] = 0.486f;
            c[1] = 0.745f;
            c[2] = 1.0f;
            c[3] = 0.30f * e * reveal;
            SM_Fill(tx + tw * 0.30f, tabY + tabH - SM_LenBorder(1.0f), tw * 0.40f, SM_LenBorder(1.0f), c, NULL);
        }
        UI_Home_ColorBlend(c, lkMuted, smTextSoft, e);
        if (active) {
            UI_Home_ColorBlend(c, c, smText, 1.0f);
        }
        UI_Home_TextCentered(tx + tw * 0.5f, SM_Baseline(FONT_DEFAULT, 11.0f, tabY, tabH), FONT_DEFAULT, 11.0f, c,
                             tabs[i], qtrue);
        SM_Hit(tx, tabY, tw, tabH, HM_HIT_SIDE_TAB, i, NULL);
    }
    if (reveal > 0.01f) {
        c[0] = 0.486f;
        c[1] = 0.745f;
        c[2] = 1.0f;
        c[3] = 0.20f * reveal;
        SM_Fill(hmChrome.sideUnderX - SM_Len(4.0f), tabY + tabH - SM_Len(4.0f), hmChrome.sideUnderW + SM_Len(8.0f),
                SM_Len(4.0f), c, NULL);
        UI_Home_ColorAlpha(c, smPrimary, reveal);
        SM_Fill(hmChrome.sideUnderX, tabY + tabH - SM_Len(2.0f), hmChrome.sideUnderW, SM_Len(2.0f), c, NULL);
    }

    if (hr.panel == 0) {
        SM_Fill(x, contentY, w, contentH, lkPanel, NULL);
        SM_Fill(x, contentY, w, SM_LenBorder(1.0f), lkLineSoft, NULL);
        SM_Text(x + SM_Len(12.0f), SM_Baseline(FONT_SANS, 9.0f, contentY + SM_Len(10.0f), SM_Len(16.0f)), FONT_SANS,
                9.0f, smMuted, "STEAM FRIENDS", -1, qtrue);
        SM_Text(x + w - SM_Len(12.0f) - SM_Advance(FONT_SANS, 8.0f, "RIGHT CLICK FOR OPTIONS", -1),
                SM_Baseline(FONT_SANS, 8.0f, contentY + SM_Len(11.0f), SM_Len(16.0f)), FONT_SANS, 8.0f, smSubtle,
                "RIGHT CLICK FOR OPTIONS", -1, qtrue);
        SM_Fill(x + SM_Len(8.0f), contentY + SM_Len(32.0f), w - SM_Len(16.0f), 1.0f / smScale, lkLineSoft, NULL);
        UI_Home_DrawFriends(x + SM_Len(8.0f), contentY + SM_Len(40.0f), w - SM_Len(16.0f) - HF_SCROLL_W,
                            contentH - SM_Len(48.0f));
    } else {
        UI_Home_DrawParty(x, contentY, w, contentH);
    }
}

void UI_Home_Open(void) {
    menuDef_t* menu = Menus_FindByName("main");
    itemDef_t* item = menu ? Menu_FindItemByName(menu, "home") : NULL;

    UI_Home_LoadMenu();
    UI_Home_ChromeReset(HM_NAV_HOME);
    SM_AnimPageChanged();
    UI_Home_CloseMenus();
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

static void UI_Home_NotesPaint(void);
static qboolean UI_Home_NotesWanted(void);
static qboolean UI_Home_NotesKey(int key);

#define UI_HOME_INTRO_DURATION 4.2f
static qboolean uiHomeIntroPlayed;
static qboolean uiHomeIntroActive = qtrue;
static float uiHomeIntroTime;

static qboolean UI_Home_IntroActive(void) {
    if (uiHomeIntroPlayed) {
        return qfalse;
    }
    if (trap_Cvar_VariableValue("cl_skipIntro") || trap_Cvar_VariableValue("cl_introSkipped")) {
        uiHomeIntroActive = qfalse;
        uiHomeIntroPlayed = qtrue;
        return qfalse;
    }
    if (!uiHomeIntroActive) {
        uiHomeIntroPlayed = qtrue;
        return qfalse;
    }
    return qtrue;
}

static void UI_Home_IntroSkip(void) {
    uiHomeIntroActive = qfalse;
    uiHomeIntroPlayed = qtrue;
}

static void UI_Home_DrawIntro(void) {
    float top;
    float t;
    float fadeIn;
    float fadeOut;
    float a;
    float logoW;
    float logoH;
    float logoX;
    float logoY;
    float lineW;
    float pulse;
    vec4_t black = {0.0f, 0.0f, 0.0f, 1.0f};
    vec4_t white = {1.0f, 1.0f, 1.0f, 1.0f};
    vec4_t glowA = {0.13f, 0.45f, 1.0f, 0.0f};
    vec4_t glowB = {1.0f, 0.52f, 0.14f, 0.0f};
    vec4_t lineColor = {0.22f, 0.62f, 1.0f, 0.0f};
    vec4_t textColor = {0.72f, 0.78f, 0.86f, 0.0f};
    vec4_t accentColor = {0.26f, 0.68f, 1.0f, 0.0f};

    if (!UI_Home_IntroActive()) {
        return;
    }
    uiHomeIntroTime += SM_AnimDt();
    t = uiHomeIntroTime;
    if (t >= UI_HOME_INTRO_DURATION) {
        UI_Home_IntroSkip();
        return;
    }
    top = -smTop / smScale;
    fadeIn = SM_Ease(Com_Clamp(0.0f, 1.0f, t / 0.55f));
    fadeOut = SM_Ease(Com_Clamp(0.0f, 1.0f, (UI_HOME_INTRO_DURATION - t) / 0.6f));
    a = fadeIn * fadeOut;

    /* Full-screen black foundation, then a restrained cinematic glow. */
    SM_Fill(-1.0f, top - 1.0f, smVW + 2.0f, smBottom - top + 3.0f, black, NULL);

    glowA[3] = 0.018f * a;
    {
        int g;

        /* Layered translucent frames form a soft halo instead of a hard box. */
        for (g = 0; g < 6; g++) {
            float k = (float)(g + 1) / 6.0f;
            float gw = smVW * 0.62f * k;
            float gh = smBottom * 0.62f * k;

            SM_Fill((smVW - gw) * 0.5f, smBottom * 0.46f - gh * 0.5f, gw, gh, glowA, NULL);
        }
    }
    glowB[3] = 0.025f * a;
    SM_Fill(smVW * 0.5f - 2.0f, smBottom * 0.18f, 4.0f, smBottom * 0.56f, glowB, NULL);

    pulse = 0.5f + 0.5f * sinf(t * 2.2f);
    lineColor[3] = (0.045f + 0.025f * pulse) * a;
    SM_Fill(smVW * 0.18f, smBottom * 0.5f, smVW * 0.64f, 1.0f, lineColor, NULL);
    SM_Fill(smVW * 0.18f, smBottom * 0.5f - 32.0f, smVW * 0.64f, 1.0f, lineColor, NULL);

    logoW = smVW * 0.42f;
    if (logoW > 980.0f) {
        logoW = 980.0f;
    }
    logoH = logoW * (280.0f / 1100.0f);
    logoX = (smVW - logoW) * 0.5f;
    logoY = smBottom * 0.44f - logoH * 0.5f;
    if (hr.logo) {
        white[3] = a;
        SM_PicColor(logoX, logoY, logoW, logoH, hr.logo, white, NULL);
    } else {
        vec4_t titleColor = {0.96f, 0.96f, 0.98f, a};
        SM_SpacedText((smVW - SM_SpacedWidth(FONT_DEFAULT, 56.0f, "IRON VEIL", 2.0f, qtrue)) * 0.5f,
                      SM_Baseline(FONT_DEFAULT, 56.0f, logoY, logoH), FONT_DEFAULT, 56.0f, titleColor,
                      "IRON VEIL", 2.0f, qtrue);
    }

    /* Accent rule expands outward under the logo. */
    lineW = (260.0f + 520.0f * SM_Ease(Com_Clamp(0.0f, 1.0f, t / 1.1f)));
    accentColor[3] = 0.85f * a;
    SM_Fill((smVW - lineW) * 0.5f, logoY + logoH + 44.0f, lineW, 2.0f, accentColor, NULL);

    textColor[3] = 0.72f * a;
    SM_SpacedText((smVW - SM_SpacedWidth(FONT_SANS, 13.0f, "LIVE CHAMPIONS // ARENA SHOOTER", 2.1f, qtrue)) * 0.5f,
                  logoY + logoH + 78.0f, FONT_SANS, 13.0f, textColor, "LIVE CHAMPIONS // ARENA SHOOTER", 2.1f,
                  qtrue);

    if (t > 0.9f) {
        vec4_t hintColor = {0.42f, 0.47f, 0.55f, 0.72f * a};
        SM_Centered(smVW * 0.5f, smBottom - 76.0f, 11.0f, hintColor, "PRESS ANY KEY TO CONTINUE", qfalse);
    }
}

void UI_Home_Paint(void) {
    float top;

    SM_BeginFrame();
    UI_Home_LoadMenu();
    UI_Home_LoadRetail();
    top = -smTop / smScale;

    UI_Home_RetailBackdrop();
    if (hr.ranger && !UI_Home_CustomBackground()) {
        SM_Pic(smVW * 0.24f, smBottom - 959.0f, 1350.0f, 959.0f, hr.ranger, NULL);
    }
    UI_Home_DrawLockerBackdrop();
    UI_Home_DrawRail();
    UI_Home_DrawHero();
    UI_Home_DrawSide();

    {
        float lw = SM_Advance(FONT_SANS, 11, "Legal Notices", -1);
        float ly = smBottom - 31.0f;
        float lx = smVW - lw - SM_Len(18.0f);
        float b = SM_Baseline(FONT_SANS, 11, ly + 3.0f, 18.0f);

        SM_Text(lx, b, FONT_SANS, 11, smMuted, "Legal Notices", -1, qfalse);
        SM_Fill(lx, b + 2, lw, 1, smMuted, NULL);
        SM_Hit(lx - SM_Len(8.0f), ly, lw + SM_Len(16.0f), 22.0f, HM_HIT_LEGAL, 0, NULL);
    }
    (void)top;

    UI_Home_Banner();
    UI_Home_NotesPaint();
    UI_Home_DrawIntro();
    SM_EndFrame();
}

qboolean UI_Home_HandleKey(int key) {
    const smHit_t* hit;

    if (UI_Home_IntroActive()) {
        UI_Home_IntroSkip();
        return qtrue;
    }
    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    if (UI_Home_NotesWanted()) {
        return UI_Home_NotesKey(key);
    }
    if (key == K_ESCAPE && (hm2.menu != HM_MENU_MAIN || hfOpen >= 0 || hfc.open)) {
        UI_Home_CloseMenus();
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
    if (hit->type == HM_HIT_FRIEND) {
        int i;

        for (i = 0; i < hvf.count; i++) {
            if (hvf.index[i] == hit->index) {
                trap_SteamFriendAction(hit->index, hvf.list[i].server ? UI_FRIEND_JOIN : UI_FRIEND_PROFILE);
                break;
            }
        }
        return qtrue;
    }
    if (hit->type == HM_HIT_SIDE_TAB) {
        hr.panel = hit->index;
        return qtrue;
    }
    if (hit->type == HM_HIT_CHAMP_PREV) {
        UI_Home_ChampionStep(-1);
        return qtrue;
    }
    if (hit->type == HM_HIT_CHAMP_NEXT) {
        UI_Home_ChampionStep(1);
        return qtrue;
    }
    if (hit->type == HM_HIT_CHAMP_CARD) {
        UI_Home_ChampionApply(hit->index);
        return qtrue;
    }
    if (hit->type == HM_HIT_LEGAL) {
        Menus_CloseAll();
        Menus_ActivateByName("legal");
        return qtrue;
    }
    if (hit->type == HM_HIT_ITEM) {
        UI_Home_ItemActivate(hit->index);
    }
    return qtrue;
}

#define HM_ERROR_H 300.0f
#define HM_ERROR_SIDE 0.15f

static const vec4_t hmErrorDialog = {0.032f, 0.042f, 0.058f, 0.97f};
static char hmError[1024];

void UI_Home_ShowError(const char* text) {
    char* c;

    Q_strncpyz(hmError, text, sizeof(hmError));
    for (c = hmError; *c; c++) {
        if (*c == '\n' || *c == '\r' || *c == '\t') {
            *c = ' ';
        }
    }
}

qboolean UI_Home_ErrorActive(void) {
    return (qboolean)(hmError[0] != '\0');
}

void UI_Home_ErrorPaint(void) {
    float top = smBottom * 0.5f - HM_ERROR_H * 0.5f;
    float x = smVW * HM_ERROR_SIDE;
    float w = smVW * (1.0f - 2.0f * HM_ERROR_SIDE);
    float okW = SM_WebButtonWidth("OK");
    float okX = x + w - okW;
    float okY = top + HM_ERROR_H - 25.0f - SM_WEB_BUTTON_H;
    int starts[SM_MAX_LINES], lens[SM_MAX_LINES];
    int lines, i;

    if (!hmError[0]) {
        return;
    }
    SM_Fill(0, 0, smVW, smBottom, hmBlack80, NULL);
    SM_Fill(0, top, smVW, HM_ERROR_H, hmErrorDialog, NULL);
    SM_SetSpacing(SM_SPACING_H1);
    SM_TextRaw(x + 6.4f, SM_Baseline(FONT_DEFAULT, 32, top + 24.0f, 38.4f), FONT_DEFAULT, 32, smText,
               NOVA_CLIENT_NAME " Error", -1, qfalse);
    SM_SetSpacing(0);
    lines = SM_Wrap(FONT_SANS, HM_TEXT, hmError, w, starts, lens);
    for (i = 0; i < lines; i++) {
        SM_TextRaw(x, SM_Baseline(FONT_SANS, HM_TEXT, top + 88.4f + i * 20.0f, 20.0f), FONT_SANS, HM_TEXT, smText,
                   hmError + starts[i], lens[i], qfalse);
    }
    SM_Hit(0, 0, smVW, smBottom, HM_HIT_ERROR, 0, NULL);
    SM_WebButton(okX, okY, okW, "OK", qfalse, SM_Over(HM_HIT_ERROR_OK, 0), NULL);
    SM_Hit(okX, okY, okW, SM_WEB_BUTTON_H, HM_HIT_ERROR_OK, 0, NULL);
    SM_EndFrame();
}

qboolean UI_Home_ErrorKey(int key) {
    const smHit_t* hit;

    if (key != K_MOUSE1) {
        return qtrue;
    }
    hit = SM_HitAt(smMX, smMY);
    if (hit && hit->type == HM_HIT_ERROR_OK) {
        hmError[0] = '\0';
        trap_Cvar_Set("com_errorMessage", "");
    }
    return qtrue;
}

#define HN_TEXT 8192
#define HN_PARAS 128
#define HN_ROWS 384
#define HN_LINE 20.0f
#define HN_HEAD 18.0f
#define HN_HEAD_LINE 28.0f
#define HN_GAP 10.0f
#define HN_INDENT 18.0f
#define HN_BODY_MAX 0.55f

enum { HN_PLAIN, HN_HEADING, HN_BULLET };

static struct {
    char version[32];
    char text[HN_TEXT];
    int numParas;
    int paraStart[HN_PARAS];
    byte paraKind[HN_PARAS];
    byte paraGap[HN_PARAS];
    float width;
    int numRows;
    int rowStart[HN_ROWS];
    int rowLen[HN_ROWS];
    byte rowKind[HN_ROWS];
    byte rowMark[HN_ROWS];
    float rowY[HN_ROWS];
    float height;
    float scroll;
} hn;

static int UI_Home_NotesInline(const char* in, int len, char* out, int size) {
    int i, n = 0;

    for (i = 0; i < len && n < size - 1; i++) {
        char c = in[i];

        if (c == '`') {
            continue;
        }
        if ((c == '*' || c == '_') && i + 1 < len && in[i + 1] == c) {
            i++;
            continue;
        }
        if (c == '\\' && i + 1 < len && strchr("\\`*_[]()#+-.!", in[i + 1])) {
            out[n++] = in[++i];
            continue;
        }
        if (c == '!' && i + 1 < len && in[i + 1] == '[') {
            int j = i + 2;

            while (j < len && in[j] != ']') {
                j++;
            }
            if (j + 1 < len && in[j + 1] == '(') {
                while (j < len && in[j] != ')') {
                    j++;
                }
                i = j;
                continue;
            }
        }
        if (c == '[') {
            int j = i + 1;

            while (j < len && in[j] != ']') {
                j++;
            }
            if (j + 1 < len && in[j + 1] == '(') {
                int k = j + 2;

                while (k < len && in[k] != ')') {
                    k++;
                }
                if (k < len) {
                    n += UI_Home_NotesInline(in + i + 1, j - i - 1, out + n, size - n);
                    i = k;
                    continue;
                }
            }
        }
        out[n++] = c;
    }
    out[n] = '\0';
    return n;
}

static qboolean UI_Home_NotesRule(const char* s, int len) {
    int i;

    if (len < 3) {
        return qfalse;
    }
    for (i = 0; i < len; i++) {
        if (s[i] != '-' && s[i] != '*' && s[i] != '_' && s[i] != ' ') {
            return qfalse;
        }
    }
    return qtrue;
}

static void UI_Home_NotesLoad(void) {
    static char raw[HN_TEXT];
    const char* p;
    qboolean gap = qfalse;
    int n = 0;

    hn.numParas = 0;
    hn.width = -1.0f;
    hn.scroll = 0.0f;
    if (trap_UpdateNotes(raw, sizeof(raw)) <= 0) {
        return;
    }
    for (p = raw; *p;) {
        const char* eol = strchr(p, '\n');
        const char* s = p;
        int len = eol ? (int)(eol - p) : (int)strlen(p);
        int kind = HN_PLAIN;

        p += len + (eol ? 1 : 0);
        while (len > 0 && *s == ' ') {
            s++;
            len--;
        }
        while (len > 0 && s[len - 1] == ' ') {
            len--;
        }
        if (!len || UI_Home_NotesRule(s, len)) {
            gap = (qboolean)(hn.numParas > 0);
            continue;
        }
        if (*s == '#') {
            while (len > 0 && *s == '#') {
                s++;
                len--;
            }
            while (len > 0 && *s == ' ') {
                s++;
                len--;
            }
            kind = HN_HEADING;
        } else if (len >= 2 && (*s == '-' || *s == '*' || *s == '+') && s[1] == ' ') {
            s += 2;
            len -= 2;
            kind = HN_BULLET;
        } else if (!gap && hn.numParas > 0 && hn.paraKind[hn.numParas - 1] != HN_HEADING && n < HN_TEXT - 2) {
            hn.text[n - 1] = ' ';
            n += UI_Home_NotesInline(s, len, hn.text + n, HN_TEXT - n) + 1;
            continue;
        }
        if (!len || hn.numParas == HN_PARAS || n >= HN_TEXT - 2) {
            continue;
        }
        hn.paraStart[hn.numParas] = n;
        hn.paraKind[hn.numParas] = (byte)kind;
        hn.paraGap[hn.numParas] = (byte)gap;
        hn.numParas++;
        gap = qfalse;
        n += UI_Home_NotesInline(s, len, hn.text + n, HN_TEXT - n) + 1;
    }
}

static void UI_Home_NotesLayout(float width) {
    float y = 0.0f;
    int i, j;

    if (width == hn.width) {
        return;
    }
    hn.width = width;
    hn.numRows = 0;
    for (i = 0; i < hn.numParas; i++) {
        const char* text = hn.text + hn.paraStart[i];
        int kind = hn.paraKind[i];
        float size = kind == HN_HEADING ? HN_HEAD : HM_TEXT;
        float line = kind == HN_HEADING ? HN_HEAD_LINE : HN_LINE;
        int starts[SM_MAX_LINES], lens[SM_MAX_LINES];
        int lines = SM_Wrap(FONT_SANS, size, text, width - (kind == HN_BULLET ? HN_INDENT : 0.0f), starts, lens);

        if (hn.paraGap[i]) {
            y += HN_GAP;
        }
        for (j = 0; j < lines && hn.numRows < HN_ROWS; j++) {
            hn.rowStart[hn.numRows] = hn.paraStart[i] + starts[j];
            hn.rowLen[hn.numRows] = lens[j];
            hn.rowKind[hn.numRows] = (byte)kind;
            hn.rowMark[hn.numRows] = (byte)(kind == HN_BULLET && j == 0);
            hn.rowY[hn.numRows] = y;
            hn.numRows++;
            y += line;
        }
    }
    hn.height = y;
}

static qboolean UI_Home_NotesWanted(void) {
    char status[16];
    char version[32];
    char seen[32];

    if (UI_Home_InMatch() || UI_Home_ErrorActive()) {
        return qfalse;
    }
    trap_Cvar_VariableStringBuffer("cl_updateStatus", status, sizeof(status));
    if (Q_stricmp(status, "available")) {
        return qfalse;
    }
    trap_Cvar_VariableStringBuffer("cl_updateVersion", version, sizeof(version));
    trap_Cvar_VariableStringBuffer("ui_updateNotesSeen", seen, sizeof(seen));
    if (!version[0] || !Q_stricmp(seen, version)) {
        return qfalse;
    }
    if (strcmp(hn.version, version)) {
        Q_strncpyz(hn.version, version, sizeof(hn.version));
        UI_Home_NotesLoad();
    }
    return (qboolean)(hn.numParas > 0);
}

static void UI_Home_NotesClose(qboolean update) {
    trap_Cvar_Set("ui_updateNotesSeen", hn.version);
    if (update) {
        trap_Cmd_ExecuteText(EXEC_APPEND,
                             trap_Cvar_VariableValue("cl_updateAuto") ? "updatedownload\n" : "openupdate\n");
    }
}

static float UI_Home_NotesBodyH(void) {
    float top = -smTop / smScale;
    float room = (smBottom - top) * HN_BODY_MAX;

    return hn.height < room ? hn.height : room;
}

static void UI_Home_NotesPaint(void) {
    static const char* const later = "Update later";
    static const char* const update = "Update";
    float top = -smTop / smScale;
    float x = smVW * HM_ERROR_SIDE;
    float w = smVW * (1.0f - 2.0f * HM_ERROR_SIDE);
    float bodyH, h, band, bodyTop, by, updW, laterW, updX, laterX;
    int i;

    if (!UI_Home_NotesWanted()) {
        return;
    }
    UI_Home_NotesLayout(w - SM_Len(16.0f));
    bodyH = UI_Home_NotesBodyH();
    if (hn.scroll > hn.height - bodyH) {
        hn.scroll = hn.height - bodyH;
    }
    if (hn.scroll < 0.0f) {
        hn.scroll = 0.0f;
    }
    h = 88.4f + bodyH + 25.0f + SM_WEB_BUTTON_H + 25.0f;
    band = top + (smBottom - top - h) * 0.5f;
    bodyTop = band + 88.4f;

    SM_Fill(-1, top, smVW + 2, smBottom - top + 1, hmBlack80, NULL);
    SM_Fill(-1, band, smVW + 2, h, hmErrorDialog, NULL);
    SM_Hit(0, top, smVW, smBottom - top, HM_HIT_NOTES, 0, NULL);

    SM_SetSpacing(SM_SPACING_H1);
    SM_TextRaw(x + 6.4f, SM_Baseline(FONT_DEFAULT, 32, band + 24.0f, 38.4f), FONT_DEFAULT, 32, smText,
               va("A new version is out: %s", hn.version), -1, qfalse);
    SM_SetSpacing(0);

    for (i = 0; i < hn.numRows; i++) {
        int kind = hn.rowKind[i];
        float size = kind == HN_HEADING ? HN_HEAD : HM_TEXT;
        float line = kind == HN_HEADING ? HN_HEAD_LINE : HN_LINE;
        float ry = bodyTop + hn.rowY[i] - hn.scroll;
        float base = SM_Baseline(FONT_SANS, size, ry, line);
        float tx = x + (kind == HN_BULLET ? HN_INDENT : 0.0f);

        if (ry < bodyTop - 0.5f || ry + line > bodyTop + bodyH + 0.5f) {
            continue;
        }
        if (hn.rowMark[i]) {
            SM_Fill(x + 5.0f, base - 6.0f, 4.0f, 4.0f, smText, NULL);
        }
        SM_Text(tx, base, FONT_SANS, size, kind == HN_HEADING ? smGold : smText, hn.text + hn.rowStart[i],
                hn.rowLen[i], qfalse);
    }
    if (hn.height > bodyH) {
        float thumb = bodyH * bodyH / hn.height;
        float pos = (bodyH - thumb) * hn.scroll / (hn.height - bodyH);

        SM_Fill(x + w - SM_Len(4.0f), bodyTop, SM_Len(4.0f), bodyH, smWebButton, NULL);
        SM_Fill(x + w - SM_Len(4.0f), bodyTop + pos, SM_Len(4.0f), thumb, smWebButtonHover, NULL);
    }

    by = band + h - 25.0f - SM_WEB_BUTTON_H;
    updW = SM_WebButtonWidth(update);
    laterW = SM_WebButtonWidth(later);
    updX = x + w - updW;
    laterX = updX - SM_Len(10.0f) - laterW;
    SM_WebButton(laterX, by, laterW, later, qfalse, SM_Over(HM_HIT_NOTES_LATER, 0), NULL);
    SM_Hit(laterX, by, laterW, SM_WEB_BUTTON_H, HM_HIT_NOTES_LATER, 0, NULL);
    SM_WebButton(updX, by, updW, update, qfalse, SM_Over(HM_HIT_NOTES_UPDATE, 0), NULL);
    SM_Hit(updX, by, updW, SM_WEB_BUTTON_H, HM_HIT_NOTES_UPDATE, 0, NULL);
}

static qboolean UI_Home_NotesKey(int key) {
    const smHit_t* hit;

    if (key == K_ESCAPE) {
        UI_Home_NotesClose(qfalse);
        return qtrue;
    }
    if (key == K_MWHEELUP || key == K_MWHEELDOWN) {
        hn.scroll += (key == K_MWHEELUP ? -3.0f : 3.0f) * HN_LINE;
        return qtrue;
    }
    if (key != K_MOUSE1) {
        return qtrue;
    }
    hit = SM_HitAt(smMX, smMY);
    if (hit && hit->type == HM_HIT_NOTES_LATER) {
        UI_Home_NotesClose(qfalse);
    } else if (hit && hit->type == HM_HIT_NOTES_UPDATE) {
        UI_Home_NotesClose(qtrue);
    }
    return qtrue;
}
