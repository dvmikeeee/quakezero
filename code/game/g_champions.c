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
#include "g_local.h"

#define CHAMPION_CLONE_CLASS   "magican_clone"
#define CHAMPION_TURRET_CLASS  "Sentry Turret"
#define CHAMPION_TOTEM_CLASS   "nova_totem"
#define CHAMPION_BARRIER_CLASS "champion_barrier"
#define CHAMPION_PLASMA_CTRL   "nova_plasma_controller"
#define CHAMPION_PLASMA_SEG    "nova_plasma_trail"
#define CHAMPION_FIRE_CTRL     "nova_firetrail_controller"
#define CHAMPION_FIRE_SEG      "nova_firetrail"
#define CHAMPION_ACID_CLASS    "nova_acid"

static void G_ChampionPlasmaThink(gentity_t* ent);
static void G_ChampionPlasmaSegmentThink(gentity_t* ent);
static void G_ChampionFireTrailThink(gentity_t* ent);
static void G_ChampionFireSegmentThink(gentity_t* ent);
static void G_ChampionSentryThink(gentity_t* ent);
static void G_ChampionTotemThink(gentity_t* ent);
static void G_ChampionAcidPoolThink(gentity_t* ent);
static void G_ChampionCloneThink(gentity_t* ent);
static void G_ChampionCloneDestroy(int clientNum, qboolean reveal, gentity_t* enemy);
static void G_ChampionBarrierThink(gentity_t* ent);
static void G_ChampionDeployableDie(gentity_t* self, gentity_t* inflictor, gentity_t* attacker, int damage, int mod);
static void G_ChampionDroneEnd(gentity_t* owner, qboolean destroyDrone);
static gentity_t* G_ChampionFindOwnedDrone(gentity_t* owner);
static qboolean G_ChampionClassIsDrone(gentity_t* ent);
static void G_ChampionDroneCmdAngles(gclient_t* client, const usercmd_t* cmd, vec3_t outAngles);
static void G_ChampionDroneUpdateState(gentity_t* drone, vec3_t origin, vec3_t angles);

static qboolean G_ChampionClassPrefix(const char* cls, const char* prefix) {
    if (!cls || !prefix) {
        return qfalse;
    }
    return (qboolean)(Q_stricmpn(cls, prefix, (int)strlen(prefix)) == 0);
}

static int G_ChampionLight(int r, int g, int b, int intensity) {
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g < 0) g = 0;
    if (g > 255) g = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    if (intensity < 0) intensity = 0;
    if (intensity > 255) intensity = 255;
    return r | (g << 8) | (b << 16) | (intensity << 24);
}

static void G_ChampionSetAngles(gentity_t* ent, float pitch, float yaw, float roll) {
    if (!ent) {
        return;
    }
    ent->s.angles[PITCH] = pitch;
    ent->s.angles[YAW] = yaw;
    ent->s.angles[ROLL] = roll;
    ent->s.apos.trType = TR_STATIONARY;
    ent->s.apos.trTime = level.time;
    VectorCopy(ent->s.angles, ent->s.apos.trBase);
    VectorClear(ent->s.apos.trDelta);
    VectorCopy(ent->s.angles, ent->r.currentAngles);
}

static void G_ChampionSetOrigin(gentity_t* ent, vec3_t origin) {
    G_SetOrigin(ent, origin);
    VectorCopy(origin, ent->s.origin);
    VectorCopy(origin, ent->r.currentOrigin);
}

static void G_ChampionMessage(gentity_t* ent, const char* text) {
    if (!ent || !ent->client) {
        return;
    }
    trap_SendServerCommand(ent->s.number, va("print \"%s\n\"", text));
}

const championDef_t* G_ClientChampion(gclient_t* client) {
    if (!g_champions.integer || !client) {
        return BG_Champion(CHAMPION_NONE);
    }
    return BG_Champion(client->champion);
}

void G_ChampionFiringSound(gentity_t* ent, const char* sound) {
    gentity_t* te;

    if (!ent || !sound) {
        return;
    }
    te = G_TempEntity(ent->r.currentOrigin, EV_GENERAL_SOUND);
    te->r.svFlags |= SVF_BROADCAST;
    te->s.eventParm = G_SoundIndex((char*)sound);
}

void G_ChampionSoundAt(vec3_t origin, const char* sound) {
    gentity_t* te;

    if (!sound) {
        return;
    }
    te = G_TempEntity(origin, EV_GENERAL_SOUND);
    te->r.svFlags |= SVF_BROADCAST;
    te->s.eventParm = G_SoundIndex((char*)sound);
}

static void G_ChampionImpactFx(vec3_t origin, int weapon) {
    gentity_t* te;
    vec3_t dir;

    VectorSet(dir, 0.0f, 0.0f, 1.0f);
    te = G_TempEntity(origin, EV_MISSILE_MISS);
    te->s.weapon = weapon;
    te->s.eventParm = DirToByte(dir);
}

qboolean G_ChampionImmuneToDamage(gclient_t* client, gentity_t* inflictor, int mod) {
    int champ;

    if (!client || !g_champions.integer) {
        return qfalse;
    }
    champ = client->champion;
    if (champ == CHAMPION_DEATHKNIGHT) {
        if (mod == MOD_LAVA) {
            return qtrue;
        }
        if (inflictor && G_ChampionClassPrefix(inflictor->classname, "nova_fire")) {
            return qtrue;
        }
    }
    if (champ == CHAMPION_KHAN && mod == MOD_LAVA) {
        return qtrue;
    }
    if (champ == CHAMPION_SORLAG || champ == CHAMPION_KLESK || champ == CHAMPION_TOXIN) {
        if (inflictor && G_ChampionClassPrefix(inflictor->classname, CHAMPION_ACID_CLASS)) {
            return qtrue;
        }
    }
    return qfalse;
}

void G_ChampionApplyBurn(gentity_t* attacker, gentity_t* victim, int burnType, int duration) {
    gclient_t* vclient;

    if (!g_champions.integer || !victim || !victim->inuse || !victim->client || victim->health <= 0) {
        return;
    }
    vclient = victim->client;
    if (burnType == 1) {
        if (vclient->champion == CHAMPION_DEATHKNIGHT || vclient->champion == CHAMPION_KHAN) {
            return;
        }
    } else if (burnType == 2) {
        if (vclient->champion == CHAMPION_SORLAG || vclient->champion == CHAMPION_KLESK ||
            vclient->champion == CHAMPION_TOXIN) {
            return;
        }
    } else {
        return;
    }
    if (victim->client->ps.pm_type == PM_DEAD || victim->client->ps.pm_type == PM_SPECTATOR) {
        return;
    }
    if (victim->client->burnUntil < level.time + duration) {
        victim->client->burnUntil = level.time + duration;
    }
    if (victim->client->burnNext < level.time + 100) {
        victim->client->burnNext = level.time + 500;
    }
    victim->client->burnType = burnType;
    victim->client->burnAttacker = (attacker && attacker->client) ? attacker->s.number : -1;
}

static int G_ChampionActiveChargeCount(gclient_t* client) {
    if (!client || client->abilityMaxCharges <= 0) {
        return 0;
    }
    return client->abilityCharges;
}

static qboolean G_ChampionAbilityActive(gclient_t* client) {
    if (!client) {
        return qfalse;
    }
    if (client->ghostUntil > level.time || client->blinkUntil > level.time ||
        client->barrierUntil > level.time || client->rushUntil > level.time ||
        client->berserkUntil > level.time || client->sightUntil > level.time ||
        client->dualUntil > level.time) {
        return qtrue;
    }
    if (client->plasmaTrail > 0 && client->plasmaTrail < level.num_entities &&
        g_entities[client->plasmaTrail].inuse) {
        return qtrue;
    }
    if (client->cloneEnt > 0 && client->cloneEnt < level.num_entities &&
        g_entities[client->cloneEnt].inuse) {
        return qtrue;
    }
    if (client->droneEnt > 0 && client->droneEnt < level.num_entities) {
        gentity_t* drone = &g_entities[client->droneEnt];
        if (drone->inuse && G_ChampionClassIsDrone(drone)) {
            return qtrue;
        }
    }
    if ((client->ps.pm_flags & PMF_GRAPPLE_PULL) && client->hook) {
        return qtrue;
    }
    return qfalse;
}

void G_ChampionRefreshStats(gentity_t* ent) {
    gclient_t* client;
    int remaining = 0;
    int state;

    if (!ent || !ent->client) {
        return;
    }
    client = ent->client;
    if (client->abilityMaxCharges > 0 && client->abilityCharges < client->abilityMaxCharges &&
        client->abilityNextCharge > 0) {
        remaining = client->abilityNextCharge - level.time;
        if (remaining < 0) {
            remaining = 0;
        }
    }
    remaining = (remaining + 999) / 100;
    if (remaining > 63) {
        remaining = 63;
    }
    state = client->abilityCharges & 0x0F;
    if (G_ChampionAbilityActive(client)) {
        state |= 0x10;
    }
    if (client->dronePiloting) {
        state |= CHAMPION_DRONE_STAT_BIT;
    }
    if (G_ChampionActiveChargeCount(client) > 15) {
        state = (state & 0xF0) | 15;
    }
    client->ps.stats[STAT_ABILITY_COOLDOWN] = remaining | (state << 6);
}

static void G_ChampionUpdateStateFlags(gclient_t* client) {
    if (!client) {
        return;
    }
    if (client->dualUntil > level.time) {
        client->ps.eFlags |= EF_CHAMPION_DUAL;
    } else {
        client->ps.eFlags &= ~EF_CHAMPION_DUAL;
    }
    if (client->blinkUntil > level.time) {
        client->ps.eFlags |= EF_CHAMPION_INVIS70;
    } else {
        client->ps.eFlags &= ~EF_CHAMPION_INVIS70;
    }
}

static void G_ChampionSyncMaxHealth(gclient_t* client) {
    int base;
    int maxHealth;

    if (!client || !g_champions.integer) {
        return;
    }
    base = BG_ChampionStartHealth(client->champion);
    if (g_gametype.integer == GT_WIPEOUT) {
        base = 200;
    }
    maxHealth = base + client->maxHealthBonus;
    if (maxHealth < 100) {
        maxHealth = 100;
    }
    client->pers.maxHealth = maxHealth;
    client->ps.stats[STAT_MAX_HEALTH] = maxHealth;
}

static int G_ChampionCooldownInterval(gclient_t* client) {
    const championDef_t* champ;
    int cd;

    champ = G_ClientChampion(client);
    cd = champ->abilityCooldown;
    if (client && client->champion == CHAMPION_VEGA && cd > 0) {
        cd = (cd * 3) / 4;
    }
    return cd;
}

static void G_ChampionInitAbility(gclient_t* client) {
    if (!client) {
        return;
    }
    client->abilityMaxCharges = BG_ChampionAbilityCharges(client->champion);
    client->abilityCharges = client->abilityMaxCharges;
    client->abilityNextCharge = 0;
    client->abilityReadyTime = 0;
}

void G_ChampionReduceCooldown(gentity_t* ent, int msec) {
    gclient_t* client;

    if (!ent || !ent->client || msec <= 0) {
        return;
    }
    client = ent->client;
    if (client->abilityMaxCharges <= 0 || client->abilityCharges >= client->abilityMaxCharges) {
        return;
    }
    if (client->abilityNextCharge <= 0) {
        return;
    }
    client->abilityNextCharge -= msec;
    if (client->abilityNextCharge < level.time) {
        client->abilityNextCharge = level.time;
    }
    client->abilityReadyTime = client->abilityNextCharge;
    G_ChampionRefreshStats(ent);
}

static void G_ChampionConsumeCharge(gentity_t* ent) {
    gclient_t* client;
    int cd;

    if (!ent || !ent->client) {
        return;
    }
    client = ent->client;
    cd = G_ChampionCooldownInterval(client);
    if (client->abilityCharges > 0) {
        client->abilityCharges--;
    }
    if (client->abilityCharges < client->abilityMaxCharges &&
        client->abilityNextCharge <= level.time) {
        client->abilityNextCharge = level.time + (cd > 0 ? cd : 45000);
    }
    if (client->abilityNextCharge > 0) {
        client->abilityReadyTime = client->abilityNextCharge;
    }
    G_ChampionRefreshStats(ent);
}

/* ------------------------------------------------------------------------- */

static void G_ChampionAreaDamageEx(gentity_t* owner, gentity_t* inflictor, vec3_t origin,
                                   float radius, int damage, int mod, qboolean knockback) {
    int i;

    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];
        vec3_t delta, dir;

        if (!other->inuse || !other->client || other == owner || other->health <= 0) {
            continue;
        }
        if (other->client->pers.connected != CON_CONNECTED) {
            continue;
        }
        if (other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM && owner && owner->client &&
            other->client->sess.sessionTeam == owner->client->sess.sessionTeam) {
            continue;
        }
        VectorSubtract(other->client->ps.origin, origin, delta);
        if (VectorLength(delta) <= radius) {
            if (knockback) {
                VectorCopy(delta, dir);
                VectorNormalize(dir);
                dir[2] = 0.15f;
                G_Damage(other, inflictor ? inflictor : owner, owner, dir, origin, damage, 0, mod);
            } else {
                G_Damage(other, inflictor ? inflictor : owner, owner, NULL, origin, damage, 0, mod);
            }
        }
    }
}

static void G_ChampionAreaDamage(gentity_t* owner, vec3_t origin, float radius, int damage, int mod) {
    G_ChampionAreaDamageEx(owner, owner, origin, radius, damage, mod, qfalse);
}

static void G_ChampionStim(gentity_t* ent) {
    int maxHealth = ent->client->ps.stats[STAT_MAX_HEALTH];

    if (ent->health < maxHealth) {
        ent->health += 40;
        if (ent->health > maxHealth) {
            ent->health = maxHealth;
        }
        ent->client->ps.stats[STAT_HEALTH] = ent->health;
        ent->s.health = ent->health;
    }
    ent->client->abilityBoostUntil = level.time + 4000;
    G_ChampionMessage(ent, "^2Stim: ^7health restored, +25% speed for 4 seconds.");
}

static void G_ChampionFortify(gentity_t* ent) {
    int cap = BG_ChampionMaxArmor(ent->client->champion);
    int armor = ent->client->ps.stats[STAT_ARMOR] + 50;

    if (armor > cap) {
        armor = cap;
    }
    ent->client->ps.stats[STAT_ARMOR] = armor;
    ent->s.armor = armor;
    G_ChampionMessage(ent, "^2Fortify: ^7+50 armor.");
}

static gentity_t* G_ChampionAimPoint(gentity_t* ent, float range, vec3_t out) {
    vec3_t start, end, forward;
    trace_t tr;

    VectorCopy(ent->client->ps.origin, start);
    start[2] += ent->client->ps.viewheight;
    AngleVectors(ent->client->ps.viewangles, forward, NULL, NULL);
    VectorMA(start, range, forward, end);
    trap_Trace(&tr, start, NULL, NULL, end, ent->s.number, MASK_SHOT);
    VectorCopy(tr.endpos, out);
    return tr.fraction < 1.0f ? &g_entities[tr.entityNum] : NULL;
}

/* ------------------------------------------------------------------------- */
/* Slash: Plasma Trail                                                        */

static void G_ChampionPlasmaClear(gentity_t* owner) {
    int i;

    if (!owner) {
        return;
    }
    for (i = MAX_CLIENTS; i < level.num_entities; i++) {
        gentity_t* e = &g_entities[i];
        if (!e->inuse || e->parent != owner) {
            continue;
        }
        if (e->classname &&
            (!Q_stricmp(e->classname, CHAMPION_PLASMA_SEG) ||
             !Q_stricmp(e->classname, CHAMPION_PLASMA_CTRL))) {
            G_FreeEntity(e);
        }
    }
    if (owner->client) {
        owner->client->plasmaTrail = 0;
    }
}

