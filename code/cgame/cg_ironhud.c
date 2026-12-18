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

/*
 * IRON VEIL in-game HUD.
 *
 * Five selectable 640x480-virtual layouts in a shared dark-glass / cool-blue
 * palette.  Layout 5 (or cg_hudStyle outside 0..4) falls through to the
 * classic editable menu HUD and HUD editor.
 */

#include "cg_local.h"
#include "../ui/ui_shared.h"

#define IH_ACCENT_LEFT   1
#define IH_ACCENT_TOP    2
#define IH_ACCENT_RIGHT  4
#define IH_ACCENT_BOTTOM 8

#define IH_MAX_PILLS 14

/* IRON VEIL palette (matches code/ui/ui_web.c sm* colors). */
static const vec4_t ihPanel = {0.035f, 0.044f, 0.060f, 0.80f};
static const vec4_t ihPanelDeep = {0.020f, 0.027f, 0.038f, 0.86f};
static const vec4_t ihRaised = {0.070f, 0.088f, 0.114f, 0.84f};
static const vec4_t ihBorder = {52.0f / 255.0f, 64.0f / 255.0f, 82.0f / 255.0f, 0.90f};
static const vec4_t ihBarTrack = {0.015f, 0.021f, 0.030f, 0.92f};
static const vec4_t ihAccent = {124.0f / 255.0f, 190.0f / 255.0f, 255.0f / 255.0f, 1.0f};
static const vec4_t ihAccentSoft = {0.72f, 0.86f, 1.0f, 1.0f};
static const vec4_t ihText = {242.0f / 255.0f, 245.0f / 255.0f, 250.0f / 255.0f, 1.0f};
static const vec4_t ihTextSoft = {202.0f / 255.0f, 212.0f / 255.0f, 225.0f / 255.0f, 1.0f};
static const vec4_t ihMuted = {136.0f / 255.0f, 149.0f / 255.0f, 168.0f / 255.0f, 1.0f};
static const vec4_t ihSubtle = {82.0f / 255.0f, 96.0f / 255.0f, 116.0f / 255.0f, 1.0f};
static const vec4_t ihDanger = {226.0f / 255.0f, 102.0f / 255.0f, 112.0f / 255.0f, 1.0f};
static const vec4_t ihWarn = {236.0f / 255.0f, 196.0f / 255.0f, 112.0f / 255.0f, 1.0f};
static const vec4_t ihSuccess = {104.0f / 255.0f, 196.0f / 255.0f, 150.0f / 255.0f, 1.0f};

static const vec4_t ihTeamRed = {1.0f, 0.50f, 0.52f, 1.0f};
static const vec4_t ihTeamBlue = {0.54f, 0.76f, 1.0f, 1.0f};
static const vec4_t ihTeamFree = {0.95f, 0.97f, 1.0f, 1.0f};
static const vec4_t ihTeamSpec = {0.84f, 0.88f, 0.94f, 1.0f};
static const vec4_t ihTeamOther = {1.0f, 0.80f, 0.42f, 1.0f};

static qboolean ihFontsTried;
static int ihFontRegular;
static int ihFontBold;

static void IH_EnsureFonts(void)
{
    int r, b;

    if (ihFontsTried) {
        return;
    }
    ihFontsTried = qtrue;
    r = trap_R_Font_Register("fonts/Barlow-Regular.ttf");
    b = trap_R_Font_Register("fonts/Barlow-Bold.ttf");
    ihFontRegular = (r >= 0) ? r : 0;
    ihFontBold = (b >= 0) ? b : ihFontRegular;
}

static void IH_ColorAlpha(const vec4_t src, vec4_t out, float alpha)
{
    out[0] = src[0];
    out[1] = src[1];
    out[2] = src[2];
    out[3] = src[3] * alpha;
}

/* Desired virtual font em size (640x480 units) maps to CG text scale size/60. */
static float IH_FontScale(float size)
{
    return size / 60.0f;
}

static float IH_TextWidth(const char* text, float size, qboolean bold)
{
    float w = 0.0f;

    if (!text || !*text) {
        return 0.0f;
    }
    IH_EnsureFonts();
    CG_MeasureTextInFont(text, bold ? ihFontBold : ihFontRegular, IH_FontScale(size), &w, NULL);
    return w;
}

static void IH_Text(float x, float y, float size, const vec4_t color, const char* text, int align, qboolean bold)
{
    float w;

    if (!text || !*text) {
        return;
    }
    IH_EnsureFonts();
    if (align == 1) {
        w = IH_TextWidth(text, size, bold);
        x -= w * 0.5f;
    } else if (align == 2) {
        w = IH_TextWidth(text, size, bold);
        x -= w;
    }
    CG_DrawTextInFont(x, y, bold ? ihFontBold : ihFontRegular, IH_FontScale(size), color, text, ITEM_TEXTSTYLE_NORMAL);
}

static float IH_CenterBaseline(float centerY, float size)
{
    return centerY + size * 0.34f;
}

static void IH_Truncate(char* out, int outSize, const char* in, float size, qboolean bold, float maxW)
{
    int len;
    char test[320];

    if (!out || outSize <= 0) {
        return;
    }
    if (!in) {
        in = "";
    }
    Q_strncpyz(out, in, outSize);
    if (maxW <= 0.0f || IH_TextWidth(out, size, bold) <= maxW) {
        return;
    }
    len = (int)strlen(out);
    while (len > 0) {
        do {
            len--;
        } while (len > 0 && (((unsigned char)out[len] & 0xC0) == 0x80));
        out[len] = '\0';
        Com_sprintf(test, sizeof(test), "%s...", out);
        if (IH_TextWidth(test, size, bold) <= maxW) {
            Q_strncpyz(out, test, outSize);
            return;
        }
    }
    Q_strncpyz(out, "...", outSize);
}

static void IH_Border(float x, float y, float w, float h, const vec4_t color)
{
    CG_FillRect(x, y, w, 1.0f, color);
    CG_FillRect(x, y + h - 1.0f, w, 1.0f, color);
    CG_FillRect(x, y, 1.0f, h, color);
    CG_FillRect(x + w - 1.0f, y, 1.0f, h, color);
}

static void IH_PanelEx(float x, float y, float w, float h, int accent, const vec4_t accentColor)
{
    if (w <= 0.0f || h <= 0.0f) {
        return;
    }
    CG_FillRect(x, y, w, h, ihPanel);
    IH_Border(x, y, w, h, ihBorder);

    if (accent & IH_ACCENT_LEFT) {
        CG_FillRect(x + 1.0f, y + 1.0f, 2.0f, h - 2.0f, accentColor);
    }
    if (accent & IH_ACCENT_RIGHT) {
        CG_FillRect(x + w - 3.0f, y + 1.0f, 2.0f, h - 2.0f, accentColor);
    }
    if (accent & IH_ACCENT_TOP) {
        CG_FillRect(x + 1.0f, y + 1.0f, w - 2.0f, 2.0f, accentColor);
    }
    if (accent & IH_ACCENT_BOTTOM) {
        CG_FillRect(x + 1.0f, y + h - 3.0f, w - 2.0f, 2.0f, accentColor);
    }
}

static void IH_VerticalDivider(float x, float y, float h)
{
    CG_FillRect(x, y, 1.0f, h, ihSubtle);
}

static void IH_SimpleBar(float x, float y, float w, float h, float frac, const vec4_t fill)
{
    vec4_t c;

    if (w <= 0.0f || h <= 0.0f) {
        return;
    }
    CG_FillRect(x, y, w, h, ihBarTrack);
    if (frac < 0.0f) {
        frac = 0.0f;
    } else if (frac > 1.0f) {
        frac = 1.0f;
    }
    if (frac > 0.0f) {
        IH_ColorAlpha(fill, c, 1.0f);
        CG_FillRect(x, y, w * frac, h, c);
    }
}

/* Vital bar: base fill at the bottom, overmax portion as a brighter top strip. */
static void IH_VitalBar(float x, float y, float w, float h, int value, int maxValue, const vec4_t baseColor)
{
    float frac, overFrac, baseH;

    if (w <= 0.0f || h <= 0.0f) {
        return;
    }
    CG_FillRect(x, y, w, h, ihBarTrack);
    if (maxValue <= 0) {
        maxValue = 100;
    }
    if (value < 0) {
        value = 0;
    }
    overFrac = 0.0f;
    if (value > maxValue) {
        overFrac = (float)(value - maxValue) / (float)maxValue;
        if (overFrac > 1.0f) {
            overFrac = 1.0f;
        }
        frac = 1.0f;
    } else {
        frac = (float)value / (float)maxValue;
    }
    if (overFrac > 0.0f) {
        baseH = h * 0.62f;
        CG_FillRect(x, y + h - baseH, w * frac, baseH, baseColor);
        CG_FillRect(x, y, w * overFrac, h - baseH, ihAccentSoft);
    } else if (frac > 0.0f) {
        CG_FillRect(x, y, w * frac, h, baseColor);
    }
}

static const char* IH_WeaponShort(int weapon)
{
    static const char* const names[WP_NUM_WEAPONS] = {
        "--", "GAUNT", "MG", "SG", "GL", "RL", "LG", "RG", "PG", "BFG",
        "GRAPPLE", "NG", "PL", "CG", "HMG"
    };

    if (weapon <= WP_NONE || weapon >= WP_NUM_WEAPONS) {
        return "--";
    }
    return names[weapon];
}

static const char* IH_PowerupShort(int pw)
{
    switch (pw) {
        case PW_QUAD: return "QUAD";
        case PW_BATTLESUIT: return "BS";
        case PW_HASTE: return "HASTE";
        case PW_INVIS: return "INVIS";
        case PW_REGEN: return "REGEN";
        case PW_FLIGHT: return "FLY";
        case PW_INVULNERABILITY: return "INVULN";
        case PW_SCOUT: return "SCOUT";
        case PW_GUARD: return "GUARD";
        case PW_DOUBLER: return "DBL";
        case PW_AMMOREGEN: return "AMMO";
        case PW_FREEZE: return "FRZ";
        case PW_REDFLAG: return "RED";
        case PW_BLUEFLAG: return "BLUE";
        case PW_NEUTRALFLAG: return "NEU";
        default: return "PW";
    }
}

