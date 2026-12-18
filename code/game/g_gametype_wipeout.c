/*
 * Wipeout (Diabotical-style) game mode.
 *
 * 3v3 round based, first to roundlimit round wins (default factory: 4, best of seven).
 * A round is won by eliminating the entire enemy team at the same time (team wipe).
 * Dead players auto-respawn after a delay that grows with their team's deaths in
 * the round (+increment per death, capped). A team with exactly one living player
 * gets lifesteal from damage dealt until a teammate respawns.
 */
#include "g_local.h"

static int wi_teamDeaths[TEAM_NUM_TEAMS];
static int wi_lastRespawnAnnounce[MAX_CLIENTS];

static int WI_TeamAliveCount(int team) {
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

static int WI_ClampRespawnDelay(int delay) {
    int base = g_wipeoutRespawnBase.integer;
    int cap = g_wipeoutRespawnMax.integer;

    if (base < 0) {
        base = 0;
    }
    if (cap < 1000) {
        cap = 1000;
    }
    if (delay < base) {
        delay = base;
    }
    if (delay > cap) {
        delay = cap;
    }
    return delay;
}

static void WI_ClearAnnouncements(void) {
    int i;
    for (i = 0; i < MAX_CLIENTS; i++) {
        wi_lastRespawnAnnounce[i] = -1;
    }
}

static void WI_PlayRoundSound(int winTeam) {
    int soundType;
    gentity_t* te;

    if (winTeam == TEAM_RED) {
        soundType = GTS_RED_WINS_ROUND;
    } else if (winTeam == TEAM_BLUE) {
        soundType = GTS_BLUE_WINS_ROUND;
    } else {
        soundType = GTS_DRAW_ROUND;
    }
    te = G_TempEntity(vec3_origin, EV_GLOBAL_TEAM_SOUND);
    te->r.svFlags |= SVF_BROADCAST;
    te->s.eventParm = soundType;
}

void WI_InitRoundState(void) {
    memset(wi_teamDeaths, 0, sizeof(wi_teamDeaths));
    WI_ClearAnnouncements();
    level.roundState.tNext = 0;
    level.roundState.eCurrent = (level.warmupTime == 0) ? RS_COUNTDOWN : RS_WARMUP;
    WI_RoundStateTransition();
}

int WI_GetRoundState(void) {
    if (level.roundState.tNext != 0) {
        if (level.time < level.roundState.tNext) {
            return -1;
        }
        level.roundState.tNext = 0;
        level.roundState.eCurrent = level.roundState.eNext;
        level.roundState.startTime = level.time;
        WI_RoundStateTransition();
    }
    return level.roundState.eCurrent;
}

qboolean WI_CheckExitRules(int doExit) {
    int mercyTime;

    if (level.teamScores[TEAM_RED] == level.teamScores[TEAM_BLUE]) {
        return qfalse;
    }

    if (g_timelimit.integer != 0 &&
        g_timelimit.integer * 60000 <= level.time - level.startTime) {
        if (!doExit) return qtrue;
        trap_SendServerCommand(-1, "print \"Timelimit hit.\n\"");
        LogExit(0, 0, "Timelimit hit.");
        return qtrue;
    }

    if (roundlimit.integer != 0) {
        if (roundlimit.integer <= level.teamScores[TEAM_RED]) {
            if (!doExit) return qtrue;
            trap_SendServerCommand(-1, "print \"Red hit the roundlimit.\n\"");
            LogExit(0, 0, "Roundlimit hit.");
            return qtrue;
        }
        if (roundlimit.integer <= level.teamScores[TEAM_BLUE]) {
            if (!doExit) return qtrue;
            trap_SendServerCommand(-1, "print \"Blue hit the roundlimit.\n\"");
            LogExit(0, 0, "Roundlimit hit.");
            return qtrue;
        }
    }

    if (g_mercylimit.integer == 0) {
        return qfalse;
    }

    mercyTime = g_mercytime.integer * 60000 + level.timeOvertime;
    if (level.time - level.startTime < mercyTime) {
        return qfalse;
    }

    if (level.teamScores[TEAM_RED] - level.teamScores[TEAM_BLUE] >= g_mercylimit.integer) {
        if (!doExit) return qtrue;
        trap_SendServerCommand(-1, "print \"Red hit the mercylimit.\n\"");
        LogExit(0, 0, "Mercylimit hit.");
        return qtrue;
    }
    if (level.teamScores[TEAM_BLUE] - level.teamScores[TEAM_RED] >= g_mercylimit.integer) {
        if (!doExit) return qtrue;
        trap_SendServerCommand(-1, "print \"Blue hit the mercylimit.\n\"");
        LogExit(0, 0, "Mercylimit hit.");
        return qtrue;
    }

    return qfalse;
}

void WI_RoundStateTransition(void) {
    int i;
    int winTeam = 0;

    if (level.roundState.tNext != 0) {
        if (level.time < level.roundState.tNext) {
            return;
        }
        level.roundState.tNext = 0;
        level.roundState.eCurrent = level.roundState.eNext;
        level.roundState.startTime = level.time;
        WI_RoundStateTransition();
        return;
    }

    switch (level.roundState.eCurrent) {
    case RS_WARMUP:
        trap_SetConfigstring(CS_ROUND_STATUS, "\\time\\-1\\round\\0");
        return;

    case RS_COUNTDOWN:
        memset(wi_teamDeaths, 0, sizeof(wi_teamDeaths));
        WI_ClearAnnouncements();

        for (i = 0; i < level.maxclients; i++) {
            gclient_t* cl = &level.clients[i];
            gentity_t* ent = &g_entities[i];
            if (cl->pers.connected == CON_CONNECTED &&
                cl->sess.sessionTeam != TEAM_SPECTATOR &&
                cl->sess.sessionTeam != TEAM_FREE) {
                cl->ps.pm_type = PM_NORMAL;
                ClientSpawn(ent);
                cl->ps.pm_flags |= PMF_FROZEN;
            }
        }

        level.roundState.round = level.teamScores[TEAM_BLUE] + level.teamScores[TEAM_RED] + 1;

        if (g_roundWarmupDelay.integer == 0) {
            level.roundState.tNext = 0;
            level.roundState.eCurrent = RS_PLAYING;
            level.roundState.startTime = level.time;
            WI_RoundStateTransition();
            return;
        }

        level.roundState.tNext = level.time + g_roundWarmupDelay.integer;
        level.roundState.eNext = RS_PLAYING;
        trap_SetConfigstring(CS_ROUND_STATUS,
            va("\\time\\%d\\round\\%d", level.time + g_roundWarmupDelay.integer,
               level.roundState.round));
        return;

    case RS_PLAYING:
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

        level.roundState.round = level.teamScores[TEAM_BLUE] + level.teamScores[TEAM_RED] + 1;
        trap_SetConfigstring(CS_ROUND_TIME, va("%d", level.time));
        trap_SetConfigstring(CS_ROUND_STATUS, va("\\round\\%d", level.roundState.round));
        return;

    case RS_ROUND_OVER:
    {
        int redAlive = 0, blueAlive = 0;
        int played = level.roundState.round;

        for (i = 0; i < level.maxclients; i++) {
            gclient_t* cl = &level.clients[i];
            if (cl->pers.connected == CON_CONNECTED &&
                cl->sess.sessionTeam != TEAM_SPECTATOR) {
                cl->ps.pm_flags |= PMF_FROZEN;
            }
        }

        Team_LivingTeamCounts(&redAlive, &blueAlive);

        if (redAlive == 0 && blueAlive == 0) {
            winTeam = TEAM_FREE;
            trap_SendServerCommand(-1, "print \"Both teams were wiped out - round drawn.\n\"");
        } else if (redAlive == 0) {
            winTeam = TEAM_BLUE;
        } else if (blueAlive == 0) {
            winTeam = TEAM_RED;
        }

        if (winTeam == TEAM_RED || winTeam == TEAM_BLUE) {
            level.teamScores[winTeam]++;
            trap_SendServerCommand(-1,
                va("print \"%s%s TEAM^3 WIPES OUT THE ENEMY and wins round %i!^7\n\"",
                   (winTeam == TEAM_RED) ? "^1" : "^4", TeamName(winTeam), played));
        }
        level.roundState.round++;
        CalculateRanks();
        STAT_AddRoundOverStat(played, winTeam, winTeam == TEAM_FREE);

        if (level.teamScores[TEAM_RED] != level.teamScores[TEAM_BLUE]) {
            if ((g_timelimit.integer != 0 &&
                 g_timelimit.integer * 60000 <= level.time - level.startTime) ||
                (roundlimit.integer != 0 &&
                 (roundlimit.integer <= level.teamScores[TEAM_RED] ||
                  roundlimit.integer <= level.teamScores[TEAM_BLUE]))) {
                level.roundState.tNext = level.time + 1500;
                level.roundState.eNext = RS_EXIT;
                return;
            }
            if (g_mercylimit.integer != 0) {
                int mercyTime = g_mercytime.integer * 60000 + level.timeOvertime;
                if (mercyTime <= level.time - level.startTime) {
                    if (g_mercylimit.integer <= level.teamScores[TEAM_RED] - level.teamScores[TEAM_BLUE] ||
                        g_mercylimit.integer <= level.teamScores[TEAM_BLUE] - level.teamScores[TEAM_RED]) {
                        level.roundState.tNext = level.time + 1500;
                        level.roundState.eNext = RS_EXIT;
                        return;
                    }
                }
            }
        }

        WI_PlayRoundSound(winTeam);
        level.roundState.tNext = level.time + 3500;
        level.roundState.eNext = RS_COUNTDOWN;
        trap_SetConfigstring(CS_ROUND_TIME, "-1");
        return;
    }

    case RS_EXIT:
        WI_CheckExitRules(1);
        return;

    default:
        G_Error("WI_RoundStateTransition: invalid state");
        return;
    }
}

qboolean WI_AdjustDamage(gentity_t* target, gentity_t* attacker, int* take, int* asave) {
    int flags = g_dmflags.integer;

    if (target == attacker) {
        if (flags & 4) *take = 0;
        flags &= 8;
    } else {
        gclient_t* tCl = target->client;
        gclient_t* aCl = attacker->client;

        if (tCl == NULL) {
            goto checkRound;
        }
        if (aCl != NULL &&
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
        WI_RoundStateTransition();
    }

    if (level.roundState.eCurrent != RS_PLAYING) {
        return qfalse;
    }

    if (attacker && attacker->client != NULL && target->client != NULL &&
        !OnSameTeam(target, attacker) && target->health > 0) {
        int takeClamp = target->client->ps.stats[STAT_HEALTH];
        int armorClamp = target->client->ps.stats[STAT_ARMOR];
        int dealt;

        if (takeClamp > *take) takeClamp = *take;
        if (armorClamp > *asave) armorClamp = *asave;
        if (takeClamp < 0) takeClamp = 0;
        if (armorClamp < 0) armorClamp = 0;

        *take = takeClamp;
        *asave = armorClamp;
        dealt = takeClamp + armorClamp;

        /* Lifesteal: a team's last living player heals from damage dealt. */
        if (dealt > 0 && attacker != target && attacker->health > 0 &&
            attacker->client->ps.pm_type == PM_NORMAL &&
            (attacker->client->sess.sessionTeam == TEAM_RED ||
             attacker->client->sess.sessionTeam == TEAM_BLUE) &&
            WI_TeamAliveCount(attacker->client->sess.sessionTeam) == 1) {
            int maxHealth = attacker->client->ps.stats[STAT_MAX_HEALTH];
            float pct = g_wipeoutLifesteal.value;
            int heal;

            if (maxHealth < 1) {
                maxHealth = 200;
            }
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 2.0f) pct = 2.0f;
            heal = (int)(dealt * pct + 0.5f);
            if (heal > 0 && attacker->health < maxHealth) {
                attacker->health += heal;
                if (attacker->health > maxHealth) {
                    attacker->health = maxHealth;
                }
                attacker->s.health = attacker->health;
                attacker->client->ps.stats[STAT_HEALTH] = attacker->health;
            }
        }
    }

    return qtrue;
}

void WI_PlayerKilled(gentity_t* victim) {
    gclient_t* cl;
    int team, delay, deathNum;

    if (!victim || !victim->client) {
        return;
    }
    if (level.warmupTime != 0 || level.intermissionTime || level.intermissionQueued) {
        return;
    }
    if (WI_GetRoundState() != RS_PLAYING) {
        return;
    }
    cl = victim->client;
    team = cl->sess.sessionTeam;
    if (team != TEAM_RED && team != TEAM_BLUE) {
        return;
    }

    wi_teamDeaths[team]++;
    deathNum = wi_teamDeaths[team];
    delay = g_wipeoutRespawnBase.integer +
            (deathNum - 1) * g_wipeoutRespawnIncrement.integer;
    delay = WI_ClampRespawnDelay(delay);
    cl->respawnTime = level.time + delay;

    trap_SendServerCommand(victim - g_entities,
        va("cp \"Respawning in %.1f seconds\n\"", delay / 1000.0f));
}

void WI_Think(void) {
    int redAlive, blueAlive, i;

    if (level.intermissionQueued || level.intermissionTime || level.warmupTime != 0) {
        return;
    }
    if (level.timePauseBegin != 0) {
        level.roundState.startTime += level.frametime;
        return;
    }
    if (WI_GetRoundState() != RS_PLAYING) {
        return;
    }

    Team_LivingTeamCounts(&redAlive, &blueAlive);
    if (redAlive == 0 || blueAlive == 0) {
        level.roundState.tNext = 0;
        level.roundState.eCurrent = RS_ROUND_OVER;
        WI_RoundStateTransition();
        return;
    }

    /* Auto respawn dead players whose team-scaled delay elapsed. */
    for (i = 0; i < level.maxclients; i++) {
        gentity_t* ent = &g_entities[i];
        gclient_t* cl = ent->client;
        if (!cl || cl->pers.connected != CON_CONNECTED) {
            continue;
        }
        if (cl->sess.sessionTeam != TEAM_RED && cl->sess.sessionTeam != TEAM_BLUE) {
            continue;
        }
        if (cl->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        if (cl->ps.pm_flags & PMF_FOLLOW) {
            continue;
        }
        if (ent->health > 0 && cl->ps.pm_type != PM_DEAD) {
            continue;
        }
        if (cl->respawnTime > level.time) {
            continue;
        }
        if (wi_lastRespawnAnnounce[i] == cl->respawnTime) {
            continue;
        }
        wi_lastRespawnAnnounce[i] = cl->respawnTime;
        CopyToBodyQue(ent);
        cl->ps.pm_type = PM_NORMAL;
        ClientSpawn(ent);
        if (cl->ps.pm_type == PM_SPECTATOR) {
            continue;
        }
        cl->ps.pm_flags &= ~PMF_FROZEN;
        cl->respawnTime = level.time;
    }
}
