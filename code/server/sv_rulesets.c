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
#include "server.h"

#include "../qcommon/json.h"

#define MAX_RULESET_CVARS 128
#define MAX_RULESET_DEFS 4
#define MAX_RULESET_NAME 32

typedef struct {
    const char* name;
    const char* value;
} rulesetDefaultCvar_t;

typedef struct {
    char* name;
    char* value;
} rulesetCvar_t;

typedef struct {
    char name[MAX_RULESET_NAME];
    int numCvars;
    rulesetCvar_t cvars[MAX_RULESET_CVARS];
} rulesetDef_t;

typedef struct {
    char name[128];
    char* previous;
    qboolean existed;
} rulesetSavedCvar_t;

static rulesetDef_t sv_rulesetDefs[MAX_RULESET_DEFS];
static int sv_numRulesetDefs;

static struct {
    char active[MAX_RULESET_NAME];
    int numSaved;
    rulesetSavedCvar_t saved[MAX_RULESET_CVARS];
} sv_rulesetState;

/*
 * Defaults mirror the game module cvar table in code/game/g_main.c. They are
 * used when a ruleset overlay touches a cvar that has not been registered yet
 * (for example on a dedicated server before the game VM is spawned). This keeps
 * the cvar's resetString clean and lets SV_ClearRuleset restore legacy values.
 */
static const rulesetDefaultCvar_t sv_rulesetDefaults[] = {
    {"g_champions", "1"},
    {"g_characterAbilities", "1"},
    {"g_runes", "0"},
    {"g_speed", "320"},
    {"g_gravity", "800"},
    {"g_knockback", "1000"},
    {"g_weaponRespawn", "5"},
    {"pmove_JumpVelocity", "275.0f"},
    {"pmove_JumpVelocityMax", "700.0f"},
    {"pmove_JumpVelocityScaleAdd", "0.4f"},
    {"pmove_JumpVelocityTimeThreshold", "500.0f"},
    {"pmove_JumpVelocityTimeThresholdOffset", "0.6f"},
    {"pmove_ChainJump", "1"},
    {"pmove_ChainJumpVelocity", "110.0f"},
    {"pmove_StepJumpVelocity", "48.0f"},
    {"pmove_JumpTimeDeltaMin", "100.0f"},
    {"pmove_RampJump", "0"},
    {"pmove_RampJumpScale", "1.0f"},
    {"pmove_StepJump", "1"},
    {"pmove_CrouchStepJump", "1"},
    {"pmove_AutoHop", "1"},
    {"pmove_BunnyHop", "1"},
    {"pmove_AirAccel", "1.0f"},
    {"pmove_AirStopAccel", "1.0f"},
    {"pmove_AirControl", "0"},
    {"pmove_StrafeAccel", "1.0f"},
    {"pmove_WalkAccel", "10.0f"},
    {"pmove_WalkFriction", "6.0f"},
    {"pmove_CircleStrafeFriction", "6.0f"},
    {"pmove_CrouchSlideFriction", "0.5"},
    {"pmove_CrouchSlideTime", "2000"},
    {"pmove_AirSteps", "1"},
    {"pmove_AirStepFriction", "0.03f"},
    {"pmove_DoubleJump", "0"},
    {"pmove_CrouchSlide", "0"},
    {"pmove_noPlayerClip", "0"},
    {"pmove_BlinkHoverHeight", "165"},
    {"pmove_BlinkHoverControl", "0.5"},
    {"pmove_BlinkHoverClimb", "220"},
};

/* Built-in fallback used when scripts/rulesets.json is missing or incomplete. */
static const rulesetDefaultCvar_t sv_qlBuiltin[] = {
    {"g_champions", "0"},
    {"g_characterAbilities", "0"},
    {"g_runes", "0"},
    {"g_speed", "320"},
    {"g_gravity", "800"},
    {"g_knockback", "1000"},
    {"g_weaponRespawn", "5"},
    {"pmove_JumpVelocity", "270.0f"},
    {"pmove_JumpVelocityMax", "700.0f"},
    {"pmove_JumpVelocityScaleAdd", "0.4f"},
    {"pmove_JumpVelocityTimeThreshold", "500.0f"},
    {"pmove_JumpVelocityTimeThresholdOffset", "0.6f"},
    {"pmove_ChainJump", "1"},
    {"pmove_ChainJumpVelocity", "110.0f"},
    {"pmove_StepJumpVelocity", "48.0f"},
    {"pmove_JumpTimeDeltaMin", "100.0f"},
    {"pmove_RampJump", "0"},
    {"pmove_RampJumpScale", "1.0f"},
    {"pmove_StepJump", "1"},
    {"pmove_CrouchStepJump", "1"},
    {"pmove_AutoHop", "0"},
    {"pmove_BunnyHop", "0"},
    {"pmove_AirAccel", "1.0f"},
    {"pmove_AirStopAccel", "1.0f"},
    {"pmove_AirControl", "0"},
    {"pmove_StrafeAccel", "1.0f"},
    {"pmove_WalkAccel", "10.0f"},
    {"pmove_WalkFriction", "6.0f"},
    {"pmove_CircleStrafeFriction", "6.0f"},
    {"pmove_CrouchSlideFriction", "6.0f"},
    {"pmove_CrouchSlideTime", "0"},
    {"pmove_AirSteps", "0"},
    {"pmove_AirStepFriction", "0.03f"},
    {"pmove_DoubleJump", "0"},
    {"pmove_CrouchSlide", "0"},
    {"pmove_noPlayerClip", "0"},
    {"pmove_BlinkHoverHeight", "0"},
    {"pmove_BlinkHoverControl", "0.5"},
    {"pmove_BlinkHoverClimb", "220"},
};