static const char* IH_HoldableShort(int tag)
{
    switch (tag) {
        case HI_MEDKIT: return "MEDKIT";
        case HI_KAMIKAZE: return "KAMIKAZE";
        case HI_INVULNERABILITY: return "INVULN";
        case HI_FLIGHT: return "FLIGHT";
        case HI_PORTAL: return "PORTAL";
        case HI_TELEPORTER: return "TELE";
        default: return "ITEM";
    }
}

static gitem_t* IH_FindItemByTypeTag(int type, int tag)
{
    int i;

    for (i = 1; i < bg_numItems; i++) {
        if (bg_itemlist[i].giType == type && bg_itemlist[i].giTag == tag) {
            return &bg_itemlist[i];
        }
    }
    return NULL;
}

static void IH_TeamColor(int team, vec4_t out, float alpha)
{
    const vec4_t* c;

    switch (team) {
        case TEAM_FREE: c = &ihTeamFree; break;
        case TEAM_RED: c = &ihTeamRed; break;
        case TEAM_BLUE: c = &ihTeamBlue; break;
        case TEAM_SPECTATOR: c = &ihTeamSpec; break;
        default: c = &ihTeamOther; break;
    }
    IH_ColorAlpha(*c, out, alpha);
}

static qboolean IH_IsRoundMode(int gametype)
{
    switch (gametype) {
        case GT_CA:
        case GT_FREEZE:
        case GT_RR:
        case GT_WIPEOUT:
        case GT_SLIPGATE:
            return qtrue;
        default:
            return qfalse;
    }
}

static int IH_ScoreLimit(void)
{
    switch (cgs.gametype) {
        case GT_CTF:
        case GT_1FCTF:
        case GT_OBELISK:
        case GT_HARVESTER:
            return cgs.capturelimit;
        case GT_CA:
        case GT_FREEZE:
        case GT_RR:
        case GT_WIPEOUT:
        case GT_SLIPGATE:
            return cgs.roundlimit;
        case GT_DOMINATION:
        case GT_AD:
            return cgs.scorelimit;
        default:
            return cgs.fraglimit;
    }
}

typedef struct {
    const playerState_t* ps;
    int health;
    int maxHealth;
    int armor;
    int armorType;
    int weapon;
    int ammo;
    int ammoMax;
    const char* weaponName;
    qhandle_t weaponIcon;
    int score;
    int speed;
    int ping;
    int kills;
    int deaths;
    int accuracy;
    qboolean hasPing;
    qboolean hasKD;
    qboolean hasAccuracy;
    int team;
    int rank;
    int redScore;
    int blueScore;
    int ownFrags;
    int enemyFrags;
    int scoreLimit;
    int overtime;
    int round;
    int roundLimit;
    int checkpointsLeft;
    int raceMs;
    char timer[32];
    qboolean hasTimer;
    qboolean warmup;
    qboolean teamGame;
    qboolean race;
    qboolean roundMode;
} ihData_t;

static int IH_WeaponMax(int weapon)
{
    int maxAmmo;

    if (weapon <= WP_NONE || weapon >= WP_NUM_WEAPONS) {
        return 100;
    }
    maxAmmo = maxAmmoStandard[weapon];
    if (maxAmmo <= 0) {
        return 100;
    }
    return maxAmmo;
}

static void IH_Gather(ihData_t* d)
{
    const playerState_t* ps;
    int msec;

    memset(d, 0, sizeof(*d));
    ps = &cg.snap->ps;
    d->ps = ps;

    d->health = ps->stats[STAT_HEALTH];
    d->maxHealth = ps->stats[STAT_MAX_HEALTH];
    if (d->maxHealth <= 0) {
        d->maxHealth = 100;
    }
    d->armor = ps->stats[STAT_ARMOR];
    d->armorType = ps->stats[STAT_ARMORTYPE];

    d->weapon = ps->weapon;
    if (d->weapon > WP_NONE && d->weapon < WP_NUM_WEAPONS) {
        if (!cg_weapons[d->weapon].registered) {
            CG_RegisterWeapon(d->weapon);
        }
        d->weaponIcon = cg_weapons[d->weapon].weaponIcon;
        d->ammo = ps->ammo[d->weapon];
        d->ammoMax = IH_WeaponMax(d->weapon);
        d->weaponName = IH_WeaponShort(d->weapon);
    } else {
        d->weapon = WP_NONE;
        d->weaponIcon = 0;
        d->ammo = 0;
        d->ammoMax = 100;
        d->weaponName = IH_WeaponShort(WP_NONE);
    }

    d->score = ps->persistant[PERS_SCORE];
    d->team = ps->persistant[PERS_TEAM];
    d->rank = (ps->persistant[PERS_RANK] & ~RANK_TIED_FLAG) + 1;
    if (d->rank < 1) {
        d->rank = 1;
    }
    d->teamGame = (cgs.gametype >= GT_TEAM) ? qtrue : qfalse;
    d->race = (cgs.gametype == GT_RACE) ? qtrue : qfalse;
    d->roundMode = IH_IsRoundMode(cgs.gametype);
    d->redScore = cgs.scores1;
    d->blueScore = cgs.scores2;
    if (d->redScore == SCORE_NOT_PRESENT || d->redScore < 0) {
        d->redScore = 0;
    }
    if (d->blueScore == SCORE_NOT_PRESENT || d->blueScore < 0) {
        d->blueScore = 0;
    }
    d->ownFrags = d->score;
    d->enemyFrags = 0;
    if (d->teamGame) {
        int localTeam = ps->persistant[PERS_TEAM];
        int localClient = cg.snap->ps.clientNum;

        if (localClient >= 0 && localClient < MAX_CLIENTS && cgs.clientinfo[localClient].infoValid) {
            localTeam = cgs.clientinfo[localClient].team;
        }
        if (localTeam == TEAM_BLUE) {
            d->ownFrags = d->blueScore;
            d->enemyFrags = d->redScore;
        } else {
            d->ownFrags = d->redScore;
            d->enemyFrags = d->blueScore;
        }
    } else {
        int i;
        int localClient = cg.snap->ps.clientNum;

        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].client != localClient && cg.scores[i].score > d->enemyFrags) {
                d->enemyFrags = cg.scores[i].score;
            }
        }
    }
    d->scoreLimit = IH_ScoreLimit();
    d->warmup = cg.warmup ? qtrue : qfalse;
    d->round = cgs.roundNum ? cgs.roundNum : (cg.warmupRound ? cg.warmupRound : 1);
    d->roundLimit = cgs.roundlimit;
    if (!d->race && !d->roundMode && cgs.timelimit && cgs.timelimit_overtime) {
        d->overtime = CG_GetOvertimeCount();
    } else {
        d->overtime = 0;
    }

    if (d->race) {
        int raceMs = cg.race.active ? ((cgs.freezeEnd ? cgs.freezeEnd : cg.time) - cg.race.startTime)
                                    : cg.race.lastTime;
        if (raceMs < 0) {
            raceMs = 0;
        }
        d->raceMs = raceMs;
        Q_strncpyz(d->timer, CG_FormatRaceTime(raceMs), sizeof(d->timer));
        d->hasTimer = qtrue;
        d->checkpointsLeft = CG_RaceCheckpointsLeft();
        if (d->checkpointsLeft < 0) {
            d->checkpointsLeft = 0;
        }
    } else if (CG_GetLevelTimerMsec(&msec)) {
        int totalSec, mins, secs;
        totalSec = msec / 1000;
        if (totalSec < 0) {
            totalSec = 0;
        }
        mins = totalSec / 60;
        secs = totalSec - mins * 60;
        Com_sprintf(d->timer, sizeof(d->timer), "%d:%02d", mins, secs);
        d->hasTimer = qtrue;
    } else {
        Q_strncpyz(d->timer, "--:--", sizeof(d->timer));
        d->hasTimer = qfalse;
    }

    {
        float vx = cg.predictedPlayerState.velocity[0];
        float vy = cg.predictedPlayerState.velocity[1];
        float speed = sqrtf(vx * vx + vy * vy);

        if (speed < 0.0f) {
            speed = 0.0f;
        }
        d->speed = (int)(speed + 0.5f);
        if (d->speed > 9999) {
            d->speed = 9999;
        }
    }

    d->ping = ps->ping;
    d->hasPing = (qboolean)(ps->ping >= 0 ? qtrue : qfalse);
    {
        int i;

        for (i = 0; i < cg.numScores; i++) {
            const score_t* s = &cg.scores[i];

            if (s->client != ps->clientNum) {
                continue;
            }
            if (!d->race) {
                if (s->frags >= 0 && s->deaths >= 0) {
                    d->kills = s->frags;
                    d->deaths = s->deaths;
                    if (d->kills > 9999) d->kills = 9999;
                    if (d->deaths > 9999) d->deaths = 9999;
                    d->hasKD = qtrue;
                }
                if (s->ping >= 0 && s->accuracy >= 0) {
                    int acc = s->accuracy;
                    if (acc > 100) acc = 100;
                    d->accuracy = acc;
                    d->hasAccuracy = qtrue;
                }
            }
            if (!d->hasPing && s->ping >= 0) {
                d->ping = s->ping;
                d->hasPing = qtrue;
            }
            break;
        }
    }
}

static void IH_HealthColor(const ihData_t* d, vec4_t out, float alpha)
{
    const vec4_t* c;
    int max = d->maxHealth > 0 ? d->maxHealth : 100;
    int pct = d->health > 0 ? (d->health * 100) / max : 0;

    if (d->health <= 0 || pct <= 33) {
        c = &ihDanger;
    } else if (pct <= 65) {
        c = &ihWarn;
    } else {
        c = &ihSuccess;
    }
    IH_ColorAlpha(*c, out, alpha);
}

