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

#include <stdio.h>
#include <string.h>

typedef enum {
    CH_HIT_CARD = SM_HIT_SHARED + 300,
    CH_HIT_DONE
} chHitType_t;

static const vec4_t chPage = {0.020f, 0.028f, 0.040f, 0.18f};
static const vec4_t chCard = {0.030f, 0.040f, 0.055f, 0.52f};
static const vec4_t chCardHover = {0.062f, 0.082f, 0.110f, 0.70f};
static const vec4_t chCardSelected = {0.085f, 0.118f, 0.160f, 0.82f};
static const vec4_t chText = {0.945f, 0.960f, 0.980f, 1.0f};
static const vec4_t chMuted = {0.55f, 0.61f, 0.69f, 1.0f};
static const vec4_t chSubtle = {0.31f, 0.37f, 0.45f, 1.0f};
static const vec4_t chGold = {124 / 255.0f, 190 / 255.0f, 1.0f, 1.0f};
static const vec4_t chGreen = {104 / 255.0f, 196 / 255.0f, 150 / 255.0f, 1.0f};
static const vec4_t chOnGold = {0.030f, 0.050f, 0.080f, 1.0f};

static float chAccent[CHAMPION_COUNT];

static void CH_AbilityKey(char* out, int outSize) {
    int k;
    char* p;

    if (!out || outSize <= 0) {
        return;
    }
    for (k = 0; k < K_LAST_KEY; k++) {
        char binding[MAX_STRING_CHARS];

        trap_Key_GetBindingBuf(k, binding, sizeof(binding));
        if (binding[0] && !Q_stricmp(binding, "ability")) {
            trap_Key_KeynumToStringBuf(k, out, outSize);
            for (p = out; *p; p++) {
                if (*p >= 'a' && *p <= 'z') {
                    *p = (char)(*p - 'a' + 'A');
                }
            }
            return;
        }
    }
    Q_strncpyz(out, "UNBOUND", outSize);
}

