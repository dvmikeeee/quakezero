/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.
Copyright (C) 2025 ioquakezero contributors

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2, or (at your
option) any later version.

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
Spawn peek (server side).

The probability table produced here is computed with exactly the same
math as SelectSpawnSpot() in g_client.c, so what the client renders is
the real distribution the engine rolls against when a player respawns.
On top of that the module streams the remaining respawn time of every
map item, which the client draws as a ghost item plus a countdown.

Wire format (server -> client, reliable server commands):

  speekg <part> p <x> <y> <z> <yaw> i <x> <y> <z> <item> ...
      static geometry, records are never split between chunks
  speekgen
      geometry transfer finished
  speekp <n> <spotIndex> <permille> ...
      per spot spawn probability (0..1000)
  speeki <n> <itemIndex> <ms> ...
      remaining respawn time in milliseconds for absent items
  speekoff
      feature disabled, client drops all state

Client -> server:  spawnpeek 1 | spawnpeek 0
*/

#include "g_local.h"

#define SPEEK_MAX_LIST      64
#define SPEEK_MAX_SPOTS     512
#define SPEEK_MAX_ITEMS     512
#define SPEEK_MAX_CANDIDATES 26
#define SPEEK_UPDATE_MSEC   150
#define SPEEK_CHUNK         820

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

static const char* speekSpawnClassnames[] = {
    "info_player_deathmatch",
    "team_CTF_redplayer",
    "team_CTF_blueplayer",
    "team_CTF_redspawn",
    "team_CTF_bluespawn",
};

static void SPE_BuildLists(void) {
    int i;
    int c;

    speekNumSpots = 0;
    speekNumItems = 0;

    for (i = 0; i < level.num_entities; i++) {
        gentity_t* ent = &g_entities[i];

        if (!ent->inuse || !ent->classname) {
            continue;
        }

        if (speekNumSpots < SPEEK_MAX_SPOTS) {
            for (c = 0; c < (int)ARRAY_LEN(speekSpawnClassnames); c++) {
                if (!Q_stricmp(ent->classname, speekSpawnClassnames[c])) {
                    speekSpots[speekNumSpots++] = ent;
                    break;
                }
            }
        }

        if (speekNumItems < SPEEK_MAX_ITEMS && ent->item && ent->s.eType == ET_ITEM &&
            !(ent->flags & FL_DROPPED_ITEM)) {
            speekItems[speekNumItems++] = ent;
        }
    }
}

/*
Same team/initial resolution as SelectClientSpawnPoint() in g_client.c.
Domination and training maps pick spots with different code paths and are
not covered here; the caller skips them.
*/
static void SPE_ResolveMode(gentity_t* ent, int* team, int* otherTeam, qboolean* initial) {
    int gt = g_gametype.integer;
    qboolean teamSpawns = (qboolean)(gt >= GT_CA && gt <= GT_AD);

    *team = 0;
    *otherTeam = 0;
    *initial = qfalse;

    if (gt == GT_DUEL && !ent->client->pers.initialSpawn) {
        *initial = qtrue;
    }

    if (!teamSpawns) {
        return;
    }

    if (ent->client->pers.teamState.state == TEAM_BEGIN || (gt == GT_AD && !level.warmupTime)) {
        *initial = qtrue;
    }

    *team = (ent->client->sess.sessionTeam == TEAM_RED) ? TEAM_RED : TEAM_BLUE;

    if (gt == GT_FREEZE || gt == GT_DOMINATION) {
        *otherTeam = *team;
    } else {
        *otherTeam = (*team == TEAM_RED) ? TEAM_BLUE : TEAM_RED;
    }
}