static void IH_ArmorColor(const ihData_t* d, vec4_t out, float alpha)
{
    const vec4_t* c;

    if (d->armor <= 0) {
        c = &ihMuted;
    } else if (d->armor <= 33) {
        c = &ihDanger;
    } else if (d->armor <= 65) {
        c = &ihWarn;
    } else {
        c = &ihAccent;
    }
    IH_ColorAlpha(*c, out, alpha);
}

static void IH_AmmoColor(const ihData_t* d, vec4_t out, float alpha)
{
    const vec4_t* c;
    int lowLimit;

    if (d->ammo < 0) {
        c = &ihAccentSoft;
    } else if (d->ammo == 0) {
        c = &ihDanger;
    } else {
        lowLimit = d->ammoMax / 5;
        if (lowLimit > 10) {
            lowLimit = 10;
        }
        if (lowLimit < 3) {
            lowLimit = 3;
        }
        c = (d->ammo <= lowLimit) ? &ihWarn : &ihText;
    }
    IH_ColorAlpha(*c, out, alpha);
}

static void IH_DrawWeaponIcon(const ihData_t* d, float x, float y, float size, float alpha)
{
    vec4_t c;

    if (!d->weaponIcon || size <= 0.0f) {
        return;
    }
    IH_ColorAlpha(ihText, c, alpha);
    trap_R_SetColor(c);
    CG_DrawPic(x, y, size, size, d->weaponIcon);
    trap_R_SetColor(NULL);
}

static void IH_DrawAmmoValue(const ihData_t* d, float anchorX, float baseline, float size, int align, float alpha)
{
    char buf[24];
    vec4_t c;
    float iconSize;

    if (d->ammo < 0) {
        if (cgs.media.infiniteAmmoShader) {
            iconSize = size * 1.15f;
            IH_ColorAlpha(ihAccentSoft, c, alpha);
            trap_R_SetColor(c);
            if (align == 1) {
                anchorX -= iconSize * 0.5f;
            } else if (align == 2) {
                anchorX -= iconSize;
            }
            CG_DrawPic(anchorX, baseline - size * 0.85f, iconSize, iconSize, cgs.media.infiniteAmmoShader);
            trap_R_SetColor(NULL);
            return;
        }
        Q_strncpyz(buf, "INF", sizeof(buf));
    } else {
        Com_sprintf(buf, sizeof(buf), "%d", d->ammo);
    }
    IH_AmmoColor(d, c, alpha);
    IH_Text(anchorX, baseline, size, c, buf, align, qtrue);
}

static void IH_DrawAmmoBar(const ihData_t* d, float x, float y, float w, float h, float alpha)
{
    vec4_t c;
    float frac;

    IH_AmmoColor(d, c, alpha);
    if (d->ammo < 0) {
        frac = 1.0f;
    } else if (d->ammoMax > 0) {
        frac = (float)d->ammo / (float)d->ammoMax;
    } else {
        frac = 0.0f;
    }
    IH_SimpleBar(x, y, w, h, frac, c);
}

/* -------------------------------------------------------------------------
 * Status pills: powerups, holdable, flag, rune and keys
 * ------------------------------------------------------------------------- */

typedef struct {
    char label[40];
    qhandle_t icon;
    vec4_t accent;
} ihPill_t;

static void IH_AddPill(ihPill_t* pills, int* count, int maxPills, const char* label,
                       qhandle_t icon, const vec4_t accent)
{
    ihPill_t* p;

    if (*count >= maxPills) {
        return;
    }
    p = &pills[*count];
    memset(p, 0, sizeof(*p));
    Q_strncpyz(p->label, label ? label : "", sizeof(p->label));
    p->icon = icon;
    IH_ColorAlpha(accent, p->accent, 1.0f);
    (*count)++;
}

/*
 * mode 0: powerups, holdable, flag, rune, keys (full strip)
 * mode 1: powerups, holdable (Corner Cards powerup row)
 * mode 2: flag, rune, keys (Corner Cards badges)
 */
static int IH_BuildPills(const ihData_t* d, ihPill_t* pills, int maxPills, int mode)
{
    const playerState_t* ps = d->ps;
    int count = 0;
    int i, j;

    if (mode == 0 || mode == 1) {
        int pwIdx[MAX_POWERUPS];
        int pwTime[MAX_POWERUPS];
        int pwCount = 0;

        for (i = PW_QUAD; i < PW_NUM_POWERUPS; i++) {
            int t;
            if (i == PW_FLIGHT || i == PW_FREEZE) {
                continue;
            }
            if (!ps->powerups[i] || ps->powerups[i] == INT_MAX) {
                continue;
            }
            t = ps->powerups[i] - cg.time;
            if (t <= 0) {
                continue;
            }
            for (j = 0; j < pwCount; j++) {
                if (pwTime[j] >= t) {
                    int k;
                    for (k = pwCount - 1; k >= j; k--) {
                        pwIdx[k + 1] = pwIdx[k];
                        pwTime[k + 1] = pwTime[k];
                    }
                    break;
                }
            }
            pwIdx[j] = i;
            pwTime[j] = t;
            pwCount++;
        }
        for (i = 0; i < pwCount; i++) {
            gitem_t* item = BG_FindItemForPowerup(pwIdx[i]);
            qhandle_t icon = (item && item->icon) ? trap_R_RegisterShader(item->icon) : 0;
            char label[40];
            Com_sprintf(label, sizeof(label), "%s %d", IH_PowerupShort(pwIdx[i]), (pwTime[i] + 999) / 1000);
            IH_AddPill(pills, &count, maxPills, label, icon, ihAccent);
        }

        if (ps->stats[STAT_HOLDABLE_ITEM] > 0 && ps->stats[STAT_HOLDABLE_ITEM] < bg_numItems) {
            int index = ps->stats[STAT_HOLDABLE_ITEM];
            gitem_t* item = &bg_itemlist[index];
            qhandle_t icon;
            if (item->classname) {
                CG_RegisterItemVisuals(index);
                icon = cg_items[index].icon;
                IH_AddPill(pills, &count, maxPills, IH_HoldableShort(item->giTag), icon, ihAccent);
            }
        }
    }

    if (mode == 0 || mode == 2) {
        int flagPw = 0;
        const char* flagLabel = NULL;
        const vec4_t* flagColor = &ihAccent;
        qhandle_t flagIcon = 0;

        if (ps->powerups[PW_REDFLAG]) {
            flagPw = PW_REDFLAG;
            flagLabel = (mode == 2) ? "RED" : "RED FLAG";
            flagColor = &ihTeamRed;
        } else if (ps->powerups[PW_BLUEFLAG]) {
            flagPw = PW_BLUEFLAG;
            flagLabel = (mode == 2) ? "BLUE" : "BLUE FLAG";
            flagColor = &ihTeamBlue;
        } else if (ps->powerups[PW_NEUTRALFLAG]) {
            flagPw = PW_NEUTRALFLAG;
            flagLabel = (mode == 2) ? "NEU" : "NEUTRAL";
            flagColor = &ihTeamOther;
        }
        if (flagPw) {
            gitem_t* item = BG_FindItemForPowerup(flagPw);
            if (item && item->icon) {
                flagIcon = trap_R_RegisterShader(item->icon);
            }
            IH_AddPill(pills, &count, maxPills, flagLabel, flagIcon, *flagColor);
        }

        if (ps->stats[STAT_RUNE]) {
            gitem_t* item = IH_FindItemByTypeTag(IT_PERSISTANT_POWERUP, ps->stats[STAT_RUNE]);
            if (item) {
                int index = (int)(item - bg_itemlist);
                CG_RegisterItemVisuals(index);
                IH_AddPill(pills, &count, maxPills, "RUNE", cg_items[index].icon, ihAccent);
            }
        }

        {
            static const int keyBits[3] = {KEY_SILVER, KEY_GOLD, KEY_MASTER};
            static const char* const keyLabels[3] = {"SILVER", "GOLD", "MASTER"};
            for (i = 0; i < 3; i++) {
                gitem_t* item;
                if (!(ps->stats[STAT_KEY] & keyBits[i])) {
                    continue;
                }
                item = IH_FindItemByTypeTag(IT_KEY, keyBits[i]);
                if (item) {
                    int index = (int)(item - bg_itemlist);
                    CG_RegisterItemVisuals(index);
                    IH_AddPill(pills, &count, maxPills, (mode == 2) ? "" : keyLabels[i],
                               cg_items[index].icon, ihAccent);
                }
            }
        }
    }

    return count;
}

static void IH_DrawStatusStrip(const ihData_t* d, float x, float y, float w, float h, int mode)
{
    ihPill_t pills[IH_MAX_PILLS];
    int count, i;
    float curX = x;
    float textSize, iconSize;
    float gap = 4.0f;
    vec4_t textColor;

    count = IH_BuildPills(d, pills, IH_MAX_PILLS, mode);
    if (count <= 0) {
        return;
    }
    textSize = h * 0.42f;
    if (textSize < 6.5f) {
        textSize = 6.5f;
    } else if (textSize > 9.0f) {
        textSize = 9.0f;
    }
    iconSize = h - 6.0f;
    if (iconSize < 9.0f) {
        iconSize = 9.0f;
    } else if (iconSize > 14.0f) {
        iconSize = 14.0f;
    }
    IH_ColorAlpha(ihText, textColor, 1.0f);

    for (i = 0; i < count; i++) {
        ihPill_t* p = &pills[i];
        float tw = IH_TextWidth(p->label, textSize, qtrue);
        float padL = 6.0f;
        float padR = 7.0f;
        float iconRoom = p->icon ? (iconSize + gap) : 0.0f;
        float pillW = padL + iconRoom + tw + padR;
        float tx = curX + padL + iconRoom;
        float baseline = IH_CenterBaseline(y + h * 0.5f, textSize);

        if (curX + pillW > x + w + 0.05f) {
            break;
        }
        CG_FillRect(curX, y, pillW, h, ihRaised);
        IH_Border(curX, y, pillW, h, ihBorder);
        CG_FillRect(curX + 1.0f, y + 1.0f, 2.0f, h - 2.0f, p->accent);
        if (p->icon) {
            vec4_t white;
            IH_ColorAlpha(ihText, white, 1.0f);
            trap_R_SetColor(white);
            CG_DrawPic(curX + padL, y + (h - iconSize) * 0.5f, iconSize, iconSize, p->icon);
            trap_R_SetColor(NULL);
        }
        IH_Text(tx, baseline, textSize, textColor, p->label, 0, qtrue);
        curX += pillW + 3.0f;
    }
}