static const rulesetDefaultCvar_t sv_qcBuiltin[] = {
    {"g_champions", "1"},
    {"g_characterAbilities", "1"},
    {"g_runes", "0"},
    {"g_speed", "320"},
    {"g_gravity", "800"},
    {"g_knockback", "1000"},
    {"g_weaponRespawn", "5"},
    {"pmove_JumpVelocity", "275.0f"},
    {"pmove_JumpVelocityMax", "700.0f"},
    {"pmove_JumpVelocityScaleAdd", "0.4f"},
    {"pmove_JumpVelocityTimeThreshold", "500.0f"},
    {"pmove_JumpVelocityTimeThresholdOffset", "0.6f"},
    {"pmove_ChainJump", "1"},
    {"pmove_ChainJumpVelocity", "110.0f"},
    {"pmove_StepJumpVelocity", "48.0f"},
    {"pmove_JumpTimeDeltaMin", "100.0f"},
    {"pmove_RampJump", "0"},
    {"pmove_RampJumpScale", "1.0f"},
    {"pmove_StepJump", "1"},
    {"pmove_CrouchStepJump", "1"},
    {"pmove_AutoHop", "1"},
    {"pmove_BunnyHop", "1"},
    {"pmove_AirAccel", "1.0f"},
    {"pmove_AirStopAccel", "1.0f"},
    {"pmove_AirControl", "0"},
    {"pmove_StrafeAccel", "1.0f"},
    {"pmove_WalkAccel", "10.0f"},
    {"pmove_WalkFriction", "6.0f"},
    {"pmove_CircleStrafeFriction", "6.0f"},
    {"pmove_CrouchSlideFriction", "0.5"},
    {"pmove_CrouchSlideTime", "2000"},
    {"pmove_AirSteps", "1"},
    {"pmove_AirStepFriction", "0.03f"},
    {"pmove_DoubleJump", "0"},
    {"pmove_CrouchSlide", "0"},
    {"pmove_noPlayerClip", "0"},
    {"pmove_BlinkHoverHeight", "165"},
    {"pmove_BlinkHoverControl", "0.5"},
    {"pmove_BlinkHoverClimb", "220"},
};

static const char* SV_RulesetDefaultValue(const char* name) {
    int i;

    for (i = 0; i < (int)ARRAY_LEN(sv_rulesetDefaults); i++) {
        if (!Q_stricmp(sv_rulesetDefaults[i].name, name)) {
            return sv_rulesetDefaults[i].value;
        }
    }
    return NULL;
}

static void SV_FreeRulesetDef(rulesetDef_t* def) {
    int i;

    if (!def) {
        return;
    }
    for (i = 0; i < def->numCvars; i++) {
        if (def->cvars[i].name) {
            Z_Free(def->cvars[i].name);
        }
        if (def->cvars[i].value) {
            Z_Free(def->cvars[i].value);
        }
    }
    memset(def, 0, sizeof(*def));
}

static void SV_SetRulesetDef(const char* name, const rulesetDefaultCvar_t* cvars, int numCvars) {
    rulesetDef_t* def;
    int i;

    def = NULL;
    for (i = 0; i < sv_numRulesetDefs; i++) {
        if (!Q_stricmp(sv_rulesetDefs[i].name, name)) {
            def = &sv_rulesetDefs[i];
            SV_FreeRulesetDef(def);
            break;
        }
    }
    if (!def) {
        if (sv_numRulesetDefs >= MAX_RULESET_DEFS) {
            return;
        }
        def = &sv_rulesetDefs[sv_numRulesetDefs++];
    }
    memset(def, 0, sizeof(*def));
    Q_strncpyz(def->name, name, sizeof(def->name));
    Q_strlwr(def->name);
    for (i = 0; i < numCvars && def->numCvars < MAX_RULESET_CVARS; i++) {
        if (!cvars[i].name || !cvars[i].value) {
            continue;
        }
        def->cvars[def->numCvars].name = CopyString(cvars[i].name);
        def->cvars[def->numCvars].value = CopyString(cvars[i].value);
        def->numCvars++;
    }
}