/*
Mirror of SelectSpawnSpot() for the regular (non training, non domination)
code path. Fills probs[] indexed like speekSpots[].
*/
static void SPE_Compute(gentity_t* ent, int team, int otherTeam, qboolean initial, float* probs) {
    speekCandidate_t list[SPEEK_MAX_LIST];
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
    int pickCounts[SPEEK_MAX_LIST];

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

    numSpots = 0;
    numCandidates = 3;
    count = 0;

    for (i = 0; i < speekNumSpots; i++) {
        gentity_t* spot = speekSpots[i];

        if (count >= SPEEK_MAX_CANDIDATES) {
            break;
        }

        if (Q_stricmp(spot->classname, classname)) {
            continue;
        }

        if (spot->spawnflags & 2) {
            continue;
        }

        if (!team && initial && !(spot->spawnflags & 1)) {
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
                if (threshold != 0 && dist <= threshold) {
                    break;
                }
            }
        }

        if (nearest > threshold && count < SPEEK_MAX_LIST - 1) {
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
        if (!numSpots) {
            return;
        }
        for (i = 0; i < speekNumSpots; i++) {
            gentity_t* spot = speekSpots[i];

            if (Q_stricmp(spot->classname, classname)) {
                continue;
            }
            if (!team && initial && !(spot->spawnflags & 1)) {
                continue;
            }
            probs[i] = 1.0f / (float)numSpots;
        }
        return;
    }

    if (numCandidates > count) {
        numCandidates = count;
    }

    while (numCandidates > 0 && list[numCandidates - 1].dist < (float)g_spawnMinDistance.integer) {
        numCandidates--;
    }
    if (!numCandidates) {
        numCandidates = 1;
    }

    /*
    The engine rolls `(rand() & 0x7fff) / 32767.0 * numCandidates` and
    clamps the result to count - 1. Walk the whole rand() range to get the
    exact per-slot weights instead of assuming a uniform pick.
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
}

static void SPE_SendGeometry(int clientNum) {
    char payload[SPEEK_CHUNK];
    int len = 0;
    int part = 0;
    int i;

    payload[0] = '\0';

    /* rules record: the client needs them to run the same analysis locally */
    len = Com_sprintf(payload, sizeof(payload), "c %d %d %d ",
                      (int)(g_spawnRandomRatio.value * 1000.0f + 0.5f),
                      g_spawnMinDistance.integer,
                      (int)(g_enemyTeamRespawnRatio.value * 1000.0f + 0.5f));

    for (i = 0; i < speekNumSpots; i++) {
        gentity_t* spot = speekSpots[i];
        char record[128];
        int recordLen;
        int kind;

        if (!Q_stricmpn(spot->classname, "team_CTF_red", 12)) {
            kind = 1;
        } else if (!Q_stricmpn(spot->classname, "team_CTF_blue", 13)) {
            kind = 2;
        } else {
            kind = 0;
        }

        recordLen = Com_sprintf(record, sizeof(record), "p %d %d %d %d %d ",
                                (int)spot->s.origin[0], (int)spot->s.origin[1], (int)spot->s.origin[2],
                                (int)spot->s.angles[YAW], kind);

        if (len + recordLen + 1 >= (int)sizeof(payload)) {
            trap_SendServerCommand(clientNum, va("speekg %d %s", part++, payload));
            len = 0;
            payload[0] = '\0';
        }

        memcpy(payload + len, record, recordLen + 1);
        len += recordLen;
    }

    for (i = 0; i < speekNumItems; i++) {
        gentity_t* item = speekItems[i];
        char record[128];
        int recordLen;

        recordLen = Com_sprintf(record, sizeof(record), "i %d %d %d %d ",
                                (int)item->s.pos.trBase[0], (int)item->s.pos.trBase[1],
                                (int)item->s.pos.trBase[2], (int)(item->item - bg_itemlist));

        if (len + recordLen + 1 >= (int)sizeof(payload)) {
            trap_SendServerCommand(clientNum, va("speekg %d %s", part++, payload));
            len = 0;
            payload[0] = '\0';
        }

        memcpy(payload + len, record, recordLen + 1);
        len += recordLen;
    }

    if (len) {
        trap_SendServerCommand(clientNum, va("speekg %d %s", part++, payload));
    }

    trap_SendServerCommand(clientNum, "speekgen");

    if (trap_Cvar_VariableIntegerValue("developer")) {
        G_Printf("spawnpeek: sent %d spawn spots and %d items to client %d\n", speekNumSpots, speekNumItems,
                 clientNum);
    }
}

