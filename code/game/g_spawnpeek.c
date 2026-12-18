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
Spawn peek / item timers (server side).

The server owns the spawn list, the item list and the item respawn clocks.
Geometry is streamed once per request, chunked to keep every server command
comfortably below the ~1024 byte limit:

    speekg <part> c <ratio*1000> <minDist> <enemyRatio*1000> \
           p <x> <y> <z> <yaw> <kind> \
           i <x> <y> <z> <itemIndex> ...
    speekgen
    speekp <n> <idx> <prob*1000> ...     (optional hint, client recomputes)
    speeki <n> <idx> <ms> ...            (remaining respawn time, -1 none)
    speekoff

Client -> server: spawnpeek 1 | spawnpeek 0
*/

#include "g_local.h"

#define SPEEK_MAX_SPOTS      512
#define SPEEK_MAX_ITEMS      512
#define SPEEK_MAX_CANDIDATES 26
#define SPEEK_UPDATE_MSEC    150
#define SPEEK_CHUNK          820

typedef struct {
    gentity_t* spot;
    int index;
    float dist;
} speekCandidate_t;

typedef struct {
    qboolean enabled;
    qboolean geomSent;
    int nextUpdate;
} speekClient_t;

static speekClient_t speekClients[MAX_CLIENTS];
static int speekLevelTime;

static gentity_t* speekSpots[SPEEK_MAX_SPOTS];
static int speekNumSpots;

static gentity_t* speekItems[SPEEK_MAX_ITEMS];
static int speekNumItems;

/* 0 = deathmatch, 1 = red team, 2 = blue team */
static int SPE_SpawnKind(const char* classname) {
    if (!classname) {
        return -1;
    }
    if (!Q_stricmp(classname, "info_player_deathmatch")) {
        return 0;
    }
    if (!Q_stricmp(classname, "team_CTF_redplayer") || !Q_stricmp(classname, "team_CTF_redspawn")) {
        return 1;
    }
    if (!Q_stricmp(classname, "team_CTF_blueplayer") || !Q_stricmp(classname, "team_CTF_bluespawn")) {
        return 2;
    }
    return -1;
}

static qboolean SPE_HasKind(int kind) {
    int i;

    for (i = 0; i < speekNumSpots; i++) {
        if (SPE_SpawnKind(speekSpots[i]->classname) == kind) {
            return qtrue;
        }
    }
    return qfalse;
}

static qboolean SPE_IsTeamSpawnGametype(int gt) {
    return (qboolean)((gt >= GT_CA && gt <= GT_AD) || gt == GT_WIPEOUT || gt == GT_SLIPGATE);
}

static void SPE_BuildLists(void) {
    int i;

    speekNumSpots = 0;
    speekNumItems = 0;

    for (i = 0; i < level.num_entities; i++) {
        gentity_t* ent = &g_entities[i];
        int kind;

        if (!ent->inuse || !ent->classname) {
            continue;
        }

        kind = SPE_SpawnKind(ent->classname);
        if (kind >= 0) {
            if (speekNumSpots < SPEEK_MAX_SPOTS && !(ent->spawnflags & 2)) {
                speekSpots[speekNumSpots++] = ent;
            }
            continue;
        }

        if (speekNumItems < SPEEK_MAX_ITEMS && ent->item && ent->s.eType == ET_ITEM &&
            !(ent->flags & FL_DROPPED_ITEM)) {
            int itemIndex = (int)(ent->item - bg_itemlist);

            if (itemIndex >= 0 && itemIndex < bg_numItems) {
                speekItems[speekNumItems++] = ent;
            }
        }
    }
}

