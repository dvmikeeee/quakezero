# Wipeout and Slipgate game modes

This document covers the two round-based team modes added to IRON VEIL / Quake Zero:

* `GT_WIPEOUT` (`g_gametype 13`, short name `wipeout`)
* `GT_SLIPGATE` (`g_gametype 14`, short name `slipgate`)

Both modes keep the existing Clan Arena / Attack & Defend round-state machine
(`RS_WARMUP -> RS_COUNTDOWN -> RS_PLAYING -> RS_ROUND_OVER -> RS_COUNTDOWN ... -> RS_EXIT`)
and use `level.teamScores[TEAM_RED/TEAM_BLUE]` for round wins.

## Wipeout (Diabotical-style)

* **Format:** 3v3 team deathmatch rounds, best-of-seven / first to 4 round wins
  by default. The round win limit is the existing `roundlimit` cvar; the supplied
  `wipeout` factory sets `roundlimit 4` and `teamsize 3`.
* **Round objective:** eliminate the entire enemy team at the same time (team
  wipe). A round with both teams wiped in the same tick is a drawn round.
* **Loadout:** every spawn gives all weapons with infinite ammo, 200 health and
  100 armor. No item pickups spawn or can be grabbed (`BG_CanItemBeGrabbed`
  also rejects every item for this mode). Champion passives and abilities are
  active when Live Champions (`g_champions 1`, `g_characterAbilities 1`) are on;
  the supplied factory enables them.
* **Auto respawn:** dead players automatically respawn while the round is still
  live. The delay is tracked per team and starts at `g_wipeoutRespawnBase`
  (default `3000` ms), increases by `g_wipeoutRespawnIncrement` (default
  `4000` ms) for each team death in that round, and is capped by
  `g_wipeoutRespawnMax` (default `80000` ms). The death counters reset every
  round.
* **Last-player lifesteal:** when a team has exactly one living player, that
  player heals for 50% of damage dealt to enemies (`g_wipeoutLifesteal 0.5`),
  capped at the player's max health. It stops as soon as a teammate respawns.
* **Round timer:** Wipeout has no round clock by default; the supplied factory
  sets `roundtimelimit 0`. `g_timelimit` still ends the match after a full round.

### Wipeout cvars

| cvar | default | description |
| --- | --- | --- |
| `g_wipeoutRespawnBase` | `3000` | Base respawn delay in ms before the per-death increment |
| `g_wipeoutRespawnIncrement` | `4000` | Added delay in ms per team death in the round |
| `g_wipeoutRespawnMax` | `80000` | Maximum respawn delay in ms |
| `g_wipeoutLifesteal` | `0.5` | Fraction of damage dealt healed while last alive |

## Slipgate (Quake Champions-style)

* **Format:** 4v4 attack vs. defend, one life per live round. Dead players
  become spectators until the next round. The supplied `slipgate` factory sets
  `teamsize 4`.
* **Loadout:** every spawn has all weapons with infinite ammo. Health/armor use
  the existing starting/champion values (`g_startingHealth`,
  `g_startingHealthBonus`, `g_startingArmor`, champion spawn health/armor);
  health and armor above max decay in the same CA-style way during live play.
  Item pickups are disabled. Champion passives/abilities are active when Live
  Champions is enabled (the supplied factory enables `g_champions 1` and
  `g_characterAbilities 1`).
* **Champion selection:** the H champion menu (`champmenu`) is available in
  Slipgate as well as FFA. Living players can only change champion during
  warmup/countdown; dead players can pre-pick for the next round.
* **Self damage:** weapon self-damage and fall damage are disabled in Slipgate
  (`SG_AdjustDamage` zeroes self damage and falling damage is ignored). Rocket
  knockback is still applied.
* **Objective:** attackers must seal the defenders' Slipgate by staying within
  `slipgate_closeRadius` units of the objective and holding USE (`+use` or
  `+button4`; `BUTTON_USE_HOLDABLE`) for `slipgate_closeTime` ms. Progress is
  shown in the HUD and decays at `slipgate_progressDecay` times the capture rate
  when nobody is channelling (set `0` to keep progress).
* **Round clock:** 2:00 (`slipgate_roundTime 120`) by default, with stage
  checkpoints at 1:00 (`slipgate_stage1Time 60`) and 1:30
  (`slipgate_stage2Time 90`). At each checkpoint the stage advances (HUD shows
  `DESTABILISING` / `CRITICAL` and a team announcement is sent). Reaching
  `slipgate_roundTime` with the gate still open is a defender win.
