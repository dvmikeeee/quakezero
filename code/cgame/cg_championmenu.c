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

#define CM_PANEL_X 10.0f
#define CM_PANEL_Y 288.0f
#define CM_PANEL_W 620.0f
#define CM_PANEL_H 180.0f
#define CM_COLS 15
#define CM_CARD_W 38.0f
#define CM_CARD_H 40.0f
#define CM_CARD_GAP 2.0f
#define CM_ICON 28.0f
#define CM_CARD_X 12.0f
#define CM_CARD_Y 326.0f

static vec4_t cmDim = {0.0f, 0.0f, 0.0f, 0.35f};
static vec4_t cmPanel = {0.065f, 0.065f, 0.066f, 0.95f};
static vec4_t cmCard = {0.105f, 0.105f, 0.107f, 0.88f};
static vec4_t cmCardSelected = {0.240f, 0.135f, 0.050f, 0.97f};
static vec4_t cmGold = {0.84f, 0.37f, 0.11f, 1.0f};
static vec4_t cmMuted = {0.50f, 0.48f, 0.44f, 1.0f};
static vec4_t cmGreen = {0.46f, 0.72f, 0.34f, 1.0f};

static const char* const cmChampionShort[CHAMPION_COUNT] = {
    "REC", "RNG", "ANA", "NYX", "SLH", "ATH", "VIS", "GAL", "BJ", "DOOM",
    "STR", "DK", "EIS", "SOR", "CLT", "SCL", "KEE", "SRG", "KLS", "ORB",
    "URI", "HAY", "VEG", "CYB", "KHN", "BLK", "TOX", "BLW", "MAG"
};

static const byte cmChampionColor[CHAMPION_COUNT][3] = {
    {150, 150, 150}, {70, 170, 255}, {90, 230, 120}, {170, 120, 255}, {255, 110, 220},
    {255, 200, 80}, {255, 80, 80}, {150, 255, 90}, {220, 190, 130}, {255, 70, 50},
    {170, 210, 90}, {255, 120, 40}, {210, 170, 90}, {120, 255, 70}, {140, 190, 255},
    {200, 160, 90}, {255, 170, 70}, {190, 200, 210}, {130, 220, 150}, {200, 160, 255},
    {255, 230, 140}, {210, 210, 255}, {110, 220, 255}, {255, 90, 60}, {255, 215, 100},
    {255, 150, 230}, {140, 240, 90}, {150, 200, 180}, {180, 140, 255}
};

static const char* const cmAbilitySoundPath[CHAMPION_COUNT] = {
    NULL,
    "sound/weapons/plasma/plasmx1a.ogg",
    "sound/items/use_medkit.ogg",
    "sound/items/invul_activate.ogg",
    "sound/weapons/plasma/hyprbf1a.ogg",
    "sound/weapons/grapple/grfire.ogg",
    "sound/items/scout.ogg",
    "sound/items/protect.wav",
    "sound/weapons/hmg/machgf1b.ogg",
    "sound/weapons/melee/fsthum.ogg",
    "sound/weapons/proxmine/wstbfire.ogg",
    "sound/weapons/rocket/rocklf1a.ogg",
    "sound/weapons/machinegun/machgf2b.ogg",
    "sound/weapons/grenade/grenlf1a.ogg",
    "sound/items/armourfield.wav",
    "sound/weapons/melee/fstatck.ogg",
    "sound/weapons/grenade/hgrenb2a.ogg",
    "sound/items/regen.ogg",
    "sound/world/turksquish22.wav",
    "sound/items/guard.ogg",
    "sound/items/protect3.ogg",
    "sound/weapons/machinegun/machgf3b.ogg",
    "sound/weapons/proxmine/wstbactv.ogg",
    "sound/weapons/rocket/rockfly.ogg",
    "sound/world/fire1.wav",
    "sound/world/teleout.ogg",
    "sound/weapons/nailgun/wnalimpd.ogg",
    "sound/items/invul_impact_01.ogg",
    "sound/world/telein.ogg"
};

static const char* const cmVoiceSuffix[CHAMPION_COUNT] = {
    "taunt.wav", "taunt.wav", "pain25_1.wav", "taunt.wav", "pain50_1.wav",
    "taunt.wav", "pain25_1.wav", "pain50_1.wav", "taunt.wav", "pain75_1.wav",
    "pain50_1.wav", "taunt.wav", "pain25_1.wav", "taunt.wav", "pain50_1.wav",
    "pain75_1.wav", "pain25_1.wav", "taunt.wav", "pain50_1.wav", "taunt.wav",
    "pain25_1.wav", "pain50_1.wav", "pain75_1.wav", "taunt.wav", "pain25_1.wav",
    "pain50_1.wav", "taunt.wav", "pain75_1.wav", "taunt.wav"
};

static struct {
    qboolean active;
    int selected;
    int hovered;
    int current;
    qhandle_t icon[CHAMPION_COUNT];
    qboolean iconTried[CHAMPION_COUNT];
    sfxHandle_t abilitySound[CHAMPION_COUNT];
    sfxHandle_t voiceSound[CHAMPION_COUNT];
    qboolean soundsLoaded;
    qboolean viewModelsLoaded;
    qhandle_t medkitModel;
    qhandle_t grappleModel;
    int sightFxTime;
    int lastCooldownWarn;
    float cursorX;
    float cursorY;
    int bindState;
} cm;