/*
Same team/initial resolution as SelectClientSpawnPoint() in g_client.c for the
regular spawn path. Spectators have no respawn state of their own, so they are
treated as a normal (non-initial) respawn for the purpose of the probabilities.
*/
static void SPE_ResolveMode(gentity_t* ent, int* team, int* otherTeam, qboolean* initial) {
    int gt = g_gametype.integer;
    qboolean teamSpawns = SPE_IsTeamSpawnGametype(gt);
    qboolean spectator;

    *team = 0;
    *otherTeam = 0;
    *initial = qfalse;

    if (!ent || !ent->client) {
        return;
    }

    spectator = (qboolean)(ent->client->sess.sessionTeam == TEAM_SPECTATOR ||
                           ent->client->ps.pm_type == PM_SPECTATOR);
    if (!spectator) {
        if (gt == GT_DUEL && !ent->client->pers.initialSpawn) {
            *initial = qtrue;
        }
        if (level.mapIsTrainingMap) {
            if (level.warmupTime && !ent->client->pers.initialSpawn) {
                *initial = qtrue;
            } else if (!level.warmupTime) {
                *initial = qfalse;
            }
        }
        if (teamSpawns) {
            if (ent->client->pers.teamState.state == TEAM_BEGIN ||
                ((gt == GT_AD || gt == GT_WIPEOUT || gt == GT_SLIPGATE) && !level.warmupTime)) {
                *initial = qtrue;
            }
        }
    }

    if (!teamSpawns) {
        return;
    }

    *team = (ent->client->sess.sessionTeam == TEAM_RED) ? TEAM_RED : TEAM_BLUE;
    if (gt == GT_FREEZE || gt == GT_DOMINATION) {
        *otherTeam = *team;
    } else {
        *otherTeam = (*team == TEAM_RED) ? TEAM_BLUE : TEAM_RED;
    }
}

/*
Mirror of the per-spot filters in SelectSpawnSpot() for the regular spawn path.
Training maps use the flags&3 rule for normal spawns (the warmup initial case is
handled separately before the candidate loop).
*/
static qboolean SPE_SpotEligible(gentity_t* spot, const char* classname, int team, qboolean initial) {
    if (!spot || !spot->classname || Q_stricmp(spot->classname, classname)) {
        return qfalse;
    }
    if (spot->spawnflags & 2) {
        return qfalse;
    }
    if (level.mapIsTrainingMap) {
        if (spot->spawnflags & 3) {
            return qfalse;
        }
    }
    if (!team && initial && !(spot->spawnflags & 1)) {
        return qfalse;
    }
    return qtrue;
}

static void SPE_UniformClass(const char* classname, int team, qboolean initial, float* probs) {
    int i;
    int total = 0;

    for (i = 0; i < speekNumSpots; i++) {
        if (SPE_SpotEligible(speekSpots[i], classname, team, initial)) {
            total++;
        }
    }
    if (!total) {
        return;
    }

    for (i = 0; i < speekNumSpots; i++) {
        if (SPE_SpotEligible(speekSpots[i], classname, team, initial)) {
            probs[i] = 1.0f / (float)total;
        }
    }
}