static void CH_MixColor(vec4_t out, const vec4_t a, const vec4_t b, float t) {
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

static struct {
    int selected;
    int current;
    qhandle_t icon[CHAMPION_COUNT];
    qboolean iconTried[CHAMPION_COUNT];
} ch;

static qhandle_t CH_Icon(int id) {
    char path[MAX_QPATH];

    if (id < 0 || id >= CHAMPION_COUNT) {
        return 0;
    }
    if (!ch.iconTried[id]) {
        const char* model = BG_Champion(id)->model;
        if (!model || !model[0]) {
            model = "bitterman";
        }
        ch.iconTried[id] = qtrue;
        Com_sprintf(path, sizeof(path), "models/players/%s/icon_default", model);
        ch.icon[id] = trap_R_RegisterShaderNoMip(path);
    }
    return ch.icon[id];
}

static const char* CH_ShortName(int id) {
    switch (id) {
        case CHAMPION_RANGER: return "RNG";
        case CHAMPION_ANARKI: return "ANA";
        case CHAMPION_NYX: return "NYX";
        case CHAMPION_SLASH: return "SLH";
        case CHAMPION_ATHENA: return "ATH";
        case CHAMPION_VISOR: return "VIS";
        case CHAMPION_GALENA: return "GAL";
        case CHAMPION_BJ: return "BJ";
        case CHAMPION_DOOM: return "DOOM";
        case CHAMPION_STROGG: return "STR";
        case CHAMPION_DEATHKNIGHT: return "DK";
        case CHAMPION_EISEN: return "EIS";
        case CHAMPION_SORLAG: return "SOR";
        case CHAMPION_CLUTCH: return "CLT";
        case CHAMPION_SCALEBEARER: return "SCL";
        case CHAMPION_KEEL: return "KEE";
        case CHAMPION_SARGE: return "SRG";
        case CHAMPION_KLESK: return "KLS";
        case CHAMPION_ORBB: return "ORB";
        case CHAMPION_URIEL: return "URI";
        case CHAMPION_HAYDEN: return "HAY";
        case CHAMPION_VEGA: return "VEG";
        case CHAMPION_CYBERDEMON: return "CYB";
        case CHAMPION_KHAN: return "KHN";
        case CHAMPION_BLINK: return "BLK";
        case CHAMPION_TOXIN: return "TOX";
        case CHAMPION_BULWARK: return "BLW";
        case CHAMPION_MAGICAN: return "MAG";
        default: return "REC";
    }
}

static const char* CH_DisplayName(int id) {
    switch (id) {
        case CHAMPION_BJ: return "B.J.";
        case CHAMPION_DOOM: return "DOOM";
        case CHAMPION_STROGG: return "Strogg";
        case CHAMPION_DEATHKNIGHT: return "Death";
        case CHAMPION_SCALEBEARER: return "Scale";
        case CHAMPION_KLESK: return "Klesk";
        case CHAMPION_ORBB: return "Orbb";
        case CHAMPION_URIEL: return "Uriel";
        case CHAMPION_HAYDEN: return "Hayden";
        case CHAMPION_CYBERDEMON: return "Cyber";
        case CHAMPION_KHAN: return "Khan";
        case CHAMPION_BULWARK: return "Bulwark";
        case CHAMPION_MAGICAN: return "Magican";
        default: return BG_Champion(id)->name;
    }
}

static int CH_Current(void) {
    char model[MAX_QPATH];
    char value[16];
    int id;

    trap_Cvar_VariableStringBuffer("champion", value, sizeof(value));
    id = atoi(value);
    if (id > CHAMPION_NONE && id < CHAMPION_COUNT) {
        return id;
    }
    trap_Cvar_VariableStringBuffer("model", model, sizeof(model));
    return BG_ChampionForModel(model);
}

static int CH_Clamp(int id) {
    if (id < CHAMPION_NONE || id >= CHAMPION_COUNT) {
        return CHAMPION_NONE;
    }
    return id;
}

static const char* CH_ModelFor(int id) {
    id = CH_Clamp(id);
    if (id == CHAMPION_NONE || !bg_champions[id].model) {
        return "bitterman/default";
    }
    return bg_champions[id].model;
}

static const char* CH_HeadFor(int id) {
    id = CH_Clamp(id);
    if (id == CHAMPION_NONE || !bg_champions[id].model) {
        return "bitterman";
    }
    return bg_champions[id].model;
}

static void CH_Apply(int id) {
    const char* model;
    const char* head;

    id = CH_Clamp(id);
    model = CH_ModelFor(id);
    head = CH_HeadFor(id);
    trap_Cvar_Set("champion", va("%d", id));
    trap_Cvar_Set("model", model);
    trap_Cvar_Set("headmodel", head);
    trap_Cvar_Set("team_model", model);
    trap_Cvar_Set("team_headmodel", head);
    ch.selected = id;
}

const char* UI_Champion_CurrentName(void) {
    return BG_Champion(CH_Current())->name;
}

static void CH_DrawCard(int id, float x, float y, float w, float h) {
    const championDef_t* def = BG_Champion(id);
    qboolean selected = (qboolean)(ch.selected == id);
    qboolean current = (qboolean)(ch.current == id);
    qboolean over = SM_Over(CH_HIT_CARD, id);
    float hf = SM_Hover(CH_HIT_CARD, id);
    float icon = SM_Len(20.0f);
    float tx = x + SM_Len(30.0f);
    float textW = x + w - tx - SM_Len(12.0f);
    qhandle_t face = CH_Icon(id);
    const float* color = current ? chGreen : (selected ? chGold : chSubtle);
    vec4_t cardFill;
    float accent;

    (void)over;
    if (selected) {
        CH_MixColor(cardFill, chCardSelected, chCardHover, 0.30f * hf);
    } else {
        CH_MixColor(cardFill, chCard, chCardHover, hf);
    }
    SM_Round(x, y, w, h, SM_RADIUS_SM, cardFill, NULL);
    if (hf > 0.01f && !selected) {
        vec4_t border = {chGold[0], chGold[1], chGold[2], 0.30f * hf};

        SM_Border(x, y, w, h, SM_LenBorder(1.0f), border, NULL);
    }
    accent = SM_Approach(chAccent[id], (selected || current) ? 1.0f : 0.0f, 14.0f);
    chAccent[id] = accent;
    if (accent > 0.01f) {
        const float* barColor = current ? chGreen : chGold;
        vec4_t bar = {barColor[0], barColor[1], barColor[2], barColor[3] * accent};
        float barH = h * accent;

        SM_Fill(x, y + (h - barH) * 0.5f, SM_Len(2.0f), barH, bar, NULL);
    }
    if (face) {
        SM_Pic(x + SM_Len(4.0f), y + (h - icon) * 0.5f, icon, icon, face, NULL);
    } else {
        SM_Round(x + SM_Len(4.0f), y + (h - icon) * 0.5f, icon, icon, SM_RADIUS_SM, color, NULL);
    }
    SM_Text(tx, SM_Baseline(FONT_DEFAULT, 11.0f, y + SM_Len(3.0f), SM_LineHeight(13.0f, 1.15f)), FONT_DEFAULT,
            11.0f, selected ? chGold : chText, CH_DisplayName(id),
            SM_Fit(FONT_DEFAULT, 11.0f, CH_DisplayName(id), textW), qfalse);
    SM_Text(tx, SM_Baseline(FONT_SANS, 8.0f, y + SM_Len(14.0f), SM_LineHeight(10.0f, 1.2f)), FONT_SANS, 8.0f,
            chMuted, def->abilityName, SM_Fit(FONT_SANS, 8.0f, def->abilityName, textW), qfalse);
    if (current) {
        SM_Fill(x + w - SM_Len(7.0f), y + (h - SM_Len(4.0f)) * 0.5f, SM_Len(4.0f), SM_Len(4.0f), chGreen, NULL);
    }
    SM_Hit(x, y, w, h, CH_HIT_CARD, id, NULL);
}

static void CH_Stat(float x, float y, float w, const char* label, const char* value) {
    SM_Text(x, SM_Baseline(FONT_SANS, 9.5f, y, SM_LineHeight(12.0f, 1.2f)), FONT_SANS, 9.5f, chMuted, label, -1,
            qtrue);
    SM_Text(x, SM_Baseline(FONT_DEFAULT, 16.0f, y + SM_Len(14.0f), SM_LineHeight(18.0f, 1.2f)), FONT_DEFAULT, 16.0f,
            chText, value, SM_Fit(FONT_DEFAULT, 16.0f, value, w), qfalse);
}

static void CH_DrawDetail(float x, float y, float w, float h) {
    const championDef_t* def = BG_Champion(ch.selected);
    int current = ch.current;
    char value[64];
    char ability[96];
    float pad = SM_Len(16.0f);
    float badge = SM_Len(150.0f);
    float anim = SM_AnimTime();
    float bob = sinf(anim * 2.0f) * SM_Len(2.0f);
    float pulse = 0.5f + 0.5f * sinf(anim * 2.4f);
    vec4_t aura = {124 / 255.0f, 190 / 255.0f, 1.0f, 0.06f + 0.06f * pulse};
    float statsY;
    int col;

    SM_Round(x, y, w, h, SM_RADIUS_MD, chCard, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);
    SM_Circle(x + pad + badge * 0.5f, y + pad + badge * 0.5f, badge * (0.60f + 0.03f * pulse), aura, NULL);
    SM_Round(x + pad, y + pad, badge, badge, SM_RADIUS_SM, current == ch.selected ? chGreen : chGold, NULL);
    if (CH_Icon(ch.selected)) {
        SM_Pic(x + pad + SM_Len(3.0f), y + pad + bob + SM_Len(3.0f), badge - SM_Len(6.0f), badge - SM_Len(6.0f),
               CH_Icon(ch.selected), NULL);
    } else {
        SM_Centered(x + pad + badge * 0.5f, SM_Baseline(FONT_DEFAULT, 28.0f, y + pad, badge), 28.0f, chOnGold,
                    CH_ShortName(ch.selected), qtrue);
    }

    SM_Text(x + pad + badge + SM_Len(16.0f), SM_Baseline(FONT_SANS, 10.0f, y + pad + SM_Len(1.0f), SM_Len(16.0f)),
            FONT_SANS, 10.0f, chGold, "CHAMPION PROFILE", -1, qtrue);
    SM_Text(x + pad + badge + SM_Len(16.0f), SM_Baseline(FONT_DEFAULT, 32.0f, y + pad + SM_Len(16.0f), SM_Len(38.0f)),
            FONT_DEFAULT, 32.0f, chText, def->name, -1, qfalse);
    SM_Text(x + pad + badge + SM_Len(16.0f), SM_Baseline(FONT_SANS, 12.0f, y + pad + SM_Len(56.0f), SM_Len(20.0f)),
            FONT_SANS, 12.0f, chMuted, def->abilityName, -1, qfalse);

    statsY = y + pad + badge + SM_Len(18.0f);
    SM_Fill(x + pad, statsY - SM_Len(8.0f), w - 2.0f * pad, 1.0f / smScale, chSubtle, NULL);
    for (col = 0; col < 3; col++) {
        float sx = x + pad + col * ((w - 2.0f * pad) / 3.0f);

        if (col == 0) {
            Com_sprintf(value, sizeof(value), "%d%%", (int)(def->speedScale * 100.0f + 0.5f));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "MOVE SPEED", value);
        } else if (col == 1) {
            Com_sprintf(value, sizeof(value), "%d%%", (int)(def->gravityScale * 100.0f + 0.5f));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "GRAVITY", value);
        } else {
            Com_sprintf(value, sizeof(value), "%d%%", (int)(def->fallDamageScale * 100.0f + 0.5f));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "FALL DAMAGE", value);
        }
    }
    statsY += SM_Len(44.0f);
    for (col = 0; col < 3; col++) {
        float sx = x + pad + col * ((w - 2.0f * pad) / 3.0f);

        if (col == 0) {
            Com_sprintf(value, sizeof(value), "%d", BG_ChampionStartArmor(ch.selected));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "START ARMOR", value);
        } else if (col == 1) {
            if (def->healthRegenRate) {
                Com_sprintf(value, sizeof(value), "%d/s", def->healthRegenRate);
            } else {
                Q_strncpyz(value, "NONE", sizeof(value));
            }
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "HEALTH REGEN", value);
        } else {
            if (def->ammoRegen) {
                Com_sprintf(value, sizeof(value), "%d/s", def->ammoRegen);
            } else {
                Q_strncpyz(value, "NONE", sizeof(value));
            }
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "AMMO REGEN", value);
        }
    }

    statsY += SM_Len(44.0f);
    for (col = 0; col < 3; col++) {
        float sx = x + pad + col * ((w - 2.0f * pad) / 3.0f);

        if (col == 0) {
            Com_sprintf(value, sizeof(value), "%d%%", (int)(BG_ChampionWeight(ch.selected) * 100.0f + 0.5f));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "BODY WEIGHT", value);
        } else if (col == 1) {
            Com_sprintf(value, sizeof(value), "%d%%", (int)(BG_ChampionAccelScale(ch.selected) * 100.0f + 0.5f));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "ACCELERATION", value);
        } else {
            Com_sprintf(value, sizeof(value), "%d%%", (int)(BG_ChampionHitboxScale(ch.selected) * 100.0f + 0.5f));
            CH_Stat(sx, statsY, (w - 2.0f * pad) / 3.0f, "HITBOX", value);
        }
    }

    statsY += SM_Len(30.0f);
    Com_sprintf(value, sizeof(value), "START  %d HP  /  %d AP", BG_ChampionStartHealth(ch.selected),
                BG_ChampionStartArmor(ch.selected));
    SM_Text(x + pad, statsY, FONT_SANS, 11.0f, chGold, value, -1, qtrue);
    statsY += SM_Len(20.0f);
    SM_Text(x + pad, statsY, FONT_SANS, 10.0f, chGold, "PASSIVE", -1, qtrue);
    SM_Text(x + pad, statsY + SM_Len(14.0f), FONT_DEFAULT, 16.0f, chText, def->passiveName, -1, qtrue);
    SM_Text(x + pad, statsY + SM_Len(34.0f), FONT_SANS, 12.0f, chMuted, def->passiveDesc,
            SM_Fit(FONT_SANS, 12.0f, def->passiveDesc, w - 2.0f * pad), qfalse);

    statsY += SM_Len(62.0f);
    SM_Fill(x + pad, statsY - SM_Len(8.0f), w - 2.0f * pad, 1.0f / smScale, chSubtle, NULL);
    SM_Text(x + pad, statsY, FONT_SANS, 10.0f, chGold, "ACTIVE ABILITY", -1, qtrue);
    SM_Text(x + pad, statsY + SM_Len(14.0f), FONT_DEFAULT, 17.0f, chText, def->abilityName, -1, qtrue);

    if (def->ability == CHAMPION_ABILITY_NONE) {
        Q_strncpyz(ability, "No active ability. Pick a champion to gain one.", sizeof(ability));
    } else if (BG_ChampionAbilityCharges(ch.selected) > 1) {
        Com_sprintf(ability, sizeof(ability), "%s  |  %d charges, %d sec recharge", def->abilityDesc,
                    BG_ChampionAbilityCharges(ch.selected), def->abilityCooldown / 1000);
    } else {
        Com_sprintf(ability, sizeof(ability), "%s  |  %d sec cooldown", def->abilityDesc,
                    def->abilityCooldown / 1000);
    }
    SM_Text(x + pad, statsY + SM_Len(36.0f), FONT_SANS, 12.0f, chMuted, ability,
            SM_Fit(FONT_SANS, 12.0f, ability, w - 2.0f * pad), qfalse);
    if (def->ability != CHAMPION_ABILITY_NONE) {
        char key[32], hint[96];

        CH_AbilityKey(key, sizeof(key));
        if (Q_stricmp(key, "UNBOUND")) {
            Com_sprintf(hint, sizeof(hint), "Press %s to use your active ability.", key);
        } else {
            Q_strncpyz(hint, "Bind a key to the 'ability' command in Controls.", sizeof(hint));
        }
        SM_Text(x + pad, statsY + SM_Len(54.0f), FONT_SANS, 10.0f, chSubtle,
                SM_Fit(FONT_SANS, 10.0f, hint, w - 2.0f * pad), -1, qfalse);
    }

    if (current == ch.selected) {
        SM_Fill(x + pad, y + h - SM_Len(42.0f), w - 2.0f * pad, SM_Len(28.0f), chGreen, NULL);
        SM_Centered(x + w * 0.5f, SM_Baseline(FONT_SANS, 11.0f, y + h - SM_Len(42.0f), SM_Len(28.0f)), 11.0f,
                    chOnGold, "ACTIVE CHAMPION", qtrue);
    } else {
        SM_Round(x + pad, y + h - SM_Len(42.0f), w - 2.0f * pad, SM_Len(28.0f), SM_RADIUS_SM, chGold, NULL);
        SM_Centered(x + w * 0.5f, SM_Baseline(FONT_SANS, 11.0f, y + h - SM_Len(42.0f), SM_Len(28.0f)), 11.0f,
                    chOnGold, "CLICK A CARD TO EQUIP THIS CHAMPION", qtrue);
    }
}