static void SPE_SendUpdate(int clientNum, gentity_t* ent) {
    static float probsRed[SPEEK_MAX_SPOTS];
    static float probsBlue[SPEEK_MAX_SPOTS];
    static float probsFFA[SPEEK_MAX_SPOTS];
    char pairs[MAX_STRING_CHARS];
    int team;
    int otherTeam;
    int num;
    int len;
    int i;
    qboolean initial;
    qboolean teamSpawns;

    SPE_ResolveMode(ent, &team, &otherTeam, &initial);

    teamSpawns = (qboolean)(g_gametype.integer >= GT_CA && g_gametype.integer <= GT_AD);

    memset(probsRed, 0, sizeof(probsRed));
    memset(probsBlue, 0, sizeof(probsBlue));
    memset(probsFFA, 0, sizeof(probsFFA));

    if (teamSpawns) {
        int sameTeam = (g_gametype.integer == GT_FREEZE || g_gametype.integer == GT_DOMINATION);

        /* both teams are analysed so a spectator sees the whole picture */
        SPE_Compute(ent, TEAM_RED, sameTeam ? TEAM_RED : TEAM_BLUE, initial, probsRed);
        SPE_Compute(ent, TEAM_BLUE, sameTeam ? TEAM_BLUE : TEAM_RED, initial, probsBlue);
    } else {
        SPE_Compute(ent, 0, 0, initial, probsFFA);
    }

    len = 0;
    num = 0;
    pairs[0] = '\0';

    for (i = 0; i < speekNumSpots; i++) {
        const char* classname = speekSpots[i]->classname;
        float prob;

        if (teamSpawns) {
            if (!Q_stricmpn(classname, "team_CTF_red", 12)) {
                prob = probsRed[i];
            } else if (!Q_stricmpn(classname, "team_CTF_blue", 13)) {
                prob = probsBlue[i];
            } else {
                prob = 0.0f;
            }
        } else {
            prob = Q_stricmp(classname, "info_player_deathmatch") ? 0.0f : probsFFA[i];
        }

        if (prob <= 0.0f) {
            continue;
        }

        len += Com_sprintf(pairs + len, sizeof(pairs) - len, " %d %d", i, (int)(prob * 1000.0f + 0.5f));
        num++;

        if (len > (int)sizeof(pairs) - 160) {
            break;
        }
    }

    trap_SendServerCommand(clientNum, va("speekp %d%s", num, pairs));

    len = 0;
    num = 0;
    pairs[0] = '\0';

    for (i = 0; i < speekNumItems; i++) {
        gentity_t* item = speekItems[i];
        int remaining = -1;

        if (item->nextthink && item->think == RespawnItem) {
            remaining = item->nextthink - level.time;
            if (remaining < 0) {
                remaining = 0;
            }
        }

        len += Com_sprintf(pairs + len, sizeof(pairs) - len, " %d %d", i, remaining);
        num++;

        if (len > (int)sizeof(pairs) - 160) {
            trap_SendServerCommand(clientNum, va("speeki %d%s", num, pairs));
            len = 0;
            num = 0;
            pairs[0] = '\0';
        }
    }

    if (num) {
        trap_SendServerCommand(clientNum, va("speeki %d%s", num, pairs));
    }
}

void Cmd_SpawnPeek_f(gentity_t* ent) {
    char arg[16];
    int clientNum;

    if (!ent || !ent->client) {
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
        trap_SendServerCommand(clientNum, "speekoff");
        trap_SendServerCommand(clientNum, "print \"^5spawnpeek^7: off\n\"");
        return;
    }

    /*
    Spectators always get the analyser. A player who is in the match gets it
    only when the server runs with cheats enabled.
    */
    if (ent->client->sess.sessionTeam != TEAM_SPECTATOR && ent->client->ps.pm_type != PM_SPECTATOR) {
        if (!trap_Cvar_VariableIntegerValue("sv_cheats")) {
            speekClients[clientNum].enabled = qfalse;
            speekClients[clientNum].geomSent = qfalse;
            trap_SendServerCommand(clientNum, "speekoff");
            trap_SendServerCommand(clientNum, "print \"^5spawnpeek^7: requires sv_cheats 1 while in the match\n\"");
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

    if (level.time < speekLevelTime) {
        memset(speekClients, 0, sizeof(speekClients));
    }
    speekLevelTime = level.time;

    if (level.restarted || !level.num_entities) {
        return;
    }

    for (i = 0; i < level.maxclients; i++) {
        gentity_t* ent = &g_entities[i];

        if (!speekClients[i].enabled) {
            continue;
        }

        if (!ent->client || ent->client->pers.connected != CON_CONNECTED) {
            speekClients[i].enabled = qfalse;
            continue;
        }

        /* a player who joined the match on a cheats-off server loses the feed;
           spectators keep it */
        if (!trap_Cvar_VariableIntegerValue("sv_cheats") &&
            ent->client->sess.sessionTeam != TEAM_SPECTATOR && ent->client->ps.pm_type != PM_SPECTATOR) {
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

    if (g_gametype.integer == GT_DOMINATION || level.mapIsTrainingMap) {
        return;
    }

    SPE_BuildLists();

    for (i = 0; i < level.maxclients; i++) {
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