static const char* CM_ModelFor(int id) {
    id = (id < 0 || id >= CHAMPION_COUNT) ? CHAMPION_NONE : id;
    if (id == CHAMPION_NONE || !bg_champions[id].model) {
        return "bitterman";
    }
    return bg_champions[id].model;
}

static void CM_Apply(int id) {
    const char* model;
    char modelFile[MAX_QPATH];

    id = (id < 0 || id >= CHAMPION_COUNT) ? CHAMPION_NONE : id;
    model = CM_ModelFor(id);
    if (id == CHAMPION_NONE) {
        Q_strncpyz(modelFile, "bitterman/default", sizeof(modelFile));
    } else {
        Q_strncpyz(modelFile, model, sizeof(modelFile));
    }

    trap_SendConsoleCommand(va("set champion %d\nmodel %s\nheadmodel %s\n", id, modelFile, model));
    cm.selected = id;
}

static qhandle_t CM_Icon(int id) {
    char path[MAX_QPATH];

    if (id < 0 || id >= CHAMPION_COUNT) {
        return 0;
    }
    if (!cm.iconTried[id]) {
        cm.iconTried[id] = qtrue;
        Com_sprintf(path, sizeof(path), "models/players/%s/icon_default", CM_ModelFor(id));
        cm.icon[id] = trap_R_RegisterShaderNoMip(path);
    }
    return cm.icon[id];
}

static void CM_LoadAbilitySounds(void) {
    int i;
    char path[MAX_QPATH];

    if (cm.soundsLoaded) {
        return;
    }
    cm.soundsLoaded = qtrue;
    memset(cm.abilitySound, 0, sizeof(cm.abilitySound));
    memset(cm.voiceSound, 0, sizeof(cm.voiceSound));
    for (i = 0; i < CHAMPION_COUNT; i++) {
        if (cmAbilitySoundPath[i]) {
            cm.abilitySound[i] = trap_S_RegisterSound(cmAbilitySoundPath[i], qfalse);
        }
        Com_sprintf(path, sizeof(path), "sound/player/%s/%s", CM_ModelFor(i), cmVoiceSuffix[i]);
        cm.voiceSound[i] = trap_S_RegisterSound(path, qfalse);
    }
}

static void CM_LoadViewModels(void) {
    if (cm.viewModelsLoaded) {
        return;
    }
    cm.viewModelsLoaded = qtrue;
    cm.medkitModel = cgs.media.medkitUsageModel;
    if (!cm.medkitModel) {
        cm.medkitModel = trap_R_RegisterModel("models/powerups/holdable/medkit.md3");
    }
    cm.grappleModel = trap_R_RegisterModel("models/weapons2/grapple/grapple.md3");
    CG_RegisterWeapon(WP_GRAPPLING_HOOK);
}

static int CM_Current(void) {
    const clientInfo_t* ci = &cgs.clientinfo[cg.clientNum];
    char model[MAX_QPATH];

    if (ci->infoValid && ci->champion > CHAMPION_NONE && ci->champion < CHAMPION_COUNT) {
        return ci->champion;
    }
    if (ci->infoValid && ci->modelName[0]) {
        return BG_ChampionForModel(ci->modelName);
    }
    trap_Cvar_VariableStringBuffer("model", model, sizeof(model));
    return BG_ChampionForModel(model);
}

static int CM_ChampionForClient(int clientNum) {
    const clientInfo_t* ci;

    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return CHAMPION_NONE;
    }
    ci = &cgs.clientinfo[clientNum];
    if (ci->infoValid && ci->champion > CHAMPION_NONE && ci->champion < CHAMPION_COUNT) {
        return ci->champion;
    }
    if (ci->infoValid && ci->modelName[0]) {
        return BG_ChampionForModel(ci->modelName);
    }
    return CM_Current();
}

static void CM_SlotRect(int slot, float* x, float* y, float* w, float* h) {
    int col = slot % CM_COLS;
    int row = slot / CM_COLS;

    *x = CM_CARD_X + col * (CM_CARD_W + CM_CARD_GAP);
    *y = CM_CARD_Y + row * (CM_CARD_H + CM_CARD_GAP);
    *w = CM_CARD_W;
    *h = CM_CARD_H;
}