/*
Mirror of SelectSpawnSpot() for the regular (non domination, non special
training warmup) path. Fills probs[] indexed like speekSpots[].
Returns qtrue if the classname had at least one eligible spawn.
*/
static qboolean SPE_Compute(gentity_t* ent, int team, int otherTeam, qboolean initial, int mode, float* probs) {
    speekCandidate_t list[SPEEK_MAX_CANDIDATES];
    const char* classname;
    float ratio;
    float weight;
    float dist;
    float nearest;
    float threshold;
    int numSpots;
    int numCandidates;
    int count;
    int i;
    int k;
    int r;
    int pickCounts[SPEEK_MAX_CANDIDATES];

    (void)ent;
    memset(probs, 0, sizeof(float) * speekNumSpots);

    if (team == TEAM_RED) {
        classname = initial ? "team_CTF_redplayer" : "team_CTF_redspawn";
    } else if (team == TEAM_BLUE) {
        classname = initial ? "team_CTF_blueplayer" : "team_CTF_bluespawn";
    } else {
        classname = "info_player_deathmatch";
    }

    ratio = g_spawnRandomRatio.value;
    if (ratio < 0.1f) {
        ratio = 0.1f;
    } else if (ratio > 1.0f) {
        ratio = 1.0f;
    }

    /* training warmup: SelectSpawnSpot returns the first matching human spot */
    if (level.mapIsTrainingMap && level.warmupTime && initial) {
        for (i = 0; i < speekNumSpots; i++) {
            gentity_t* spot = speekSpots[i];

            if (!Q_stricmp(spot->classname, classname) && (spot->spawnflags & 1)) {
                probs[i] = 1.0f;
                return qtrue;
            }
        }
        /* no initial spawn spot: SelectSpawnSpot retries with initial = false */
        initial = qfalse;
        if (team == TEAM_RED) {
            classname = "team_CTF_redspawn";
        } else if (team == TEAM_BLUE) {
            classname = "team_CTF_bluespawn";
        } else {
            classname = "info_player_deathmatch";
        }
    }

    numSpots = 0;
    numCandidates = 3;
    count = 0;

    for (i = 0; i < speekNumSpots && count < SPEEK_MAX_CANDIDATES; i++) {
        gentity_t* spot = speekSpots[i];

        if (!SPE_SpotEligible(spot, classname, team, initial)) {
            continue;
        }

        numSpots++;
        numCandidates = (int)ceil(numSpots * ratio);
        if (numCandidates > SPEEK_MAX_CANDIDATES) {
            numCandidates = SPEEK_MAX_CANDIDATES;
        } else if (numCandidates < 3) {
            numCandidates = 3;
        }

        threshold = (count >= numCandidates && count >= 5) ? list[count - 1].dist : 0.0f;

        nearest = -1.0f;
        for (k = 0; k < level.maxclients; k++) {
            gclient_t* cl = g_entities[k].client;

            if (!cl || cl->pers.connected == CON_DISCONNECTED ||
                cl->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR || cl->ps.stats[STAT_HEALTH] <= 0) {
                continue;
            }

            weight = 1.0f;
            if (otherTeam && cl->ps.persistant[PERS_TEAM] == otherTeam) {
                if (g_enemyTeamRespawnRatio.value == 0) {
                    continue;
                }
                weight = g_enemyTeamRespawnRatio.value;
            }

            dist = (float)fabs(spot->s.origin[0] - cl->ps.origin[0]);
            if ((float)fabs(spot->s.origin[1] - cl->ps.origin[1]) > dist) {
                dist = (float)fabs(spot->s.origin[1] - cl->ps.origin[1]);
            }
            if ((float)fabs(spot->s.origin[2] - cl->ps.origin[2]) > dist) {
                dist = (float)fabs(spot->s.origin[2] - cl->ps.origin[2]);
            }
            dist *= weight;

            if (nearest == -1.0f || dist < nearest) {
                nearest = dist;
                if (threshold != 0.0f && dist <= threshold) {
                    break;
                }
            }
        }

        if (level.mapIsTrainingMap && nearest == -1.0f) {
            nearest = 1.0f;
        }

        if (nearest > threshold && count < SPEEK_MAX_CANDIDATES) {
            for (k = count; k > 0 && list[k - 1].dist < nearest; k--) {
                list[k] = list[k - 1];
            }
            list[k].spot = spot;
            list[k].index = i;
            list[k].dist = nearest;
            count++;
        }
    }

    if (!count) {
        if (numSpots) {
            SPE_UniformClass(classname, team, initial, probs);
        }
        return (qboolean)(numSpots > 0);
    }

    if (numCandidates > count) {
        numCandidates = count;
    }

    if (mode) {
        while (numCandidates > 0 && list[numCandidates - 1].dist < (float)g_spawnMinDistance.integer) {
            numCandidates--;
        }
        if (!numCandidates) {
            if (mode == 2) {
                /* the engine call would return NULL and fall back to another
                   classname/team; approximate that chain with a uniform pick
                   over this classname's eligible spots */
                SPE_UniformClass(classname, team, initial, probs);
                return (qboolean)(numSpots > 0);
            }
            numCandidates = 1;
        }
    }

    /*
    The engine rolls `(rand() & 0x7fff) / 32767.0 * numCandidates` and clamps
    the result to count - 1. Walk the whole rand() range to get the exact
    per-slot weights instead of assuming a uniform pick.
    */
    memset(pickCounts, 0, sizeof(pickCounts));
    for (r = 0; r < 0x8000; r++) {
        int pick = (int)((r / 32767.0) * numCandidates);

        if (pick >= count) {
            pick = count - 1;
        }
        if (pick < 0) {
            pick = 0;
        }
        pickCounts[pick]++;
    }

    for (i = 0; i < numCandidates; i++) {
        probs[list[i].index] = pickCounts[i] / 32768.0f;
    }
    return (qboolean)(numSpots > 0);
}

static void SPE_FlushGeomChunk(int clientNum, int* part, char* payload, int* len) {
    if (*len <= 0) {
        return;
    }
    trap_SendServerCommand(clientNum, va("speekg %d %s", (*part)++, payload));
    payload[0] = '\0';
    *len = 0;
}