static gentity_t* G_ChampionPlasmaSegment(gentity_t* owner, vec3_t origin) {
    gentity_t* seg;

    seg = G_Spawn();
    seg->classname = CHAMPION_PLASMA_SEG;
    seg->parent = owner;
    seg->r.ownerNum = owner->s.number;
    seg->s.eType = ET_GENERAL;
    seg->s.modelindex = G_ModelIndex("models/powerups/orb/b_orb.md3");
    seg->s.constantLight = G_ChampionLight(70, 160, 255, 34);
    seg->s.apos.trType = TR_STATIONARY;
    seg->r.svFlags = SVF_BROADCAST;
    seg->r.contents = 0;
    seg->takedamage = qfalse;
    seg->timestamp = level.time + 4200;
    seg->count = level.time + 220;
    seg->think = G_ChampionPlasmaSegmentThink;
    seg->nextthink = level.time + 100;
    G_ChampionSetOrigin(seg, origin);
    G_ChampionSetAngles(seg, 0.0f, (float)((level.time / 3) % 360), 0.0f);
    trap_LinkEntity(seg);
    return seg;
}

static void G_ChampionPlasmaSegmentThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;

    if (!owner || !owner->client || owner->health <= 0 || level.time > ent->timestamp) {
        G_FreeEntity(ent);
        return;
    }
    if (level.time >= ent->count) {
        ent->count = level.time + 420;
        G_ChampionAreaDamageEx(owner, ent, ent->s.origin, 78.0f, 10, MOD_PLASMA_SPLASH, qfalse);
    }
    ent->s.angles[YAW] += 12.0f;
    G_ChampionSetAngles(ent, 0.0f, ent->s.angles[YAW], 0.0f);
    ent->nextthink = level.time + 100;
}

static void G_ChampionPlasmaThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;
    vec3_t origin, delta;

    if (!owner || !owner->client || owner->health <= 0 || level.time > ent->timestamp) {
        if (owner && owner->client) {
            G_ChampionMessage(owner, "^3Plasma Trail: ^7ended.");
        }
        G_ChampionPlasmaClear(owner);
        return;
    }
    VectorCopy(owner->client->ps.origin, origin);
    G_ChampionSetOrigin(ent, origin);
    VectorSubtract(origin, ent->pos2, delta);
    if (VectorLength(delta) >= 38.0f || level.time - ent->count >= 170) {
        G_ChampionPlasmaSegment(owner, origin);
        VectorCopy(origin, ent->pos2);
        ent->count = level.time;
    }
    ent->nextthink = level.time + 60;
}

static qboolean G_ChampionPlasmaStart(gentity_t* ent) {
    gentity_t* ctrl;
    vec3_t origin;

    VectorCopy(ent->client->ps.origin, origin);
    ctrl = G_Spawn();
    ctrl->classname = CHAMPION_PLASMA_CTRL;
    ctrl->parent = ent;
    ctrl->r.ownerNum = ent->s.number;
    ctrl->s.eType = ET_GENERAL;
    ctrl->s.modelindex = 0;
    ctrl->r.svFlags = SVF_NOCLIENT;
    ctrl->r.contents = 0;
    ctrl->takedamage = qfalse;
    ctrl->timestamp = level.time + 5200;
    ctrl->count = level.time;
    ctrl->think = G_ChampionPlasmaThink;
    ctrl->nextthink = level.time + 60;
    VectorCopy(origin, ctrl->pos2);
    G_ChampionSetOrigin(ctrl, origin);
    trap_LinkEntity(ctrl);
    ent->client->plasmaTrail = ctrl->s.number;
    G_ChampionPlasmaSegment(ent, origin);
    G_ChampionSoundAt(origin, "sound/weapons/plasma/lasfly.ogg");
    G_ChampionMessage(ent, "^2Plasma Trail: ^7active. Reactivate to detonate.");
    return qtrue;
}

static qboolean G_ChampionPlasmaDetonate(gentity_t* ent) {
    gentity_t* ctrl = NULL;
    int i;
    int segCount = 0;
    vec3_t fxOrigin;

    if (ent->client->plasmaTrail > 0 && ent->client->plasmaTrail < level.num_entities) {
        ctrl = &g_entities[ent->client->plasmaTrail];
        if (!ctrl->inuse || !ctrl->classname || Q_stricmp(ctrl->classname, CHAMPION_PLASMA_CTRL)) {
            ctrl = NULL;
        }
    }
    VectorCopy(ent->client->ps.origin, fxOrigin);
    for (i = MAX_CLIENTS; i < level.num_entities; i++) {
        gentity_t* seg = &g_entities[i];
        if (!seg->inuse || seg->parent != ent || !seg->classname ||
            Q_stricmp(seg->classname, CHAMPION_PLASMA_SEG)) {
            continue;
        }
        VectorCopy(seg->s.origin, fxOrigin);
        segCount++;
    }
    (void)ctrl;

    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];
        int j;
        qboolean hit = qfalse;
        vec3_t hitOrigin, delta, dir;

        if (!other->inuse || !other->client || other == ent || other->health <= 0) {
            continue;
        }
        if (other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM && other->client->sess.sessionTeam == ent->client->sess.sessionTeam) {
            continue;
        }
        for (j = MAX_CLIENTS; j < level.num_entities; j++) {
            gentity_t* seg = &g_entities[j];
            if (!seg->inuse || seg->parent != ent || !seg->classname ||
                Q_stricmp(seg->classname, CHAMPION_PLASMA_SEG)) {
                continue;
            }
            VectorSubtract(other->client->ps.origin, seg->s.origin, delta);
            if (VectorLength(delta) <= 150.0f) {
                hit = qtrue;
                VectorCopy(seg->s.origin, hitOrigin);
                break;
            }
        }
        if (!hit) {
            continue;
        }
        VectorSubtract(other->client->ps.origin, hitOrigin, dir);
        VectorNormalize(dir);
        G_Damage(other, ent, ent, dir, hitOrigin, 25, 0, MOD_PLASMA_SPLASH);
    }

    for (i = MAX_CLIENTS; i < level.num_entities; i++) {
        gentity_t* seg = &g_entities[i];
        if (!seg->inuse || seg->parent != ent || !seg->classname ||
            Q_stricmp(seg->classname, CHAMPION_PLASMA_SEG)) {
            continue;
        }
        G_ChampionImpactFx(seg->s.origin, WP_PLASMAGUN);
    }
    if (segCount == 0) {
        G_ChampionImpactFx(fxOrigin, WP_PLASMAGUN);
    }
    G_ChampionSoundAt(fxOrigin, "sound/weapons/plasma/plasmx1a.ogg");
    G_ChampionPlasmaClear(ent);
    G_ChampionMessage(ent, "^2Plasma Trail: ^7detonated for 25.");
    return qtrue;
}

/* ------------------------------------------------------------------------- */
/* Deployables: totem, sentry turret, Peeker drone                            */

static void G_ChampionDeployableDie(gentity_t* self, gentity_t* inflictor, gentity_t* attacker, int damage, int mod) {
    if (self && self->inuse) {
        G_FreeEntity(self);
    }
}

static void G_ChampionTotemThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;
    int i;

    if (!owner || !owner->inuse || !owner->client || level.time > ent->timestamp) {
        if (owner && owner->client && owner->client->totemEnt == ent->s.number) {
            owner->client->totemEnt = 0;
        }
        G_FreeEntity(ent);
        return;
    }
    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];
        vec3_t delta;

        if (!other->inuse || !other->client || other->health <= 0) {
            continue;
        }
        if (other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        VectorSubtract(other->client->ps.origin, ent->s.origin, delta);
        if (VectorLength(delta) > 180.0f) {
            continue;
        }
        if (other == owner || (g_gametype.integer >= GT_TEAM &&
                               other->client->sess.sessionTeam == owner->client->sess.sessionTeam)) {
            if (other->health < other->client->ps.stats[STAT_MAX_HEALTH]) {
                other->health += 5;
                if (other->health > other->client->ps.stats[STAT_MAX_HEALTH]) {
                    other->health = other->client->ps.stats[STAT_MAX_HEALTH];
                }
                other->client->ps.stats[STAT_HEALTH] = other->health;
                other->s.health = other->health;
            }
        } else {
            G_Damage(other, ent, owner, NULL, ent->s.origin, 5, 0, MOD_PLASMA_SPLASH);
        }
        if (!ent->inuse) {
            return;
        }
    }
    ent->s.angles[YAW] = (float)((level.time / 12) % 360);
    G_ChampionSetAngles(ent, 0.0f, ent->s.angles[YAW], 0.0f);
    ent->nextthink = level.time + 500;
}

static qboolean G_ChampionTotem(gentity_t* ent) {
    gentity_t* totem;
    vec3_t origin;

    G_ChampionAimPoint(ent, 320.0f, origin);
    origin[2] += 12.0f;
    totem = G_Spawn();
    totem->classname = CHAMPION_TOTEM_CLASS;
    totem->parent = ent;
    totem->r.ownerNum = ent->s.number;
    totem->s.eType = ET_GENERAL;
    totem->s.modelindex = G_ModelIndex("models/powerups/holdable/teleporter.md3");
    totem->s.constantLight = G_ChampionLight(60, 230, 120, 34);
    totem->s.apos.trType = TR_STATIONARY;
    totem->r.svFlags = SVF_BROADCAST;
    totem->health = 50;
    totem->s.health = 50;
    totem->takedamage = qtrue;
    totem->die = G_ChampionDeployableDie;
    totem->timestamp = level.time + 15000;
    totem->think = G_ChampionTotemThink;
    totem->nextthink = level.time + 500;
    totem->r.contents = CONTENTS_BODY;
    totem->clipmask = 0;
    totem->r.mins[0] = -14; totem->r.mins[1] = -14; totem->r.mins[2] = 0;
    totem->r.maxs[0] = 14; totem->r.maxs[1] = 14; totem->r.maxs[2] = 32;
    G_ChampionSetOrigin(totem, origin);
    G_ChampionSetAngles(totem, 0.0f, 0.0f, 0.0f);
    trap_LinkEntity(totem);
    ent->client->totemEnt = totem->s.number;
    G_ChampionSoundAt(origin, "sound/items/protect.wav");
    G_ChampionMessage(ent, "^2Unholy Totem: ^7deployed for 15s.");
    return qtrue;
}

static qboolean G_ChampionSentryFindTarget(gentity_t* ent, gentity_t* owner, gentity_t** out, float* outDist) {
    int i;
    gentity_t* best = NULL;
    float bestDist = 999999.0f;
    qboolean isDrone = (qboolean)(ent->classname && !Q_stricmp(ent->classname, CHAMPION_DRONE_CLASS));

    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];
        vec3_t delta, eye, target;
        trace_t tr;
        float dist;

        if (!other->inuse || !other->client || other == owner || other->health <= 0 ||
            other->client->pers.connected != CON_CONNECTED) {
            continue;
        }
        if (other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR ||
            other->client->sess.sessionTeam == TEAM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM && owner && owner->client &&
            other->client->sess.sessionTeam == owner->client->sess.sessionTeam) {
            continue;
        }
        VectorSubtract(other->client->ps.origin, ent->s.origin, delta);
        dist = VectorLength(delta);
        if (isDrone && dist > 1400.0f) {
            continue;
        }
        if (dist >= bestDist) {
            continue;
        }
        /* Autonomous line-of-sight test from the deployable itself. MASK_SOLID
           ignores players so only walls/obstacles block the shot; the turret is
           independent of the owner's position, view direction and range. */
        VectorCopy(ent->s.origin, eye);
        eye[2] += 20.0f;
        VectorCopy(other->client->ps.origin, target);
        target[2] += 24.0f;
        trap_Trace(&tr, eye, NULL, NULL, target, ent->s.number, MASK_SOLID);
        if (tr.fraction < 0.999f || tr.startsolid) {
            continue;
        }
        bestDist = dist;
        best = other;
    }
    if (out) {
        *out = best;
    }
    if (outDist) {
        *outDist = bestDist;
    }
    return (qboolean)(best != NULL);
}

static void G_ChampionSentryThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;
    gentity_t* best = NULL;
    qboolean isDrone;
    vec3_t origin;

    if (!ent->inuse) {
        return;
    }
    isDrone = (qboolean)(ent->classname && !Q_stricmp(ent->classname, CHAMPION_DRONE_CLASS));
    if (!owner || !owner->inuse || !owner->client || ent->health <= 0) {
        if (owner && owner->inuse && owner->client) {
            if (isDrone) {
                G_ChampionDroneEnd(owner, qtrue);
                return;
            }
            if (owner->client->sentryEnt == ent->s.number) {
                owner->client->sentryEnt = 0;
            }
        }
        if (ent->inuse) {
            G_FreeEntity(ent);
        }
        return;
    }
    if (ent->timestamp > 0 && level.time > ent->timestamp) {
        if (isDrone) {
            G_ChampionMessage(owner, "^3Peeker: ^7drone expired. Control returned.");
            G_ChampionDroneEnd(owner, qtrue);
            return;
        }
        if (owner->client->sentryEnt == ent->s.number) {
            owner->client->sentryEnt = 0;
        }
        G_FreeEntity(ent);
        return;
    }
    if (isDrone && owner->client->dronePiloting && owner->client->droneEnt == ent->s.number) {
        /* Server-authoritative piloting is driven by the owner's usercmds in
           G_ChampionDroneClientThink(); the entity think only validates state
           and enforces the 15 s lifetime. */
        ent->nextthink = level.time + 100;
        return;
    }

    if (isDrone) {
        vec3_t forward;
        AngleVectors(owner->client->ps.viewangles, forward, NULL, NULL);
        forward[2] = 0.0f;
        VectorNormalize(forward);
        VectorCopy(owner->client->ps.origin, origin);
        origin[2] += 42.0f;
        VectorMA(origin, 62.0f, forward, origin);
        VectorCopy(origin, ent->s.origin);
        VectorCopy(origin, ent->r.currentOrigin);
        G_ChampionSetOrigin(ent, origin);
        G_ChampionSetAngles(ent, 0.0f, owner->client->ps.viewangles[YAW], 0.0f);
        trap_LinkEntity(ent);
    }

    if (G_ChampionSentryFindTarget(ent, owner, &best, NULL)) {
        vec3_t dir, targetPoint;
        VectorSubtract(best->client->ps.origin, ent->s.origin, dir);
        VectorNormalize(dir);
        VectorCopy(best->client->ps.origin, targetPoint);
        targetPoint[2] += 26.0f;
        ent->count++;
        if (isDrone && !(ent->count % 3)) {
            gentity_t* bolt = fire_rocket(owner, ent->s.origin, dir);
            if (bolt) {
                bolt->classname = "nova_drone_rocket";
                bolt->damage = 18;
                bolt->splashDamage = 18;
                bolt->splashRadius = 100;
                bolt->parent = owner;
            }
        } else {
            gentity_t* attacker = owner && owner->client && owner->client->pers.connected == CON_CONNECTED
                                      ? owner : NULL;
            G_Damage(best, ent, attacker, dir, ent->s.origin, ent->damage, 0, MOD_MACHINEGUN);
        }
        vectoangles(dir, ent->s.angles);
        G_ChampionSetAngles(ent, ent->s.angles[PITCH], ent->s.angles[YAW], 0.0f);
        if (isDrone) {
            G_ChampionFiringSound(ent, "sound/weapons/plasma/lasfly.ogg");
        } else {
            G_ChampionFiringSound(ent, "sound/weapons/machinegun/machgf1b.ogg");
            G_ChampionImpactFx(targetPoint, WP_MACHINEGUN);
        }
        ent->nextthink = level.time + (isDrone ? 180 : 140);
    } else {
        ent->nextthink = level.time + 250;
    }
}