static void CM_DrawCard(int id, int slot) {
    float x, y, w, h;
    float ix, iy;
    qboolean selected = (qboolean)(cm.selected == id);
    qboolean hovered = (qboolean)(cm.hovered == id);
    qboolean current = (qboolean)(cm.current == id);
    qhandle_t icon;

    CM_SlotRect(slot, &x, &y, &w, &h);
    CG_FillRect(x, y, w, h, (selected || hovered) ? cmCardSelected : cmCard);
    if (selected || hovered) {
        CG_FillRect(x, y, 2.0f, h, cmGold);
    }
    if (current) {
        CG_FillRect(x, y, w, 2.0f, cmGreen);
    }
    CG_FillRect(x, y, w, 1.0f, selected ? cmGold : cmMuted);
    CG_FillRect(x, y + h - 1.0f, w, 1.0f, selected ? cmGold : cmMuted);

    icon = CM_Icon(id);
    ix = x + (w - CM_ICON) * 0.5f;
    iy = y + (h - CM_ICON) * 0.5f;
    if (icon) {
        CG_DrawPic(ix, iy, CM_ICON, CM_ICON, icon);
    } else {
        vec4_t color = {0.84f, 0.37f, 0.11f, 1.0f};
        CG_FillRect(ix, iy, CM_ICON, CM_ICON, selected ? color : cmMuted);
        CG_DrawSmallStringColor((int)(ix + 4), (int)(iy + 8), cmChampionShort[id], cmGold);
    }
}

void CG_ChampionMenu_Draw(void) {
    char hint[256];
    int displayId;
    int hoverSlot;
    float hx, hy, hw, hh;

    if (!cm.active || (cgs.gametype != GT_FFA && cgs.gametype != GT_SLIPGATE)) {
        return;
    }
    cm.current = CM_Current();
    cm.hovered = -1;
    if (cm.cursorX > 0.0f && cm.cursorY > 0.0f) {
        for (hoverSlot = 0; hoverSlot < CHAMPION_COUNT; hoverSlot++) {
            CM_SlotRect(hoverSlot, &hx, &hy, &hw, &hh);
            if (cm.cursorX >= hx && cm.cursorX <= hx + hw &&
                cm.cursorY >= hy && cm.cursorY <= hy + hh) {
                cm.hovered = hoverSlot;
                break;
            }
        }
    }

    CG_FillRect(0, 0, 640, 480, cmDim);
    CG_FillRect(CM_PANEL_X, CM_PANEL_Y, CM_PANEL_W, CM_PANEL_H, cmPanel);
    CG_FillRect(CM_PANEL_X, CM_PANEL_Y, CM_PANEL_W, 1.0f, cmGold);
    CG_FillRect(CM_PANEL_X, CM_PANEL_Y + CM_PANEL_H - 1.0f, CM_PANEL_W, 1.0f, cmGold);

    CG_DrawBigStringColor((int)CM_PANEL_X + 12, (int)CM_PANEL_Y + 7,
                          (cgs.gametype == GT_SLIPGATE) ? "CHAMPIONS  /  SLIPGATE" : "CHAMPIONS  /  FFA", cmGold);
    CG_DrawSmallStringColor((int)CM_PANEL_X + CM_PANEL_W - 84, (int)CM_PANEL_Y + 10, "H  CLOSE", cmMuted);
    {
        int i;
        for (i = 0; i < CHAMPION_COUNT; i++) {
            CM_DrawCard(i, i);
        }
    }

    displayId = cm.hovered >= 0 ? cm.hovered : cm.selected;
    if (displayId < 0 || displayId >= CHAMPION_COUNT) {
        displayId = CHAMPION_NONE;
    }
    Com_sprintf(hint, sizeof(hint), "%s  //  %s", bg_champions[displayId].name ? bg_champions[displayId].name : "Recruit",
                bg_champions[displayId].abilityName ? bg_champions[displayId].abilityName : "");
    CG_DrawBigStringColor((int)CM_PANEL_X + 12, (int)CM_PANEL_Y + 128, hint, cmGold);

    if (cm.cursorX > 0.0f && cm.cursorY > 0.0f) {
        CG_FillRect(cm.cursorX - 2.0f, cm.cursorY - 2.0f, 5.0f, 1.0f, cmGold);
        CG_FillRect(cm.cursorX - 2.0f, cm.cursorY - 2.0f, 1.0f, 5.0f, cmGold);
    }
}

void CG_ChampionMenu_SetCursor(int x, int y) {
    cm.cursorX = (float)x;
    cm.cursorY = (float)y;
}

static void CM_Close(void) {
    int catcher;

    if (!cm.active) {
        return;
    }
    cm.active = qfalse;
    catcher = trap_Key_GetCatcher();
    trap_Key_SetCatcher(catcher & ~KEYCATCH_CGAME);
}

void CG_ChampionMenu_Init(void) {
    char binding[128];

    memset(&cm, 0, sizeof(cm));
    cm.bindState = 0;
    trap_Key_SetCatcher(trap_Key_GetCatcher() & ~KEYCATCH_CGAME);

    if (cm.bindState == 0) {
        cm.bindState = 1;
        trap_Key_GetBindingBuf('h', binding, sizeof(binding));
        if (!binding[0] || !Q_stricmp(binding, "+chat") || !Q_stricmp(binding, "messagemode")) {
            if (binding[0]) {
                CG_Printf("Champion menu: H rebound from '%s' (bind h +chat to restore chat).\n", binding);
            }
            trap_SendConsoleCommand("bind h champmenu\n");
        }
        trap_Key_GetBindingBuf('v', binding, sizeof(binding));
        if (!binding[0]) {
            trap_SendConsoleCommand("bind v ability\n");
        }
    }
}

