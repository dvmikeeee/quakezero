# QL / QC server rulesets (Phase 1)

IRON VEIL / Quake Zero supports two named ruleset profiles on top of the existing
factory system:

* `ql` — classic Quake Live rules and movement (champions, character abilities,
  auto-hop/bhop overaccel, crouch-slide and Blink hover disabled; classic jump
  velocity 270, gravity 800, speed 320).
* `qc` — Live Champions (champions, character passives/abilities and the
  Quake Champions movement layer enabled; jump velocity 275, auto-hop and
  bunny-hop overaccel on, crouch-slide 2000 ms / friction 0.5, Blink hover
  165/0.5/220).

## Map command grammar

```
map <map> <factory> [ql|qc]
devmap <map> <factory> [ql|qc]
```

* `map <map> <factory>` (legacy two-argument form) is unchanged: it applies only
  the factory and clears any active ruleset.
* `map <map> <factory> ql` / `map <map> <factory> qc` selects the ruleset
  profile explicitly.
* Any other third argument prints usage and aborts the map command.
* Convenience form `map <map> ql` / `map <map> qc` keeps the current factory
  (`ffa` is used when no factory is active). `map <map>` without a factory also
  keeps the current factory and active ruleset while the server is running.
* More than three arguments prints usage and aborts.

The active ruleset is published as the server cvar `g_ruleset` (values `ql`,
`qc`, or empty for legacy factory-only maps, flags `CVAR_SERVERINFO | CVAR_ROM`).
It is available in `CS_SERVERINFO`, `status`/serverinfo responses and in the
minimal `infoResponse` query.

## Overlay file and precedence

Overlays are loaded from `scripts/rulesets.json` (shipped as
`content/pak01/scripts/rulesets.json`) through the Quake filesystem. If the file
is missing or malformed, the built-in `ql` and `qc` tables in
`code/server/sv_rulesets.c` are used.

Schema:

```json
{
  "rulesets": {
    "ql": { "cvars": { "g_champions": "0" } },
    "qc": { "cvars": { "g_champions": "1" } }
  }
}
```

Precedence for a map spawn is:

1. Restore any previously applied ruleset cvars to their pre-ruleset values.
2. Apply the factory cvars (`SV_ApplyFactory`).
3. Apply the selected ruleset overlay last.

The ruleset module snapshots every cvar it overrides (name plus previous value
and whether it existed) and restores that snapshot before every factory/ruleset
change. Factory cvars continue to use the engine's separate `factoryString`
snapshot, so switching between `ql`, `qc`, factories and legacy maps does not
leak values. Switching rulesets on the same factory forces the factory to be
re-applied from its saved values (the server calls `SV_ApplyFactory(factory,
qtrue)`).

Wipeout and Slipgate factories (`wipeout`, `slipgate` in `qz.factories`) hardcode
`g_champions 1` and `g_characterAbilities 1`. Because the ruleset overlay is
applied after the factory, `map <map> wipeout ql` overrides those values back to
`0` (classic rules), while `map <map> wipeout qc` keeps Live Champions on.

## Overlay cvars

Both profiles set the following keys; see `content/pak01/scripts/rulesets.json`
for the exact values:

* Rules / champions: `g_champions`, `g_characterAbilities`, `g_runes`, `g_speed`,
  `g_gravity`, `g_knockback`, `g_weaponRespawn`.
* Jump / chain jump: `pmove_JumpVelocity`, `pmove_JumpVelocityMax`,
  `pmove_JumpVelocityScaleAdd`, `pmove_JumpVelocityTimeThreshold`,
  `pmove_JumpVelocityTimeThresholdOffset`, `pmove_ChainJump`,
  `pmove_ChainJumpVelocity`, `pmove_StepJumpVelocity`, `pmove_JumpTimeDeltaMin`,
  `pmove_RampJump`, `pmove_RampJumpScale`, `pmove_StepJump`,
  `pmove_CrouchStepJump`.
* Movement: `pmove_AutoHop`, `pmove_BunnyHop`, `pmove_AirAccel`,
  `pmove_AirStopAccel`, `pmove_AirControl`, `pmove_StrafeAccel`,
  `pmove_WalkAccel`, `pmove_WalkFriction`, `pmove_CircleStrafeFriction`,
  `pmove_CrouchSlideFriction`, `pmove_CrouchSlideTime`, `pmove_AirSteps`,
  `pmove_AirStepFriction`, `pmove_DoubleJump`, `pmove_CrouchSlide`,
  `pmove_noPlayerClip`.
* Champion hover: `pmove_BlinkHoverHeight`, `pmove_BlinkHoverControl`,
  `pmove_BlinkHoverClimb`.

`pmove_DoubleJump` and `pmove_CrouchSlide` global flags stay `0` in both
profiles: in Live Champions those movement traits are granted per champion by
`G_ChampionApplyMovement` (DOOM Slayer, Slash, Strogg & Peeker, Anarki, Sorlag,
Blink), not to every player.

## Rotation, map pool and vote propagation

`SV_StartRandomMap_f`, `SV_SetNextMap`, the map-wrap restart in `sv_main.c` and
the end-of-match map vote handler in `g_main.c` append the active ruleset to the
composed `map` command when `g_ruleset` is non-empty, so rotations/votes keep the
selected profile.

## Stats and UI

* `MATCH_STARTED`, `PLAYER_STATS` and `MATCH_REPORT` JSON documents now include
  top-level `RULESET` (string from `g_ruleset`), `CHAMPIONS` and
  `CHARACTER_ABILITIES` (integers).
* Start Match maps the `qz_serverMode` preset to `qc` (Live Champions) or `ql`
  (Classic) and emits the three-argument map command.
* Ranked stores ratings/ladder entries per `(mode, ruleset)` in `ranked.dat`
  (old mode-only entries migrate to the ruleset selected by the saved toggle);
  reports with a `RULESET` field update that ruleset's bucket. Wipeout/Slipgate
  ranked matches always launch with `qc`.
