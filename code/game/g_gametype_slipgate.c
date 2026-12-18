/*
 * Slipgate (Quake Champions-style attack/defend) game mode.
 *
 * 4v4 round-based, one life per live round. Attackers spawn with a full
 * loadout and must seal the defenders' Slipgate by holding USE (+use /
 * +button4, BUTTON_USE) inside a radius around the objective before the
 * round timer expires. Defenders win if every attacker is eliminated or the
 * Slipgate is not sealed before the deadline. Attackers still have to seal
 * the gate even if all defenders are dead.
 *
 * The round has 3 stages at stage1Time / stage2Time / roundTime (defaults
 * 60 / 90 / 120 seconds). Stages are announced and exposed to the HUD;
 * reaching roundTime with the gate still open is a defender win.
 *
 * Sides swap every slipgate_roundsPerSide rounds (default 4; 1 = every
 * round, <=0 = never). First team to slipgate_winLimit round wins takes the
 * match (default 5; set 7 for first-to-7).
 */
#include "g_local.h"

typedef struct {
    qboolean initialized;
    team_t attackerTeam;
    team_t defenderTeam;
    vec3_t objectiveOrigin;
    qboolean objectiveNative;
    const char *objectiveClass;
    int stage;
    int progress;
    qboolean closed;
    int roundWinner;
    char endReason[128];
    int lastProgressMilestone;
    int lastStageAnnounce;
    int lastAliveAtt;
    int lastAliveDef;
    int lastPercentSent;
    char lastStatus[MAX_INFO_STRING];
} sgState_t;

static sgState_t sg;

static int SG_AliveCount(int team) {
    int i, count = 0;

    for (i = 0; i < level.maxclients; i++) {
        gclient_t* cl = &level.clients[i];
        if (cl->pers.connected != CON_CONNECTED) {
            continue;
        }
        if (cl->sess.sessionTeam != team) {
            continue;
        }
        if (cl->ps.pm_type != PM_NORMAL) {
            continue;
        }
        if (g_entities[i].health <= 0) {
            continue;
        }
        count++;
    }
    return count;
}

static int SG_AverageClassOrigin(const char* classname, vec3_t out) {
    gentity_t* spot = NULL;
    vec3_t sum;
    int count = 0;

    VectorClear(sum);
    while ((spot = G_Find(spot, FOFS(classname), classname)) != NULL) {
        VectorAdd(sum, spot->s.origin, sum);
        count++;
        if (count >= 64) {
            break;
        }
    }
    if (count > 0) {
        VectorScale(sum, 1.0f / (float)count, out);
    }
    return count;
}

static qboolean SG_NameLooksLikeObjective(const char* name) {
    if (!name || !name[0]) {
        return qfalse;
    }
    if (strstr(name, "slip") || strstr(name, "Slip") || strstr(name, "SLIP")) {
        return qtrue;
    }
    if (strstr(name, "gate") || strstr(name, "Gate") || strstr(name, "GATE")) {
        return qtrue;
    }
    return qfalse;
}

static qboolean SG_EntityOrigin(const char* classname, vec3_t out, qboolean requireName) {
    gentity_t* ent = NULL;

    while ((ent = G_Find(ent, FOFS(classname), classname)) != NULL) {
        if (requireName && !SG_NameLooksLikeObjective(ent->targetname)) {
            continue;
        }
        VectorCopy(ent->s.origin, out);
        return qtrue;
    }
    return qfalse;
}