void CG_ChampionMenu_Shutdown(void) {
    CM_Close();
}

void CG_ChampionMenu_f(void) {
    int catcher;

    if (cgs.gametype != GT_FFA && cgs.gametype != GT_SLIPGATE) {
        CG_Printf("Champion select is available in FFA and Slipgate.\n");
        return;
    }
    if (cm.active) {
        CM_Close();
        return;
    }

    cm.active = qtrue;
    cm.selected = CM_Current();
    cm.current = cm.selected;
    catcher = trap_Key_GetCatcher();
    trap_Key_SetCatcher(catcher | KEYCATCH_CGAME);
}

qboolean CG_ChampionMenu_KeyEvent(int key, qboolean down) {
    int i;
    float x, y, w, h;

    if (!cm.active) {
        return qfalse;
    }
    if (!down) {
        return qtrue;
    }
    if (key == K_ESCAPE || key == 'h' || key == 'H') {
        CM_Close();
        return qtrue;
    }
    if (key >= '1' && key <= '9') {
        int id = key - '1';
        if (id < CHAMPION_COUNT) {
            CM_Apply(id);
        }
        return qtrue;
    }
    if (key == K_LEFTARROW) {
        cm.selected = (cm.selected + CHAMPION_COUNT - 1) % CHAMPION_COUNT;
        return qtrue;
    }
    if (key == K_RIGHTARROW) {
        cm.selected = (cm.selected + 1) % CHAMPION_COUNT;
        return qtrue;
    }
    if (key == K_UPARROW) {
        cm.selected = (cm.selected + CHAMPION_COUNT - CM_COLS) % CHAMPION_COUNT;
        return qtrue;
    }
    if (key == K_DOWNARROW) {
        cm.selected = (cm.selected + CM_COLS) % CHAMPION_COUNT;
        return qtrue;
    }
    if (key == K_ENTER || key == K_KP_ENTER) {
        CM_Apply(cm.selected);
        return qtrue;
    }
    if (key == K_MOUSE1) {
        for (i = 0; i < CHAMPION_COUNT; i++) {
            CM_SlotRect(i, &x, &y, &w, &h);
            if (cm.cursorX >= x && cm.cursorX <= x + w && cm.cursorY >= y && cm.cursorY <= y + h) {
                CM_Apply(i);
                break;
            }
        }
        return qtrue;
    }
    return qtrue;
}

qboolean CG_ChampionMenu_Active(void) {
    return cm.active;
}

/* ------------------------------------------------------------------------- */
/* Ability event, HUD, view models and through-wall sight overlay             */

void CG_ChampionAbilityEvent(centity_t* cent, int champion) {
    int clientNum;
    sfxHandle_t sfx;

    if (champion <= CHAMPION_NONE || champion >= CHAMPION_COUNT) {
        return;
    }
    CM_LoadAbilitySounds();
    if (!cent) {
        return;
    }
    clientNum = cent->currentState.clientNum;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        clientNum = cent->currentState.number;
    }
    sfx = cm.abilitySound[champion];
    if (sfx) {
        trap_S_StartSound(NULL, cent->currentState.number, CHAN_ITEM, sfx);
    }
    if (clientNum == cg.snap->ps.clientNum) {
        cg.championUseTime = cg.time;
        cg.championUseChampion = champion;
        if (cm.voiceSound[champion]) {
            trap_S_StartSound(NULL, cent->currentState.number, CHAN_VOICE, cm.voiceSound[champion]);
        }
    }
    if (champion == CHAMPION_ANARKI && clientNum >= 0 && clientNum < MAX_CLIENTS) {
        cgs.clientinfo[clientNum].medkitUsageTime = cg.time;
    }
}

static void CM_DrawBox(float x, float y, float w, float h, const vec4_t color) {
    CG_FillRect(x, y, w, h, color);
}

static void CM_Border(float x, float y, float w, float h, float t, const vec4_t color) {
    CG_FillRect(x, y, w, t, color);
    CG_FillRect(x, y + h - t, w, t, color);
    CG_FillRect(x, y, t, h, color);
    CG_FillRect(x + w - t, y, t, h, color);
}

static void CM_DrawHourglass(float cx, float cy, float w, float h, float frac, const vec4_t color) {
    int rows = 6;
    int r;
    float half = h * 0.5f;
    float rowH = half / (float)rows;

    for (r = 0; r < rows; r++) {
        float t = ((float)r + 0.5f) / (float)rows;
        float rw = w * (1.0f - t);
        if (rw < 1.5f) {
            rw = 1.5f;
        }
        CG_FillRect(cx - rw * 0.5f, cy + (float)r * rowH, rw, rowH + 0.6f, color);
    }
    for (r = 0; r < rows; r++) {
        float t = ((float)r + 0.5f) / (float)rows;
        float rw = w * t;
        if (rw < 1.5f) {
            rw = 1.5f;
        }
        CG_FillRect(cx - rw * 0.5f, cy + half + (float)r * rowH, rw, rowH + 0.6f, color);
    }
    if (frac > 0.02f) {
        int sandRows = (int)(frac * (float)(rows * 2) + 0.5f);
        if (sandRows < 1) {
            sandRows = 1;
        }
        if (sandRows > rows * 2) {
            sandRows = rows * 2;
        }
        for (r = 0; r < sandRows; r++) {
            float yy = cy + (float)r * (h / (float)(rows * 2));
            float rw = w * 0.55f * ((float)(r + 1) / (float)(rows * 2));
            if (rw < 1.2f) {
                rw = 1.2f;
            }
            CG_FillRect(cx - rw * 0.5f, yy, rw, 1.1f, color);
        }
    }
}