/* -------------------------------------------------------------------------
 * Kill feed
 * ------------------------------------------------------------------------- */

static void IH_DrawKillFeed(float x, float y, float w, int maxRows)
{
    int i, drawn = 0;
    int lifetime = ch_animateScroll.integer ? (OBIT_FADEIN + OBIT_FADEDELAY + OBIT_FADEOUT) : 2000;
    float rowH = 12.5f;
    float gap = 2.0f;
    float size = 7.2f;
    float iconSize = 9.0f;
    float mid = x + w * 0.5f;
    vec4_t white;

    IH_ColorAlpha(ihText, white, 1.0f);
    for (i = 0; i < MAX_OBITUARIES && drawn < maxRows; i++) {
        int age, remaining;
        float alpha, rowTop, baseline;
        vec4_t bg, border, accent, attackerColor, victimColor;
        char attacker[64], victim[64];
        float halfGap = 3.0f;
        float attackerRight = mid - iconSize * 0.5f - halfGap;
        float victimLeft = mid + iconSize * 0.5f + halfGap;
        float attackerRoom = attackerRight - (x + 6.0f);
        float victimRoom = (x + w - 6.0f) - victimLeft;

        if (!cg.obituaries[i].active || cg.obituaries[i].time <= 0) {
            continue;
        }
        age = cg.time - cg.obituaries[i].time;
        if (age < 0) {
            age = 0;
        }
        if (age >= lifetime) {
            continue;
        }
        remaining = lifetime - age;
        alpha = 1.0f;
        if (age < OBIT_FADEIN) {
            alpha = (float)age / (float)OBIT_FADEIN;
        } else if (remaining < OBIT_FADEOUT) {
            alpha = (float)remaining / (float)OBIT_FADEOUT;
        }
        if (alpha <= 0.01f) {
            continue;
        }
        if (alpha > 1.0f) {
            alpha = 1.0f;
        }

        rowTop = y + (float)drawn * (rowH + gap);
        baseline = IH_CenterBaseline(rowTop + rowH * 0.5f, size);

        IH_ColorAlpha(ihPanel, bg, alpha * 0.90f);
        IH_ColorAlpha(ihBorder, border, alpha * 0.70f);
        CG_FillRect(x, rowTop, w, rowH, bg);
        IH_Border(x, rowTop, w, rowH, border);

        if (cg.obituaries[i].hasAttacker == 1) {
            IH_TeamColor(cg.obituaries[i].attackerTeam, accent, alpha);
        } else {
            IH_TeamColor(cg.obituaries[i].victimTeam, accent, alpha);
        }
        CG_FillRect(x + 1.0f, rowTop + 1.0f, 2.0f, rowH - 2.0f, accent);

        IH_TeamColor(cg.obituaries[i].attackerTeam, attackerColor, alpha);
        IH_TeamColor(cg.obituaries[i].victimTeam, victimColor, alpha);

        if (!cg.obituaries[i].hasAttacker && !cg.obituaries[i].weaponIcon) {
            IH_Truncate(victim, sizeof(victim), cg.obituaries[i].victimName, size, qtrue, w - 14.0f);
            IH_Text(mid, baseline, size, victimColor, victim, 1, qtrue);
        } else {
            if (cg.obituaries[i].hasAttacker == 1) {
                IH_Truncate(attacker, sizeof(attacker), cg.obituaries[i].attackerName, size, qtrue, attackerRoom);
                IH_Text(attackerRight, baseline, size, attackerColor, attacker, 2, qtrue);
            }
            if (cg.obituaries[i].weaponIcon) {
                trap_R_SetColor(white);
                CG_DrawPic(mid - iconSize * 0.5f, rowTop + (rowH - iconSize) * 0.5f, iconSize, iconSize,
                           cg.obituaries[i].weaponIcon);
                trap_R_SetColor(NULL);
            }
            IH_Truncate(victim, sizeof(victim), cg.obituaries[i].victimName, size, qtrue, victimRoom);
            IH_Text(victimLeft, baseline, size, victimColor, victim, 0, qtrue);
        }
        drawn++;
    }
}

/* -------------------------------------------------------------------------
 * Match info
 * ------------------------------------------------------------------------- */

static void IH_MatchContext(const ihData_t* d, char* buf, int buflen)
{
    char tmp[40];

    if (!buf || buflen <= 0) {
        return;
    }
    buf[0] = '\0';
    if (d->warmup) {
        Q_strncpyz(buf, "WARMUP", buflen);
        return;
    }
    if (d->roundMode) {
        if (d->roundLimit > 0) {
            Com_sprintf(tmp, sizeof(tmp), "ROUND %d/%d", d->round, d->roundLimit);
        } else {
            Com_sprintf(tmp, sizeof(tmp), "ROUND %d", d->round);
        }
        Q_strcat(buf, buflen, tmp);
    }
    if (d->overtime > 0) {
        if (buf[0]) {
            Q_strcat(buf, buflen, "  ");
        }
        if (d->overtime > 1) {
            Com_sprintf(tmp, sizeof(tmp), "OVERTIME x%d", d->overtime);
        } else {
            Q_strncpyz(tmp, "OVERTIME", sizeof(tmp));
        }
        Q_strcat(buf, buflen, tmp);
    }
    if (d->race) {
        if (buf[0]) {
            Q_strcat(buf, buflen, "  ");
        }
        Q_strcat(buf, buflen, "RACE");
    }
    if (d->rank > 0 && d->rank < 1000) {
        if (buf[0]) {
            Q_strcat(buf, buflen, "  ");
        }
        Com_sprintf(tmp, sizeof(tmp), "RANK #%d", d->rank);
        Q_strcat(buf, buflen, tmp);
    }
    if (!buf[0]) {
        Q_strncpyz(buf, "MATCH", buflen);
    }
}

static void IH_DrawScore(const ihData_t* d, float anchorX, float baseline, float size, float alpha,
                         int align, qboolean showLimit);

static void IH_ClockContext(const ihData_t* d, char* buf, int buflen)
{
    char tmp[24];

    if (!buf || buflen <= 0) {
        return;
    }
    buf[0] = '\0';
    if (d->warmup) {
        Q_strncpyz(buf, "WARMUP", buflen);
        return;
    }
    if (d->roundMode) {
        if (d->roundLimit > 0) {
            Com_sprintf(buf, buflen, "ROUND %d/%d", d->round, d->roundLimit);
        } else {
            Com_sprintf(buf, buflen, "ROUND %d", d->round);
        }
        if (d->overtime > 0) {
            if (d->overtime > 1) {
                Com_sprintf(tmp, sizeof(tmp), " OT x%d", d->overtime);
            } else {
                Q_strncpyz(tmp, " OT", sizeof(tmp));
            }
            Q_strcat(buf, buflen, tmp);
        }
        return;
    }
    if (d->race) {
        if (d->rank > 0 && d->rank < 1000) {
            Com_sprintf(buf, buflen, "RACE #%d", d->rank);
        } else {
            Q_strncpyz(buf, "RACE", buflen);
        }
        return;
    }
    if (d->overtime > 0) {
        if (d->overtime > 1) {
            Com_sprintf(buf, buflen, "OVERTIME x%d", d->overtime);
        } else {
            Q_strncpyz(buf, "OVERTIME", buflen);
        }
        return;
    }
    if (d->rank > 0 && d->rank < 1000) {
        if (d->teamGame) {
            Com_sprintf(buf, buflen, "TEAM RANK #%d", d->rank);
        } else {
            Com_sprintf(buf, buflen, "RANK #%d", d->rank);
        }
        return;
    }
    Q_strncpyz(buf, "MATCH", buflen);
}

static float IH_ScoreWidth(const ihData_t* d, float size, qboolean showLimit)
{
    char a[24], b[24];
    float gap = size * 0.22f;
    float sizeLim = size * 0.72f;
    float wA, wSep = 0.0f, wB = 0.0f, wLim = 0.0f;

    if (d->race) {
        Com_sprintf(a, sizeof(a), "CP %d", d->checkpointsLeft);
        return IH_TextWidth(a, size, qtrue);
    }
    if (showLimit && d->scoreLimit > 0) {
        Com_sprintf(b, sizeof(b), "/%d", d->scoreLimit);
        wLim = IH_TextWidth(b, sizeLim, qtrue);
    }
    if (d->teamGame) {
        Com_sprintf(a, sizeof(a), "%d", d->redScore);
        Com_sprintf(b, sizeof(b), "%d", d->blueScore);
        wA = IH_TextWidth(a, size, qtrue);
        wSep = IH_TextWidth("-", size, qtrue);
        wB = IH_TextWidth(b, size, qtrue);
        return wA + gap + wSep + gap + wB + ((showLimit && d->scoreLimit > 0) ? (gap + wLim) : 0.0f);
    }
    Com_sprintf(a, sizeof(a), "%d", d->score);
    wA = IH_TextWidth(a, size, qtrue);
    return wA + ((showLimit && d->scoreLimit > 0) ? (gap + wLim) : 0.0f);
}

/*
 * Compact, translucent match clock directly below the crosshair (640x480
 * virtual coords, outside the central aim area).  Deliberately small, static
 * and low-contrast around the edges so it stays readable in peripheral focus
 * without pulling attention away from the crosshair.
 */