static void SG_FindObjectiveOrigin(void) {
    vec3_t origin;

    sg.objectiveClass = "fallback";
    sg.objectiveNative = qfalse;

    if (SG_EntityOrigin("slipgate", origin, qfalse)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveNative = qtrue;
        sg.objectiveClass = "slipgate";
        return;
    }
    if (SG_EntityOrigin("target_slipgate", origin, qfalse)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveNative = qtrue;
        sg.objectiveClass = "target_slipgate";
        return;
    }
    if (SG_EntityOrigin("target_position", origin, qtrue) ||
        SG_EntityOrigin("info_notnull", origin, qtrue)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveClass = "named_target";
        return;
    }
    if (SG_EntityOrigin("team_dom_point", origin, qfalse)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveClass = "dom_point";
        return;
    }
    if (SG_EntityOrigin("target_position", origin, qfalse)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveClass = "target_position";
        return;
    }
    if (SG_EntityOrigin("info_notnull", origin, qfalse)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveClass = "info_notnull";
        return;
    }
    {
        vec3_t redOrigin, blueOrigin;
        int hasRed = SG_AverageClassOrigin("team_CTF_redspawn", redOrigin);
        int hasBlue = SG_AverageClassOrigin("team_CTF_bluespawn", blueOrigin);

        if (hasRed && hasBlue) {
            VectorAdd(redOrigin, blueOrigin, sg.objectiveOrigin);
            VectorScale(sg.objectiveOrigin, 0.5f, sg.objectiveOrigin);
            sg.objectiveClass = "team_spawns_center";
            return;
        }
        if (hasBlue) {
            VectorCopy(blueOrigin, sg.objectiveOrigin);
            sg.objectiveClass = "blue_spawns";
            return;
        }
        if (hasRed) {
            VectorCopy(redOrigin, sg.objectiveOrigin);
            sg.objectiveClass = "red_spawns";
            return;
        }
    }
    if (SG_AverageClassOrigin("info_player_deathmatch", origin)) {
        VectorCopy(origin, sg.objectiveOrigin);
        sg.objectiveClass = "spawn_center";
        return;
    }
    VectorClear(sg.objectiveOrigin);
    sg.objectiveClass = "world_origin";
}

team_t SG_AttackerTeam(void) {
    if (!sg.initialized) {
        return TEAM_RED;
    }
    return sg.attackerTeam;
}

team_t SG_DefenderTeam(void) {
    if (!sg.initialized) {
        return TEAM_BLUE;
    }
    return sg.defenderTeam;
}

static team_t SG_AttackerForRound(int roundNumber) {
    int perSide = slipgate_roundsPerSide.integer;

    if (roundNumber < 1) {
        roundNumber = 1;
    }
    if (perSide <= 0) {
        return TEAM_RED;
    }
    if (((roundNumber - 1) / perSide) & 1) {
        return TEAM_BLUE;
    }
    return TEAM_RED;
}

static void SG_SendStatus(qboolean force) {
    char status[MAX_INFO_STRING];
    int percent;

    if (level.roundState.eCurrent != RS_PLAYING) {
        return;
    }
    if (slipgate_closeTime.integer > 0) {
        percent = (sg.progress * 100) / slipgate_closeTime.integer;
    } else {
        percent = sg.closed ? 100 : 0;
    }
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    Com_sprintf(status, sizeof(status),
        "\\round\\%d\\turn\\%d\\state\\2\\sgstage\\%d\\sgprog\\%d\\sgclosed\\%d"
        "\\sgatt\\%d\\sgdef\\%d\\sga\\%d\\sgd\\%d\\ox\\%.1f\\oy\\%.1f\\oz\\%.1f"
        "\\sgobj\\1\\sgend\\%d",
        level.roundState.round,
        (sg.attackerTeam == TEAM_BLUE) ? 1 : 0,
        sg.stage, percent, sg.closed ? 1 : 0,
        (int)sg.attackerTeam, (int)sg.defenderTeam,
        SG_AliveCount(TEAM_RED), SG_AliveCount(TEAM_BLUE),
        sg.objectiveOrigin[0], sg.objectiveOrigin[1], sg.objectiveOrigin[2],
        level.roundState.startTime + slipgate_roundTime.integer * 1000);

    if (!force && !strcmp(status, sg.lastStatus)) {
        return;
    }
    Q_strncpyz(sg.lastStatus, status, sizeof(sg.lastStatus));
    trap_SetConfigstring(CS_ROUND_STATUS, status);
}

static void SG_EndRound(int winTeam, const char* reason) {
    if (level.roundState.eCurrent != RS_PLAYING) {
        return;
    }
    sg.roundWinner = winTeam;
    Q_strncpyz(sg.endReason, reason ? reason : "", sizeof(sg.endReason));
    level.roundState.tNext = 0;
    level.roundState.eCurrent = RS_ROUND_OVER;
    SG_RoundStateTransition();
}