static int SV_ParseRulesetCvars(const char* obj, const char* end, rulesetDef_t* def) {
    const char* cvars;
    const char* member;
    char key[128];
    char value[512];

    memset(def, 0, sizeof(*def));
    cvars = JSON_ObjectGetNamedValue(obj, end, "cvars");
    if (!cvars || JSON_ValueGetType(cvars, end) != JSONTYPE_OBJECT) {
        return 0;
    }
    member = JSON_ArrayGetFirstValue(cvars, end);
    while (member) {
        const char* valueStart;
        const char* p = member;
        int klen = 0;
        int i;
        unsigned int type;

        if (*p != '"') {
            break;
        }
        p++;
        while (p < end && *p && *p != '"' && klen < (int)sizeof(key) - 1) {
            key[klen++] = *p++;
        }
        key[klen] = '\0';
        if (p >= end || *p != '"') {
            break;
        }
        p++;
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':')) {
            p++;
        }
        if (p >= end || !*p) {
            break;
        }
        valueStart = p;
        type = JSON_ValueGetType(p, end);
        if (type == JSONTYPE_STRING) {
            JSON_ValueGetString(p, end, value, sizeof(value));
        } else if (type == JSONTYPE_VALUE && (*p == 't' || *p == 'T')) {
            Q_strncpyz(value, "1", sizeof(value));
        } else if (type == JSONTYPE_VALUE && (*p == 'f' || *p == 'F')) {
            Q_strncpyz(value, "0", sizeof(value));
        } else {
            JSON_ValueGetString(p, end, value, sizeof(value));
        }
        if (key[0]) {
            for (i = 0; i < def->numCvars; i++) {
                if (!Q_stricmp(def->cvars[i].name, key)) {
                    break;
                }
            }
            if (i < def->numCvars) {
                Z_Free(def->cvars[i].value);
                def->cvars[i].value = CopyString(value);
            } else if (def->numCvars >= MAX_RULESET_CVARS) {
                Com_Printf("^1rulesets: too many cvars, ignoring '%s'^7\n", key);
            } else {
                def->cvars[def->numCvars].name = CopyString(key);
                def->cvars[def->numCvars].value = CopyString(value);
                def->numCvars++;
            }
        }
        member = JSON_ArrayGetNextValue(valueStart, end);
    }
    return def->numCvars;
}

static void SV_LoadRulesetsFromFile(const char* filename) {
    fileHandle_t f;
    int len;
    char buf[0x8000];
    const char* end;
    const char* rulesets;
    const char* names[2] = {"ql", "qc"};
    int i;

    len = FS_FOpenFileRead(filename, &f, qfalse);
    if (!f) {
        Com_Printf("rulesets: %s not found, using built-in ql/qc defaults\n", filename);
        return;
    }
    if (len <= 0 || len >= (int)sizeof(buf)) {
        Com_Printf("^1rulesets: invalid size for %s (%i), using built-in defaults^7\n", filename, len);
        FS_FCloseFile(f);
        return;
    }
    FS_Read(buf, len, f);
    FS_FCloseFile(f);
    buf[len] = '\0';
    end = buf + len;

    rulesets = JSON_ObjectGetNamedValue(buf, end, "rulesets");
    if (!rulesets || JSON_ValueGetType(rulesets, end) != JSONTYPE_OBJECT) {
        Com_Printf("^1rulesets: %s has no \"rulesets\" object, using built-in defaults^7\n", filename);
        return;
    }

    for (i = 0; i < 2; i++) {
        const char* obj = JSON_ObjectGetNamedValue(rulesets, end, names[i]);
        rulesetDef_t parsed;

        if (!obj || JSON_ValueGetType(obj, end) != JSONTYPE_OBJECT) {
            continue;
        }
        Q_strncpyz(parsed.name, names[i], sizeof(parsed.name));
        if (SV_ParseRulesetCvars(obj, end, &parsed) > 0) {
            rulesetDef_t* dst = NULL;
            int j;

            for (j = 0; j < sv_numRulesetDefs; j++) {
                if (!Q_stricmp(sv_rulesetDefs[j].name, names[i])) {
                    dst = &sv_rulesetDefs[j];
                    SV_FreeRulesetDef(dst);
                    break;
                }
            }
            if (!dst && sv_numRulesetDefs < MAX_RULESET_DEFS) {
                dst = &sv_rulesetDefs[sv_numRulesetDefs++];
            }
            if (dst) {
                memset(dst, 0, sizeof(*dst));
                *dst = parsed;
                Q_strncpyz(dst->name, names[i], sizeof(dst->name));
            } else {
                SV_FreeRulesetDef(&parsed);
            }
        } else {
            SV_FreeRulesetDef(&parsed);
        }
    }
    Com_Printf("loaded rulesets from %s\n", filename);
}