static qboolean G_ChampionSentry(gentity_t* ent, int health, int damage, int duration, const char* name) {
    gentity_t* sentry;
    vec3_t origin, forward;
    qboolean isDrone = (qboolean)(!Q_stricmp(name, CHAMPION_DRONE_CLASS));
    int i;

    /* only one owned sentry/drone of a given type at a time */
    for (i = MAX_CLIENTS; i < level.num_entities; i++) {
        gentity_t* old = &g_entities[i];
        if (!old->inuse || old->parent != ent || !old->classname || Q_stricmp(old->classname, name)) {
            continue;
        }
        if (ent->client && ent->client->sentryEnt == old->s.number) {
            ent->client->sentryEnt = 0;
        }
        G_FreeEntity(old);
    }

    G_ChampionAimPoint(ent, 320.0f, origin);
    origin[2] += 14.0f;

    sentry = G_Spawn();
    sentry->classname = (char*)name;
    sentry->parent = ent;
    sentry->r.ownerNum = ent->s.number;
    sentry->s.eType = ET_GENERAL;
    if (isDrone) {
        sentry->s.modelindex = G_ModelIndex("models/powerups/orb/r_orb.md3");
        sentry->s.constantLight = G_ChampionLight(255, 90, 50, 36);
    } else {
        sentry->s.modelindex = G_ModelIndex("models/weapons2/machinegun/machinegun.md3");
        sentry->s.constantLight = G_ChampionLight(255, 190, 80, 34);
    }
    sentry->s.apos.trType = TR_STATIONARY;
    sentry->r.svFlags = SVF_BROADCAST;
    sentry->health = health;
    sentry->s.health = health;
    sentry->takedamage = qtrue;
    sentry->die = G_ChampionDeployableDie;
    sentry->damage = damage;
    sentry->timestamp = duration > 99 ? level.time + duration : 0;
    sentry->think = G_ChampionSentryThink;
    sentry->nextthink = level.time + 300;
    sentry->r.contents = CONTENTS_BODY;
    sentry->clipmask = 0;
    sentry->r.mins[0] = -14; sentry->r.mins[1] = -14; sentry->r.mins[2] = 0;
    sentry->r.maxs[0] = 14; sentry->r.maxs[1] = 14; sentry->r.maxs[2] = 26;
    AngleVectors(ent->client->ps.viewangles, forward, NULL, NULL);
    forward[2] = 0.0f;
    VectorNormalize(forward);
    if (isDrone) {
        VectorCopy(ent->client->ps.origin, origin);
        origin[2] += 42.0f;
        VectorMA(origin, 62.0f, forward, origin);
    }
    G_ChampionSetOrigin(sentry, origin);
    G_ChampionSetAngles(sentry, 0.0f, ent->client->ps.viewangles[YAW], 0.0f);
    trap_LinkEntity(sentry);
    ent->client->sentryEnt = sentry->s.number;
    G_ChampionSoundAt(origin, "sound/world/teleout.ogg");
    G_ChampionMessage(ent, isDrone ? "^2Peeker: ^7drone deployed." : "^2Sentry Turret: ^7deployed (125 HP, active until destroyed).");
    return qtrue;
}

/* ------------------------------------------------------------------------- */
/* Strogg & Peeker manual drone control                                       */

#define CHAMPION_DRONE_SPEED 520.0f
#define CHAMPION_DRONE_ACCEL 10.0f
#define CHAMPION_DRONE_FIRE_INTERVAL 180
#define CHAMPION_DRONE_DAMAGE 6
#define CHAMPION_DRONE_ROCKET_EVERY 3
#define CHAMPION_DRONE_DURATION 15000
#define CHAMPION_DRONE_EXPLODE_RADIUS 160.0f
#define CHAMPION_DRONE_EXPLODE_DAMAGE 75

static qboolean G_ChampionClassIsDrone(gentity_t* ent) {
    return (qboolean)(ent && ent->classname && !Q_stricmp(ent->classname, CHAMPION_DRONE_CLASS));
}

static gentity_t* G_ChampionFindOwnedDrone(gentity_t* owner) {
    int i;
    int num;

    if (!owner) {
        return NULL;
    }
    if (owner->client) {
        num = owner->client->droneEnt;
        if (num > 0 && num < level.num_entities) {
            gentity_t* e = &g_entities[num];
            if (e->inuse && e->parent == owner && G_ChampionClassIsDrone(e)) {
                return e;
            }
        }
    }
    for (i = MAX_CLIENTS; i < level.num_entities; i++) {
        gentity_t* e = &g_entities[i];
        if (e->inuse && e->parent == owner && G_ChampionClassIsDrone(e)) {
            return e;
        }
    }
    return NULL;
}

static void G_ChampionDroneCmdAngles(gclient_t* client, const usercmd_t* cmd, vec3_t outAngles) {
    short temp;
    int i;

    if (outAngles) {
        VectorClear(outAngles);
    }
    if (!client || !cmd || !outAngles) {
        return;
    }
    for (i = 0; i < 3; i++) {
        temp = (short)(cmd->angles[i] + client->ps.delta_angles[i]);
        if (i == PITCH) {
            if (temp > 16000) {
                temp = 16000;
            } else if (temp < -16000) {
                temp = -16000;
            }
        }
        outAngles[i] = (float)SHORT2ANGLE(temp);
    }
    outAngles[ROLL] = 0.0f;
}

static void G_ChampionDroneUpdateState(gentity_t* drone, vec3_t origin, vec3_t angles) {
    if (!drone || !drone->inuse) {
        return;
    }
    VectorCopy(origin, drone->s.origin);
    VectorCopy(origin, drone->s.pos.trBase);
    drone->s.pos.trType = TR_INTERPOLATE;
    drone->s.pos.trTime = level.time;
    VectorClear(drone->s.pos.trDelta);
    VectorCopy(origin, drone->r.currentOrigin);

    VectorCopy(angles, drone->s.angles);
    VectorCopy(angles, drone->s.apos.trBase);
    drone->s.apos.trType = TR_INTERPOLATE;
    drone->s.apos.trTime = level.time;
    VectorClear(drone->s.apos.trDelta);
    VectorCopy(angles, drone->r.currentAngles);
    trap_LinkEntity(drone);
}

qboolean G_ChampionDronePiloting(gentity_t* ent) {
    gentity_t* drone;

    if (!ent || !ent->client || !g_champions.integer) {
        return qfalse;
    }
    if (!ent->client->dronePiloting) {
        return qfalse;
    }
    if (ent->health <= 0 || ent->client->ps.pm_type == PM_DEAD ||
        ent->client->ps.pm_type == PM_SPECTATOR ||
        ent->client->ps.pm_type == PM_INTERMISSION) {
        return qfalse;
    }
    drone = G_ChampionFindOwnedDrone(ent);
    if (!drone || ent->client->droneEnt != drone->s.number) {
        return qfalse;
    }
    return qtrue;
}

void G_ChampionDroneLockOwner(gentity_t* ent) {
    gclient_t* client;

    if (!ent || !ent->client) {
        return;
    }
    client = ent->client;
    if (!client->dronePiloting) {
        return;
    }
    VectorCopy(client->droneAnchor, client->ps.origin);
    VectorCopy(client->droneAnchor, ent->s.pos.trBase);
    VectorCopy(client->droneAnchor, ent->s.origin);
    VectorCopy(client->droneAnchor, ent->r.currentOrigin);
    VectorClear(client->ps.velocity);
    VectorCopy(client->droneAnchorAngles, client->ps.viewangles);
    client->ps.pm_flags |= PMF_DUCKED | PMF_FROZEN;
    client->ps.pm_flags &= ~PMF_CROUCH_SLIDE;
    client->ps.viewheight = CROUCH_VIEWHEIGHT;
    client->ps.crouchSlideTime = 0;
    ent->s.frame = CHAMPION_DRONE_SEATED_FRAME;
}

static void G_ChampionDroneDie(gentity_t* self, gentity_t* inflictor, gentity_t* attacker, int damage, int mod) {
    gentity_t* owner;

    if (!self || !self->inuse) {
        return;
    }
    owner = self->parent;
    if (owner && owner->inuse && owner->client) {
        if (attacker && attacker->client && attacker != owner) {
            G_ChampionMessage(owner, va("^1Peeker: ^7destroyed by %s.",
                                        attacker->client->pers.netname));
            G_ChampionMessage(attacker, "^2Peeker: ^7destroyed.");
        } else {
            G_ChampionMessage(owner, "^1Peeker: ^7destroyed.");
        }
        G_ChampionDroneEnd(owner, qtrue);
    } else {
        self->parent = NULL;
        self->takedamage = qfalse;
        G_FreeEntity(self);
    }
}

static void G_ChampionDroneEnd(gentity_t* owner, qboolean destroyDrone) {
    gclient_t* client;
    gentity_t* drone;
    vec3_t finalAngles;
    qboolean hadPilot;
    int i;

    if (!owner) {
        return;
    }
    client = owner->client;
    if (!client) {
        if (destroyDrone) {
            for (i = MAX_CLIENTS; i < level.num_entities; i++) {
                gentity_t* e = &g_entities[i];
                if (e->inuse && e->parent == owner && G_ChampionClassIsDrone(e)) {
                    e->parent = NULL;
                    G_FreeEntity(e);
                }
            }
        }
        return;
    }

    hadPilot = (qboolean)client->dronePiloting;
    drone = G_ChampionFindOwnedDrone(owner);
    VectorClear(finalAngles);
    if (drone) {
        VectorCopy(drone->s.angles, finalAngles);
        finalAngles[ROLL] = 0.0f;
        if (client->sentryEnt == drone->s.number) {
            client->sentryEnt = 0;
        }
    }
    client->droneEnt = 0;
    client->dronePiloting = 0;
    client->droneNextShot = 0;
    client->droneShotCount = 0;
    client->droneStartTime = 0;
    VectorClear(client->droneVelocity);
    owner->s.frame = 0;

    if (hadPilot) {
        if (owner->health > 0 && client->ps.pm_type != PM_DEAD &&
            client->ps.pm_type != PM_SPECTATOR && client->ps.pm_type != PM_INTERMISSION) {
            if (drone) {
                VectorCopy(finalAngles, client->ps.viewangles);
            }
            G_ChampionApplyMovement(client);
            client->ps.pm_flags &= ~(PMF_DUCKED | PMF_FROZEN);
            client->ps.viewheight = DEFAULT_VIEWHEIGHT;
            client->ps.crouchSlideTime = 0;
            {
                trace_t tr;
                trap_Trace(&tr, client->ps.origin, owner->r.mins, owner->r.maxs,
                           client->ps.origin, owner->s.number, MASK_PLAYERSOLID);
                if (tr.allsolid || tr.startsolid) {
                    client->ps.pm_flags |= PMF_DUCKED;
                    client->ps.viewheight = CROUCH_VIEWHEIGHT;
                }
            }
        } else {
            client->ps.pm_flags &= ~(PMF_DUCKED | PMF_FROZEN);
        }
    }

    if (drone && destroyDrone) {
        drone->parent = NULL;
        drone->takedamage = qfalse;
        drone->think = NULL;
        drone->die = NULL;
        if (drone->inuse) {
            G_FreeEntity(drone);
        }
    }
    G_ChampionRefreshStats(owner);
}

static void G_ChampionDroneSeatOwner(gentity_t* owner, gentity_t* drone) {
    gclient_t* client;

    if (!owner || !owner->client || !drone) {
        return;
    }
    client = owner->client;
    VectorCopy(client->ps.origin, client->droneAnchor);
    VectorCopy(client->ps.viewangles, client->droneAnchorAngles);
    client->droneAnchorAngles[ROLL] = 0.0f;
    VectorClear(client->droneVelocity);
    client->dronePiloting = 1;
    client->droneNextShot = level.time;
    client->droneShotCount = 0;
    client->droneStartTime = level.time;
    client->droneEnt = drone->s.number;

    VectorClear(client->ps.velocity);
    VectorCopy(client->droneAnchor, client->ps.origin);
    client->ps.pm_flags |= PMF_DUCKED | PMF_FROZEN;
    client->ps.pm_flags &= ~PMF_CROUCH_SLIDE;
    client->ps.viewheight = CROUCH_VIEWHEIGHT;
    client->ps.crouchSlideTime = 0;
    owner->s.frame = CHAMPION_DRONE_SEATED_FRAME;
    VectorCopy(client->droneAnchor, owner->s.pos.trBase);
    VectorCopy(client->droneAnchor, owner->s.origin);
    VectorCopy(client->droneAnchor, owner->r.currentOrigin);
    trap_LinkEntity(owner);
    G_ChampionRefreshStats(owner);
}

static void G_ChampionDroneLaunchRocket(gentity_t* owner, gentity_t* drone, vec3_t dir) {
    gentity_t* bolt;
    vec3_t start;

    if (!owner || !owner->client || !drone || !dir) {
        return;
    }
    VectorNormalize(dir);
    VectorCopy(drone->s.origin, start);
    start[2] += 4.0f;
    VectorMA(start, 28.0f, dir, start);
    bolt = fire_rocket(owner, start, dir);
    if (bolt) {
        bolt->classname = "nova_drone_rocket";
        bolt->damage = 18;
        bolt->splashDamage = 18;
        bolt->splashRadius = 100;
        bolt->parent = owner;
    }
}

static void G_ChampionDroneFireShot(gentity_t* owner, gentity_t* drone, vec3_t forward) {
    vec3_t start, end;
    trace_t tr;
    gentity_t* hit;
    gentity_t* te;

    if (!owner || !owner->client || !drone || !forward) {
        return;
    }
    VectorCopy(drone->s.origin, start);
    start[2] += 4.0f;
    VectorMA(start, 4096.0f, forward, end);
    G_TracePlayerHit(&tr, start, NULL, NULL, end, drone->s.number, MASK_SHOT);
    hit = NULL;
    if (tr.entityNum >= 0 && tr.entityNum < level.num_entities) {
        hit = &g_entities[tr.entityNum];
    }
    if (hit && hit != owner && hit != drone && hit->takedamage) {
        G_Damage(hit, drone, owner, forward, tr.endpos, CHAMPION_DRONE_DAMAGE, 0, MOD_MACHINEGUN);
    }

    te = G_TempEntity(tr.endpos, EV_RAILTRAIL);
    te->s.clientNum = owner->client->ps.clientNum;
    te->s.weapon = WP_PLASMAGUN;
    VectorCopy(tr.endpos, te->s.pos.trBase);
    VectorCopy(start, te->s.origin2);
    if (tr.fraction < 1.0f && !(tr.surfaceFlags & SURF_NOIMPACT)) {
        te->s.eventParm = DirToByte(tr.plane.normal);
    } else {
        te->s.eventParm = 255;
    }
    G_ChampionFiringSound(drone, "sound/weapons/plasma/lasfly.ogg");
}

