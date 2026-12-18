# Quake Champions — physics and passive analogues in IRON VEIL

This is the implementation reference for the Live Champions movement layer and passive traits. Active abilities
are documented separately in `QUAKE_CHAMPIONS_ANALOGUES.md`.

The roster now contains 29 selectable champion IDs (28 original entries plus Magican). Recruit is the
baseline/no-ability entry.

## Movement model

Quake Champions characters differ in three layers:

1. **Base movement profile** — speed, acceleration, air control, gravity, friction and jump behaviour.
2. **Passive/body trait** — fall damage, health/armor economy, slide, hover, wall bounce, elemental resistance.
3. **Active ability** — handled by `g_champions.c` plus the hook/orb support in `g_missile.c`/`g_weapon.c`.

IRON VEIL uses the existing server-authoritative prediction flags in `bg_pmove.c`:

- `PMF_PROMODE` — CPMA/PQL air control, circle-strafe acceleration and chain-jump rules (Anarki, Sorlag).
- `PMF_CROUCH_SLIDE` — crouch-slide friction and momentum retention (Slash, Strogg & Peeker).
  Crouching while moving at >180 u/s on the ground starts a slide (`pm_crouchSlideTime`, default 2000 ms);
  holding crouch keeps the low-friction slide until the timer ends, releasing crouch ends it, jumping
  cancels it. The client `BUTTON_CROUCH` bit is supported alongside `upmove < 0`.
- `PMF_DOUBLE_JUMPED` — one air jump per landing (DOOM Slayer).
- `PMF_CHAMPION_HOVER` + `EF_CHAMPION_HOVER` — Blink passive: a second jump press while airborne does not
  apply a double-jump impulse; it starts a controlled vertical ascend/hover with reduced air control.
- `PMF_CHAMPION_GRAPPLE` — Athena's hook pull/swing movement in `PM_AthenaGrappleMove`.
- `EF_CHAMPION_RAMPJUMP` — Athena ramp-jump launch profile (`pm_rampJump` path in `PM_DoJump`).
- `EF_CHAMPION_DUAL` — B.J. Blazkowicz Dual Wield fire-rate doubling in `PM_ScaleWeaponReloadTime`.
- `EF_CHAMPION_INVIS70` — Blink 70% invisibility rendering state (no invulnerability, no telefrag).
- `EF_CHAMPION_ACCEL_FAST/SLOW` and `EF_CHAMPION_HITBOX_SMALL/LARGE` — body acceleration and hitbox tuning.

`playerState_t.eFlags` and `entityState_t.eFlags` are serialized with 29 bits so the champion flags actually
reach prediction and cgame (the old 16/19-bit widths truncated the high champion bits).

`G_ChampionApplyMovement()` applies movement flags and hitbox bounds at spawn/switch/model change.
`G_ChampionSpawn()` resets ability state and restores health/armor caps. `ClientSpawn()` preserves the selected
champion, announced champion and Anarki max-health bonus across the client struct reset.

## Per-champion physics / passives