static void CM_DrawCenteredSmall(const char* text, float cx, float y, const vec4_t color) {
    int len = (int)strlen(text);
    vec4_t tmp;
    Vector4Copy(color, tmp);
    CG_DrawSmallStringColor((int)(cx - (float)(len * SMALLCHAR_WIDTH) * 0.5f), (int)y, text, tmp);
}

void CG_ChampionAbilityHUD_Draw(void) {
    int champ;
    const championDef_t* def;
    const playerState_t* ps;
    int state;
    int charges;
    int cooldown;
    int maxCharges;
    qboolean active, cooling, ready, noAbility;
    float box, labelH, x, y;
    vec4_t bg = {0.025f, 0.025f, 0.030f, 0.80f};
    vec4_t panel = {0.015f, 0.015f, 0.020f, 0.85f};
    vec4_t accent, dimAccent, white = {1.0f, 1.0f, 1.0f, 1.0f};
    char buf[32];
    qhandle_t icon;

    if (!cg_championAbilityHud.integer || !cg.snap) {
        return;
    }
    {
        const char* info = CG_ConfigString(CS_SERVERINFO);
        const char* abilities;

        if (atoi(Info_ValueForKey(info, "g_champions")) == 0) {
            return;
        }
        abilities = Info_ValueForKey(info, "g_characterAbilities");
        if (abilities && abilities[0] && atoi(abilities) == 0) {
            return;
        }
    }
    if (cg.snap->ps.pm_type == PM_SPECTATOR || cg.snap->ps.pm_type == PM_INTERMISSION ||
        cg.snap->ps.stats[STAT_HEALTH] <= 0) {
        return;
    }
    champ = CM_ChampionForClient(cg.snap->ps.clientNum);
    if (champ < 0 || champ >= CHAMPION_COUNT) {
        return;
    }
    def = BG_Champion(champ);
    ps = &cg.snap->ps;
    {
        int packed = ps->stats[STAT_ABILITY_COOLDOWN];
        state = (packed >> 6) & 0x3F;
        cooldown = packed & 0x3F;
    }
    charges = state & 0x0F;
    maxCharges = BG_ChampionAbilityCharges(champ);
    active = (qboolean)((state & 0x10) != 0);
    noAbility = (qboolean)(def->ability == CHAMPION_ABILITY_NONE);
    if (noAbility) {
        charges = 0;
        cooldown = 0;
        maxCharges = 0;
    }
    cooling = (qboolean)(!noAbility && charges <= 0 && cooldown > 0);
    ready = (qboolean)(!noAbility && charges > 0);

    box = (float)cg_championAbilitySize.value;
    if (box < 24.0f) {
        box = 24.0f;
    } else if (box > 88.0f) {
        box = 88.0f;
    }
    labelH = 11.0f;
    x = cg_championAbilityX.value;
    y = cg_championAbilityY.value;
    if (x < 4.0f) {
        x = 4.0f;
    }
    if (y < 4.0f) {
        y = 4.0f;
    }
    if (x + box > 636.0f) {
        x = 636.0f - box;
    }
    if (y + box + labelH > 476.0f) {
        y = 476.0f - box - labelH;
    }

    accent[0] = cmChampionColor[champ][0] / 255.0f;
    accent[1] = cmChampionColor[champ][1] / 255.0f;
    accent[2] = cmChampionColor[champ][2] / 255.0f;
    accent[3] = 1.0f;
    dimAccent[0] = accent[0] * 0.55f;
    dimAccent[1] = accent[1] * 0.55f;
    dimAccent[2] = accent[2] * 0.55f;
    dimAccent[3] = 0.95f;

    /* outer frame + dark panel */
    CM_DrawBox(x - 2.0f, y - 2.0f, box + 4.0f, box + 4.0f,
               active ? white : (ready ? accent : dimAccent));
    CM_DrawBox(x, y, box, box, bg);

    icon = CM_Icon(champ);
    if (icon) {
        CG_DrawPic(x + 2.0f, y + 2.0f, box - 4.0f, box - 4.0f, icon);
    } else {
        CM_DrawBox(x + 3.0f, y + 3.0f, box - 6.0f, box - 6.0f, noAbility ? dimAccent : accent);
        CM_DrawCenteredSmall(cmChampionShort[champ], x + box * 0.5f, y + box * 0.5f - 4.0f, white);
    }

    if (noAbility) {
        vec4_t shroud = {0.0f, 0.0f, 0.0f, 0.50f};
        CM_DrawBox(x, y, box, box, shroud);
        CM_DrawCenteredSmall("--", x + box * 0.5f, y + box * 0.5f - 4.0f, white);
    } else if (cooling) {
        float maxCd = (def->abilityCooldown > 0) ? (float)(def->abilityCooldown / 1000) : 45.0f;
        float frac = (float)cooldown / maxCd;
        vec4_t shroud = {0.0f, 0.0f, 0.0f, 0.48f};
        vec4_t sand = {accent[0], accent[1], accent[2], 0.30f};
        vec4_t glass = {accent[0], accent[1], accent[2], 0.95f};
        if (frac < 0.0f) {
            frac = 0.0f;
        } else if (frac > 1.0f) {
            frac = 1.0f;
        }
        CM_DrawBox(x, y, box, box, shroud);
        /* falling-sand sweep: remaining time fills the lower part */
        CM_DrawBox(x + 2.0f, y + 2.0f + (box - 4.0f) * (1.0f - frac), box - 4.0f,
                   (box - 4.0f) * frac, sand);
        CM_DrawHourglass(x + box - 13.0f, y + 4.0f, 10.0f, 13.0f, frac, glass);
        Com_sprintf(buf, sizeof(buf), "%d", cooldown);
        CM_DrawCenteredSmall(buf, x + box * 0.5f, y + box * 0.5f - 4.0f, white);
    } else if (active) {
        float pulse = 0.5f + 0.5f * sinf((float)cg.time * 0.008f);
        vec4_t glow = {1.0f, 1.0f, 1.0f, 0.20f + 0.25f * pulse};
        CM_DrawBox(x + box - 9.0f, y + 4.0f, 5.0f, 5.0f, glow);
    }

    /* key hint: show the actual bound ability key */
    {
        char keyHint[32];
        int i, keyLen, boxW;
        float boxX;
        vec4_t keyBg = {0.02f, 0.02f, 0.025f, 0.92f};
        vec4_t keyColor;

        CG_KeyNameForCommand("ability", keyHint, sizeof(keyHint));
        for (i = 0; keyHint[i]; i++) {
            if (keyHint[i] >= 'a' && keyHint[i] <= 'z') {
                keyHint[i] = (char)(keyHint[i] - 'a' + 'A');
            }
        }
        keyLen = (int)strlen(keyHint);
        boxW = keyLen * SMALLCHAR_WIDTH + 4;
        if (boxW < 12) {
            boxW = 12;
        }
        boxX = x - 4.0f;
        if (boxX < 2.0f) {
            boxX = 2.0f;
        }
        if (boxX + boxW > 638.0f) {
            boxX = 638.0f - boxW;
        }
        CM_DrawBox(boxX, y - 4.0f, (float)boxW, 12.0f, keyBg);
        CM_Border(boxX, y - 4.0f, (float)boxW, 12.0f, 1.0f, accent);
        Vector4Copy(ready ? accent : dimAccent, keyColor);
        CG_DrawSmallStringColor((int)(boxX + (boxW - keyLen * SMALLCHAR_WIDTH) * 0.5f),
                                (int)(y - 3.0f), keyHint, keyColor);
    }

    /* charge pips for multi-charge abilities */
    if (maxCharges > 1) {
        int i;
        float pipW = 5.0f;
        float total = maxCharges * pipW + (maxCharges - 1) * 1.0f;
        float px = x + (box - total) * 0.5f;
        float py = y + box - 7.0f;
        for (i = 0; i < maxCharges; i++) {
            vec4_t pip;
            if (i < charges) {
                Vector4Copy(accent, pip);
            } else {
                Vector4Copy(dimAccent, pip);
            }
            CM_DrawBox(px + i * (pipW + 1.0f), py, pipW, 3.0f, pip);
        }
    }

    /* label strip below with per-champion badge code */
    CM_DrawBox(x, y + box + 1.0f, box, labelH, panel);
    CM_Border(x, y + box + 1.0f, box, labelH, 1.0f, active ? white : (ready ? accent : dimAccent));
    CM_DrawCenteredSmall(cmChampionShort[champ], x + box * 0.5f, y + box + 2.0f,
                         ready ? accent : dimAccent);
}