void G_ChampionDroneClientThink(gentity_t* ent, usercmd_t* cmd, int msec) {
    gclient_t* client;
    gentity_t* drone;
    vec3_t angles, forward, right, up, wishvel, wishdir;
    vec3_t origin, target;
    float dt, fwd, side, rise, wishlen, wishspeed, accel, addspeed, accelspeed, dot;
    float damp;
    trace_t tr;
    int i;

    if (!ent || !ent->client || !cmd) {
        return;
    }
    client = ent->client;
    if (!client->dronePiloting) {
        return;
    }
    drone = G_ChampionFindOwnedDrone(ent);
    if (!drone || client->droneEnt != drone->s.number) {
        G_ChampionDroneEnd(ent, qtrue);
        return;
    }
    if (ent->health <= 0 || client->ps.pm_type != PM_NORMAL) {
        G_ChampionDroneEnd(ent, qtrue);
        return;
    }
    if (drone->timestamp > 0 && level.time > drone->timestamp) {
        G_ChampionMessage(ent, "^3Peeker: ^7drone expired. Control returned.");
        G_ChampionDroneEnd(ent, qtrue);
        return;
    }

    dt = (float)msec * 0.001f;
    if (dt < 0.001f) {
        dt = 0.001f;
    } else if (dt > 0.1f) {
        dt = 0.1f;
    }

    G_ChampionDroneCmdAngles(client, cmd, angles);
    VectorCopy(angles, drone->s.angles);
    VectorCopy(angles, drone->r.currentAngles);

    AngleVectors(angles, forward, right, up);
    fwd = (float)cmd->forwardmove / 127.0f;
    side = (float)cmd->rightmove / 127.0f;
    rise = (float)cmd->upmove / 127.0f;
    if (fwd > 1.0f) fwd = 1.0f; else if (fwd < -1.0f) fwd = -1.0f;
    if (side > 1.0f) side = 1.0f; else if (side < -1.0f) side = -1.0f;
    if (rise > 1.0f) rise = 1.0f; else if (rise < -1.0f) rise = -1.0f;

    VectorClear(wishvel);
    VectorMA(wishvel, fwd, forward, wishvel);
    VectorMA(wishvel, side, right, wishvel);
    VectorMA(wishvel, rise, up, wishvel);
    wishlen = VectorLength(wishvel);
    if (wishlen > 1.0f) {
        VectorScale(wishvel, 1.0f / wishlen, wishvel);
        wishlen = 1.0f;
    }
    if (wishlen > 0.001f) {
        VectorCopy(wishvel, wishdir);
        VectorNormalize(wishdir);
        wishspeed = CHAMPION_DRONE_SPEED * wishlen;
        accel = CHAMPION_DRONE_ACCEL;
        addspeed = wishspeed - DotProduct(client->droneVelocity, wishdir);
        if (addspeed > 0.0f) {
            accelspeed = accel * dt * wishspeed;
            if (accelspeed > addspeed) {
                accelspeed = addspeed;
            }
            VectorMA(client->droneVelocity, accelspeed, wishdir, client->droneVelocity);
        }
    } else {
        damp = 1.0f - 5.0f * dt;
        if (damp < 0.0f) {
            damp = 0.0f;
        }
        VectorScale(client->droneVelocity, damp, client->droneVelocity);
    }
    wishspeed = VectorLength(client->droneVelocity);
    if (wishspeed > CHAMPION_DRONE_SPEED) {
        VectorScale(client->droneVelocity, CHAMPION_DRONE_SPEED / wishspeed, client->droneVelocity);
    }

    VectorCopy(drone->s.origin, origin);
    for (i = 0; i < 2; i++) {
        VectorMA(origin, dt, client->droneVelocity, target);
        trap_Trace(&tr, origin, drone->r.mins, drone->r.maxs, target, drone->s.number, MASK_DEADSOLID);
        if (tr.startsolid || tr.allsolid) {
            VectorClear(client->droneVelocity);
            break;
        }
        VectorCopy(tr.endpos, origin);
        if (tr.fraction >= 0.999f) {
            break;
        }
        dot = DotProduct(client->droneVelocity, tr.plane.normal);
        if (dot < 0.0f) {
            VectorMA(client->droneVelocity, -dot, tr.plane.normal, client->droneVelocity);
        }
        dt *= (1.0f - tr.fraction);
        if (dt < 0.001f) {
            break;
        }
    }
    G_ChampionDroneUpdateState(drone, origin, angles);

    if ((cmd->buttons & BUTTON_ATTACK) && level.time >= client->droneNextShot) {
        client->droneNextShot = level.time + CHAMPION_DRONE_FIRE_INTERVAL;
        client->droneShotCount++;
        G_ChampionDroneFireShot(ent, drone, forward);
        if ((client->droneShotCount % CHAMPION_DRONE_ROCKET_EVERY) == 0) {
            G_ChampionDroneLaunchRocket(ent, drone, forward);
        }
    }
}

static qboolean G_ChampionDroneDeploy(gentity_t* ent) {
    gclient_t* client;
    gentity_t* drone;
    vec3_t eulers, forward, origin, angles;
    int i;

    if (!ent || !ent->client) {
        return qfalse;
    }
    client = ent->client;
    G_ChampionDroneEnd(ent, qtrue);
    for (i = MAX_CLIENTS; i < level.num_entities; i++) {
        gentity_t* old = &g_entities[i];
        if (old->inuse && old->parent == ent && G_ChampionClassIsDrone(old)) {
            old->parent = NULL;
            G_FreeEntity(old);
        }
    }

    VectorSet(eulers, 0.0f, client->ps.viewangles[YAW], 0.0f);
    AngleVectors(eulers, forward, NULL, NULL);
    VectorCopy(client->ps.origin, origin);
    origin[2] += 42.0f;
    VectorMA(origin, 62.0f, forward, origin);
    VectorCopy(client->ps.viewangles, angles);
    angles[ROLL] = 0.0f;

    drone = G_Spawn();
    drone->classname = CHAMPION_DRONE_CLASS;
    drone->parent = ent;
    drone->r.ownerNum = ent->s.number;
    drone->s.otherEntityNum = ent->s.number;
    drone->s.generic1 = CHAMPION_DRONE_MARKER;
    drone->s.eType = ET_GENERAL;
    drone->s.modelindex = G_ModelIndex("models/powerups/orb/r_orb.md3");
    drone->s.constantLight = G_ChampionLight(255, 90, 50, 36);
    drone->s.apos.trType = TR_INTERPOLATE;
    drone->r.svFlags = SVF_BROADCAST;
    drone->health = 90;
    drone->s.health = 90;
    drone->takedamage = qtrue;
    drone->die = G_ChampionDroneDie;
    drone->damage = CHAMPION_DRONE_DAMAGE;
    drone->timestamp = level.time + CHAMPION_DRONE_DURATION;
    drone->think = G_ChampionSentryThink;
    drone->nextthink = level.time + 100;
    drone->r.contents = CONTENTS_BODY;
    drone->clipmask = 0;
    drone->r.mins[0] = -14; drone->r.mins[1] = -14; drone->r.mins[2] = 0;
    drone->r.maxs[0] = 14; drone->r.maxs[1] = 14; drone->r.maxs[2] = 26;
    G_ChampionDroneUpdateState(drone, origin, angles);

    client->sentryEnt = drone->s.number;
    client->droneEnt = drone->s.number;
    G_ChampionDroneSeatOwner(ent, drone);
    G_ChampionSoundAt(origin, "sound/world/teleout.ogg");
    G_ChampionMessage(ent, "^2Peeker: ^7drone deployed - piloting. Press ability again to launch a rocket and detonate it.");
    return qtrue;
}

static void G_ChampionDroneReactivation(gentity_t* ent) {
    gentity_t* drone;
    vec3_t forward, angles, origin;

    if (!ent || !ent->client) {
        return;
    }
    drone = G_ChampionFindOwnedDrone(ent);
    if (!drone) {
        G_ChampionDroneEnd(ent, qtrue);
        return;
    }
    VectorCopy(drone->s.angles, angles);
    angles[ROLL] = 0.0f;
    AngleVectors(angles, forward, NULL, NULL);
    VectorCopy(drone->s.origin, origin);
    origin[2] += 4.0f;

    G_ChampionDroneLaunchRocket(ent, drone, forward);
    G_ChampionAreaDamageEx(ent, drone, origin, CHAMPION_DRONE_EXPLODE_RADIUS,
                           CHAMPION_DRONE_EXPLODE_DAMAGE, MOD_ROCKET_SPLASH, qtrue);
    G_ChampionImpactFx(origin, WP_ROCKET_LAUNCHER);
    G_ChampionMessage(ent, "^2Peeker: ^7rocket launched, drone detonated for 75 area damage.");
    G_ChampionDroneEnd(ent, qtrue);
}

/* ------------------------------------------------------------------------- */
/* Acid pools / projectiles                                                    */

static qboolean G_ChampionAcidPool(gentity_t* ent) {
    gentity_t* pool;
    vec3_t origin;

    G_ChampionAimPoint(ent, 260.0f, origin);
    origin[2] += 8.0f;
    pool = G_Spawn();
    pool->classname = CHAMPION_ACID_CLASS;
    pool->parent = ent;
    pool->r.ownerNum = ent->s.number;
    pool->s.eType = ET_GENERAL;
    pool->s.modelindex = G_ModelIndex("models/powerups/health/medium_sphere.md3");
    pool->s.constantLight = G_ChampionLight(70, 255, 60, 32);
    pool->s.apos.trType = TR_STATIONARY;
    pool->r.svFlags = SVF_BROADCAST;
    pool->timestamp = level.time + 6000;
    pool->think = G_ChampionAcidPoolThink;
    pool->nextthink = level.time + 450;
    pool->r.contents = 0;
    pool->clipmask = 0;
    pool->takedamage = qfalse;
    G_ChampionSetOrigin(pool, origin);
    G_ChampionSetAngles(pool, 0.0f, 0.0f, 0.0f);
    trap_LinkEntity(pool);
    return qtrue;
}

static void G_ChampionAcidPoolThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;

    if (!owner || !owner->client || level.time > ent->timestamp) {
        G_FreeEntity(ent);
        return;
    }
    G_ChampionAreaDamageEx(owner, ent, ent->s.origin, 125.0f, 5, MOD_PLASMA_SPLASH, qfalse);
    G_ChampionImpactFx(ent->s.origin, WP_GRENADE_LAUNCHER);
    ent->nextthink = level.time + 500;
}

/* ------------------------------------------------------------------------- */
/* Death Knight: Flame Strike + fire trail                                    */

static gentity_t* G_ChampionFireSegment(gentity_t* owner, vec3_t origin) {
    gentity_t* seg;

    seg = G_Spawn();
    seg->classname = CHAMPION_FIRE_SEG;
    seg->parent = owner;
    seg->r.ownerNum = owner ? owner->s.number : ENTITYNUM_NONE;
    seg->s.eType = ET_GENERAL;
    seg->s.modelindex = G_ModelIndex("models/powerups/orb/r_orb.md3");
    seg->s.constantLight = G_ChampionLight(255, 120, 30, 38);
    seg->s.apos.trType = TR_STATIONARY;
    seg->r.svFlags = SVF_BROADCAST;
    seg->r.contents = 0;
    seg->clipmask = 0;
    seg->takedamage = qfalse;
    seg->timestamp = level.time + 3200;
    seg->count = level.time + 200;
    seg->think = G_ChampionFireSegmentThink;
    seg->nextthink = level.time + 200;
    G_ChampionSetOrigin(seg, origin);
    G_ChampionSetAngles(seg, 0.0f, 0.0f, 0.0f);
    trap_LinkEntity(seg);
    return seg;
}

static void G_ChampionFireSegmentThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;

    if (!owner || !owner->client || level.time > ent->timestamp) {
        G_FreeEntity(ent);
        return;
    }
    if (level.time >= ent->count) {
        ent->count = level.time + 420;
        G_ChampionAreaDamageEx(owner, ent, ent->s.origin, 72.0f, 5, MOD_PLASMA_SPLASH, qfalse);
    }
    ent->nextthink = level.time + 120;
}

static void G_ChampionFireTrailThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;
    gentity_t* bolt;
    vec3_t origin, delta;

    if (!owner || !owner->client || level.time > ent->timestamp) {
        G_FreeEntity(ent);
        return;
    }
    if (ent->r.ownerNum <= 0 || ent->r.ownerNum >= level.num_entities) {
        G_FreeEntity(ent);
        return;
    }
    bolt = &g_entities[ent->r.ownerNum];
    if (!bolt->inuse || bolt->s.eType != ET_MISSILE || !bolt->classname ||
        Q_stricmp(bolt->classname, "nova_fireball")) {
        G_FreeEntity(ent);
        return;
    }
    BG_EvaluateTrajectory(&bolt->s.pos, level.time, origin);
    VectorSubtract(origin, ent->pos2, delta);
    if (VectorLength(delta) >= 32.0f || level.time - ent->count >= 150) {
        G_ChampionFireSegment(owner, origin);
        VectorCopy(origin, ent->pos2);
        ent->count = level.time;
    }
    ent->nextthink = level.time + 50;
}

static void G_ChampionSpawnFireTrail(gentity_t* owner, gentity_t* bolt) {
    gentity_t* trail;
    vec3_t origin;

    if (!bolt || !owner) {
        return;
    }
    BG_EvaluateTrajectory(&bolt->s.pos, level.time, origin);
    trail = G_Spawn();
    trail->classname = CHAMPION_FIRE_CTRL;
    trail->parent = owner;
    trail->r.ownerNum = bolt->s.number;
    trail->s.eType = ET_GENERAL;
    trail->s.modelindex = 0;
    trail->r.svFlags = SVF_NOCLIENT;
    trail->r.contents = 0;
    trail->takedamage = qfalse;
    trail->timestamp = level.time + 1700;
    trail->count = level.time;
    trail->think = G_ChampionFireTrailThink;
    trail->nextthink = level.time + 50;
    VectorCopy(origin, trail->pos2);
    G_ChampionSetOrigin(trail, origin);
    trap_LinkEntity(trail);
    G_ChampionFireSegment(owner, origin);
}

static qboolean G_ChampionFlame(gentity_t* ent) {
    vec3_t forward, right, up, start, dir;
    int i;

    AngleVectors(ent->client->ps.viewangles, forward, right, up);
    VectorCopy(ent->client->ps.origin, start);
    start[2] += ent->client->ps.viewheight;
    for (i = -1; i <= 1; i++) {
        gentity_t* bolt;
        VectorCopy(forward, dir);
        VectorMA(dir, i * 0.14f, right, dir);
        VectorMA(dir, 0.04f, up, dir);
        VectorNormalize(dir);
        bolt = fire_rocket(ent, start, dir);
        if (bolt) {
            bolt->damage = 25;
            bolt->splashDamage = 25;
            bolt->splashRadius = 120;
            bolt->classname = "nova_fireball";
            G_ChampionSpawnFireTrail(ent, bolt);
        }
    }
    G_ChampionMessage(ent, "^2Flame Strike: ^7triple burning fireball launched.");
    return qtrue;
}

static qboolean G_ChampionAcid(gentity_t* ent) {
    vec3_t forward, right, up, start, dir;
    int i;

    AngleVectors(ent->client->ps.viewangles, forward, right, up);
    VectorCopy(ent->client->ps.origin, start);
    start[2] += ent->client->ps.viewheight;
    for (i = 0; i < 2; i++) {
        gentity_t* bolt;
        VectorCopy(forward, dir);
        VectorMA(dir, (i ? 0.08f : -0.08f), right, dir);
        VectorNormalize(dir);
        bolt = fire_grenade(ent, start, dir);
        if (bolt) {
            bolt->damage = 15;
            bolt->splashDamage = 20;
            bolt->splashRadius = 120;
            bolt->nextthink = level.time + 1200;
            bolt->classname = CHAMPION_ACID_CLASS;
        }
    }
    G_ChampionAcidPool(ent);
    G_ChampionMessage(ent, "^2Acid Spit: ^7acid volley and pool deployed.");
    return qtrue;
}

/* ------------------------------------------------------------------------- */
/* Clutch barrier + mining laser                                              */

static void G_ChampionBarrierThink(gentity_t* self) {
    gentity_t* owner;
    vec3_t forward, origin;

    if (!self->inuse) {
        return;
    }
    if (self->r.ownerNum < 0 || self->r.ownerNum >= MAX_CLIENTS) {
        G_FreeEntity(self);
        return;
    }
    owner = &g_entities[self->r.ownerNum];
    if (!owner->inuse || !owner->client || owner->health <= 0 ||
        owner->client->barrierUntil <= level.time || owner->client->ps.pm_type == PM_DEAD) {
        if (owner && owner->client && owner->client->barrierEnt == self->s.number) {
            owner->client->barrierEnt = 0;
        }
        G_FreeEntity(self);
        return;
    }

    AngleVectors(owner->client->ps.viewangles, forward, NULL, NULL);
    forward[2] = 0.0f;
    VectorNormalize(forward);
    VectorCopy(owner->client->ps.origin, origin);
    origin[2] += 26.0f;
    VectorMA(origin, 32.0f, forward, origin);
    G_ChampionSetOrigin(self, origin);
    G_ChampionSetAngles(self, sin((float)level.time * 0.006f) * 4.0f, owner->client->ps.viewangles[YAW], 0.0f);
    self->nextthink = level.time + 40;
}