static void SG_PlayRoundSound(int winTeam) {
    int soundType;
    gentity_t* te;

    if (winTeam == TEAM_RED) soundType = GTS_RED_WINS_ROUND;
    else if (winTeam == TEAM_BLUE) soundType = GTS_BLUE_WINS_ROUND;
    else soundType = GTS_DRAW_ROUND;
    te = G_TempEntity(vec3_origin, EV_GLOBAL_TEAM_SOUND);
    te->r.svFlags |= SVF_BROADCAST;
    te->s.eventParm = soundType;
}

void SG_InitRoundState(void) {
    memset(&sg, 0, sizeof(sg));
    sg.initialized = qtrue;
    sg.attackerTeam = TEAM_RED;
    sg.defenderTeam = TEAM_BLUE;
    sg.stage = 1;
    sg.lastProgressMilestone = 0;
    sg.lastStageAnnounce = 1;
    sg.lastPercentSent = -1;
    sg.lastAliveAtt = -1;
    sg.lastAliveDef = -1;
    SG_FindObjectiveOrigin();

    level.roundState.tNext = 0;
    level.roundState.turn = 0;
    level.roundState.round = 0;
    level.roundState.eCurrent = (level.warmupTime == 0) ? RS_COUNTDOWN : RS_WARMUP;
    SG_RoundStateTransition();
}

int SG_GetRoundState(void) {
    if (level.roundState.tNext != 0) {
        if (level.time < level.roundState.tNext) {
            return -1;
        }
        level.roundState.tNext = 0;
        level.roundState.eCurrent = level.roundState.eNext;
        level.roundState.startTime = level.time;
        SG_RoundStateTransition();
    }
    return level.roundState.eCurrent;
}

qboolean SG_CheckExitRules(int doExit) {
    int winLimit = slipgate_winLimit.integer;

    if (winLimit <= 0) {
        winLimit = 5;
    }

    if (g_timelimit.integer != 0 &&
        g_timelimit.integer * 60000 <= level.time - level.startTime) {
        if (!doExit) return qtrue;
        trap_SendServerCommand(-1, "print \"Timelimit hit.\n\"");
        LogExit(0, 0, "Timelimit hit.");
        return qtrue;
    }

    if (level.teamScores[TEAM_RED] >= winLimit && level.teamScores[TEAM_RED] > level.teamScores[TEAM_BLUE]) {
        if (!doExit) return qtrue;
        trap_SendServerCommand(-1, "print \"Red hit the win limit.\n\"");
        LogExit(0, 0, "Win limit hit.");
        return qtrue;
    }
    if (level.teamScores[TEAM_BLUE] >= winLimit && level.teamScores[TEAM_BLUE] > level.teamScores[TEAM_RED]) {
        if (!doExit) return qtrue;
        trap_SendServerCommand(-1, "print \"Blue hit the win limit.\n\"");
        LogExit(0, 0, "Win limit hit.");
        return qtrue;
    }

    return qfalse;
}