static void IH_DrawCenterClock(const ihData_t* d)
{
    char ctx[64], ctxFit[64];
    float h = 22.0f, y = 286.0f;
    float timerSize = 11.6f;
    float ctxSize = 5.4f;
    float fallbackSize = 8.0f;
    float scoreSize = 7.4f;
    float padX = 8.0f, gap = 6.0f;
    float leftW, ctxW, scoreW, rightW, totalW, x, cy;
    float divX, rightX;
    vec4_t bgColor, borderColor, timerColor, ctxColor, divColor;

    /* After warmup the clock is just the timer: no labels, score or context beside it. */
    if (!d->warmup) {
        float timerW;

        if (!d->hasTimer || !d->timer[0]) {
            return;
        }
        timerW = IH_TextWidth(d->timer, timerSize, qtrue);
        totalW = padX * 2.0f + timerW;
        x = 320.0f - totalW * 0.5f;
        cy = y + h * 0.5f;
        IH_ColorAlpha(ihPanelDeep, bgColor, 0.62f);
        IH_ColorAlpha(ihBorder, borderColor, 0.55f);
        IH_ColorAlpha(ihAccentSoft, timerColor, 1.0f);
        if (d->overtime > 0) {
            IH_ColorAlpha(ihWarn, timerColor, 1.0f);
        }
        CG_FillRect(x, y, totalW, h, bgColor);
        IH_Border(x, y, totalW, h, borderColor);
        IH_Text(x + padX, IH_CenterBaseline(cy, timerSize), timerSize, timerColor, d->timer, 0, qtrue);
        return;
    }

    IH_ClockContext(d, ctx, sizeof(ctx));
    ctxW = IH_TextWidth(ctx, ctxSize, qtrue);
    if (ctxW > 78.0f) {
        IH_Truncate(ctxFit, sizeof(ctxFit), ctx, ctxSize, qtrue, 78.0f);
        Q_strncpyz(ctx, ctxFit, sizeof(ctx));
        ctxW = IH_TextWidth(ctx, ctxSize, qtrue);
    }
    scoreW = IH_ScoreWidth(d, scoreSize, qtrue);

    if (d->hasTimer) {
        leftW = IH_TextWidth(d->timer, timerSize, qtrue);
        rightW = ctxW > scoreW ? ctxW : scoreW;
        if (rightW < 38.0f) {
            rightW = 38.0f;
        }
        totalW = padX + leftW + gap + 1.0f + gap + rightW + padX;
    } else {
        leftW = IH_TextWidth(ctx, fallbackSize, qtrue);
        if (leftW > 90.0f) {
            IH_Truncate(ctxFit, sizeof(ctxFit), ctx, fallbackSize, qtrue, 90.0f);
            Q_strncpyz(ctx, ctxFit, sizeof(ctx));
            leftW = IH_TextWidth(ctx, fallbackSize, qtrue);
        }
        rightW = scoreW;
        totalW = padX + leftW + gap + 1.0f + gap + rightW + padX;
    }
    x = 320.0f - totalW * 0.5f;
    cy = y + h * 0.5f;

    IH_ColorAlpha(ihPanelDeep, bgColor, 0.62f);
    IH_ColorAlpha(ihBorder, borderColor, 0.55f);
    IH_ColorAlpha(ihAccentSoft, timerColor, 1.0f);
    if (d->overtime > 0) {
        IH_ColorAlpha(ihWarn, timerColor, 1.0f);
    }
    IH_ColorAlpha((d->overtime > 0) ? ihWarn : (d->hasTimer ? ihMuted : ihTextSoft), ctxColor, 1.0f);
    IH_ColorAlpha(ihBorder, divColor, 0.80f);

    CG_FillRect(x, y, totalW, h, bgColor);
    IH_Border(x, y, totalW, h, borderColor);

    if (d->hasTimer) {
        divX = x + padX + leftW + gap;
        rightX = divX + 1.0f + gap;
        IH_Text(x + padX, IH_CenterBaseline(cy, timerSize), timerSize, timerColor, d->timer, 0, qtrue);
        CG_FillRect(divX, y + 5.0f, 1.0f, h - 10.0f, divColor);
        IH_Text(rightX, IH_CenterBaseline(y + 6.0f, ctxSize), ctxSize, ctxColor, ctx, 0, qtrue);
        IH_DrawScore(d, rightX, IH_CenterBaseline(y + 15.4f, scoreSize), scoreSize, 1.0f, 0, qtrue);
    } else {
        divX = x + padX + leftW + gap;
        rightX = divX + 1.0f + gap;
        IH_Text(x + padX, IH_CenterBaseline(cy, fallbackSize), fallbackSize, ctxColor, ctx, 0, qtrue);
        CG_FillRect(divX, y + 5.0f, 1.0f, h - 10.0f, divColor);
        IH_DrawScore(d, rightX, IH_CenterBaseline(cy, scoreSize), scoreSize, 1.0f, 0, qtrue);
    }
}

static void IH_DrawScore(const ihData_t* d, float anchorX, float baseline, float size, float alpha,
                         int align, qboolean showLimit)
{
    char a[24], b[24], lim[24];
    float gap = size * 0.22f;
    float sizeLim = size * 0.72f;
    float wA, wSep = 0.0f, wB = 0.0f, wLim = 0.0f, total, x;
    qboolean hasLim;
    vec4_t cA, cSep, cB, cLim;

    IH_ColorAlpha(ihText, cA, alpha);
    IH_ColorAlpha(ihTextSoft, cB, alpha);
    IH_ColorAlpha(ihMuted, cSep, alpha);
    IH_ColorAlpha(ihMuted, cLim, alpha);

    if (d->race) {
        Com_sprintf(a, sizeof(a), "CP %d", d->checkpointsLeft);
        IH_ColorAlpha(ihAccent, cA, alpha);
        wA = IH_TextWidth(a, size, qtrue);
        if (align == 1) {
            x = anchorX - wA * 0.5f;
        } else if (align == 2) {
            x = anchorX - wA;
        } else {
            x = anchorX;
        }
        IH_Text(x, baseline, size, cA, a, 0, qtrue);
        return;
    }

    hasLim = (showLimit && d->scoreLimit > 0) ? qtrue : qfalse;
    if (hasLim) {
        Com_sprintf(lim, sizeof(lim), "/%d", d->scoreLimit);
        wLim = IH_TextWidth(lim, sizeLim, qtrue);
    }

    if (d->teamGame) {
        Com_sprintf(a, sizeof(a), "%d", d->redScore);
        Com_sprintf(b, sizeof(b), "%d", d->blueScore);
        wA = IH_TextWidth(a, size, qtrue);
        wSep = IH_TextWidth("-", size, qtrue);
        wB = IH_TextWidth(b, size, qtrue);
        total = wA + gap + wSep + gap + wB + (hasLim ? (gap + wLim) : 0.0f);
        if (align == 1) {
            x = anchorX - total * 0.5f;
        } else if (align == 2) {
            x = anchorX - total;
        } else {
            x = anchorX;
        }
        IH_ColorAlpha(ihTeamRed, cA, alpha);
        IH_ColorAlpha(ihTeamBlue, cB, alpha);
        IH_Text(x, baseline, size, cA, a, 0, qtrue);
        x += wA + gap;
        IH_Text(x, baseline, size * 0.85f, cSep, "-", 0, qtrue);
        x += wSep + gap;
        IH_Text(x, baseline, size, cB, b, 0, qtrue);
        x += wB;
        if (hasLim) {
            x += gap;
            IH_Text(x, baseline, sizeLim, cLim, lim, 0, qtrue);
        }
    } else {
        Com_sprintf(a, sizeof(a), "%d", d->score);
        wA = IH_TextWidth(a, size, qtrue);
        total = wA + (hasLim ? (gap + wLim) : 0.0f);
        if (align == 1) {
            x = anchorX - total * 0.5f;
        } else if (align == 2) {
            x = anchorX - total;
        } else {
            x = anchorX;
        }
        IH_Text(x, baseline, size, cA, a, 0, qtrue);
        if (hasLim) {
            x += wA + gap;
            IH_Text(x, baseline, sizeLim, cLim, lim, 0, qtrue);
        }
    }
}

/*
 * rows == 2: compact top-left/center card (h 24..28).
 * rows == 3: tournament match card (h 36).
 */
static void IH_DrawMatchCard(const ihData_t* d, float x, float y, float w, float h, int rows)
{
    char ctx[96], fit[96];
    vec4_t ctxColor, timerColor;
    float headSize, mainSize, headBase, mainBase;

    /* Player HUD keeps the compact clock only; the match card is spectator-only. */
    if (cg.snap && cg.snap->ps.pm_type != PM_SPECTATOR) {
        return;
    }

    IH_PanelEx(x, y, w, h, IH_ACCENT_TOP, ihAccent);
    IH_MatchContext(d, ctx, sizeof(ctx));

    if (rows >= 3) {
        headSize = 6.1f;
        mainSize = 13.0f;
        headBase = y + 9.5f;
        mainBase = y + 23.5f;

        IH_ColorAlpha(d->overtime > 0 ? ihWarn : ihMuted, ctxColor, 1.0f);
        IH_Truncate(fit, sizeof(fit), ctx, headSize, qtrue, w - 14.0f);
        IH_Text(x + w * 0.5f, headBase, headSize, ctxColor, fit, 1, qtrue);

        IH_ColorAlpha(d->hasTimer ? (d->overtime > 0 ? ihWarn : ihText) : ihMuted, timerColor, 1.0f);
        IH_Text(x + w * 0.5f, mainBase, mainSize, timerColor, d->timer, 1, qtrue);

        IH_DrawScore(d, x + w * 0.5f, y + 33.0f, 8.4f, 1.0f, 1, qtrue);
        return;
    }

    headSize = (h >= 26.0f) ? 6.1f : 5.7f;
    mainSize = (h >= 26.0f) ? 11.2f : 10.2f;
    headBase = y + h * 0.36f;
    mainBase = y + h * 0.82f;

    IH_ColorAlpha(d->overtime > 0 ? ihWarn : ihMuted, ctxColor, 1.0f);
    IH_Truncate(fit, sizeof(fit), ctx, headSize, qtrue, w - 14.0f);
    IH_Text(x + 7.0f, headBase, headSize, ctxColor, fit, 0, qtrue);

    IH_ColorAlpha(d->hasTimer ? (d->overtime > 0 ? ihWarn : ihText) : ihMuted, timerColor, 1.0f);
    IH_Text(x + 8.0f, mainBase, mainSize, timerColor, d->timer, 0, qtrue);
    IH_DrawScore(d, x + w - 8.0f, mainBase, mainSize, 1.0f, 2, qtrue);
}