static qboolean G_ChampionBarrier(gentity_t* ent) {
    gentity_t* shield;

    ent->client->barrierUntil = level.time + 5000;
    ent->client->barrierNextLaser = level.time + 250;
    if (ent->client->barrierEnt > 0 && ent->client->barrierEnt < level.num_entities) {
        shield = &g_entities[ent->client->barrierEnt];
        if (shield->inuse) {
            shield->nextthink = level.time + 40;
            return qtrue;
        }
    }

    shield = G_Spawn();
    shield->classname = CHAMPION_BARRIER_CLASS;
    shield->parent = ent;
    shield->s.eType = ET_GENERAL;
    shield->r.ownerNum = ent->s.number;
    shield->s.pos.trType = TR_STATIONARY;
    shield->s.apos.trType = TR_STATIONARY;
    shield->s.modelindex = G_ModelIndex("models/powerups/shield/shield.md3");
    shield->s.constantLight = G_ChampionLight(100, 180, 255, 34);
    shield->r.svFlags = SVF_BROADCAST;
    shield->r.contents = 0;
    shield->clipmask = 0;
    shield->takedamage = qfalse;
    shield->think = G_ChampionBarrierThink;
    shield->nextthink = level.time + 40;
    G_ChampionBarrierThink(shield);
    trap_LinkEntity(shield);
    ent->client->barrierEnt = shield->s.number;
    G_ChampionSoundAt(ent->client->ps.origin, "sound/items/armourfield.wav");
    G_ChampionMessage(ent, "^2Barrier: ^7damage halved and mining laser active for 5s.");
    return qtrue;
}

static void G_ChampionMiningLaser(gentity_t* ent) {
    gclient_t* client = ent->client;
    vec3_t start, forward, target, dir, delta;
    trace_t tr;
    int i;
    gentity_t* best = NULL;
    float bestDot = 0.65f;

    if (client->champion != CHAMPION_CLUTCH || client->barrierUntil <= level.time) {
        return;
    }
    if (level.time < client->barrierNextLaser) {
        return;
    }
    client->barrierNextLaser = level.time + 260;
    AngleVectors(client->ps.viewangles, forward, NULL, NULL);
    VectorCopy(client->ps.origin, start);
    start[2] += client->ps.viewheight - 6.0f;
    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];
        if (!other->inuse || !other->client || other == ent || other->health <= 0) {
            continue;
        }
        if (other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM && other->client->sess.sessionTeam == client->sess.sessionTeam) {
            continue;
        }
        VectorSubtract(other->client->ps.origin, start, delta);
        if (VectorLength(delta) > 900.0f) {
            continue;
        }
        VectorNormalize(delta);
        {
            float d = DotProduct(delta, forward);
            if (d > bestDot) {
                vec3_t eye, tgt;
                VectorCopy(start, eye);
                VectorCopy(other->client->ps.origin, tgt);
                tgt[2] += 26.0f;
                trap_Trace(&tr, eye, NULL, NULL, tgt, ent->s.number, MASK_SOLID);
                if (tr.fraction >= 1.0f || tr.entityNum == other->s.number) {
                    bestDot = d;
                    best = other;
                }
            }
        }
    }
    if (!best) {
        return;
    }
    VectorCopy(best->client->ps.origin, target);
    target[2] += 26.0f;
    VectorSubtract(target, start, dir);
    VectorNormalize(dir);
    {
        gentity_t* te = G_TempEntity(start, EV_RAILTRAIL);
        te->s.clientNum = ent->s.number;
        te->s.weapon = WP_RAILGUN;
        VectorCopy(target, te->s.pos.trBase);
        VectorCopy(start, te->s.origin2);
        te->s.eventParm = DirToByte(dir);
    }
    G_Damage(best, ent, ent, dir, start, 7, 0, MOD_MACHINEGUN);
    G_ChampionFiringSound(ent, "sound/weapons/lightning/lg_fire.ogg");
}

/* ------------------------------------------------------------------------- */
/* Scalebearer / Clutch generic                                               */

void G_ChampionDash(gentity_t* ent, usercmd_t* cmd) {
    gclient_t* client;
    vec3_t forward, right, dir;
    float speed;
    int direction = -1;
    int previous;

    if (!ent || !ent->client || !cmd || ent->client->champion != CHAMPION_CLUTCH || !g_champions.integer) {
        return;
    }
    client = ent->client;

    if (cmd->forwardmove > 0) {
        direction = 0;
    } else if (cmd->forwardmove < 0) {
        direction = 1;
    } else if (cmd->rightmove > 0) {
        direction = 2;
    } else if (cmd->rightmove < 0) {
        direction = 3;
    }

    if (direction >= 0) {
        previous = direction < 2 ? client->lastForwardMove : client->lastRightMove;
        if (previous == 0) {
            if (client->lastTapTime[direction] && level.time - client->lastTapTime[direction] < 300 &&
                level.time >= client->dashReadyTime) {
                AngleVectors(client->ps.viewangles, forward, right, NULL);
                forward[2] = 0.0f;
                right[2] = 0.0f;
                VectorNormalize(forward);
                VectorNormalize(right);
                if (direction == 0) {
                    VectorCopy(forward, dir);
                } else if (direction == 1) {
                    VectorScale(forward, -1.0f, dir);
                } else if (direction == 2) {
                    VectorCopy(right, dir);
                } else {
                    VectorScale(right, -1.0f, dir);
                }
                VectorMA(client->ps.velocity, 520.0f, dir, client->ps.velocity);
                client->ps.velocity[2] += 40.0f;
                speed = VectorLength(client->ps.velocity);
                if (speed > 1000.0f) {
                    VectorScale(client->ps.velocity, 1000.0f / speed, client->ps.velocity);
                }
                client->dashReadyTime = level.time + 900;
                client->lastTapTime[direction] = 0;
                G_ChampionMessage(ent, "^2Acceleration: ^7dodge dash.");
            } else {
                client->lastTapTime[direction] = level.time;
            }
        }
    }

    client->lastForwardMove = cmd->forwardmove;
    client->lastRightMove = cmd->rightmove;
}

void G_ChampionScalebearerTick(gentity_t* ent) {
    gclient_t* client;
    vec3_t velocity, end;
    trace_t trace;
    float speed;
    int i;
    qboolean active;

    if (!ent || !ent->client || ent->client->champion != CHAMPION_SCALEBEARER || !g_champions.integer) {
        return;
    }
    client = ent->client;
    active = (qboolean)(client->rushUntil > level.time);

    VectorCopy(client->ps.velocity, velocity);
    velocity[2] = 0.0f;
    speed = VectorLength(velocity);

    if (client->ps.groundEntityNum != ENTITYNUM_NONE) {
        client->scalebearerLastGround = level.time;
        if (client->scalebearerSteps < 1) {
            client->scalebearerSteps = 1;
            client->scalebearerStepTime = level.time;
        } else if (speed > 80.0f && level.time - client->scalebearerStepTime > 170) {
            if (client->scalebearerSteps < 3) {
                client->scalebearerSteps++;
            }
            client->scalebearerStepTime = level.time;
        }
    } else if (level.time - client->scalebearerLastGround > 600) {
        client->scalebearerSteps = 0;
    }

    if (active && speed > 80.0f) {
        VectorNormalize(velocity);
        VectorMA(client->ps.origin, 56.0f, velocity, end);
        trap_Trace(&trace, client->ps.origin, ent->r.mins, ent->r.maxs, end, ent->s.number, MASK_PLAYERSOLID);
        if (trace.fraction < 1.0f && (trace.entityNum >= level.maxclients || trace.entityNum == ENTITYNUM_WORLD)) {
            client->rushUntil = 0;
            G_ChampionMessage(ent, "^2Bull Rush: ^7stopped by the arena.");
            return;
        }
    }

    if (speed < (active ? 300.0f : 260.0f)) {
        return;
    }
    if (!active && client->scalebearerSteps < 2) {
        return;
    }
    if (!active && level.time - client->scalebearerHitTime < 300) {
        return;
    }

    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];
        vec3_t delta;
        float dist;
        float dz;
        int damage;

        if (!other->inuse || !other->client || other == ent || other->health <= 0 ||
            other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM && other->client->sess.sessionTeam == client->sess.sessionTeam) {
            continue;
        }
        if (client->scalebearerLastVictim == i && level.time - client->scalebearerHitTime < 650) {
            continue;
        }

        VectorSubtract(other->client->ps.origin, client->ps.origin, delta);
        dz = delta[2];
        delta[2] = 0.0f;
        dist = VectorLength(delta);
        if (dist > ent->r.maxs[0] + other->r.maxs[0] + 12.0f || fabs(dz) > 64.0f) {
            continue;
        }

        damage = (int)((speed - 220.0f) * 0.12f);
        if (active) {
            damage += 18;
        }
        if (damage < 5) {
            damage = 5;
        }
        if (damage > 65) {
            damage = 65;
        }

        VectorNormalize(delta);
        VectorMA(other->client->ps.velocity, active ? 400.0f : 210.0f, delta, other->client->ps.velocity);
        other->client->ps.velocity[2] += active ? 45.0f : 20.0f;
        G_Damage(other, ent, ent, vec3_origin, other->client->ps.origin, damage, 0, MOD_CRUSH);
        client->scalebearerLastVictim = i;
        client->scalebearerHitTime = level.time;
        if (active) {
            client->rushUntil = 0;
            G_ChampionMessage(ent, va("^2Bull Rush: ^7impact for %i damage.", damage));
            break;
        }
    }
}

static qboolean G_ChampionRush(gentity_t* ent) {
    ent->client->rushUntil = level.time + 2600;
    ent->client->abilityBoostUntil = 0;
    ent->client->scalebearerHitTime = 0;
    ent->client->scalebearerLastVictim = -1;
    G_ChampionMessage(ent, "^2Bull Rush: ^7charging.");
    return qtrue;
}

/* ------------------------------------------------------------------------- */
/* Grenades, Scan, Sight, Injection, Dual, Berserk, Phase, Ghost              */

static qboolean G_ChampionGrenades(gentity_t* ent) {
    vec3_t forward, right, start, dir;
    int i;

    AngleVectors(ent->client->ps.viewangles, forward, right, NULL);
    VectorCopy(ent->client->ps.origin, start);
    start[2] += ent->client->ps.viewheight;
    for (i = -2; i <= 2; i++) {
        gentity_t* bolt;
        VectorCopy(forward, dir);
        VectorMA(dir, i * 0.075f, right, dir);
        VectorMA(dir, 0.03f * (float)abs(i), forward, dir);
        VectorNormalize(dir);
        bolt = fire_grenade(ent, start, dir);
        if (bolt) {
            bolt->damage = 50;
            bolt->splashDamage = 50;
            bolt->splashRadius = 150;
            bolt->nextthink = level.time + 1600 + abs(i) * 90;
        }
    }
    G_ChampionMessage(ent, "^2Grenade Swarm: ^7five grenades launched.");
    return qtrue;
}

static qboolean G_ChampionScan(gentity_t* ent) {
    vec3_t eye, end, dir;
    trace_t tr;
    int i;
    int found = 0;

    VectorCopy(ent->client->ps.origin, eye);
    eye[2] += ent->client->ps.viewheight;

    for (i = 0; i < level.maxclients && found < 6; i++) {
        gentity_t* other = &g_entities[i];
        float dist;
        float targetYaw;
        float delta;
        const char* side;

        if (other == ent || !other->inuse || !other->client) {
            continue;
        }
        if (other->client->pers.connected != CON_CONNECTED) {
            continue;
        }
        if (other->health <= 0 || other->client->ps.pm_type == PM_DEAD ||
            other->client->ps.pm_type == PM_SPECTATOR ||
            other->client->sess.sessionTeam == TEAM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM &&
            other->client->sess.sessionTeam == ent->client->sess.sessionTeam) {
            continue;
        }

        VectorSubtract(other->client->ps.origin, ent->client->ps.origin, dir);
        dist = VectorLength(dir);
        if (dist > 4000.0f) {
            continue;
        }

        VectorCopy(other->client->ps.origin, end);
        end[2] += other->client->ps.viewheight * 0.5f;
        trap_Trace(&tr, eye, NULL, NULL, end, ent->s.number, MASK_SOLID);
        if (tr.fraction < 1.0f) {
            continue;
        }

        targetYaw = atan2(dir[1], dir[0]) * 180.0f / M_PI;
        delta = targetYaw - ent->client->ps.viewangles[YAW];
        while (delta > 180.0f) {
            delta -= 360.0f;
        }
        while (delta < -180.0f) {
            delta += 360.0f;
        }

        if (delta >= -22.5f && delta <= 22.5f) {
            side = "ahead";
        } else if (delta > 22.5f && delta <= 67.5f) {
            side = "front-right";
        } else if (delta < -22.5f && delta >= -67.5f) {
            side = "front-left";
        } else if (delta > 67.5f && delta <= 157.5f) {
            side = "right";
        } else if (delta < -67.5f && delta >= -157.5f) {
            side = "left";
        } else {
            side = "behind";
        }

        trap_SendServerCommand(ent->s.number,
            va("print \"^2Scan: ^7%s, %i units, %s\n\"",
               other->client->pers.netname, (int)dist, side));
        found++;
    }

    if (!found) {
        G_ChampionMessage(ent, "^2Scan: ^7no enemies detected.");
    }
    return qtrue;
}