void SG_RoundStateTransition(void) {
    int i;

    if (level.roundState.tNext != 0) {
        if (level.time < level.roundState.tNext) {
            return;
        }
        level.roundState.tNext = 0;
        level.roundState.eCurrent = level.roundState.eNext;
        level.roundState.startTime = level.time;
        SG_RoundStateTransition();
        return;
    }

    switch (level.roundState.eCurrent) {
    case RS_WARMUP:
        sg.initialized = qtrue;
        sg.stage = 1;
        sg.progress = 0;
        sg.closed = qfalse;
        trap_SetConfigstring(CS_ROUND_STATUS, "\\time\\-1\\round\\0\\state\\0");
        return;

    case RS_COUNTDOWN:
    {
        int roundNumber = level.teamScores[TEAM_RED] + level.teamScores[TEAM_BLUE] + 1;

        sg.initialized = qtrue;
        sg.attackerTeam = SG_AttackerForRound(roundNumber);
        sg.defenderTeam = (sg.attackerTeam == TEAM_RED) ? TEAM_BLUE : TEAM_RED;
        sg.stage = 1;
        sg.progress = 0;
        sg.closed = qfalse;
        sg.roundWinner = 0;
        sg.endReason[0] = '\0';
        sg.lastProgressMilestone = 0;
        sg.lastStageAnnounce = 1;
        sg.lastPercentSent = -1;
        sg.lastAliveAtt = -1;
        sg.lastAliveDef = -1;
        sg.lastStatus[0] = '\0';
        SG_FindObjectiveOrigin();

        level.roundState.round = roundNumber;
        level.roundState.turn = (sg.attackerTeam == TEAM_BLUE) ? 1 : 0;
        level.attackingTeam = sg.attackerTeam;

        for (i = 0; i < level.maxclients; i++) {
            gclient_t* cl = &level.clients[i];
            gentity_t* ent = &g_entities[i];
            if (cl->pers.connected != CON_CONNECTED ||
                cl->sess.sessionTeam == TEAM_SPECTATOR ||
                cl->sess.sessionTeam == TEAM_FREE) {
                continue;
            }
            cl->ps.pm_type = PM_NORMAL;
            cl->respawnTime = level.time;
            ClientSpawn(ent);
            cl->ps.pm_flags |= PMF_FROZEN;
        }

        if (g_roundWarmupDelay.integer == 0) {
            level.roundState.tNext = 0;
            level.roundState.eCurrent = RS_PLAYING;
            level.roundState.startTime = level.time;
            SG_RoundStateTransition();
            return;
        }

        level.roundState.tNext = level.time + g_roundWarmupDelay.integer;
        level.roundState.eNext = RS_PLAYING;
        trap_SetConfigstring(CS_ROUND_STATUS,
            va("\\time\\%d\\round\\%d\\turn\\%d\\state\\1\\sgstage\\1\\sgprog\\0"
               "\\sgclosed\\0\\sgatt\\%d\\sgdef\\%d\\ox\\%.1f\\oy\\%.1f\\oz\\%.1f"
               "\\sgobj\\1\\sgend\\%d",
               level.time + g_roundWarmupDelay.integer, roundNumber,
               (sg.attackerTeam == TEAM_BLUE) ? 1 : 0,
               (int)sg.attackerTeam, (int)sg.defenderTeam,
               sg.objectiveOrigin[0], sg.objectiveOrigin[1], sg.objectiveOrigin[2],
               level.time + g_roundWarmupDelay.integer + slipgate_roundTime.integer * 1000));

        for (i = 0; i < level.maxclients; i++) {
            gclient_t* cl = &level.clients[i];
            const char* role;
            const char* color;

            if (cl->pers.connected != CON_CONNECTED ||
                cl->sess.sessionTeam == TEAM_SPECTATOR ||
                cl->sess.sessionTeam == TEAM_FREE) {
                continue;
            }
            if (cl->sess.sessionTeam == sg.attackerTeam) {
                role = "ATTACKING - hold USE (+use / +button4) near the Slipgate to seal it!";
                color = (sg.attackerTeam == TEAM_RED) ? "^1" : "^4";
            } else {
                role = "DEFENDING - stop the attackers from sealing the Slipgate!";
                color = (sg.defenderTeam == TEAM_RED) ? "^1" : "^4";
            }
            trap_SendServerCommand(i,
                va("print \"^3Slipgate round %d: ^7%s you are %s\n\"",
                   roundNumber, color, role));
            if (g_champions.integer) {
                trap_SendServerCommand(i,
                    "print \"Press H (champmenu) during the countdown to choose your champion.\n\"");
            }
        }
        return;
    }

    case RS_PLAYING:
        sg.stage = 1;
        sg.progress = 0;
        sg.closed = qfalse;
        sg.roundWinner = 0;
        sg.endReason[0] = '\0';
        sg.lastProgressMilestone = 0;
        sg.lastStageAnnounce = 1;
        sg.lastPercentSent = -1;
        sg.lastStatus[0] = '\0';
        level.attackingTeam = sg.attackerTeam;

        CA_ClearDamage(-1);
        for (i = 0; i < level.maxclients; i++) {
            gclient_t* cl = &level.clients[i];
            if (cl->pers.connected != CON_CONNECTED) {
                continue;
            }
            cl->ps.pm_flags &= ~PMF_FROZEN;
            if (cl->sess.sessionTeam != TEAM_SPECTATOR && cl->sess.sessionTeam != TEAM_FREE) {
                cl->ps.pm_type = PM_NORMAL;
            }
            cl->round_shots = 0;
            cl->round_hits = 0;
            cl->round_damage = 0;
            cl->expandedStats.killStreak = 0;
        }
        trap_SetConfigstring(CS_ROUND_TIME, va("%d", level.time));
        SG_SendStatus(qtrue);
        return;

    case RS_ROUND_OVER:
    {
        int winner = sg.roundWinner;
        int played = level.roundState.round;

        for (i = 0; i < level.maxclients; i++) {
            gclient_t* cl = &level.clients[i];
            if (cl->pers.connected == CON_CONNECTED &&
                cl->sess.sessionTeam != TEAM_SPECTATOR) {
                cl->ps.pm_flags |= PMF_FROZEN;
            }
        }

        if (winner == TEAM_RED || winner == TEAM_BLUE) {
            level.teamScores[winner]++;
            trap_SendServerCommand(-1,
                va("print \"%s%s TEAM^3 WINS round %i^7 (%s)\n\"",
                   (winner == TEAM_RED) ? "^1" : "^4", TeamName(winner), played,
                   sg.endReason[0] ? sg.endReason : "round over"));
        } else {
            trap_SendServerCommand(-1, "print \"Slipgate round drawn.\n\"");
        }

        level.roundState.round++;
        CalculateRanks();
        STAT_AddRoundOverStat(played, winner, winner == TEAM_FREE);
        trap_SetConfigstring(CS_ROUND_STATUS,
            va("\\round\\%d\\state\\3\\sgstage\\%d\\sgprog\\%d\\sgclosed\\%d",
               played, sg.stage, (sg.progress * 100) / (slipgate_closeTime.integer > 0 ? slipgate_closeTime.integer : 1),
               sg.closed ? 1 : 0));

        if (SG_CheckExitRules(0)) {
            level.roundState.tNext = level.time + 1500;
            level.roundState.eNext = RS_EXIT;
            trap_SetConfigstring(CS_ROUND_TIME, "-1");
            return;
        }

        SG_PlayRoundSound(winner);
        level.roundState.tNext = level.time + 3500;
        level.roundState.eNext = RS_COUNTDOWN;
        trap_SetConfigstring(CS_ROUND_TIME, "-1");
        return;
    }

    case RS_EXIT:
        SG_CheckExitRules(1);
        return;

    default:
        G_Error("SG_RoundStateTransition: invalid state");
        return;
    }
}