/* -------------------------------------------------------------------------
 * Shared vital/widget pieces
 * ------------------------------------------------------------------------- */

static void IH_DrawMinimalBar(const ihData_t* d, float x, float y, float w, float h)
{
    float cy, valBase, labelBase;
    float px;
    float labelSize = 6.3f;
    float valSize = 10.4f;
    float barW = 50.0f;
    float barH = 5.0f;
    char buf[24];
    vec4_t hc, ac, muted;

    IH_PanelEx(x, y, w, h, IH_ACCENT_TOP, ihAccent);
    IH_HealthColor(d, hc, 1.0f);
    IH_ArmorColor(d, ac, 1.0f);
    IH_ColorAlpha(ihMuted, muted, 1.0f);

    cy = y + h * 0.5f;
    valBase = IH_CenterBaseline(cy, valSize);
    labelBase = IH_CenterBaseline(cy, labelSize);

    px = x + 10.0f;
    IH_Text(px, labelBase, labelSize, muted, "HP", 0, qtrue);
    px += IH_TextWidth("HP", labelSize, qtrue) + 4.0f;
    Com_sprintf(buf, sizeof(buf), "%d", d->health);
    IH_Text(px, valBase, valSize, hc, buf, 0, qtrue);
    px += IH_TextWidth(buf, valSize, qtrue) + 6.0f;
    IH_VitalBar(px, cy - barH * 0.5f, barW, barH, d->health, d->maxHealth, hc);
    px += barW + 7.0f;

    IH_VerticalDivider(px, y + 5.0f, h - 10.0f);
    px += 7.0f;

    IH_Text(px, labelBase, labelSize, muted, "AP", 0, qtrue);
    px += IH_TextWidth("AP", labelSize, qtrue) + 4.0f;
    Com_sprintf(buf, sizeof(buf), "%d", d->armor);
    IH_Text(px, valBase, valSize, ac, buf, 0, qtrue);
    px += IH_TextWidth(buf, valSize, qtrue) + 6.0f;
    IH_VitalBar(px, cy - barH * 0.5f, barW, barH, d->armor, 100, ac);
    px += barW + 7.0f;

    IH_VerticalDivider(px, y + 5.0f, h - 10.0f);
    px += 7.0f;

    IH_DrawWeaponIcon(d, px, cy - 7.0f, 14.0f, 1.0f);
    px += 18.0f;
    {
        vec4_t txt;
        IH_ColorAlpha(ihText, txt, 1.0f);
        IH_Text(px, valBase, 9.0f, txt, d->weaponName, 0, qtrue);
    }

    IH_DrawAmmoValue(d, x + w - 10.0f, valBase + 0.4f, 11.2f, 2, 1.0f);
}

static void IH_DrawBigVitalBlock(const ihData_t* d, float x, float y, float w, float h,
                                 const char* label, int value, int maxValue, const vec4_t color)
{
    char buf[24];
    vec4_t muted, txt;
    float barY = y + h - 10.3f;

    IH_PanelEx(x, y, w, h, IH_ACCENT_BOTTOM, ihAccent);
    IH_ColorAlpha(ihMuted, muted, 1.0f);
    IH_ColorAlpha(ihText, txt, 1.0f);

    IH_Text(x + 9.0f, y + 11.0f, 6.1f, muted, label, 0, qtrue);
    Com_sprintf(buf, sizeof(buf), "%d", value);
    IH_Text(x + 9.0f, y + 28.0f, 16.5f, color, buf, 0, qtrue);
    IH_VitalBar(x + 9.0f, barY, w - 18.0f, 3.4f, value, maxValue, color);
    (void)txt;
}

static void IH_DrawBigWeaponBlock(const ihData_t* d, float x, float y, float w, float h)
{
    vec4_t txt;
    float barY = y + h - 10.3f;

    IH_PanelEx(x, y, w, h, IH_ACCENT_BOTTOM, ihAccent);
    IH_ColorAlpha(ihText, txt, 1.0f);
    IH_DrawWeaponIcon(d, x + 9.0f, y + 8.0f, 22.0f, 1.0f);
    IH_Text(x + 35.0f, y + 15.5f, 9.4f, txt, d->weaponName, 0, qtrue);
    IH_DrawAmmoValue(d, x + w - 9.0f, y + 29.0f, 15.5f, 2, 1.0f);
    IH_DrawAmmoBar(d, x + 9.0f, barY, w - 18.0f, 3.4f, 1.0f);
}

static void IH_DrawClassicBlocks(const ihData_t* d)
{
    vec4_t hc, ac;

    IH_HealthColor(d, hc, 1.0f);
    IH_ArmorColor(d, ac, 1.0f);

    IH_DrawBigVitalBlock(d, 130.0f, 438.0f, 115.0f, 38.0f, "HEALTH", d->health, d->maxHealth, hc);
    IH_DrawBigWeaponBlock(d, 260.0f, 438.0f, 120.0f, 38.0f);
    IH_DrawBigVitalBlock(d, 395.0f, 438.0f, 115.0f, 38.0f, "ARMOR", d->armor, 100, ac);
}

static void IH_DrawCornerVitals(const ihData_t* d, float x, float y, float w, float h)
{
    float barW, badgeX;
    float row1 = y + 13.0f;
    float row2 = y + 31.0f;
    float labelSize = 7.0f;
    float valSize = 11.4f;
    float barH = 5.0f;
    char buf[24];
    vec4_t hc, ac, muted, txt;

    IH_PanelEx(x, y, w, h, IH_ACCENT_LEFT, ihAccent);
    IH_HealthColor(d, hc, 1.0f);
    IH_ArmorColor(d, ac, 1.0f);
    IH_ColorAlpha(ihMuted, muted, 1.0f);
    IH_ColorAlpha(ihText, txt, 1.0f);

    badgeX = x + w - 72.0f;
    barW = badgeX - 6.0f - (x + 62.0f);
    if (barW < 20.0f) {
        barW = 20.0f;
    }

    IH_Text(x + 10.0f, IH_CenterBaseline(row1, labelSize), labelSize, muted, "HP", 0, qtrue);
    Com_sprintf(buf, sizeof(buf), "%d", d->health);
    IH_Text(x + 24.0f, IH_CenterBaseline(row1, valSize), valSize, hc, buf, 0, qtrue);
    IH_VitalBar(x + 62.0f, row1 - barH * 0.5f, barW, barH, d->health, d->maxHealth, hc);

    IH_Text(x + 10.0f, IH_CenterBaseline(row2, labelSize), labelSize, muted, "AP", 0, qtrue);
    Com_sprintf(buf, sizeof(buf), "%d", d->armor);
    IH_Text(x + 24.0f, IH_CenterBaseline(row2, valSize), valSize, ac, buf, 0, qtrue);
    IH_VitalBar(x + 62.0f, row2 - barH * 0.5f, barW, barH, d->armor, 100, ac);

    IH_DrawStatusStrip(d, badgeX, y + (h - 15.0f) * 0.5f, 72.0f, 15.0f, 2);
    (void)txt;
}

static void IH_DrawCornerWeapon(const ihData_t* d, float x, float y, float w, float h)
{
    vec4_t txt;
    float barW;

    IH_PanelEx(x, y, w, h, IH_ACCENT_RIGHT, ihAccent);
    IH_ColorAlpha(ihText, txt, 1.0f);
    IH_DrawWeaponIcon(d, x + 10.0f, y + 9.0f, 26.0f, 1.0f);
    IH_Text(x + 42.0f, y + 17.0f, 9.6f, txt, d->weaponName, 0, qtrue);
    IH_DrawAmmoValue(d, x + w - 10.0f, y + 29.0f, 15.0f, 2, 1.0f);
    barW = w - 52.0f;
    if (barW < 10.0f) {
        barW = 10.0f;
    }
    IH_DrawAmmoBar(d, x + 42.0f, y + 34.5f, barW, 3.4f, 1.0f);
}

static void IH_DrawCenterChip(const ihData_t* d, float x, float y, float w, float h, qboolean armor)
{
    char buf[24];
    const char* label = armor ? "AP" : "HP";
    int value = armor ? d->armor : d->health;
    int maxValue = armor ? 100 : d->maxHealth;
    vec4_t color, labelColor;
    float labelSize = 6.4f;

    IH_HealthColor(d, color, 1.0f);
    if (armor) {
        IH_ArmorColor(d, color, 1.0f);
    }
    IH_ColorAlpha(ihTextSoft, labelColor, 1.0f);

    IH_PanelEx(x, y, w, h, IH_ACCENT_BOTTOM | IH_ACCENT_TOP, color);
    IH_Text(x + 6.0f, y + 13.8f, labelSize, labelColor, label, 0, qtrue);
    Com_sprintf(buf, sizeof(buf), "%d", value);
    IH_Text(x + w - 6.0f, y + 16.0f, 12.6f, color, buf, 2, qtrue);
    IH_VitalBar(x + 6.0f, y + 21.0f, w - 12.0f, 4.2f, value, maxValue, color);
}

static void IH_DrawEsportsWeapon(const ihData_t* d, float x, float y, float w, float h)
{
    vec4_t txt;
    float barW;

    IH_PanelEx(x, y, w, h, IH_ACCENT_TOP, ihAccent);
    IH_ColorAlpha(ihText, txt, 1.0f);
    IH_DrawWeaponIcon(d, x + 9.0f, y + 5.0f, 16.0f, 1.0f);
    IH_Text(x + 31.0f, y + 13.0f, 8.5f, txt, d->weaponName, 0, qtrue);
    IH_DrawAmmoValue(d, x + w - 9.0f, y + 14.0f, 10.6f, 2, 1.0f);
    barW = w - 40.0f;
    if (barW < 10.0f) {
        barW = 10.0f;
    }
    IH_DrawAmmoBar(d, x + 31.0f, y + 18.5f, barW, 3.2f, 1.0f);
}