static void CM_DrawMedkitViewModel(float t) {
    float f = t / 1100.0f;
    float raise, inject = 0.0f;
    float xOff, yOff, zOff, pitch, roll;
    vec3_t angles;
    refEntity_t ent;

    if (f < 0.0f) {
        f = 0.0f;
    } else if (f > 1.0f) {
        f = 1.0f;
    }
    if (f < 0.32f) {
        float u = f / 0.32f;
        raise = u * u * (3.0f - 2.0f * u);
    } else if (f < 0.72f) {
        raise = 1.0f;
    } else {
        float u = (f - 0.72f) / 0.28f;
        raise = 1.0f - u * u * (3.0f - 2.0f * u);
    }
    if (f >= 0.32f && f < 0.72f) {
        float u = (f - 0.32f) / 0.40f;
        inject = sinf(u * M_PI * 2.0f) * (1.0f - 0.25f * u);
    }
    if (!cm.medkitModel) {
        CM_LoadViewModels();
    }
    if (!cm.medkitModel) {
        return;
    }
    xOff = 9.0f - 2.0f * raise + 0.8f * inject;
    yOff = -22.0f + 13.0f * raise;
    zOff = 24.0f + 2.0f * inject;
    pitch = 18.0f - 10.0f * raise - 8.0f * inject;
    roll = 24.0f - 16.0f * raise + 4.0f * inject;
    VectorCopy(cg.refdefViewAngles, angles);
    angles[PITCH] += pitch;
    angles[ROLL] += roll;
    angles[YAW] -= 8.0f;

    memset(&ent, 0, sizeof(ent));
    VectorCopy(cg.refdef.vieworg, ent.origin);
    VectorMA(ent.origin, xOff, cg.refdef.viewaxis[1], ent.origin);
    VectorMA(ent.origin, yOff, cg.refdef.viewaxis[2], ent.origin);
    VectorMA(ent.origin, zOff, cg.refdef.viewaxis[0], ent.origin);
    AnglesToAxis(angles, ent.axis);
    ent.hModel = cm.medkitModel;
    ent.renderfx = RF_DEPTHHACK | RF_FIRST_PERSON | RF_MINLIGHT | RF_NOSHADOW;
    ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = ent.shaderRGBA[3] = 255;
    trap_R_AddRefEntityToScene(&ent);
}