| Champion | Passive implementation |
|---|---|
| Recruit | Baseline 100 HP / 0 AP, no active ability. |
| Ranger | **Son of a Gun override:** takes 30% less damage from own rockets than other champions. The 0.70 scale is applied *after* `G_Damage` computes and applies knockback, so rocket-jump height/knockback is unchanged. Dire Orb teleport/telefrag remains. |
| Anarki | CPMA air control (`PMF_PROMODE`); 112% speed, 88% gravity; regeneration profile; Injection permanently adds +5 max health per use (cap +25) and heals 50 HP. |
| Nyx | **Wall Jump override:** airborne wall contact with horizontal speed >170 reflects/repels the player away from the wall (0.82 reflection + 250 outward, capped 760, 320 ms cooldown). There is no wall cling, wall hang, or wallrun state. Light 110% speed, 90% gravity. |
| Slash | Crouch-slide physics; 110% speed, 92% gravity. Plasma Trail active. |
| Athena | Ramp-jump launch flag preserves vertical momentum on ramp/step launches. Grapple uses 3 charges (15 s recharge each, 45 s total to refill). |
| Visor | Full Sprint: 108% speed, 82% gravity, higher acceleration profile; ammo regen 1. |
| Galena | Channeling: picking up health reduces totem cooldown by 3 s (including while recharging). |
| B.J. Blazkowicz | Regeneration (3 s delay, 100 ms/pip); Dual Wield doubles fire rate for 5 s with no speed bonus (uses `EF_CHAMPION_DUAL`, not `PW_HASTE`). |
| DOOM Slayer | Double jump (`PMF_DOUBLE_JUMPED`, one air jump) and Berserk speed/gauntlet damage. |
| Strogg & Peeker | Crouch-slide movement; Stroyent heals 15 HP on each kill; Drone Strike deploys a piloted 90 HP Peeker (camera takeover, frozen crouched translucent body, hyperblaster + rocket, reactivation detonation). |
| Death Knight | **Forged Skin / Charring:** immune to lava (`MOD_LAVA`), fireball/fire-trail classnames (`nova_fire*`) and afterburn. Fire damage from Death Knight sources applies a 2.6 s burning DoT to valid enemies. |
| Eisen | Repurpose: armor pickups reduce turret cooldown by 3 s. **Override:** Sentry Turret has 125 HP, no lifetime timer, and selects visible enemies with line of sight, with no range or FOV check. |
| Sorlag | CPMA bunny-hop acceleration; Acid Fiend immunity to all `nova_acid*` damage and acid DoT; 95% speed, 106% gravity, 85% fall damage. |
| Clutch | Acceleration run profile; double-tap a movement direction for an air/ground dodge dash (900 ms cooldown); Barrier halves incoming damage for 5 s and fires a mining laser at the tracked enemy in front. |
| Scalebearer | Heavyweight: collision damage after two ground steps, speed-scaled impact and heavy knockback weight; Bull Rush sets 700 speed for 2.6 s, reduces incoming damage and adds impact damage/knockback. |
| Keel | Reinforced: 10% splash damage resistance. Stockpile: ammo pickups reduce Grenade Swarm cooldown by 3 s. Ability now fires a 5-grenade burst. |
| Sarge | Legacy armor plating: extra starting armor, 3 s armor regen; Fortify restores 50 armor up to the champion cap. |
| Klesk, the Hollow | Hollow Hide immunity to acid/pools and acid DoT; 102% speed, 96% gravity; Acid Web. |
| Orbb, the Watcher | Silent Steps: server prediction sets `noFootsteps`; 65% fall damage, 106% speed, 84% gravity; All-Seeing Eye. |
| Uriel, the Judged | Heavy knockback weight (1.10) and extra armor/armor regen; Wrath Ward barrier. |
| Samuel Hayden | Extra starting armor, 3 s armor regen, slow heavy movement (94%); Sentinel Turret (125 HP infinite lifetime). |
| VEGA | Predictive Logic: ability cooldown interval is reduced by 25% (45 s becomes 33.75 s); Tactical Scan. |
| Cyberdemon | Hellforged: 20% less explosive damage (grenade/rocket/plasma splash); slow heavy movement; Rocket Barrage (5-grenade spread). |
| Khan Maykr | Maykr Flight: 86% gravity and complete lava immunity (`MOD_LAVA`); Solar Flare triple fireballs. |
| Blink | **Slipstream override:** second jump press causes an ascend/hover instead of a double-jump impulse, reaching roughly 3–4 normal jump heights (~165 units by default) with 50% movement control. Tunable cvars: `pmove_BlinkHoverHeight` (default 165), `pmove_BlinkHoverControl` (default 0.5), `pmove_BlinkHoverClimb` (default 220). Phase Shift gives 70% invisibility (`EF_CHAMPION_INVIS70`) for 3 s; can shoot normally, no invulnerability, no telefrag, no `PW_INVIS`. |
| Toxin | Contamination immunity to acid/pools and acid DoT; Toxic Flood. |
| Bulwark | Hold the Line: 15% damage reduction while moving slowly/standing still; Aegis barrier. |
| Magican | Arcane Echo passive: mirror copy reveals enemies that destroy it or touch it; Mirror Clone active (see analog doc). |

## Body mass / acceleration / hitbox / speed tuning