* **Win conditions:**
  * Attackers win when the seal progress reaches 100%.
  * Defenders win when all attackers are dead, or when the deadline is reached
    and the gate is still open. Defenders still lose if all of them die but the
    attackers fail to seal the gate before the deadline (attackers must still
    close the portal).
* **Side swap / score:** Red attacks round 1. Sides swap every
  `slipgate_roundsPerSide` rounds (default `4`). Set `slipgate_roundsPerSide 1`
  to swap every round, or `<= 0` to never swap. The match ends when a team
  reaches `slipgate_winLimit` round wins while ahead (default `5`; set `7` for
  first-to-7). Round wins are stored in `level.teamScores` and shown on the
  standard team scoreboard.
* **Objective anchor fallback (maps without slipgate entities):** the mode
  searches the map in this order:
  1. `slipgate`
  2. `target_slipgate`
  3. `target_position` / `info_notnull` whose `targetname` contains `slip` or `gate`
  4. `team_dom_point`
  5. first `target_position`
  6. first `info_notnull`
  7. midpoint of the `team_CTF_redspawn` and `team_CTF_bluespawn` averages
     (or whichever team spawn class exists)
  8. average of `info_player_deathmatch`
  9. world origin `(0,0,0)`

  `slipgate` and `target_slipgate` are registered as static map entities (like
  `info_notnull`) so maps can optionally add a dedicated anchor. Spawns fall
  back from team spawns to `info_player_deathmatch` for maps without CTF team
  spawns. The legacy `.arena` tags do not include Wipeout/Slipgate, so both
  modes allow any arena (the rotation file still controls which maps enter the
  map pool).
* **HUD:** the cgame draws a Slipgate status strip (role, countdown, stage,
  seal progress bar) and a projected `SLIPGATE` distance marker at the
  objective.

### Slipgate cvars

| cvar | default | description |
| --- | --- | --- |
| `slipgate_roundsPerSide` | `4` | Rounds before side swap (`1` = every round, `<=0` = never) |
| `slipgate_winLimit` | `5` | Round wins needed to win the match (`7` = first-to-7) |
| `slipgate_roundTime` | `120` | Live round length in seconds (final deadline) |
| `slipgate_stage1Time` | `60` | Seconds until stage 2 checkpoint |
| `slipgate_stage2Time` | `90` | Seconds until stage 3 checkpoint |
| `slipgate_closeTime` | `5000` | ms of channelling needed to seal the gate |
| `slipgate_closeRadius` | `128` | Radius around the objective anchor to channel |
| `slipgate_progressDecay` | `0.5` | Progress lost per second relative to capture rate (`0` = none) |

## Factories and UI

The following visible factories were added to `content/pak01/scripts/qz.factories`
(missing original factory ids are supplied there as well):

* `wipeout` - basegt `wipeout`, 3v3, roundlimit 4, no items, infinite ammo,
  Live Champions on.
* `slipgate` - basegt `slipgate`, 4v4, roundlimit 5 (display), 2:00 round,
  no items, infinite ammo, Live Champions on, `slipgate_*` defaults.

UI integration:

* Start Match (`ui_startmatch.c`) lists Wipeout and Slipgate, forces Live
  Champions for them, and falls back to CA/TDM/all arenas when arena tags are
  missing. Missing gametype icon PNGs fall back to CA/AD icons.
* Ranked (`ui_ranked.c`) has six mode cards: Duel, TDM, FFA, CA, Wipeout
  (`WIPEOUT` tag, 3v3, 5 bots), Slipgate (`SLIPGATE` tag, 4v4, 7 bots).
  Save/load loops over `QR_MODES` so existing ranked files keep working.
* Browser (`ui_browser.c`), map info (`ui_gameinfo.c`), HUD view/editor and the
  legacy default-factory table include both modes.
* Cgame recognizes both gametypes for team logic, scoreboards, round HUD,
  warmup/timer switches, and fallback icons (`ui/assets/hud/wo` -> `ca`,
  `ui/assets/hud/sg` -> `ad`). Scoreboard uses the TDM score packet.

## Controls

`+use` is now an alias of `+button4` (both set `BUTTON_USE_HOLDABLE`, which the
server reads as `BUTTON_USE`). Bind a key in Slipgate, for example:

```cfg
bind f "+use"
```