static void G_ChampionSightPing(gentity_t* ent) {
    int i;

    for (i = 0; i < level.maxclients; i++) {
        gentity_t* other = &g_entities[i];

        if (!other->inuse || !other->client || other == ent || other->health <= 0 ||
            other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        if (g_gametype.integer >= GT_TEAM && other->client->sess.sessionTeam == ent->client->sess.sessionTeam) {
            continue;
        }
        {
            vec3_t delta;
            VectorSubtract(other->client->ps.origin, ent->client->ps.origin, delta);
            trap_SendServerCommand(ent->s.number,
                va("print \"^2Sight: ^7%s at %i units\n\"", other->client->pers.netname,
                   (int)VectorLength(delta)));
        }
    }
}

static qboolean G_ChampionSight(gentity_t* ent) {
    ent->client->sightUntil = level.time + 5000;
    ent->client->sightNext = level.time + 1000;
    G_ChampionSightPing(ent);
    G_ChampionMessage(ent, "^2Piercing Sight: ^7every enemy is revealed through walls for 5s.");
    return qtrue;
}

static qboolean G_ChampionInjection(gentity_t* ent) {
    int maxHealth;

    ent->client->maxHealthBonus += 5;
    if (ent->client->maxHealthBonus > 25) {
        ent->client->maxHealthBonus = 25;
    }
    G_ChampionSyncMaxHealth(ent->client);
    maxHealth = ent->client->ps.stats[STAT_MAX_HEALTH];
    ent->health += 50;
    if (ent->health > maxHealth) {
        ent->health = maxHealth;
    }
    ent->client->ps.stats[STAT_HEALTH] = ent->health;
    ent->s.health = ent->health;
    ent->client->abilityBoostUntil = level.time + 10000;
    G_ChampionMessage(ent, "^2Injection: ^7+50 HP, +5 max health, speed boost for 10s.");
    return qtrue;
}

static qboolean G_ChampionDual(gentity_t* ent) {
    ent->client->dualUntil = level.time + 5000;
    ent->client->ps.eFlags |= EF_CHAMPION_DUAL;
    G_ChampionMessage(ent, "^2Dual Wield: ^7fire rate doubled for 5s.");
    return qtrue;
}

static qboolean G_ChampionBerserk(gentity_t* ent) {
    ent->client->berserkUntil = level.time + 6000;
    G_ChampionMessage(ent, "^2Berserk: ^7speed and 75-damage gauntlet for 6s.");
    return qtrue;
}

static qboolean G_ChampionGhost(gentity_t* ent) {
    ent->client->ghostUntil = level.time + 3000;
    ent->client->ghostFrag = 0;
    ent->client->ps.powerups[PW_INVIS] = level.time + 3000;
    G_ChampionMessage(ent, "^2Ghost Walk: ^7invisible and invulnerable for 3s.");
    return qtrue;
}

static qboolean G_ChampionPhase(gentity_t* ent) {
    ent->client->blinkUntil = level.time + 3000;
    ent->client->ps.eFlags |= EF_CHAMPION_INVIS70;
    G_ChampionMessage(ent, "^2Phase Shift: ^770% invisible for 3s; you can still shoot.");
    return qtrue;
}

/* ------------------------------------------------------------------------- */
/* Athena grappling hook                                                      */

static qboolean G_ChampionAthenaGrappleLaunch(gentity_t* ent) {
    vec3_t forward, right, up, start;
    gentity_t* hook;

    if (ent->client->hook) {
        return qfalse;
    }
    AngleVectors(ent->client->ps.viewangles, forward, right, up);
    VectorCopy(ent->client->ps.origin, start);
    start[2] += ent->client->ps.viewheight;
    VectorMA(start, 18.0f, forward, start);
    hook = fire_grapple(ent, start, forward);
    if (!hook) {
        return qfalse;
    }
    hook->spawnflags = CHAMPION_ATHENA;
    hook->damage = 0;
    hook->timestamp = level.time + 4500;
    hook->nextthink = level.time + 3000;
    VectorScale(hook->s.pos.trDelta, 1.35f, hook->s.pos.trDelta);
    G_ChampionSoundAt(ent->client->ps.origin, "sound/weapons/grapple/grfire.ogg");
    G_ChampionMessage(ent, "^2Grappling Hook: ^7fired. Press ability again while flying to swing; release on arrival.");
    return qtrue;
}

static void G_ChampionAthenaGrappleSwing(gentity_t* ent) {
    vec3_t forward;
    float speed;

    if (!ent || !ent->client) {
        return;
    }
    AngleVectors(ent->client->ps.viewangles, forward, NULL, NULL);
    VectorMA(ent->client->ps.velocity, 560.0f, forward, ent->client->ps.velocity);
    ent->client->ps.velocity[2] += 110.0f;
    speed = VectorLength(ent->client->ps.velocity);
    if (speed > 1050.0f) {
        VectorScale(ent->client->ps.velocity, 1050.0f / speed, ent->client->ps.velocity);
    }
    ent->client->abilityUseUntil = level.time + 250;
    G_ChampionMessage(ent, "^2Grappling Hook: ^7swing toward your aim.");
}

void G_ChampionAthenaHookRelease(gentity_t* ent) {
    gentity_t* owner;

    if (!ent) {
        return;
    }
    owner = ent->parent;
    if (owner && owner->client) {
        if (owner->client->hook == ent) {
            owner->client->hook = NULL;
        }
        owner->client->ps.pm_flags &= ~(PMF_GRAPPLE_PULL | PMF_CHAMPION_GRAPPLE);
        VectorClear(owner->client->ps.grapplePoint);
        if (ent->enemy && ent->enemy->client) {
            ent->enemy->client->ps.pm_flags &= ~PMF_HOOKED;
        }
    }
    if (ent->inuse) {
        ent->s.eType = ET_GENERAL;
        G_FreeEntity(ent);
    }
}

void G_ChampionAthenaHookThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;

    if (!ent->inuse) {
        return;
    }
    if (!owner || !owner->client || owner->client->hook != ent ||
        owner->health <= 0 || owner->client->ps.pm_type == PM_DEAD ||
        !(owner->client->ps.pm_flags & PMF_GRAPPLE_PULL)) {
        G_ChampionAthenaHookRelease(ent);
        return;
    }
    if (ent->timestamp > 0 && level.time > ent->timestamp) {
        G_ChampionMessage(owner, "^3Grappling Hook: ^7released.");
        G_ChampionAthenaHookRelease(ent);
        return;
    }
    if (ent->enemy && ent->enemy->inuse && ent->enemy->client) {
        vec3_t v;
        if (ent->enemy->health <= 0 || ent->enemy->client->ps.pm_type == PM_DEAD) {
            G_ChampionAthenaHookRelease(ent);
            return;
        }
        v[0] = ent->enemy->r.currentOrigin[0] + (ent->enemy->r.mins[0] + ent->enemy->r.maxs[0]) * 0.5f;
        v[1] = ent->enemy->r.currentOrigin[1] + (ent->enemy->r.mins[1] + ent->enemy->r.maxs[1]) * 0.5f;
        v[2] = ent->enemy->r.currentOrigin[2] + (ent->enemy->r.mins[2] + ent->enemy->r.maxs[2]) * 0.5f;
        G_ChampionSetOrigin(ent, v);
    }
    VectorCopy(ent->r.currentOrigin, owner->client->ps.grapplePoint);
    owner->client->ps.pm_flags |= PMF_GRAPPLE_PULL | PMF_CHAMPION_GRAPPLE;
    {
        vec3_t delta;
        VectorSubtract(owner->client->ps.origin, ent->r.currentOrigin, delta);
        if (VectorLength(delta) < 68.0f) {
            G_ChampionMessage(owner, "^2Grappling Hook: ^7arrived.");
            G_ChampionAthenaHookRelease(ent);
            return;
        }
    }
    ent->nextthink = level.time + 40;
}

static qboolean G_ChampionGrapple(gentity_t* ent) {
    if (ent->client->hook) {
        ent->client->ps.pm_flags |= PMF_CHAMPION_GRAPPLE;
        G_ChampionAthenaGrappleSwing(ent);
        return qfalse;
    }
    return G_ChampionAthenaGrappleLaunch(ent);
}

/* ------------------------------------------------------------------------- */
/* Magican clone                                                              */

static void G_ChampionCloneReveal(gclient_t* ownerClient, gentity_t* enemy, const char* why) {
    if (!ownerClient || !enemy || !enemy->inuse || !enemy->client) {
        return;
    }
    if (enemy->s.number == ownerClient->ps.clientNum) {
        return;
    }
    if (g_gametype.integer >= GT_TEAM &&
        ownerClient->sess.sessionTeam == enemy->client->sess.sessionTeam) {
        return;
    }
    G_PointOfInterest(enemy, 1800, enemy->s.number);
    trap_SendServerCommand(ownerClient->ps.clientNum,
        va("print \"^2Mirror Clone: ^7%s was located (%s).\n\"",
           enemy->client->pers.netname, why ? why : "clone destroyed"));
    if (g_gametype.integer >= GT_TEAM) {
        int i;
        for (i = 0; i < level.maxclients; i++) {
            gclient_t* mate = &level.clients[i];
            if (mate == ownerClient || mate->pers.connected != CON_CONNECTED ||
                mate->sess.sessionTeam != ownerClient->sess.sessionTeam) {
                continue;
            }
            trap_SendServerCommand(i, va("print \"^2Team scan: ^7%s spotted %s.\n\"",
                                         ownerClient->pers.netname, enemy->client->pers.netname));
        }
    }
}

static void G_ChampionCloneDestroy(int clientNum, qboolean reveal, gentity_t* enemy) {
    gentity_t* owner = &g_entities[clientNum];
    gclient_t* client = &level.clients[clientNum];
    int cloneNum = client->cloneEnt;

    if (cloneNum > 0 && cloneNum < level.num_entities) {
        gentity_t* clone = &g_entities[cloneNum];
        if (clone->inuse && clone->classname && !Q_stricmp(clone->classname, CHAMPION_CLONE_CLASS)) {
            G_FreeEntity(clone);
        }
    }
    client->cloneEnt = 0;
    client->cloneMode = 0;
    client->cloneUntil = 0;
    if (reveal && enemy) {
        G_ChampionCloneReveal(client, enemy, "destroyed your clone");
    }
    if (owner && owner->inuse && owner->client == client) {
        G_ChampionRefreshStats(owner);
    }
}

void G_ChampionCloneDamaged(gentity_t* clone, gentity_t* attacker) {
    gentity_t* owner;
    int clientNum;

    if (!clone || !clone->inuse || !clone->classname ||
        Q_stricmp(clone->classname, CHAMPION_CLONE_CLASS)) {
        return;
    }
    owner = clone->parent;
    if (!owner || !owner->client) {
        G_FreeEntity(clone);
        return;
    }
    clientNum = (int)(owner - g_entities);
    if (attacker && attacker->client && attacker != owner) {
        if (g_gametype.integer >= GT_TEAM && attacker->client->sess.sessionTeam == owner->client->sess.sessionTeam) {
            return;
        }
        G_ChampionCloneDestroy(clientNum, qtrue, attacker);
    } else if (!attacker || !attacker->client) {
        /* world/self splash must not remove the decoy */
        return;
    }
}

static void G_ChampionCloneClear(int clientNum, qboolean reveal, gentity_t* enemy) {
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }
    G_ChampionCloneDestroy(clientNum, reveal, enemy);
}

static void G_ChampionCloneThink(gentity_t* ent) {
    gentity_t* owner = ent->parent;
    gclient_t* client;
    int clientNum;

    if (!ent->inuse) {
        return;
    }
    if (!owner || !owner->inuse || !owner->client) {
        G_FreeEntity(ent);
        return;
    }
    client = owner->client;
    clientNum = (int)(owner - g_entities);

    if (client->cloneEnt != ent->s.number || level.time >= client->cloneUntil || owner->health <= 0 ||
        client->ps.pm_type == PM_DEAD || client->ps.pm_type == PM_SPECTATOR) {
        G_ChampionCloneDestroy(clientNum, qfalse, NULL);
        return;
    }

    if (client->cloneMode == 2) {
        vec3_t forward, clonePos, wantPos;
        trace_t tr;

        AngleVectors(client->ps.viewangles, forward, NULL, NULL);
        forward[2] = 0.0f;
        if (VectorNormalize(forward) < 0.1f) {
            VectorSet(forward, 1.0f, 0.0f, 0.0f);
        }
        VectorAdd(client->ps.origin, client->cloneOffset, wantPos);
        VectorCopy(client->ps.origin, clonePos);
        trap_Trace(&tr, client->ps.origin, ent->r.mins, ent->r.maxs, wantPos, owner->s.number, MASK_SOLID);
        if (tr.fraction < 0.999f) {
            VectorCopy(tr.endpos, clonePos);
        } else {
            VectorCopy(wantPos, clonePos);
        }
        VectorCopy(clonePos, ent->r.currentOrigin);
        VectorCopy(client->ps.velocity, ent->s.pos.trDelta);
        G_ChampionSetOrigin(ent, clonePos);
        G_ChampionSetAngles(ent, client->ps.viewangles[PITCH], client->ps.viewangles[YAW], client->ps.viewangles[ROLL]);
        ent->s.clientNum = owner->s.number;
        ent->s.weapon = client->ps.weapon;
        ent->s.legsAnim = client->ps.legsAnim;
        ent->s.torsoAnim = client->ps.torsoAnim;
        ent->s.angles2[YAW] = client->ps.movementDir;
        ent->s.eFlags = (client->ps.eFlags & (EF_CHAMPION_ACCEL_FAST | EF_CHAMPION_ACCEL_SLOW |
                                             EF_CHAMPION_HITBOX_SMALL | EF_CHAMPION_HITBOX_LARGE |
                                             EF_CHAMPION_RAMPJUMP | EF_CHAMPION_HOVER | EF_CHAMPION_DUAL |
                                             EF_CHAMPION_INVIS70 | EF_FIRING | EF_DEAD));
        ent->s.powerups = client->ps.powerups[PW_QUAD] > level.time ? (1 << PW_QUAD) : 0;
        ent->s.groundEntityNum = client->ps.groundEntityNum;
    } else {
        int dt = level.time - client->cloneLastTime;
        float step;
        vec3_t target, dir;
        trace_t tr;

        if (dt > 0) {
            if (dt > 100) {
                dt = 100;
            }
            client->cloneLastTime = level.time;
            step = 520.0f * (float)dt * 0.001f;
            VectorCopy(ent->movedir, dir);
            VectorCopy(ent->r.currentOrigin, target);
            VectorMA(target, step, dir, target);
            if (VectorLength(dir) > 0.01f) {
                int i;
                trap_Trace(&tr, ent->r.currentOrigin, ent->r.mins, ent->r.maxs, target, ent->s.number, MASK_SOLID);
                if (tr.fraction < 1.0f || tr.startsolid) {
                    VectorCopy(tr.endpos, target);
                    VectorMA(target, -1.0f, dir, target);
                    VectorClear(ent->movedir);
                }
                G_ChampionSetOrigin(ent, target);
                (void)i;
            }
        }
        ent->s.clientNum = owner->s.number;
        ent->s.weapon = client->ps.weapon;
        ent->s.legsAnim = VectorLength(ent->movedir) > 0.01f ? LEGS_RUN : LEGS_IDLE;
        ent->s.torsoAnim = TORSO_STAND;
        ent->s.eFlags = (client->ps.eFlags & (EF_CHAMPION_ACCEL_FAST | EF_CHAMPION_ACCEL_SLOW |
                                             EF_CHAMPION_HITBOX_SMALL | EF_CHAMPION_HITBOX_LARGE));
        G_ChampionSetAngles(ent, 0.0f, ent->s.angles[YAW], 0.0f);
    }
    trap_LinkEntity(ent);

    {
        int i;
        for (i = 0; i < level.maxclients; i++) {
            gentity_t* other = &g_entities[i];
            vec3_t delta;
            if (!other->inuse || !other->client || other == owner || other->health <= 0) {
                continue;
            }
            if (other->client->pers.connected != CON_CONNECTED ||
                other->client->ps.pm_type == PM_DEAD || other->client->ps.pm_type == PM_SPECTATOR ||
                other->client->sess.sessionTeam == TEAM_SPECTATOR) {
                continue;
            }
            if (g_gametype.integer >= GT_TEAM && other->client->sess.sessionTeam == client->sess.sessionTeam) {
                continue;
            }
            VectorSubtract(other->client->ps.origin, ent->r.currentOrigin, delta);
            if (VectorLength(delta) < 52.0f) {
                G_ChampionCloneDestroy(clientNum, qtrue, other);
                return;
            }
        }
    }
}

static qboolean G_ChampionClone(gentity_t* ent) {
    gclient_t* client = ent->client;
    gentity_t* clone;
    vec3_t forward, origin, desired;
    trace_t tr;

    AngleVectors(client->ps.viewangles, forward, NULL, NULL);
    forward[2] = 0.0f;
    if (VectorNormalize(forward) < 0.1f) {
        VectorSet(forward, 1.0f, 0.0f, 0.0f);
    }
    VectorCopy(client->ps.origin, origin);
    VectorMA(origin, 34.0f, forward, desired);

    clone = G_Spawn();
    clone->classname = CHAMPION_CLONE_CLASS;
    clone->parent = ent;
    clone->r.ownerNum = ent->s.number;
    clone->s.eType = ET_PLAYER;
    clone->s.clientNum = ent->s.number;
    clone->s.weapon = client->ps.weapon;
    clone->s.legsAnim = LEGS_RUN;
    clone->s.torsoAnim = TORSO_STAND;
    clone->s.pos.trType = TR_STATIONARY;
    clone->s.apos.trType = TR_STATIONARY;
    clone->r.svFlags = SVF_BROADCAST;
    clone->r.contents = CONTENTS_BODY;
    clone->clipmask = 0;
    clone->takedamage = qtrue;
    clone->health = 100;
    clone->s.health = 100;
    clone->die = G_ChampionDeployableDie;
    clone->r.mins[0] = -15; clone->r.mins[1] = -15; clone->r.mins[2] = -24;
    clone->r.maxs[0] = 15; clone->r.maxs[1] = 15; clone->r.maxs[2] = 32;
    VectorCopy(forward, clone->movedir);
    clone->speed = 520.0f;
    clone->think = NULL;
    clone->nextthink = 0;
    /* Do not spawn embedded in a wall/steps or kill the decoy on contact with geometry:
       stop at the obstruction instead; only enemies/damage destroy it. */
    trap_Trace(&tr, client->ps.origin, clone->r.mins, clone->r.maxs, desired, ent->s.number, MASK_SOLID);
    if (tr.fraction < 1.0f || tr.startsolid) {
        VectorCopy(tr.endpos, origin);
        VectorMA(origin, -1.0f, forward, origin);
        VectorClear(clone->movedir);
        clone->s.legsAnim = LEGS_IDLE;
    } else {
        VectorCopy(desired, origin);
    }
    G_ChampionSetOrigin(clone, origin);
    G_ChampionSetAngles(clone, 0.0f, client->ps.viewangles[YAW], 0.0f);
    trap_LinkEntity(clone);

    client->cloneEnt = clone->s.number;
    client->cloneMode = 1;
    client->cloneUntil = level.time + 5000;
    client->cloneLastTime = level.time;
    G_ChampionSoundAt(origin, "sound/world/telein.ogg");
    G_ChampionMessage(ent, "^2Mirror Clone: ^7copy sent forward. Press ability again to synchronize it.");
    return qtrue;
}