| Champion | Speed | Gravity | Fall dmg | Weight | Accel | Hitbox | Start HP / AP | Armor cap |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Recruit | 100% | 100% | 100% | 100% | 100% | 100% | 100 / 0 | 100 |
| Ranger | 100% | 100% | 25% | 100% | 100% | 100% | 125 / 50 | 150 |
| Anarki | 112% | 88% | 100% | 85% | 115% | 92% | 125 / 0 | 100 |
| Nyx | 110% | 90% | 100% | 88% | 112% | 94% | 125 / 0 | 100 |
| Slash | 110% | 92% | 100% | 90% | 110% | 95% | 125 / 0 | 100 |
| Athena | 108% | 92% | 100% | 95% | 105% | 97% | 125 / 0 | 100 |
| Visor | 108% | 82% | 100% | 95% | 110% | 98% | 125 / 50 | 150 |
| Galena | 100% | 100% | 100% | 100% | 100% | 100% | 125 / 50 | 150 |
| B.J. Blazkowicz | 100% | 100% | 100% | 100% | 100% | 100% | 125 / 50 | 150 |
| DOOM Slayer | 100% | 100% | 100% | 105% | 105% | 106% | 125 / 50 | 150 |
| Strogg & Peeker | 98% | 102% | 100% | 105% | 100% | 104% | 125 / 50 | 150 |
| Death Knight | 100% | 100% | 100% | 115% | 95% | 108% | 125 / 50 | 150 |
| Eisen | 100% | 100% | 100% | 100% | 100% | 100% | 125 / 50 | 150 |
| Sorlag | 95% | 106% | 85% | 110% | 105% | 105% | 125 / 100 | 200 |
| Clutch | 92% | 110% | 80% | 125% | 95% | 112% | 125 / 100 | 200 |
| Scalebearer | 90% | 108% | 75% | 135% | 90% | 118% | 125 / 100 | 200 |
| Keel | 95% | 106% | 85% | 120% | 95% | 110% | 125 / 100 | 200 |
| Sarge | 94% | 106% | 100% | 115% | 95% | 108% | 125 / 100 | 200 |
| Klesk, the Hollow | 102% | 96% | 100% | 105% | 100% | 102% | 125 / 50 | 150 |
| Orbb, the Watcher | 106% | 84% | 65% | 90% | 112% | 94% | 125 / 0 | 100 |
| Uriel, the Judged | 98% | 102% | 90% | 110% | 95% | 110% | 125 / 100 | 200 |
| Samuel Hayden | 94% | 106% | 90% | 125% | 92% | 116% | 125 / 100 | 200 |
| VEGA | 104% | 90% | 100% | 85% | 110% | 102% | 125 / 0 | 100 |
| Cyberdemon | 92% | 110% | 75% | 135% | 90% | 120% | 125 / 100 | 200 |
| Khan Maykr | 104% | 86% | 80% | 90% | 106% | 98% | 125 / 50 | 150 |
| Blink | 110% | 88% | 100% | 85% | 115% | 92% | 125 / 0 | 100 |
| Toxin | 106% | 92% | 100% | 100% | 105% | 104% | 125 / 50 | 150 |
| Bulwark | 90% | 108% | 80% | 135% | 90% | 122% | 125 / 100 | 200 |
| Magican | 105% | 92% | 100% | 100% | 108% | 98% | 125 / 50 | 150 |

Weight scales incoming knockback (`G_Damage`, after challenger knockback computation). Acceleration scales
`PM_Accelerate` via the champion `EF_CHAMPION_*` bits. Hitbox scales both `PM_CheckDuck` bounds and server entity
bounds; cgame scales the visible model by the same class and compensates the vertical origin so feet stay
planted (restored grounding offset for combined model/hitbox scale).

## Cooldowns and charges

All active abilities use a 45-second base cooldown (official QC rule), except Athena's Grappling Hook which has
3 charges with a 15-second recharge per charge (45 seconds total to refill all three). VEGA's passive reduces the
interval by 25%. Recruit has no active ability.