static const char* SPE_LocationTag(const vec3_t origin, char* buf, int size) {
    float best = 640.0f * 640.0f;
    const char* bestName = NULL;
    qboolean lastUnderscore = qfalse;
    int i;
    int n = 0;

    for (i = 0; i < level.num_entities; i++) {
        gentity_t* ent = &g_entities[i];
        float dx;
        float dy;
        float d2;

        if (!ent->inuse || !ent->classname || Q_stricmp(ent->classname, "target_location") || !ent->message) {
            continue;
        }
        dx = ent->s.origin[0] - origin[0];
        dy = ent->s.origin[1] - origin[1];
        d2 = dx * dx + dy * dy;
        if (d2 < best) {
            best = d2;
            bestName = ent->message;
        }
    }

    buf[0] = '\0';
    if (!bestName) {
        return buf;
    }

    while (*bestName && n < size - 1) {
        unsigned char c = (unsigned char)*bestName++;

        if (c == '^' && *bestName) {
            bestName++;
            continue;
        }
        if (c <= ' ' || c > '~' || c == '_') {
            if (!lastUnderscore && n > 0 && n < size - 2) {
                buf[n++] = '_';
                lastUnderscore = qtrue;
            }
            continue;
        }
        buf[n++] = (char)c;
        lastUnderscore = qfalse;
    }
    while (n > 0 && buf[n - 1] == '_') {
        n--;
    }
    buf[n] = '\0';
    return buf;
}

static void SPE_SendGeometry(int clientNum) {
    char payload[SPEEK_CHUNK];
    char record[160];
    int len = 0;
    int part = 0;
    int recordLen;
    int i;

    payload[0] = '\0';

    /* rules record: the client uses the same numbers for its local analysis */
    recordLen = Com_sprintf(record, sizeof(record), "c %d %d %d ",
                            (int)(g_spawnRandomRatio.value * 1000.0f + 0.5f),
                            g_spawnMinDistance.integer,
                            (int)(g_enemyTeamRespawnRatio.value * 1000.0f + 0.5f));
    if (recordLen >= (int)sizeof(record)) {
        recordLen = sizeof(record) - 1;
    }
    memcpy(payload + len, record, recordLen);
    len += recordLen;
    payload[len] = '\0';

    for (i = 0; i < speekNumSpots; i++) {
        gentity_t* spot = speekSpots[i];
        int kind = SPE_SpawnKind(spot->classname);
        char loc[14];

        if (kind < 0) {
            kind = 0;
        }

        SPE_LocationTag(spot->s.origin, loc, sizeof(loc));

        recordLen = Com_sprintf(record, sizeof(record), "p %f %f %f %f %d %s ",
                                spot->s.origin[0], spot->s.origin[1], spot->s.origin[2],
                                spot->s.angles[YAW], kind, loc[0] ? loc : "-");
        if (recordLen >= (int)sizeof(record)) {
            recordLen = sizeof(record) - 1;
        }

        if (len + recordLen >= (int)sizeof(payload)) {
            SPE_FlushGeomChunk(clientNum, &part, payload, &len);
        }

        memcpy(payload + len, record, recordLen);
        len += recordLen;
        payload[len] = '\0';
    }

    for (i = 0; i < speekNumItems; i++) {
        gentity_t* item = speekItems[i];
        int itemIndex = (int)(item->item - bg_itemlist);

        recordLen = Com_sprintf(record, sizeof(record), "i %f %f %f %d ",
                                item->s.pos.trBase[0], item->s.pos.trBase[1],
                                item->s.pos.trBase[2], itemIndex);
        if (recordLen >= (int)sizeof(record)) {
            recordLen = sizeof(record) - 1;
        }

        if (len + recordLen >= (int)sizeof(payload)) {
            SPE_FlushGeomChunk(clientNum, &part, payload, &len);
        }

        memcpy(payload + len, record, recordLen);
        len += recordLen;
        payload[len] = '\0';
    }

    SPE_FlushGeomChunk(clientNum, &part, payload, &len);

    trap_SendServerCommand(clientNum, "speekgen");

    if (trap_Cvar_VariableIntegerValue("developer")) {
        G_Printf("spawnpeek: sent %d spawn spots and %d items to client %d\n", speekNumSpots,
                 speekNumItems, clientNum);
    }
}