static void CM_DrawGrappleViewModel(float t, qboolean attached) {
    float raise, xOff, yOff, zOff;
    vec3_t angles;
    refEntity_t ent;

    if (!cm.grappleModel) {
        CM_LoadViewModels();
    }
    if (!cm.grappleModel) {
        return;
    }
    if (attached) {
        t = 380.0f;
    }
    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 760.0f) {
        t = 760.0f;
    }
    if (t < 180.0f) {
        raise = t / 180.0f;
    } else if (t < 700.0f) {
        raise = 1.0f;
    } else {
        raise = 1.0f - (t - 700.0f) / 60.0f;
    }
    if (raise < 0.0f) {
        raise = 0.0f;
    } else if (raise > 1.0f) {
        raise = 1.0f;
    }
    xOff = 7.0f;
    yOff = -14.0f + 8.0f * raise;
    zOff = 22.0f + 4.0f * raise;
    VectorCopy(cg.refdefViewAngles, angles);
    angles[PITCH] += 4.0f - 4.0f * raise;
    angles[ROLL] -= 6.0f;
    memset(&ent, 0, sizeof(ent));
    VectorCopy(cg.refdef.vieworg, ent.origin);
    VectorMA(ent.origin, xOff, cg.refdef.viewaxis[1], ent.origin);
    VectorMA(ent.origin, yOff, cg.refdef.viewaxis[2], ent.origin);
    VectorMA(ent.origin, zOff, cg.refdef.viewaxis[0], ent.origin);
    AnglesToAxis(angles, ent.axis);
    ent.hModel = cm.grappleModel;
    ent.renderfx = RF_DEPTHHACK | RF_FIRST_PERSON | RF_MINLIGHT | RF_NOSHADOW;
    ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = ent.shaderRGBA[3] = 255;
    trap_R_AddRefEntityToScene(&ent);
}

void CG_ChampionViewWeapon(playerState_t* ps) {
    int champ;
    int t;

    if (!ps || cg.renderingThirdPerson || cg_letterboxDrawn) {
        return;
    }
    if (ps->pm_type == PM_SPECTATOR || ps->pm_type == PM_INTERMISSION || ps->pm_type == PM_TUTORIAL) {
        return;
    }
    champ = CM_ChampionForClient(ps->clientNum);
    if (champ <= CHAMPION_NONE || champ >= CHAMPION_COUNT) {
        return;
    }
    t = cg.time - cg.championUseTime;
    if (champ == CHAMPION_ANARKI && cg.championUseChampion == CHAMPION_ANARKI &&
        t >= 0 && t < 1100) {
        CM_DrawMedkitViewModel((float)t);
    }
    if (champ == CHAMPION_ATHENA) {
        qboolean attached = (qboolean)((ps->pm_flags & PMF_GRAPPLE_PULL) != 0);
        if ((cg.championUseChampion == CHAMPION_ATHENA && t >= 0 && t < 760) || attached) {
            CM_DrawGrappleViewModel((float)(t >= 0 ? t : 380), attached);
        }
        if (attached && ps->clientNum >= 0 && ps->clientNum < MAX_CLIENTS) {
            centity_t* hook = cg.hookEntities[ps->clientNum];
            if (hook && hook->currentValid) {
                vec3_t start;
                VectorCopy(cg.refdef.vieworg, start);
                VectorMA(start, 12.0f, cg.refdef.viewaxis[0], start);
                CG_GrappleTrail(&cg.predictedPlayerEntity, hook, start);
            }
        }
    }
}

qboolean CG_ChampionDroneControlling(const playerState_t* ps) {
    int packed;

    if (!ps) {
        return qfalse;
    }
    if (ps->pm_type == PM_SPECTATOR || ps->pm_type == PM_DEAD ||
        ps->pm_type == PM_INTERMISSION) {
        return qfalse;
    }
    packed = ps->stats[STAT_ABILITY_COOLDOWN];
    return (qboolean)(((packed >> 6) & CHAMPION_DRONE_STAT_BIT) != 0);
}