Charges, cooldown, active state and the Strogg drone-piloting flag are packed into the existing 16-bit
`STAT_ABILITY_COOLDOWN` (`STAT_JUMPTIME`) stat without changing stat counts: bits 0-5 = remaining cooldown in
centiseconds (clamped 63), bits 6-9 = available charges, bit 10 = active ability window, bit 11 (`state` bit
`0x20`) = Peeker drone piloting. `MAX_STATS` remains 16, and classic QL eFlags/entityState/playerState field
widths in `msg.c` are untouched. Cgame finds the piloted Peeker by scanning the snapshot (which always
broadcasts it) for `ET_GENERAL` with `generic1 = 0x51` and `otherEntityNum = owner clientNum`.

- `G_ChampionConsumeCharge()` decrements a charge and starts/staggers the recharge timer.
- `G_ChampionTick()` advances recharge, burn DoT, Ghost expiry/telefrag, Phase/Dual expiry, Sight pings,
  wall bounce, mining laser, clone update and armor cap enforcement.
- `G_ChampionReduceCooldown()` is used by health (Galena), armor (Eisen), and ammo (Keel) pickups.

## Health and armor

All champions spawn with 125 HP (Recruit 100). `STAT_MAX_HEALTH`/`pers.maxHealth` baseline is the champion's
start health plus Anarki's persistent injection bonus. Armor starts at the champion's class default (0 light,
50 medium, 100 heavy) and is capped per class (`BG_ChampionMaxArmor`: light 100, medium 150, heavy 200) in
`G_ChampionTick` and Fortify. `g_startingHealth`/`g_startingArmor` still work as server overrides; the champion
minimum is enforced when the global value is lower.

## Asset / visual choices

All non-player champion visuals reuse existing Quake Live `pak00.pk3` assets (no new binary assets were required):

- Plasma Trail segments: `models/powerups/orb/b_orb.md3` + blue `constantLight`.
- Death Knight fire trail: `models/powerups/orb/r_orb.md3` + orange `constantLight`.
- Unholy Totem: `models/powerups/holdable/teleporter.md3` + green light.
- Sentry Turret: `models/weapons2/machinegun/machinegun.md3` + warm light; firing sound
  `sound/weapons/machinegun/machgf1b.ogg` and machinegun impact FX.
- Peeker drone: `models/powerups/orb/r_orb.md3` + orange light; plasma/fire sound. Manual control camera rides the drone with the local orb hidden; seated Strogg uses the invisibility shader at alpha 140 (`entityState.frame = 0x4452`).
- Clutch Barrier: `models/powerups/shield/shield.md3` + blue light; mining laser uses a rail trail.
- Acid pool: `models/powerups/health/medium_sphere.md3` + green light.
- Anarki Injection: `models/powerups/holdable/medkit.md3` with procedural first-person raise/inject/lower
  animation, third-person medkit usage model, `sound/items/use_medkit.ogg` and per-champion voice.
- Athena hook/rope: QL `models/weapons2/grapple/grapple_hook.md3` via `ET_GRAPPLE`, `grapple.md3` viewmodel,
  chain rope shader, QL grapple sounds.
- Magican clone: reuses the owner's player model through an `ET_PLAYER` entity with `clientNum = owner`
  (Magican's own fallback model is `xaero`).

## Notes / known approximations

- Award/voice lines use the existing QL per-model sound files (`sound/player/<model>/*`) and a unique
  ability sound registered in cgame from `pak00.pk3`.
- True Quake Champions wall-cling/wallrun, precise ramp-jump physics and anime-style grapple rope simulation
  are not cloned; the analogues above are deterministic and server-authoritative. Strogg's Peeker drone is
  manually piloted server-authoritatively through the owner's usercmd (PVS is built from the drone camera while
  piloting); classic clients that do not know the custom stat/entity markers still receive protocol-valid
  snapshots, but only this codebase's cgame performs the camera takeover and translucent seated rendering.
- Ability cooldown/active state is server-authoritative; cgame draws the icon, per-champion badge/color,
  hourglass/sand sweep, seconds countdown, charge pips, ready highlight and the actual bound ability key hint. HUD cvars:
  `cg_championAbilityHud` (default 1), `cg_championAbilityX` (588), `cg_championAbilityY` (404),
  `cg_championAbilitySize` (40). The `ability` command is bound to `V` by default only when `V` is unbound,
  and is exposed as "Champion Ability" in Settings -> Input.