static void G_ChampionCloneSync(gentity_t* ent) {
    gclient_t* client = ent->client;
    if (client->cloneEnt > 0 && client->cloneEnt < level.num_entities) {
        gentity_t* clone = &g_entities[client->cloneEnt];
        if (clone->inuse && clone->classname && !Q_stricmp(clone->classname, CHAMPION_CLONE_CLASS)) {
            client->cloneMode = 2;
            client->cloneUntil = level.time + 5000;
            /* Clone is advanced from G_ChampionTick; G_RunThink would require clone->think. */
            clone->nextthink = 0;
            clone->think = NULL;
            G_ChampionSetAngles(clone, client->ps.viewangles[PITCH], client->ps.viewangles[YAW],
                                client->ps.viewangles[ROLL]);
            /* Keep the current world position: remember the offset from the player
               so the clone follows every movement/jump while remaining visible. */
            VectorSubtract(clone->r.currentOrigin, client->ps.origin, client->cloneOffset);
            client->cloneLastTime = level.time;
            G_ChampionMessage(ent, "^2Mirror Clone: ^7synchronizing with your movement, aim, animations and weapon.");
            return;
        }
    }
    client->cloneEnt = 0;
    client->cloneMode = 0;
}

/* ------------------------------------------------------------------------- */
/* Nyx wall bounce and state cleanup                                          */

static void G_ChampionNyxWallTick(gentity_t* ent) {
    gclient_t* client = ent->client;
    vec3_t vel, dir, start, end;
    trace_t tr;
    float speed, dot;
    qboolean jumpHeld = (qboolean)(client->pers.cmd.upmove > 9);
    qboolean jumpPressed = (qboolean)(jumpHeld && !client->nyxJumpHeld);

    client->nyxJumpHeld = jumpHeld;
    if (client->champion != CHAMPION_NYX) {
        return;
    }
    if (!jumpPressed) {
        return;
    }
    if (client->ps.pm_type != PM_NORMAL || client->ps.groundEntityNum != ENTITYNUM_NONE) {
        return;
    }
    if (level.time < client->wallBounceTime || ent->waterlevel > 0) {
        return;
    }
    VectorCopy(client->ps.velocity, vel);
    vel[2] = 0.0f;
    speed = VectorLength(vel);
    if (speed < 130.0f) {
        return;
    }
    VectorScale(vel, 1.0f / speed, dir);
    VectorCopy(client->ps.origin, start);
    VectorMA(start, 26.0f, dir, end);
    trap_Trace(&tr, start, ent->r.mins, ent->r.maxs, end, ent->s.number, MASK_PLAYERSOLID);
    if (tr.fraction >= 1.0f || tr.entityNum != ENTITYNUM_WORLD || fabs(tr.plane.normal[2]) > 0.45f) {
        return;
    }
    dot = DotProduct(vel, tr.plane.normal);
    if (dot > -40.0f) {
        return;
    }
    /* Second jump press against a wall gives a single shelf-like bounce away/up.
       No wall cling, wallrun, hang or continuous wall interaction. */
    vel[0] -= 2.0f * dot * tr.plane.normal[0];
    vel[1] -= 2.0f * dot * tr.plane.normal[1];
    VectorScale(vel, 0.82f, vel);
    vel[0] += tr.plane.normal[0] * 260.0f;
    vel[1] += tr.plane.normal[1] * 260.0f;
    if (vel[2] < 270.0f) {
        vel[2] = 270.0f;
    }
    speed = VectorLength(vel);
    if (speed > 760.0f) {
        VectorScale(vel, 760.0f / speed, vel);
    }
    VectorCopy(vel, client->ps.velocity);
    client->wallBounceTime = level.time + 260;
    G_ChampionMessage(ent, "^2Wall Jump: ^7bounced off the wall.");
}

/* ------------------------------------------------------------------------- */
/* Tick, cleanup, spawn                                                       */

static void G_ChampionCleanupOwned(gentity_t* owner, qboolean includeDeployables) {
    int i;

    if (!owner) {
        return;
    }
    /* The piloted Peeker drone also restores the owner's seated/translucent
       state, so always tear it down on spawn/reset/champion-change/disconnect. */
    G_ChampionDroneEnd(owner, qtrue);
    for (i = 0; i < level.num_entities; i++) {
        gentity_t* e = &g_entities[i];
        qboolean match = qfalse;

        if (!e->inuse || e == owner || e->parent != owner || !e->classname) {
            continue;
        }
        if (!Q_stricmp(e->classname, CHAMPION_CLONE_CLASS) ||
            !Q_stricmp(e->classname, CHAMPION_PLASMA_CTRL) ||
            !Q_stricmp(e->classname, CHAMPION_PLASMA_SEG) ||
            !Q_stricmp(e->classname, CHAMPION_FIRE_CTRL) ||
            !Q_stricmp(e->classname, CHAMPION_FIRE_SEG) ||
            !Q_stricmp(e->classname, CHAMPION_ACID_CLASS) ||
            !Q_stricmp(e->classname, CHAMPION_BARRIER_CLASS)) {
            match = qtrue;
        } else if (!Q_stricmp(e->classname, CHAMPION_DRONE_CLASS) ||
                   (includeDeployables &&
                    (!Q_stricmp(e->classname, CHAMPION_TOTEM_CLASS) ||
                     !Q_stricmp(e->classname, CHAMPION_TURRET_CLASS)))) {
            match = qtrue;
        } else if (e->spawnflags == CHAMPION_ATHENA && !Q_stricmp(e->classname, "hook")) {
            match = qtrue;
        }
        if (match) {
            if (owner->client) {
                if (owner->client->cloneEnt == e->s.number) {
                    owner->client->cloneEnt = 0;
                    owner->client->cloneMode = 0;
                }
                if (owner->client->plasmaTrail == e->s.number) {
                    owner->client->plasmaTrail = 0;
                }
                if (owner->client->barrierEnt == e->s.number) {
                    owner->client->barrierEnt = 0;
                }
                if (owner->client->totemEnt == e->s.number) {
                    owner->client->totemEnt = 0;
                }
                if (owner->client->sentryEnt == e->s.number) {
                    owner->client->sentryEnt = 0;
                }
                if (owner->client->hook == e) {
                    owner->client->hook = NULL;
                }
            }
            G_FreeEntity(e);
        }
    }
    if (owner->client) {
        G_ChampionCloneDestroy((int)(owner - g_entities), qfalse, NULL);
        G_ChampionPlasmaClear(owner);
    }
}

void G_ChampionCleanupClient(int clientNum, qboolean includeDeployables) {
    gentity_t* ent;

    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }
    ent = &g_entities[clientNum];
    if (ent->client) {
        G_ChampionCloneDestroy(clientNum, qfalse, NULL);
    }
    G_ChampionCleanupOwned(ent, includeDeployables);
}

void G_ChampionClientSpawnCleanup(int clientNum) {
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }
    G_ChampionCleanupOwned(&g_entities[clientNum], qfalse);
}

static void G_ChampionResetFields(gclient_t* client) {
    if (!client) {
        return;
    }
    client->abilityReadyTime = 0;
    client->abilityBoostUntil = 0;
    client->timeResidualAmmo = 0;
    client->abilityCharges = 0;
    client->abilityMaxCharges = 0;
    client->abilityNextCharge = 0;
    client->abilityUseUntil = 0;
    client->ghostUntil = 0;
    client->ghostFrag = 0;
    client->barrierUntil = 0;
    client->rushUntil = 0;
    client->berserkUntil = 0;
    client->sightUntil = 0;
    client->sightNext = 0;
    client->plasmaTrail = 0;
    client->totemEnt = 0;
    client->sentryEnt = 0;
    client->barrierEnt = 0;
    client->burnUntil = 0;
    client->burnNext = 0;
    client->burnAttacker = -1;
    client->burnType = 0;
    client->ps.powerups[PW_INVIS] = 0;
    client->blinkUntil = 0;
    client->dualUntil = 0;
    client->wallBounceTime = 0;
    client->nyxJumpHeld = 0;
    client->barrierNextLaser = 0;
    client->cloneEnt = 0;
    client->cloneMode = 0;
    client->cloneUntil = 0;
    client->cloneLastTime = 0;
    VectorClear(client->cloneOffset);
    client->droneEnt = 0;
    client->dronePiloting = 0;
    client->droneNextShot = 0;
    client->droneShotCount = 0;
    client->droneStartTime = 0;
    VectorClear(client->droneAnchor);
    VectorClear(client->droneAnchorAngles);
    VectorClear(client->droneVelocity);
    client->lastForwardMove = 0;
    client->lastRightMove = 0;
    memset(client->lastTapTime, 0, sizeof(client->lastTapTime));
    client->dashReadyTime = 0;
    client->scalebearerSteps = 0;
    client->scalebearerStepTime = 0;
    client->scalebearerLastGround = 0;
    client->scalebearerHitTime = 0;
    client->scalebearerLastVictim = -1;
}

void G_ChampionOnDeath(gentity_t* ent) {
    gclient_t* client;

    if (!ent || !ent->client) {
        return;
    }
    client = ent->client;
    G_ChampionDroneEnd(ent, qtrue);
    G_ChampionCloneDestroy((int)(ent - g_entities), qfalse, NULL);
    G_ChampionPlasmaClear(ent);
    if (client->barrierEnt > 0 && client->barrierEnt < level.num_entities) {
        gentity_t* shield = &g_entities[client->barrierEnt];
        if (shield->inuse) {
            G_FreeEntity(shield);
        }
        client->barrierEnt = 0;
    }
    client->ghostUntil = 0;
    client->ghostFrag = 0;
    client->blinkUntil = 0;
    client->barrierUntil = 0;
    client->rushUntil = 0;
    client->berserkUntil = 0;
    client->dualUntil = 0;
    client->sightUntil = 0;
    client->sightNext = 0;
    client->abilityUseUntil = 0;
    client->burnUntil = 0;
    client->burnNext = 0;
    client->burnType = 0;
    client->ps.eFlags &= ~(EF_CHAMPION_INVIS70 | EF_CHAMPION_DUAL | EF_CHAMPION_HOVER);
    client->ps.powerups[PW_INVIS] = 0;
    client->ps.pm_flags &= ~(PMF_CHAMPION_GRAPPLE | PMF_CHAMPION_HOVER);
    G_ChampionRefreshStats(ent);
}

void G_ChampionOnChampionChanged(gentity_t* ent, int oldChampion) {
    gclient_t* client;

    if (!ent || !ent->client) {
        return;
    }
    client = ent->client;
    G_ChampionCleanupClient((int)(ent - g_entities), qtrue);
    G_ChampionResetFields(client);
    if (client->champion != oldChampion) {
        client->maxHealthBonus = 0;
    }
    G_ChampionSyncMaxHealth(client);
    if (ent->health > client->ps.stats[STAT_MAX_HEALTH]) {
        ent->health = client->ps.stats[STAT_MAX_HEALTH];
        ent->s.health = ent->health;
        client->ps.stats[STAT_HEALTH] = ent->health;
    }
    G_ChampionApplyMovement(client);
    G_ChampionInitAbility(client);
    G_ChampionRefreshStats(ent);
    if (g_champions.integer && BG_Champion(client->champion)->model &&
        client->announcedChampion != client->champion) {
        const championDef_t* champ = G_ClientChampion(client);
        client->announcedChampion = client->champion;
        trap_SendServerCommand(ent->s.number,
            va("print \"^3Champion: ^7%s ^3| Passive: ^7%s ^3| Ability: ^7%s\n\"",
               champ->name, champ->passiveName, champ->abilityName));
    }
}

void G_ChampionOnKill(gentity_t* attacker, gentity_t* victim) {
    gclient_t* client;
    int maxHealth;

    if (!g_champions.integer || !attacker || !attacker->client || attacker == victim) {
        return;
    }
    client = attacker->client;
    if (client->champion == CHAMPION_STROGG) {
        maxHealth = client->ps.stats[STAT_MAX_HEALTH];
        if (attacker->health > 0 && attacker->health < maxHealth) {
            attacker->health += 15;
            if (attacker->health > maxHealth) {
                attacker->health = maxHealth;
            }
            attacker->s.health = attacker->health;
            client->ps.stats[STAT_HEALTH] = attacker->health;
            G_ChampionMessage(attacker, "^2Stroyent: ^7+15 health from kill.");
        }
    }
}

void G_ChampionApplyMovement(gclient_t* client) {
    float accel;
    float hitbox;
    int clientNum;

    if (!client) {
        return;
    }
    if (!g_champions.integer) {
        client->ps.pm_flags &= ~(PMF_PROMODE | PMF_DOUBLE_JUMPED | PMF_CROUCH_SLIDE |
                                 PMF_CHAMPION_GRAPPLE | PMF_CHAMPION_HOVER);
        client->ps.eFlags &= ~(EF_CHAMPION_ACCEL_FAST | EF_CHAMPION_ACCEL_SLOW |
                               EF_CHAMPION_HITBOX_SMALL | EF_CHAMPION_HITBOX_LARGE |
                               EF_CHAMPION_RAMPJUMP | EF_CHAMPION_HOVER |
                               EF_CHAMPION_DUAL | EF_CHAMPION_INVIS70);
        return;
    }

    client->ps.pm_flags &= ~(PMF_PROMODE | PMF_DOUBLE_JUMPED | PMF_CROUCH_SLIDE |
                             PMF_CHAMPION_GRAPPLE | PMF_CHAMPION_HOVER);
    client->ps.eFlags &= ~(EF_CHAMPION_ACCEL_FAST | EF_CHAMPION_ACCEL_SLOW |
                           EF_CHAMPION_HITBOX_SMALL | EF_CHAMPION_HITBOX_LARGE |
                           EF_CHAMPION_RAMPJUMP | EF_CHAMPION_HOVER |
                           EF_CHAMPION_DUAL | EF_CHAMPION_INVIS70);

    accel = BG_ChampionAccelScale(client->champion);
    hitbox = BG_ChampionHitboxScale(client->champion);
    if (accel >= 1.04f) {
        client->ps.eFlags |= EF_CHAMPION_ACCEL_FAST;
    } else if (accel <= 0.97f) {
        client->ps.eFlags |= EF_CHAMPION_ACCEL_SLOW;
    }
    if (hitbox <= 0.97f) {
        client->ps.eFlags |= EF_CHAMPION_HITBOX_SMALL;
    } else if (hitbox >= 1.05f) {
        client->ps.eFlags |= EF_CHAMPION_HITBOX_LARGE;
    }
    if (client->champion == CHAMPION_ATHENA) {
        client->ps.eFlags |= EF_CHAMPION_RAMPJUMP;
    }
    if (client->champion == CHAMPION_BLINK) {
        client->ps.eFlags |= EF_CHAMPION_HOVER;
    }

    clientNum = (int)(client - level.clients);
    if (clientNum >= 0 && clientNum < MAX_CLIENTS) {
        gentity_t* ent = &g_entities[clientNum];

        if (client->ps.eFlags & EF_CHAMPION_HITBOX_SMALL) {
            ent->r.mins[0] = ent->r.mins[1] = -13.5f;
            ent->r.maxs[0] = ent->r.maxs[1] = 13.5f;
            ent->r.mins[2] = -21.0f;
            ent->r.maxs[2] = 29.0f;
        } else if (client->ps.eFlags & EF_CHAMPION_HITBOX_LARGE) {
            ent->r.mins[0] = ent->r.mins[1] = -17.0f;
            ent->r.maxs[0] = ent->r.maxs[1] = 17.0f;
            ent->r.mins[2] = -27.0f;
            ent->r.maxs[2] = 35.0f;
        } else {
            ent->r.mins[0] = ent->r.mins[1] = -15.0f;
            ent->r.maxs[0] = ent->r.maxs[1] = 15.0f;
            ent->r.mins[2] = -24.0f;
            ent->r.maxs[2] = 32.0f;
        }
    }

    switch (client->champion) {
        case CHAMPION_ANARKI:
        case CHAMPION_SORLAG:
            client->ps.pm_flags |= PMF_PROMODE;
            break;
        case CHAMPION_DOOM:
            client->ps.pm_flags |= PMF_DOUBLE_JUMPED;
            break;
        case CHAMPION_SLASH:
        case CHAMPION_STROGG:
            client->ps.pm_flags |= PMF_CROUCH_SLIDE;
            break;
        default:
            break;
    }

    if (client->champion != CHAMPION_SCALEBEARER) {
        client->scalebearerSteps = 0;
        client->scalebearerLastVictim = -1;
    }
}