static void IH_DrawTournamentVitals(const ihData_t* d, float x, float y, float w, float h)
{
    float row1 = y + 12.0f;
    float row2 = y + 24.5f;
    float labelSize = 7.2f;
    float valSize = 11.0f;
    float barX = x + 62.0f;
    float barW = w - 74.0f;
    float barH = 5.0f;
    char buf[24];
    vec4_t hc, ac, muted;

    IH_PanelEx(x, y, w, h, IH_ACCENT_LEFT, ihAccent);
    IH_HealthColor(d, hc, 1.0f);
    IH_ArmorColor(d, ac, 1.0f);
    IH_ColorAlpha(ihMuted, muted, 1.0f);

    IH_Text(x + 12.0f, IH_CenterBaseline(row1, labelSize), labelSize, muted, "HP", 0, qtrue);
    Com_sprintf(buf, sizeof(buf), "%d", d->health);
    IH_Text(x + 28.0f, IH_CenterBaseline(row1, valSize), valSize, hc, buf, 0, qtrue);
    IH_VitalBar(barX, row1 - barH * 0.5f, barW, barH, d->health, d->maxHealth, hc);

    IH_Text(x + 12.0f, IH_CenterBaseline(row2, labelSize), labelSize, muted, "AP", 0, qtrue);
    Com_sprintf(buf, sizeof(buf), "%d", d->armor);
    IH_Text(x + 28.0f, IH_CenterBaseline(row2, valSize), valSize, ac, buf, 0, qtrue);
    IH_VitalBar(barX, row2 - barH * 0.5f, barW, barH, d->armor, 100, ac);
}

static void IH_DrawTournamentWeapon(const ihData_t* d, float x, float y, float w, float h)
{
    vec4_t txt;
    float barW;

    IH_PanelEx(x, y, w, h, IH_ACCENT_TOP, ihAccent);
    IH_ColorAlpha(ihText, txt, 1.0f);
    IH_DrawWeaponIcon(d, x + 9.0f, y + 9.0f, 18.0f, 1.0f);
    IH_Text(x + 32.0f, y + 14.5f, 8.6f, txt, d->weaponName, 0, qtrue);
    IH_DrawAmmoValue(d, x + w - 9.0f, y + 27.5f, 13.5f, 2, 1.0f);
    barW = w - 18.0f;
    IH_DrawAmmoBar(d, x + 9.0f, y + 30.5f, barW, 3.0f, 1.0f);
}

static void IH_DrawCornerScore(const ihData_t* d, float x, float y, float w, float h)
{
    char own[16], enemy[16];
    float size, ownW, sepW, enemyW, gap, total, curX, baseline;
    vec4_t ownColor, sepColor, enemyColor;

    Com_sprintf(own, sizeof(own), "%d", d->ownFrags);
    Com_sprintf(enemy, sizeof(enemy), "%d", d->enemyFrags);
    size = h * 0.50f;
    if (size < 8.0f) {
        size = 8.0f;
    } else if (size > 11.0f) {
        size = 11.0f;
    }
    ownW = IH_TextWidth(own, size, qtrue);
    sepW = IH_TextWidth(":", size, qtrue);
    enemyW = IH_TextWidth(enemy, size, qtrue);
    gap = 3.0f;
    total = ownW + gap + sepW + gap + enemyW;
    if (total > w - 10.0f) {
        size *= (w - 10.0f) / total;
        ownW = IH_TextWidth(own, size, qtrue);
        sepW = IH_TextWidth(":", size, qtrue);
        enemyW = IH_TextWidth(enemy, size, qtrue);
        total = ownW + gap + sepW + gap + enemyW;
    }
    IH_PanelEx(x, y, w, h, 0, ihAccent);
    IH_ColorAlpha(ihAccentSoft, ownColor, 1.0f);
    IH_ColorAlpha(ihMuted, sepColor, 1.0f);
    IH_ColorAlpha(ihText, enemyColor, 1.0f);
    curX = x + (w - total) * 0.5f;
    baseline = IH_CenterBaseline(y + h * 0.5f, size);
    IH_Text(curX, baseline, size, ownColor, own, 0, qtrue);
    curX += ownW + gap;
    IH_Text(curX, baseline, size, sepColor, ":", 0, qtrue);
    curX += sepW + gap;
    IH_Text(curX, baseline, size, enemyColor, enemy, 0, qtrue);
}

/* -------------------------------------------------------------------------
 * Layouts
 * ------------------------------------------------------------------------- */

static qboolean IH_AbilityHudVisible(void)
{
    const char* info;
    const char* abilities;

    if (!cg_championAbilityHud.integer || !cg.snap) {
        return qfalse;
    }
    info = CG_ConfigString(CS_SERVERINFO);
    if (atoi(Info_ValueForKey(info, "g_champions")) == 0) {
        return qfalse;
    }
    abilities = Info_ValueForKey(info, "g_characterAbilities");
    if (abilities && abilities[0] && atoi(abilities) == 0) {
        return qfalse;
    }
    return qtrue;
}

static void IH_DrawCornerScoreBR(const ihData_t* d)
{
    if (IH_AbilityHudVisible()) {
        /* Keep clear of the bottom-right champion ability tile. */
        CG_SetWidescreen(WIDESCREEN_STRETCH);
        IH_DrawCornerScore(d, 524.0f, 452.0f, 60.0f, 22.0f);
    } else {
        /* Classic QL HUD: anchor the score to the real bottom-right corner. */
        CG_SetWidescreen(WIDESCREEN_RIGHT);
        IH_DrawCornerScore(d, 572.0f, 452.0f, 60.0f, 22.0f);
    }
}