static void CH_DrawNotes(float x, float y, float w, float h) {
    float pad = SM_Len(14.0f);
    char current[64];
    int id = ch.current;

    SM_Round(x, y, w, h, SM_RADIUS_MD, chCard, NULL);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), smBorder, NULL);
    SM_Text(x + pad, y + SM_Len(10.0f), FONT_DEFAULT, 14.0f, smText, "Quick Guide", -1, qtrue);
    SM_Fill(x + pad, y + SM_Len(32.0f), w - 2.0f * pad, 1.0f / smScale, chSubtle, NULL);

    Com_sprintf(current, sizeof(current), "CURRENT  %s", BG_Champion(id)->name);
    SM_Text(x + pad, y + SM_Len(44.0f), FONT_SANS, 11.0f, chGreen, current, -1, qtrue);
    SM_Text(x + pad, y + SM_Len(70.0f), FONT_SANS, 10.0f, chMuted, "Selected by champion ID", -1, qfalse);

    SM_Text(x + pad, y + SM_Len(104.0f), FONT_SANS, 10.0f, chGold, "HOW TO USE", -1, qtrue);
    SM_Text(x + pad, y + SM_Len(120.0f), FONT_SANS, 11.0f, chText, "Click a card to equip it instantly.", -1, qfalse);
    SM_Text(x + pad, y + SM_Len(138.0f), FONT_SANS, 11.0f, chText, "Passives are always active.", -1, qfalse);
    {
        char key[32], guide[96];

        CH_AbilityKey(key, sizeof(key));
        if (Q_stricmp(key, "UNBOUND")) {
            Com_sprintf(guide, sizeof(guide), "Use %s for your active ability.", key);
        } else {
            Q_strncpyz(guide, "Ability key: not bound in Controls.", sizeof(guide));
        }
        SM_Text(x + pad, y + SM_Len(156.0f), FONT_SANS, 11.0f, chText, guide, -1, qfalse);
    }
    SM_Text(x + pad, y + SM_Len(174.0f), FONT_SANS, 10.0f, chMuted, "Abilities require Live Champions in the",
            -1, qfalse);
    SM_Text(x + pad, y + SM_Len(188.0f), FONT_SANS, 10.0f, chMuted, "server rules. Classic disables them.",
            -1, qfalse);

    SM_Fill(x + pad, y + h - SM_Len(86.0f), w - 2.0f * pad, 1.0f / smScale, chSubtle, NULL);
    SM_Text(x + pad, y + h - SM_Len(74.0f), FONT_SANS, 10.0f, chGold, "TIP", -1, qtrue);
    SM_Text(x + pad, y + h - SM_Len(58.0f), FONT_SANS, 10.0f, chMuted, "Champions change movement and", -1, qfalse);
    SM_Text(x + pad, y + h - SM_Len(44.0f), FONT_SANS, 10.0f, chMuted, "survivability, not your weapon skills.", -1, qfalse);

    SM_Round(x + pad, y + h - SM_Len(30.0f), w - 2.0f * pad, SM_Len(22.0f), SM_RADIUS_SM, chGold, NULL);
    SM_Centered(x + w * 0.5f, SM_Baseline(FONT_SANS, 10.0f, y + h - SM_Len(30.0f), SM_Len(22.0f)), 10.0f, chOnGold,
                "DONE", qtrue);
    SM_Hit(x + pad, y + h - SM_Len(30.0f), w - 2.0f * pad, SM_Len(22.0f), CH_HIT_DONE, 0, NULL);
}