static entityState_t* CM_FindDroneState(snapshot_t* snap, int ownerClientNum) {
    int i;

    if (!snap) {
        return NULL;
    }
    for (i = 0; i < snap->numEntities; i++) {
        entityState_t* es = &snap->entities[i];
        if (es->eType == ET_GENERAL && es->generic1 == CHAMPION_DRONE_MARKER &&
            es->otherEntityNum == ownerClientNum) {
            return es;
        }
    }
    return NULL;
}

qboolean CG_ChampionDroneViewOrigin(vec3_t outOrigin, vec3_t outAngles) {
    static qboolean cachedValid = qfalse;
    static int cachedTime = 0;
    static vec3_t cachedOrigin;
    static vec3_t cachedAngles;
    entityState_t* cur;
    entityState_t* next;
    vec3_t p0, p1, a0, a1;
    float f = 0.0f;
    int ownerNum;

    if (!cg.snap) {
        return qfalse;
    }
    ownerNum = cg.snap->ps.clientNum;
    cur = CM_FindDroneState(cg.snap, ownerNum);
    if (!cur) {
        if (cachedValid && cg.time - cachedTime < 250) {
            if (outOrigin) {
                VectorCopy(cachedOrigin, outOrigin);
            }
            if (outAngles) {
                VectorCopy(cachedAngles, outAngles);
            }
            return qtrue;
        }
        cachedValid = qfalse;
        return qfalse;
    }

    BG_EvaluateTrajectory(&cur->pos, cg.snap->serverTime, p0);
    BG_EvaluateTrajectory(&cur->apos, cg.snap->serverTime, a0);
    next = cg.nextSnap ? CM_FindDroneState(cg.nextSnap, ownerNum) : NULL;
    if (next && cg.nextSnap->serverTime > cg.snap->serverTime) {
        f = ((float)(cg.time - cg.snap->serverTime) + cg.timeFraction) /
            (float)(cg.nextSnap->serverTime - cg.snap->serverTime);
        if (f < 0.0f) {
            f = 0.0f;
        } else if (f > 1.0f) {
            f = 1.0f;
        }
        BG_EvaluateTrajectory(&next->pos, cg.nextSnap->serverTime, p1);
        BG_EvaluateTrajectory(&next->apos, cg.nextSnap->serverTime, a1);
        p0[0] += f * (p1[0] - p0[0]);
        p0[1] += f * (p1[1] - p0[1]);
        p0[2] += f * (p1[2] - p0[2]);
        a0[0] = LerpAngle(a0[0], a1[0], f);
        a0[1] = LerpAngle(a0[1], a1[1], f);
        a0[2] = LerpAngle(a0[2], a1[2], f);
    }

    VectorCopy(p0, cachedOrigin);
    VectorCopy(a0, cachedAngles);
    cachedValid = qtrue;
    cachedTime = cg.time;
    if (outOrigin) {
        VectorCopy(p0, outOrigin);
    }
    if (outAngles) {
        VectorCopy(a0, outAngles);
    }
    return qtrue;
}

void CG_ChampionSightOverlay(void) {
    int champ;
    const playerState_t* ps;
    int i;

    if (!cg.snap) {
        return;
    }
    ps = &cg.snap->ps;
    champ = CM_ChampionForClient(ps->clientNum);
    if (champ <= CHAMPION_NONE || champ >= CHAMPION_COUNT) {
        return;
    }
    if (BG_Champion(champ)->ability != CHAMPION_ABILITY_SIGHT) {
        return;
    }
    if (!((ps->stats[STAT_ABILITY_COOLDOWN] >> 6) & 0x10)) {
        return;
    }
    if (cg.time < cm.sightFxTime + 350) {
        return;
    }
    cm.sightFxTime = cg.time;
    for (i = 0; i < MAX_CLIENTS; i++) {
        centity_t* cent;
        floatingEffect_t* fx;
        if (i == ps->clientNum || !cgs.clientinfo[i].infoValid) {
            continue;
        }
        if (cgs.gametype >= GT_TEAM && cgs.clientinfo[i].team == cgs.clientinfo[ps->clientNum].team) {
            continue;
        }
        cent = &cg_entities[i];
        if (!cent->currentValid || cent->currentState.eType != ET_PLAYER ||
            (cent->currentState.eFlags & EF_DEAD)) {
            continue;
        }
        fx = CG_AllocFloatingEffect();
        if (!fx) {
            break;
        }
        fx->type = FE_POI;
        fx->owner = NULL;
        VectorCopy(cent->lerpOrigin, fx->origin);
        fx->color[0] = 1.0f;
        fx->color[1] = 0.22f;
        fx->color[2] = 0.22f;
        fx->color[3] = 0.95f;
        fx->shader = cgs.media.poiShader;
        fx->zOffset = 64.0f;
        fx->worldSize = 20.0f;
        fx->minPixels = 10.0f;
        fx->lifeRate = 450.0f;
        fx->fadeStart = 250.0f;
        fx->doFade = 1;
        fx->followNum = i;
    }
}