qboolean SG_AdjustDamage(gentity_t* target, gentity_t* attacker, int* take, int* asave) {
    int flags = g_dmflags.integer;

    if (target == attacker) {
        /* Slipgate has no self damage from weapons; also guard here. */
        *take = 0;
        *asave = 0;
        return qtrue;
    }

    {
        gclient_t* tCl = target->client;
        gclient_t* aCl = attacker ? attacker->client : NULL;

        if (tCl != NULL && aCl != NULL &&
            (g_gametype.integer >= GT_TEAM || tCl->sess.sessionTeam == TEAM_SPECTATOR) &&
            tCl->sess.sessionTeam == aCl->sess.sessionTeam &&
            (flags & 1)) {
            *take = 0;
        }
        if (tCl == NULL || aCl == NULL ||
            (g_gametype.integer < GT_TEAM && tCl->sess.sessionTeam != TEAM_SPECTATOR) ||
            tCl->sess.sessionTeam != aCl->sess.sessionTeam) {
            goto checkRound;
        }
        flags &= 2;
    }

    if (flags != 0) {
        *asave = 0;
    }

checkRound:
    if (level.warmupTime != 0) {
        return qtrue;
    }

    if (level.roundState.tNext != 0) {
        if (level.time < level.roundState.tNext) {
            return qfalse;
        }
        level.roundState.tNext = 0;
        level.roundState.eCurrent = level.roundState.eNext;
        level.roundState.startTime = level.time;
        SG_RoundStateTransition();
    }

    if (level.roundState.eCurrent != RS_PLAYING) {
        return qfalse;
    }

    if (attacker && attacker->client != NULL && target->client != NULL &&
        !OnSameTeam(target, attacker) && target->health > 0) {
        int takeClamp = target->client->ps.stats[STAT_HEALTH];
        int armorClamp = target->client->ps.stats[STAT_ARMOR];
        if (takeClamp > *take) takeClamp = *take;
        if (armorClamp > *asave) armorClamp = *asave;
        if (takeClamp < 0) takeClamp = 0;
        if (armorClamp < 0) armorClamp = 0;
        *take = takeClamp;
        *asave = armorClamp;
    }

    return qtrue;
}