static void SPE_SendUpdate(int clientNum, gentity_t* ent) {
    static float probsRed[SPEEK_MAX_SPOTS];
    static float probsBlue[SPEEK_MAX_SPOTS];
    static float probsFFA[SPEEK_MAX_SPOTS];
    char payload[SPEEK_CHUNK];
    char pair[48];
    int gt = g_gametype.integer;
    int team;
    int otherTeam;
    int mode;
    int num;
    int len;
    int i;
    int pairLen;
    qboolean initial;
    qboolean teamSpawns;
    qboolean hasTeams;
    qboolean sameTeam;

    SPE_ResolveMode(ent, &team, &otherTeam, &initial);
    (void)team;
    (void)otherTeam;

    teamSpawns = SPE_IsTeamSpawnGametype(gt);
    hasTeams = (qboolean)(SPE_HasKind(1) || SPE_HasKind(2));
    mode = level.mapIsTrainingMap ? 1 : 2;

    memset(probsRed, 0, sizeof(probsRed));
    memset(probsBlue, 0, sizeof(probsBlue));
    memset(probsFFA, 0, sizeof(probsFFA));

    if (teamSpawns && hasTeams) {
        sameTeam = (qboolean)(gt == GT_FREEZE || gt == GT_DOMINATION);

        /* compute both sides so a spectator sees the whole picture */
        SPE_Compute(ent, TEAM_RED, sameTeam ? TEAM_RED : TEAM_BLUE, initial, mode, probsRed);
        SPE_Compute(ent, TEAM_BLUE, sameTeam ? TEAM_BLUE : TEAM_RED, initial, mode, probsBlue);
    } else {
        /* non-team modes, or team gametypes on maps without team spawns
           (Domination/training style fallback) use the deathmatch spawns */
        SPE_Compute(ent, 0, 0, teamSpawns ? qfalse : initial, mode, probsFFA);
    }

    /* optional server probability hint, chunked so no command gets near 1 KiB */
    len = 0;
    num = 0;
    payload[0] = '\0';

    for (i = 0; i < speekNumSpots; i++) {
        int kind;
        float prob;

        kind = SPE_SpawnKind(speekSpots[i]->classname);
        if (teamSpawns && hasTeams) {
            if (kind == 1) {
                prob = probsRed[i];
            } else if (kind == 2) {
                prob = probsBlue[i];
            } else {
                prob = 0.0f;
            }
        } else {
            prob = (kind == 0) ? probsFFA[i] : 0.0f;
        }

        if (prob <= 0.0f) {
            continue;
        }

        pairLen = Com_sprintf(pair, sizeof(pair), " %d %d", i, (int)(prob * 1000.0f + 0.5f));
        if (pairLen >= (int)sizeof(pair)) {
            pairLen = sizeof(pair) - 1;
        }
        if (len + pairLen >= (int)sizeof(payload)) {
            trap_SendServerCommand(clientNum, va("speekp %d%s", num, payload));
            len = 0;
            num = 0;
            payload[0] = '\0';
        }
        memcpy(payload + len, pair, pairLen);
        len += pairLen;
        payload[len] = '\0';
        num++;
    }

    trap_SendServerCommand(clientNum, va("speekp %d%s", num, payload));

    /* item respawn clocks, sent every update tick */
    len = 0;
    num = 0;
    payload[0] = '\0';

    for (i = 0; i < speekNumItems; i++) {
        gentity_t* item = speekItems[i];
        int remaining = -1;

        if (item->nextthink && item->think == RespawnItem) {
            remaining = item->nextthink - level.time;
            if (remaining < 0) {
                remaining = 0;
            }
        }

        pairLen = Com_sprintf(pair, sizeof(pair), " %d %d", i, remaining);
        if (pairLen >= (int)sizeof(pair)) {
            pairLen = sizeof(pair) - 1;
        }
        if (len + pairLen >= (int)sizeof(payload)) {
            trap_SendServerCommand(clientNum, va("speeki %d%s", num, payload));
            len = 0;
            num = 0;
            payload[0] = '\0';
        }
        memcpy(payload + len, pair, pairLen);
        len += pairLen;
        payload[len] = '\0';
        num++;
    }

    if (num) {
        trap_SendServerCommand(clientNum, va("speeki %d%s", num, payload));
    }
}