void G_ChampionSpawn(gentity_t* ent) {
    const championDef_t* champ;
    gclient_t* client;

    if (!ent || !ent->client) {
        return;
    }
    client = ent->client;
    G_ChampionResetFields(client);
    G_ChampionSyncMaxHealth(client);
    G_ChampionInitAbility(client);

    champ = G_ClientChampion(client);
    client->healthRegenActive =
        (qboolean)(g_regenHealth.integer != 0 || champ->healthRegenDelay > 0);
    client->armorRegenActive =
        (qboolean)(g_regenArmor.integer != 0 || champ->armorRegenDelay > 0);
    if (client->healthRegenActive || client->armorRegenActive) {
        client->lasthurt_time[0] = level.time;
    }

    if (g_champions.integer && champ->model) {
        G_ChampionApplyMovement(client);
    }
    G_ChampionRefreshStats(ent);

    if (champ->model && client->announcedChampion != client->champion) {
        client->announcedChampion = client->champion;
        trap_SendServerCommand(ent->s.number,
            va("print \"^3Champion: ^7%s ^3| Passive: ^7%s ^3| Ability: ^7%s\n\"",
               champ->name, champ->passiveName, champ->abilityName));
    }
}

void G_ChampionTick(gentity_t* ent) {
    gclient_t* client;

    if (!ent || !ent->client || !g_champions.integer) {
        return;
    }
    client = ent->client;

    if (client->dronePiloting) {
        gentity_t* drone = G_ChampionFindOwnedDrone(ent);
        if (!drone || (drone->timestamp > 0 && level.time > drone->timestamp)) {
            if (drone) {
                G_ChampionMessage(ent, "^3Peeker: ^7drone expired. Control returned.");
            }
            G_ChampionDroneEnd(ent, qtrue);
        } else {
            G_ChampionDroneLockOwner(ent);
        }
    }

    if (client->abilityMaxCharges > 0 && client->abilityCharges < client->abilityMaxCharges &&
        client->abilityNextCharge > 0 && level.time >= client->abilityNextCharge) {
        int interval = G_ChampionCooldownInterval(client);
        if (interval < 1) {
            interval = 45000;
        }
        while (client->abilityCharges < client->abilityMaxCharges &&
               level.time >= client->abilityNextCharge) {
            client->abilityCharges++;
            if (client->abilityCharges < client->abilityMaxCharges) {
                client->abilityNextCharge += interval;
                if (client->abilityNextCharge <= level.time) {
                    client->abilityNextCharge = level.time + 1;
                }
            } else {
                client->abilityNextCharge = 0;
            }
        }
        client->abilityReadyTime = client->abilityNextCharge;
    }

    if (client->ghostUntil && level.time >= client->ghostUntil && !client->ghostFrag) {
        int i;
        client->ghostFrag = 1;
        client->ghostUntil = 0;
        client->ps.powerups[PW_INVIS] = 0;
        for (i = 0; i < level.maxclients; i++) {
            gentity_t* other = &g_entities[i];
            vec3_t delta;
            if (!other->inuse || !other->client || other == ent || other->health <= 0) {
                continue;
            }
            if (g_gametype.integer >= GT_TEAM && other->client->sess.sessionTeam == client->sess.sessionTeam) {
                continue;
            }
            VectorSubtract(other->client->ps.origin, client->ps.origin, delta);
            if (VectorLength(delta) < 60.0f) {
                G_Damage(other, ent, ent, NULL, client->ps.origin, 1000, 0, MOD_TELEFRAG);
            }
        }
        G_ChampionMessage(ent, "^2Ghost Walk: ^7returned to the arena.");
    }
    if (client->ghostUntil > 0 && level.time >= client->ghostUntil) {
        client->ghostUntil = 0;
        client->ghostFrag = 1;
        client->ps.powerups[PW_INVIS] = 0;
    }
    if (client->blinkUntil && level.time >= client->blinkUntil) {
        client->blinkUntil = 0;
        client->ps.eFlags &= ~EF_CHAMPION_INVIS70;
    }
    if (client->dualUntil && level.time >= client->dualUntil) {
        client->dualUntil = 0;
        client->ps.eFlags &= ~EF_CHAMPION_DUAL;
    }
    if (client->abilityBoostUntil && level.time >= client->abilityBoostUntil) {
        client->abilityBoostUntil = 0;
    }
    if (client->berserkUntil && level.time >= client->berserkUntil) {
        client->berserkUntil = 0;
    }
    if (client->rushUntil && level.time >= client->rushUntil) {
        client->rushUntil = 0;
    }

    if (client->sightUntil > level.time && level.time >= client->sightNext) {
        client->sightNext = level.time + 1000;
        G_ChampionSightPing(ent);
    }
    if (client->sightUntil && level.time >= client->sightUntil) {
        client->sightUntil = 0;
        client->sightNext = 0;
    }

    if (client->burnUntil > level.time) {
        if (level.time >= client->burnNext) {
            client->burnNext = level.time + 500;
            if (!((client->burnType == 1 && (client->champion == CHAMPION_DEATHKNIGHT || client->champion == CHAMPION_KHAN)) ||
                  (client->burnType == 2 && (client->champion == CHAMPION_SORLAG || client->champion == CHAMPION_KLESK ||
                                             client->champion == CHAMPION_TOXIN)))) {
                vec3_t point;
                gentity_t* att = NULL;
                VectorCopy(client->ps.origin, point);
                point[2] += 24.0f;
                if (client->burnAttacker >= 0 && client->burnAttacker < level.maxclients) {
                    att = &g_entities[client->burnAttacker];
                }
                G_Damage(ent, att, att, NULL, point, client->burnType == 1 ? 5 : 4,
                         DAMAGE_NO_KNOCKBACK, client->burnType == 1 ? MOD_LAVA : MOD_PLASMA_SPLASH);
                if (!ent->inuse || !ent->client || ent->health <= 0) {
                    return;
                }
            }
        }
    } else if (client->burnUntil) {
        client->burnUntil = 0;
        client->burnNext = 0;
        client->burnAttacker = -1;
        client->burnType = 0;
    }

    G_ChampionNyxWallTick(ent);
    G_ChampionMiningLaser(ent);

    if (client->cloneEnt > 0 && client->cloneEnt < level.num_entities &&
        g_entities[client->cloneEnt].inuse) {
        G_ChampionCloneThink(&g_entities[client->cloneEnt]);
        if (!ent->inuse || !ent->client || ent->health <= 0) {
            return;
        }
    }

    if (client->ps.stats[STAT_ARMOR] > BG_ChampionMaxArmor(client->champion)) {
        client->ps.stats[STAT_ARMOR] = BG_ChampionMaxArmor(client->champion);
        ent->s.armor = client->ps.stats[STAT_ARMOR];
    }
    G_ChampionUpdateStateFlags(client);
    G_ChampionRefreshStats(ent);
}

void G_ChampionInfo_f(gentity_t* ent) {
    const championDef_t* champ;

    if (!ent || !ent->client) {
        return;
    }
    champ = G_ClientChampion(ent->client);
    trap_SendServerCommand(ent->s.number, va("print \"^3Champion: ^7%s\n\"", champ->name));
    if (!champ->model) {
        G_ChampionMessage(ent, "Standard movement, no passive skill, no active ability.");
        G_ChampionMessage(ent, "Pick a champion model in the Champion Select menu.");
        return;
    }
    trap_SendServerCommand(ent->s.number,
        va("print \"^3Movement: ^7speed x%.2f | gravity x%.2f\n\"",
           champ->speedScale, champ->gravityScale));
    trap_SendServerCommand(ent->s.number,
        va("print \"^3Passive: ^7%s - %s\n\"", champ->passiveName, champ->passiveDesc));
    trap_SendServerCommand(ent->s.number,
        va("print \"^3Ability: ^7%s - %s\n\"", champ->abilityName, champ->abilityDesc));
    if (champ->abilityCooldown > 0) {
        if (BG_ChampionAbilityCharges(ent->client->champion) > 1) {
            trap_SendServerCommand(ent->s.number,
                va("print \"^3Charges: ^7%i (%.0f sec recharge each)\n\"",
                   BG_ChampionAbilityCharges(ent->client->champion), champ->abilityCooldown / 1000.0f));
        } else {
            trap_SendServerCommand(ent->s.number,
                va("print \"^3Cooldown: ^7%i seconds\n\"", champ->abilityCooldown / 1000));
        }
    }
    G_ChampionMessage(ent, "Use the \"ability\" command to activate (bind it in Settings > Controls).");
}

void G_ChampionAbility_f(gentity_t* ent) {
    const championDef_t* champ;
    gclient_t* client;
    qboolean used = qfalse;

    if (!ent || !ent->client || ent->client->pers.connected != CON_CONNECTED) {
        return;
    }
    if (!g_characterAbilities.integer) {
        G_ChampionMessage(ent, "^1Champion abilities are disabled on this server.");
        return;
    }
    client = ent->client;
    if (ent->health <= 0 || client->ps.pm_type == PM_DEAD ||
        client->ps.pm_type == PM_SPECTATOR || client->ps.pm_type == PM_INTERMISSION ||
        client->ps.pm_type == PM_FREEZE || client->ps.pm_type == PM_TUTORIAL ||
        client->sess.sessionTeam == TEAM_SPECTATOR) {
        return;
    }

    champ = G_ClientChampion(client);
    if (champ->ability == CHAMPION_ABILITY_NONE) {
        G_ChampionMessage(ent, "^3Your champion has no active ability.");
        return;
    }

    /* Second-press / toggled actions bypass the charge check. */
    if (champ->ability == CHAMPION_ABILITY_ORB && G_RangerOrbActive(ent)) {
        G_RangerOrbAbility(ent);
        G_ChampionRefreshStats(ent);
        return;
    }
    if (champ->ability == CHAMPION_ABILITY_PLASMA && client->plasmaTrail > 0 &&
        client->plasmaTrail < level.num_entities && g_entities[client->plasmaTrail].inuse) {
        G_ChampionPlasmaDetonate(ent);
        G_ChampionRefreshStats(ent);
        return;
    }
    if (champ->ability == CHAMPION_ABILITY_DRONE &&
        (client->dronePiloting || G_ChampionFindOwnedDrone(ent))) {
        G_ChampionDroneReactivation(ent);
        G_ChampionRefreshStats(ent);
        return;
    }
    if (champ->ability == CHAMPION_ABILITY_CLONE && client->cloneEnt > 0 &&
        client->cloneEnt < level.num_entities && g_entities[client->cloneEnt].inuse) {
        G_ChampionCloneSync(ent);
        G_AddEvent(ent, EV_CHAMPION_ABILITY, client->champion);
        return;
    }
    if (champ->ability == CHAMPION_ABILITY_GRAPPLE && client->hook &&
        (client->ps.pm_flags & PMF_GRAPPLE_PULL)) {
        G_ChampionAthenaGrappleSwing(ent);
        G_AddEvent(ent, EV_CHAMPION_ABILITY, client->champion);
        G_ChampionRefreshStats(ent);
        return;
    }

    if (client->abilityCharges <= 0) {
        if (client->abilityNextCharge > level.time) {
            int remaining = (client->abilityNextCharge - level.time + 999) / 1000;
            trap_SendServerCommand(ent->s.number,
                va("print \"^3Ability: ^7recharging (%i s).\n\"", remaining));
        } else {
            G_ChampionMessage(ent, "^3Ability not ready.");
        }
        return;
    }

    switch (champ->ability) {
        case CHAMPION_ABILITY_ORB:
            G_RangerOrbAbility(ent);
            used = qtrue;
            break;
        case CHAMPION_ABILITY_INJECTION:
            used = G_ChampionInjection(ent);
            break;
        case CHAMPION_ABILITY_GHOST:
            used = G_ChampionGhost(ent);
            break;
        case CHAMPION_ABILITY_PHASE:
            used = G_ChampionPhase(ent);
            break;
        case CHAMPION_ABILITY_PLASMA:
            used = G_ChampionPlasmaStart(ent);
            break;
        case CHAMPION_ABILITY_GRAPPLE:
            used = G_ChampionAthenaGrappleLaunch(ent);
            break;
        case CHAMPION_ABILITY_SIGHT:
            used = G_ChampionSight(ent);
            break;
        case CHAMPION_ABILITY_TOTEM:
            used = G_ChampionTotem(ent);
            break;
        case CHAMPION_ABILITY_DUAL:
            used = G_ChampionDual(ent);
            break;
        case CHAMPION_ABILITY_BERSERK:
            used = G_ChampionBerserk(ent);
            break;
        case CHAMPION_ABILITY_DRONE:
            used = G_ChampionDroneDeploy(ent);
            break;
        case CHAMPION_ABILITY_FLAME:
            used = G_ChampionFlame(ent);
            break;
        case CHAMPION_ABILITY_TURRET:
            used = G_ChampionSentry(ent, 125, 10, 0, CHAMPION_TURRET_CLASS);
            break;
        case CHAMPION_ABILITY_ACID:
            used = G_ChampionAcid(ent);
            break;
        case CHAMPION_ABILITY_BARRIER:
            used = G_ChampionBarrier(ent);
            break;
        case CHAMPION_ABILITY_RUSH:
            used = G_ChampionRush(ent);
            break;
        case CHAMPION_ABILITY_GRENADES:
            used = G_ChampionGrenades(ent);
            break;
        case CHAMPION_ABILITY_STIM:
            G_ChampionStim(ent);
            used = qtrue;
            break;
        case CHAMPION_ABILITY_FORTIFY:
            G_ChampionFortify(ent);
            used = qtrue;
            break;
        case CHAMPION_ABILITY_SCAN:
            used = G_ChampionScan(ent);
            break;
        case CHAMPION_ABILITY_CLONE:
            used = G_ChampionClone(ent);
            break;
        default:
            break;
    }

    if (!used) {
        G_ChampionRefreshStats(ent);
        return;
    }

    G_ChampionConsumeCharge(ent);
    client->abilityUseUntil = level.time + 700;
    if (client->ps.pm_type == PM_NORMAL && client->ps.torsoTimer <= 0) {
        client->ps.torsoAnim = ((client->ps.torsoAnim & ANIM_TOGGLEBIT) ^ ANIM_TOGGLEBIT) | TORSO_ATTACK;
        client->ps.torsoTimer = 400;
    }
    G_AddEvent(ent, EV_CHAMPION_ABILITY, client->champion);
    G_ChampionRefreshStats(ent);
}