void UI_Champion_Open(void) {
    menuDef_t* menu;
    itemDef_t* item;

    ch.selected = CH_Current();
    ch.current = ch.selected;
    menu = Menus_FindByName("champions");
    item = menu ? Menu_FindItemByName(menu, "champions") : NULL;
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Champion_Paint(void) {
    float left;
    float top;
    float bottom;
    float width;
    float pad = SM_Len(8.0f);
    float gap = SM_Len(8.0f);
    float avail;
    float railW;
    float centerW;
    float notesW;
    float cardH = SM_Len(26.0f);
    float x;
    float y;
    int i;

    SM_BeginFrame();
    UI_Home_Backdrop();
    UI_Home_PageTop(HM_NAV_CHAMPIONS);
    top = UI_Home_Header(HM_NAV_H, "CHARACTER", "Champions");
    bottom = UI_Home_FrameBottom();
    left = UI_Home_Left();
    width = HM_CONTAINER_W;

    avail = width - 2.0f * pad - 2.0f * gap;
    railW = avail * 0.31f;
    centerW = avail * 0.38f;
    notesW = avail * 0.31f;
    x = left + pad;
    y = top + pad;

    {
        float cardW = railW - SM_Len(4.0f);
        float cardGap = SM_Len(1.0f);
        float listH = bottom - y - pad;
        float fitH = (listH - (CHAMPION_COUNT - 1) * cardGap) / CHAMPION_COUNT;
        if (fitH > cardH) {
            fitH = cardH;
        }
        if (fitH < SM_Len(11.0f)) {
            fitH = SM_Len(11.0f);
        }
        cardH = fitH;
        for (i = 0; i < CHAMPION_COUNT; i++) {
            CH_DrawCard(i, x, y + i * (cardH + cardGap), cardW, cardH);
        }
    }
    CH_DrawDetail(x + railW + gap, y, centerW, bottom - y - pad);
    CH_DrawNotes(x + railW + gap + centerW + gap, y, notesW, bottom - y - pad);

    UI_Home_Banner();
    SM_EndFrame();
}

qboolean UI_Champion_HandleKey(int key) {
    const smHit_t* hit;

    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    if (key == K_ESCAPE) {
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
    if (hit->type == CH_HIT_CARD) {
        CH_Apply(hit->index);
    } else if (hit->type == CH_HIT_DONE) {
        UI_Home_Go(HM_NAV_HOME);
    }
    return qtrue;
}