static void IH_Layout_0_Minimal(const ihData_t* d)
{
    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawMinimalBar(d, 120.0f, 452.0f, 400.0f, 22.0f);
    IH_DrawStatusStrip(d, 220.0f, 10.0f, 200.0f, 20.0f, 0);
    IH_DrawCenterClock(d);

    IH_DrawCornerScoreBR(d);

    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawMatchCard(d, 12.0f, 10.0f, 120.0f, 24.0f, 2);
    IH_DrawKillFeed(12.0f, 42.0f, 170.0f, 5);

    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void IH_Layout_1_Classic(const ihData_t* d)
{
    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawClassicBlocks(d);
    IH_DrawStatusStrip(d, 200.0f, 10.0f, 240.0f, 20.0f, 0);
    IH_DrawCenterClock(d);
    IH_DrawCornerScoreBR(d);

    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawMatchCard(d, 12.0f, 10.0f, 138.0f, 28.0f, 2);
    IH_DrawKillFeed(12.0f, 46.0f, 170.0f, 5);

    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void IH_Layout_2_Corner(const ihData_t* d)
{
    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawCornerVitals(d, 12.0f, 430.0f, 198.0f, 44.0f);
    IH_DrawKillFeed(12.0f, 14.0f, 170.0f, 5);

    CG_SetWidescreen(WIDESCREEN_RIGHT);
    IH_DrawCornerWeapon(d, 426.0f, 430.0f, 150.0f, 44.0f);
    IH_DrawCornerScore(d, 512.0f, 402.0f, 64.0f, 20.0f);

    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawMatchCard(d, 250.0f, 10.0f, 140.0f, 28.0f, 2);
    IH_DrawStatusStrip(d, 190.0f, 42.0f, 260.0f, 20.0f, 1);
    IH_DrawCenterClock(d);

    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void IH_Layout_3_Esports(const ihData_t* d)
{
    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawCenterChip(d, 246.0f, 326.0f, 62.0f, 28.0f, qfalse);
    IH_DrawCenterChip(d, 332.0f, 326.0f, 62.0f, 28.0f, qtrue);
    if (cg_weaponBar.integer == 0) {
        IH_DrawEsportsWeapon(d, 250.0f, 448.0f, 140.0f, 26.0f);
    }
    IH_DrawMatchCard(d, 250.0f, 10.0f, 140.0f, 24.0f, 2);
    IH_DrawStatusStrip(d, 190.0f, 38.0f, 260.0f, 20.0f, 0);
    IH_DrawCenterClock(d);
    IH_DrawCornerScoreBR(d);

    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawKillFeed(12.0f, 14.0f, 170.0f, 5);

    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void IH_Layout_4_Tournament(const ihData_t* d)
{
    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawTournamentVitals(d, 12.0f, 28.0f, 184.0f, 36.0f);
    IH_DrawStatusStrip(d, 12.0f, 70.0f, 280.0f, 20.0f, 0);
    IH_DrawKillFeed(12.0f, 96.0f, 180.0f, 5);

    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawMatchCard(d, 216.0f, 28.0f, 168.0f, 36.0f, 3);
    IH_DrawTournamentWeapon(d, 404.0f, 28.0f, 132.0f, 36.0f);
    IH_DrawCenterClock(d);
    IH_DrawCornerScoreBR(d);

    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void IH_ColoredName(const char* in, char* out, int outSize)
{
    if (!out || outSize <= 0) {
        return;
    }
    Q_strncpyz(out, in ? in : "", outSize);
    Q_CleanStr(out);
}

static int IH_FollowedClient(void)
{
    const playerState_t* ps;
    int client;

    if (!cg.snap) {
        return -1;
    }
    ps = &cg.snap->ps;
    if (!(ps->pm_flags & PMF_FOLLOW)) {
        return -1;
    }
    client = ps->clientNum;
    if (client < 0 || client >= MAX_CLIENTS || !cgs.clientinfo[client].infoValid ||
        cgs.clientinfo[client].team == TEAM_SPECTATOR) {
        return -1;
    }
    return client;
}

static void IH_DrawFollowKillerNotice(float x, float y, float w)
{
    char name[40], buf[96];
    int remain, secs, tenths;
    int client = cg.autoFollowClient;
    vec4_t color;

    if (client < 0 || client >= MAX_CLIENTS || !cgs.clientinfo[client].infoValid ||
        cg.autoFollowTime <= cg.time) {
        return;
    }
    remain = cg.autoFollowTime - cg.time;
    secs = remain / 1000;
    tenths = (remain % 1000) / 100;
    IH_Truncate(name, sizeof(name), cgs.clientinfo[client].name, 7.2f, qtrue, w - 24.0f);
    Com_sprintf(buf, sizeof(buf), "FOLLOW KILLER: %s  %d.%ds", name, secs, tenths);
    IH_ColorAlpha(ihWarn, color, 0.96f);
    IH_PanelEx(x, y, w, 18.0f, IH_ACCENT_TOP, color);
    IH_Truncate(buf, sizeof(buf), buf, 7.2f, qtrue, w - 14.0f);
    IH_Text(x + w * 0.5f, IH_CenterBaseline(y + 9.0f, 7.2f), 7.2f, color, buf, 1, qtrue);
}

static void IH_DrawSpecPlayerCard(const ihData_t* d, int client, float x, float y, float w, float h)
{
    const clientInfo_t* ci = NULL;
    vec4_t teamColor, white, muted, hc, ac;
    char name[48];
    float portrait;

    if (client >= 0 && client < MAX_CLIENTS && cgs.clientinfo[client].infoValid) {
        ci = &cgs.clientinfo[client];
        IH_TeamColor(ci->team, teamColor, 1.0f);
    } else {
        IH_ColorAlpha(ihMuted, teamColor, 1.0f);
    }
    IH_ColorAlpha(ihText, white, 1.0f);
    IH_ColorAlpha(ihMuted, muted, 1.0f);
    IH_HealthColor(d, hc, 1.0f);
    IH_ArmorColor(d, ac, 1.0f);

    IH_PanelEx(x, y, w, h, IH_ACCENT_LEFT, teamColor);
    if (!ci) {
        IH_Text(x + 10.0f, y + 15.0f, 9.4f, white, "SPECTATING", 0, qtrue);
        IH_Text(x + 10.0f, y + 28.0f, 7.0f, muted, "Mouse 1 / follow to pick a player", 0, qfalse);
        return;
    }

    portrait = h - 12.0f;
    if (portrait > 40.0f) {
        portrait = 40.0f;
    }
    if (ci->modelIcon) {
        trap_R_SetColor(white);
        CG_DrawPic(x + 8.0f, y + (h - portrait) * 0.5f, portrait, portrait, ci->modelIcon);
        trap_R_SetColor(NULL);
    }
    IH_ColoredName(ci->name, name, sizeof(name));

    if (h >= 48.0f) {
        IH_Text(x + 58.0f, y + 16.0f, 10.0f, teamColor, name, 0, qtrue);
        IH_Text(x + 58.0f, y + 26.0f, 6.2f, muted, (ci->team == TEAM_RED) ? "RED" : (ci->team == TEAM_BLUE) ? "BLUE" : "PLAYER", 0, qtrue);
        IH_Text(x + 58.0f, y + 39.0f, 7.4f, hc, va("HP %d", d->health), 0, qtrue);
        IH_Text(x + 134.0f, y + 39.0f, 7.4f, ac, va("AP %d", d->armor), 0, qtrue);
        IH_VitalBar(x + 58.0f, y + 43.0f, 70.0f, 3.4f, d->health, d->maxHealth, hc);
        IH_VitalBar(x + 134.0f, y + 43.0f, 70.0f, 3.4f, d->armor, 100, ac);
    } else {
        IH_Text(x + 58.0f, y + 16.0f, 9.4f, teamColor, name, 0, qtrue);
        IH_Text(x + 58.0f, y + 28.5f, 7.4f, hc, va("HP %d", d->health), 0, qtrue);
        IH_Text(x + 58.0f, y + 28.5f, 7.4f, ac, va("AP %d", d->armor), 2, qtrue);
    }
}

static void IH_DrawSpecWeaponCard(const ihData_t* d, float x, float y, float w, float h)
{
    vec4_t txt, teamColor;
    float barW;

    IH_ColorAlpha(ihText, txt, 1.0f);
    IH_ColorAlpha(ihAccent, teamColor, 1.0f);
    IH_PanelEx(x, y, w, h, IH_ACCENT_RIGHT, teamColor);
    IH_DrawWeaponIcon(d, x + 10.0f, y + (h - 18.0f) * 0.5f, 18.0f, 1.0f);
    IH_Text(x + 34.0f, y + 16.0f, 8.8f, txt, d->weaponName, 0, qtrue);
    IH_DrawAmmoValue(d, x + w - 10.0f, y + 18.0f, 11.5f, 2, 1.0f);
    barW = w - 44.0f;
    IH_DrawAmmoBar(d, x + 34.0f, y + h - 8.0f, barW, 3.4f, 1.0f);
}

static void IH_Layout_SpecBroadcast(const ihData_t* d)
{
    int followed = IH_FollowedClient();

    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawMatchCard(d, 230.0f, 10.0f, 180.0f, 28.0f, 2);

    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawKillFeed(12.0f, 46.0f, 176.0f, 5);
    IH_DrawSpecPlayerCard(d, followed, 12.0f, 414.0f, 220.0f, 54.0f);

    CG_SetWidescreen(WIDESCREEN_RIGHT);
    IH_DrawSpecWeaponCard(d, 408.0f, 430.0f, 220.0f, 38.0f);

    CG_SetWidescreen(WIDESCREEN_CENTER);
    IH_DrawFollowKillerNotice(230.0f, 44.0f, 180.0f);
    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void IH_Layout_SpecMinimal(const ihData_t* d)
{
    int followed = IH_FollowedClient();
    float x, y, w, h;
    vec4_t teamColor, textColor, hc, ac;
    const clientInfo_t* ci = NULL;
    char name[48];

    CG_SetWidescreen(WIDESCREEN_LEFT);
    IH_DrawMatchCard(d, 12.0f, 10.0f, 156.0f, 24.0f, 2);
    IH_DrawKillFeed(12.0f, 42.0f, 176.0f, 5);
    IH_DrawFollowKillerNotice(180.0f, 10.0f, 280.0f);

    CG_SetWidescreen(WIDESCREEN_CENTER);
    x = 140.0f;
    y = 432.0f;
    w = 360.0f;
    h = 38.0f;
    if (followed >= 0) {
        ci = &cgs.clientinfo[followed];
        IH_TeamColor(ci->team, teamColor, 1.0f);
        IH_ColorAlpha(ihText, textColor, 1.0f);
        IH_HealthColor(d, hc, 1.0f);
        IH_ArmorColor(d, ac, 1.0f);
        IH_ColoredName(ci->name, name, sizeof(name));
        IH_PanelEx(x, y, w, h, IH_ACCENT_BOTTOM, teamColor);
        IH_Text(x + 10.0f, y + 16.0f, 7.2f, teamColor, name, 0, qtrue);
        IH_Text(x + 126.0f, y + 15.0f, 8.2f, hc, va("HP %d", d->health), 0, qtrue);
        IH_Text(x + 182.0f, y + 15.0f, 8.2f, ac, va("AP %d", d->armor), 0, qtrue);
        IH_VitalBar(x + 126.0f, y + 20.0f, 46.0f, 3.4f, d->health, d->maxHealth, hc);
        IH_VitalBar(x + 182.0f, y + 20.0f, 46.0f, 3.4f, d->armor, 100, ac);
        IH_DrawWeaponIcon(d, x + w - 78.0f, y + 8.0f, 18.0f, 1.0f);
        IH_Text(x + w - 54.0f, y + 16.0f, 8.6f, textColor, d->weaponName, 0, qtrue);
        IH_DrawAmmoValue(d, x + w - 10.0f, y + 18.0f, 11.2f, 2, 1.0f);
        IH_DrawAmmoBar(d, x + 10.0f, y + h - 8.0f, w - 20.0f, 3.0f, 1.0f);
    } else {
        IH_ColorAlpha(ihMuted, teamColor, 1.0f);
        IH_ColorAlpha(ihText, textColor, 1.0f);
        IH_PanelEx(x, y, w, h, IH_ACCENT_BOTTOM, teamColor);
        IH_Text(x + w * 0.5f, y + 16.0f, 9.0f, textColor, "SPECTATING", 1, qtrue);
        IH_Text(x + w * 0.5f, y + 28.0f, 6.8f, teamColor, "Mouse 1 / follow to pick a player", 1, qfalse);
    }
    CG_SetWidescreen(WIDESCREEN_STRETCH);
}

qboolean CG_IronSpectatorHudActive(void)
{
    int style = cg_spectatorHud.integer;

    return (style >= 0 && style <= 1) ? qtrue : qfalse;
}

void CG_DrawIronSpectatorHud(void)
{
    ihData_t data;
    int style;

    if (!cg.snap) {
        return;
    }
    style = cg_spectatorHud.integer;
    if (style < 0 || style > 1) {
        return;
    }
    IH_EnsureFonts();
    IH_Gather(&data);
    if (style == 0) {
        IH_Layout_SpecBroadcast(&data);
    } else {
        IH_Layout_SpecMinimal(&data);
    }
    trap_R_SetColor(NULL);
}

qboolean CG_IronHud_Active(void)
{
    int style = cg_hudStyle.integer;

    return (style >= 0 && style <= 4) ? qtrue : qfalse;
}

void CG_DrawIronHud(void)
{
    ihData_t data;
    int style;

    if (!cg.snap) {
        return;
    }
    style = cg_hudStyle.integer;
    if (style < 0 || style > 4) {
        return;
    }

    IH_EnsureFonts();
    IH_Gather(&data);

    switch (style) {
        case 0: IH_Layout_0_Minimal(&data); break;
        case 1: IH_Layout_1_Classic(&data); break;
        case 2: IH_Layout_2_Corner(&data); break;
        case 3: IH_Layout_3_Esports(&data); break;
        case 4: IH_Layout_4_Tournament(&data); break;
        default: break;
    }

    if (!cg.scoreBoardShowing) {
        CG_SetWidescreen(WIDESCREEN_LEFT);
        CG_DrawChat(5.0f, 287.0f, 634.0f, 120.0f, 1.0f);
        CG_SetWidescreen(WIDESCREEN_STRETCH);
    }
    trap_R_SetColor(NULL);
    cg_hudPainted = qfalse;
}