void Cmd_SpawnPeek_f(gentity_t* ent) {
    char arg[16];
    int clientNum;

    if (!ent || !ent->client) {
        return;
    }
    if (ent->client->pers.connected != CON_CONNECTED) {
        return;
    }

    clientNum = (int)(ent - g_entities);
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }

    trap_Argv(1, arg, sizeof(arg));

    if (arg[0] == '0') {
        speekClients[clientNum].enabled = qfalse;
        speekClients[clientNum].geomSent = qfalse;
        speekClients[clientNum].nextUpdate = 0;
        trap_SendServerCommand(clientNum, "speekoff");
        trap_SendServerCommand(clientNum, "print \"^5spawnpeek^7: off\n\"");
        return;
    }

    /*
    Spectators always get the analyser. A player in the match gets it only
    when the server has cheats enabled.
    */
    if (ent->client->sess.sessionTeam != TEAM_SPECTATOR && ent->client->ps.pm_type != PM_SPECTATOR) {
        if (!trap_Cvar_VariableIntegerValue("sv_cheats")) {
            speekClients[clientNum].enabled = qfalse;
            speekClients[clientNum].geomSent = qfalse;
            speekClients[clientNum].nextUpdate = 0;
            trap_SendServerCommand(clientNum, "speekoff");
            trap_SendServerCommand(clientNum,
                                   "print \"^5spawnpeek^7: requires sv_cheats 1 while in the match\n\"");
            return;
        }
    }

    speekClients[clientNum].enabled = qtrue;
    speekClients[clientNum].geomSent = qfalse;
    speekClients[clientNum].nextUpdate = 0;

    trap_SendServerCommand(clientNum, "print \"^5spawnpeek^7: on, analysing spawn points\n\"");

    if (trap_Cvar_VariableIntegerValue("developer")) {
        G_Printf("spawnpeek: client %d requested the spawn feed\n", clientNum);
    }
}

void G_SpawnPeekFrame(void) {
    qboolean any = qfalse;
    int i;

    /* level.time rewind means map change/restart: drop every feed */
    if (level.time < speekLevelTime) {
        for (i = 0; i < MAX_CLIENTS; i++) {
            if (speekClients[i].enabled) {
                trap_SendServerCommand(i, "speekoff");
            }
        }
        memset(speekClients, 0, sizeof(speekClients));
    }
    speekLevelTime = level.time;

    if (level.restarted || !level.num_entities) {
        return;
    }

    for (i = 0; i < level.maxclients && i < MAX_CLIENTS; i++) {
        gentity_t* ent = &g_entities[i];

        if (!speekClients[i].enabled) {
            continue;
        }

        if (!ent->client || ent->client->pers.connected != CON_CONNECTED) {
            if (ent->client) {
                trap_SendServerCommand(i, "speekoff");
            }
            speekClients[i].enabled = qfalse;
            speekClients[i].geomSent = qfalse;
            continue;
        }

        /* a player who joined the match on a cheats-off server loses the feed;
           spectators keep it */
        if (!trap_Cvar_VariableIntegerValue("sv_cheats") &&
            ent->client->sess.sessionTeam != TEAM_SPECTATOR &&
            ent->client->ps.pm_type != PM_SPECTATOR) {
            speekClients[i].enabled = qfalse;
            speekClients[i].geomSent = qfalse;
            trap_SendServerCommand(i, "speekoff");
            continue;
        }

        any = qtrue;
    }

    if (!any) {
        return;
    }

    SPE_BuildLists();

    for (i = 0; i < level.maxclients && i < MAX_CLIENTS; i++) {
        gentity_t* ent = &g_entities[i];

        if (!speekClients[i].enabled) {
            continue;
        }

        if (!speekClients[i].geomSent) {
            SPE_SendGeometry(i);
            speekClients[i].geomSent = qtrue;
            speekClients[i].nextUpdate = 0;
        }

        if (level.time >= speekClients[i].nextUpdate) {
            SPE_SendUpdate(i, ent);
            speekClients[i].nextUpdate = level.time + SPEEK_UPDATE_MSEC;
        }
    }
}