void SG_OnPlayerDeath(gentity_t* victim) {
    gclient_t* cl;

    if (!victim || !victim->client) {
        return;
    }
    cl = victim->client;
    if (level.warmupTime != 0 || level.intermissionTime || level.intermissionQueued) {
        return;
    }
    if (SG_GetRoundState() != RS_PLAYING) {
        return;
    }
    /* One life per round: no respawn while the round is live.
       respawnTime==level.time lets ClientRespawn move the dead player to
       spectator/follow mode instead of spawning them again. */
    cl->respawnTime = level.time;
}

void SG_Think(void) {
    int i;
    int attackersAlive, defendersAlive;
    int elapsed, roundTimeMs, stage1Ms, stage2Ms;
    int newStage;
    int percent;
    qboolean channeling = qfalse;
    int closeRadius = slipgate_closeRadius.integer;
    int closeTime = slipgate_closeTime.integer;

    if (level.intermissionQueued || level.intermissionTime || level.warmupTime != 0) {
        return;
    }
    if (level.timePauseBegin != 0) {
        level.roundState.startTime += level.frametime;
        return;
    }
    if (SG_GetRoundState() != RS_PLAYING) {
        return;
    }

    /* Dead players spectate until the round ends (one life per round). */
    for (i = 0; i < level.maxclients; i++) {
        gentity_t* ent = &g_entities[i];
        gclient_t* cl = ent->client;
        if (!cl || cl->pers.connected != CON_CONNECTED) {
            continue;
        }
        if (cl->sess.sessionTeam != TEAM_RED && cl->sess.sessionTeam != TEAM_BLUE) {
            continue;
        }
        if (cl->ps.pm_type == PM_SPECTATOR || cl->ps.pm_flags & PMF_FOLLOW) {
            continue;
        }
        if (ent->health > 0 && cl->ps.pm_type != PM_DEAD) {
            continue;
        }
        cl->respawnTime = level.time;
        ClientBegin_RoundBased_impl(ent);
    }

    roundTimeMs = slipgate_roundTime.integer * 1000;
    if (roundTimeMs < 1000) {
        roundTimeMs = 1000;
    }
    stage1Ms = slipgate_stage1Time.integer * 1000;
    stage2Ms = slipgate_stage2Time.integer * 1000;
    if (stage1Ms < 0) stage1Ms = 0;
    if (stage1Ms > roundTimeMs) stage1Ms = roundTimeMs;
    if (stage2Ms < stage1Ms) stage2Ms = stage1Ms;
    if (stage2Ms > roundTimeMs) stage2Ms = roundTimeMs;

    if (closeRadius < 16) closeRadius = 16;
    if (closeTime < 100) closeTime = 100;

    elapsed = level.time - level.roundState.startTime;
    if (elapsed < 0) elapsed = 0;

    newStage = 1;
    if (elapsed >= stage2Ms) {
        newStage = 3;
    } else if (elapsed >= stage1Ms) {
        newStage = 2;
    }
    if (newStage != sg.stage) {
        int left = (roundTimeMs - elapsed) / 1000;
        char rem[24];
        if (left < 0) left = 0;
        Com_sprintf(rem, sizeof(rem), "%d:%02d", left / 60, left % 60);
        sg.stage = newStage;
        if (newStage == 2) {
            trap_SendServerCommand(-1,
                va("cp \"Slipgate destabilising - %s remaining!\"", rem));
        } else if (newStage == 3) {
            trap_SendServerCommand(-1,
                va("cp \"Slipgate critical - %s remaining!\"", rem));
        }
        SG_SendStatus(qtrue);
    }

    attackersAlive = SG_AliveCount(sg.attackerTeam);
    defendersAlive = SG_AliveCount(sg.defenderTeam);

    /* Attackers channel the seal by holding USE near the gate. */
    if (!sg.closed) {
        for (i = 0; i < level.maxclients; i++) {
            gentity_t* ent = &g_entities[i];
            gclient_t* cl = ent->client;
            vec3_t delta;
            float distSq;

            if (!cl || cl->pers.connected != CON_CONNECTED) {
                continue;
            }
            if (cl->sess.sessionTeam != sg.attackerTeam) {
                continue;
            }
            if (cl->ps.pm_type != PM_NORMAL || ent->health <= 0) {
                continue;
            }
            if (!(cl->pers.cmd.buttons & BUTTON_USE)) {
                continue;
            }
            VectorSubtract(cl->ps.origin, sg.objectiveOrigin, delta);
            distSq = DotProduct(delta, delta);
            if (distSq <= (float)(closeRadius * closeRadius)) {
                channeling = qtrue;
                break;
            }
        }

        if (channeling) {
            sg.progress += level.frametime;
            if (sg.progress > closeTime) {
                sg.progress = closeTime;
            }
        } else if (sg.progress > 0) {
            float decay = slipgate_progressDecay.value;
            if (decay < 0.0f) decay = 0.0f;
            if (decay > 1.0f) decay = 1.0f;
            sg.progress -= (int)(level.frametime * decay + 0.5f);
            if (sg.progress < 0) {
                sg.progress = 0;
            }
        }

        percent = (sg.progress * 100) / closeTime;
        if (percent > 100) percent = 100;
        if (percent >= 25 && sg.lastProgressMilestone < 25 && percent <= 100) {
            sg.lastProgressMilestone = 25;
            trap_SendServerCommand(-1, "print \"Slipgate closing: ^325%^7\n\"");
        }
        if (percent >= 50 && sg.lastProgressMilestone < 50) {
            sg.lastProgressMilestone = 50;
            trap_SendServerCommand(-1, "print \"Slipgate closing: ^350%^7\n\"");
        }
        if (percent >= 75 && sg.lastProgressMilestone < 75) {
            sg.lastProgressMilestone = 75;
            trap_SendServerCommand(-1, "print \"Slipgate closing: ^375%^7\n\"");
        }
        if (sg.progress >= closeTime) {
            sg.closed = qtrue;
            sg.progress = closeTime;
            SG_EndRound(sg.attackerTeam, "the Slipgate was sealed");
            return;
        }
    }

    /* Defenders win when all attackers are dead (unless gate was sealed above). */
    if (attackersAlive == 0) {
        SG_EndRound(sg.defenderTeam, "all attackers were eliminated");
        return;
    }

    /* Timeout: portal opens, defenders win even if all defenders died. */
    if (elapsed >= roundTimeMs) {
        SG_EndRound(sg.defenderTeam, "the Slipgate stayed open until the deadline");
        return;
    }

    percent = (closeTime > 0) ? (sg.progress * 100) / closeTime : (sg.closed ? 100 : 0);
    if (percent > 100) percent = 100;
    if (percent != sg.lastPercentSent ||
        attackersAlive != sg.lastAliveAtt ||
        defendersAlive != sg.lastAliveDef) {
        sg.lastPercentSent = percent;
        sg.lastAliveAtt = attackersAlive;
        sg.lastAliveDef = defendersAlive;
        SG_SendStatus(qtrue);
    } else {
        /* Keep timer/status fresh in case clients joined mid-round. */
        SG_SendStatus(qfalse);
    }
}