static rulesetDef_t* SV_FindRulesetDef(const char* name) {
    int i;

    if (!name || !name[0]) {
        return NULL;
    }
    for (i = 0; i < sv_numRulesetDefs; i++) {
        if (!Q_stricmp(sv_rulesetDefs[i].name, name)) {
            return &sv_rulesetDefs[i];
        }
    }
    return NULL;
}

static void SV_RestoreRulesetCvars(void) {
    int i;

    for (i = 0; i < sv_rulesetState.numSaved; i++) {
        rulesetSavedCvar_t* entry = &sv_rulesetState.saved[i];

        if (entry->existed) {
            Cvar_Set(entry->name, entry->previous ? entry->previous : "");
        } else {
            const char* def = SV_RulesetDefaultValue(entry->name);

            Cvar_Set(entry->name, def ? def : "");
        }
        if (entry->previous) {
            Z_Free(entry->previous);
            entry->previous = NULL;
        }
    }
    sv_rulesetState.numSaved = 0;
}

void SV_LoadRulesets(void) {
    memset(sv_rulesetDefs, 0, sizeof(sv_rulesetDefs));
    memset(&sv_rulesetState, 0, sizeof(sv_rulesetState));
    sv_numRulesetDefs = 0;

    SV_SetRulesetDef("ql", sv_qlBuiltin, (int)ARRAY_LEN(sv_qlBuiltin));
    SV_SetRulesetDef("qc", sv_qcBuiltin, (int)ARRAY_LEN(sv_qcBuiltin));
    SV_LoadRulesetsFromFile("scripts/rulesets.json");
    Cvar_Get("g_ruleset", "", CVAR_SERVERINFO | CVAR_ROM);
}

qboolean SV_RulesetIsValid(const char* name) {
    return (qboolean)(SV_FindRulesetDef(name) != NULL);
}

void SV_ClearRuleset(void) {
    SV_RestoreRulesetCvars();
    sv_rulesetState.active[0] = '\0';
    if (Cvar_Flags("g_ruleset") != CVAR_NONEXISTENT) {
        Cvar_Set("g_ruleset", "");
    }
}

qboolean SV_ApplyRuleset(const char* name) {
    rulesetDef_t* def;
    int i;

    def = SV_FindRulesetDef(name);
    SV_RestoreRulesetCvars();
    if (!def) {
        sv_rulesetState.active[0] = '\0';
        if (Cvar_Flags("g_ruleset") != CVAR_NONEXISTENT) {
            Cvar_Set("g_ruleset", "");
        }
        return qfalse;
    }

    for (i = 0; i < def->numCvars && sv_rulesetState.numSaved < MAX_RULESET_CVARS; i++) {
        rulesetSavedCvar_t* entry = &sv_rulesetState.saved[sv_rulesetState.numSaved++];

        Q_strncpyz(entry->name, def->cvars[i].name, sizeof(entry->name));
        entry->existed = (qboolean)(Cvar_Flags(entry->name) != CVAR_NONEXISTENT);
        if (entry->existed) {
            entry->previous = CopyString(Cvar_VariableString(entry->name));
        } else {
            const char* defValue = SV_RulesetDefaultValue(entry->name);

            Cvar_Get(entry->name, defValue ? defValue : "", 0);
            entry->previous = NULL;
        }
        Cvar_Set(entry->name, def->cvars[i].value);
    }

    Q_strncpyz(sv_rulesetState.active, def->name, sizeof(sv_rulesetState.active));
    if (Cvar_Flags("g_ruleset") == CVAR_NONEXISTENT) {
        Cvar_Get("g_ruleset", def->name, CVAR_SERVERINFO | CVAR_ROM);
    }
    Cvar_Set("g_ruleset", def->name);
    Com_DPrintf("Applied ruleset %s (%i cvars)\n", def->name, def->numCvars);
    return qtrue;
}

const char* SV_GetRuleset(void) {
    return sv_rulesetState.active;
}
