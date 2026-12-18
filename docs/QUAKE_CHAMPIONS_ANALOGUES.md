# Quake Champions -> IRON VEIL analogues

Source: Quake Champions Wiki champion pages and the Live Champions research table; the goal is an
engine-appropriate, server-authoritative analogue rather than a byte-for-byte copy. The implementation
reference for movement, passives, body tuning and HUD replication is `QUAKE_CHAMPIONS_PHYSICS.md`.

Current roster: **29 champion IDs** (`CHAMPION_NONE` = Recruit plus 28 selectable champions, including the new
Magican). All active ability cooldowns are **45 seconds** in the table; Athena's grappling hook uses 3 charges
with 15 s recharge per charge (45 s total), and VEGA's passive shortens its effective interval by 25%.

## Ability table

| Champion | QC active / passive | IRON VEIL active | IRON VEIL implementation / adaptation |
|---|---|---|---|
| Recruit | Training character | none | Baseline 100 HP, no passive, no active ability. |
| Ranger | Dire Orb / Son of a Gun | `CHAMPION_ABILITY_ORB` | Existing orb launch, anchored teleport and telefrag splash. **Override:** 30% less damage from own rockets than others; resistance is applied late after knockback is computed/applied so rocket-jump height/knockback is unchanged. Orb self-damage keeps its own 75% reduction. |
| Anarki | Injection / Hoverboard Pro | `CHAMPION_ABILITY_INJECTION` | Heals 50 HP, permanently adds +5 max health per use (stack cap +25, persists across respawn and resets on champion switch), 10 s +25% speed. Plays a first-person QL holdable medkit model (`models/powerups/holdable/medkit.md3`) with procedural raise/inject/lower animation, medkit sound and per-champion voice вЂ” never `EV_POWERUP_REGEN`. |
| Nyx | Ghost Walk / Wall Jump | `CHAMPION_ABILITY_GHOST` | 3 s invisible + damage immunity (`PW_INVIS`), then telefragging enemies within 60 u on return. **Override:** passive bounces/repels off walls while airborne; there is no wall cling, wall hang or wallrun state. |
| Slash | Plasma Trail / Crouch Slide | `CHAMPION_ABILITY_PLASMA` | Visible plasma trail segments (`b_orb.md3`, blue light) dropped as Slash moves; segments tick 10 damage every ~420 ms and detonation deals 25 area damage once per enemy in range. Fixed the immediate-detonation bug (controller no longer tests its own zero `health`). Reactivate detonates without spending a second charge. Sound on start/detonate. Crouch slide trigger/momentum fixed. |
| Athena | Grappling Hook / Ramp Jump | `CHAMPION_ABILITY_GRAPPLE` | 3 charges, 15 s recharge each. QL `ET_GRAPPLE` hook model, chain rope shader, first-person grapple viewmodel, grave/hook sounds. Linear + swing movement in `PM_AthenaGrappleMove`; second press while flying applies a sharp swing impulse toward the look direction **without detaching the anchor**. Auto-releases on arrival or after 4.5 s. Ramp-jump launch flag preserved. |
| Visor | Piercing Sight / Full Sprint | `CHAMPION_ABILITY_SIGHT` | For 5 s the server reports enemy distance/direction to Visor and cgame draws through-wall enemy POI markers locally while the active stat bit is set (no global broadcast leak). |
| Galena | Unholy Totem / Channeling | `CHAMPION_ABILITY_TOTEM` | Visible, destructible (50 HP) totem (`teleporter.md3`, green light) lasts 15 s; heals owner/allies 5 HP every 0.5 s and burns enemies for 5 damage. Channeling: health pickups reduce cooldown by 3 s. |
| B.J. Blazkowicz | Dual Wield / Regeneration | `CHAMPION_ABILITY_DUAL` | 5 s fire-rate doubling via `EF_CHAMPION_DUAL` in `PM_ScaleWeaponReloadTime` (no speed bonus, no `PW_HASTE` misuse). Regeneration at 3 s delay / 100 ms per pip. |
| DOOM Slayer | Berserk / Double Jump | `CHAMPION_ABILITY_BERSERK` | 6 s +30% speed and 75-damage gauntlet. Double jump via `PMF_DOUBLE_JUMPED` (one air jump per landing). |
| Strogg & Peeker | Drone Strike / Stroyent | `CHAMPION_ABILITY_DRONE` | Deploys a 90 HP Peeker drone (`r_orb.md3` + orange light, 15 s) and **immediately transfers control to it**: server-authoritative 3D flight with world/playerclip collision, mouse look and `+attack` Peeker hyperblaster (6 damage/180 ms, every third shot launches the custom 18-damage drone rocket with 100-radius splash) plus rail-trail/plasma impact FX and sound. While piloting, Strogg's body is locked crouched/immobile at the activation anchor, takes damage normally, and renders semi-transparent (~55% alpha ghost shader) to everyone via `entityState.frame = CHAMPION_DRONE_SEATED_FRAME`; cgame overrides the local camera to the drone, predicts look angles, disables body prediction and hides the normal weapon viewmodel. Pressing ability again launches a rocket from the drone and detonates it for 75 area damage (160 radius) before returning control; drone destruction, expiry (15 s), owner death, disconnect, champion switch or respawn also restore body/camera state and remove the drone. Other players see the drone as an `ET_GENERAL` entity (`generic1 = CHAMPION_DRONE_MARKER`, `otherEntityNum = owner`); no QL wire widths were changed. Stroyent passive heals 15 HP on kills. Crouch slide enabled. |
| Death Knight | Flame Strike / Charring + Forged Skin | `CHAMPION_ABILITY_FLAME` | 3 burning fireball rockets (`nova_fireball`) each spawning visible persistent fire-trail segments (`r_orb.md3` + orange light) that burn enemies for 5 damage per ~420 ms; direct/splash fire applies a 2.6 s burning DoT. Forged Skin/Charring: complete fire/lava/fireball/fire-trail/afterburn immunity. Acid-free fire DoT is skipped for Death Knight/Khan. |
| Eisen | Sentry Turret / Repurpose | `CHAMPION_ABILITY_TURRET` | **Override:** 125 HP sentry with **no lifetime timer** (persists until destroyed), model fallback `models/weapons2/machinegun/machinegun.md3` + warm light, machinegun firing sound and impact FX. Targets visible enemies with line of sight and no distance or FOV restriction. Repurpose: armor pickups reduce cooldown by 3 s. Only one owned turret/drone per type at a time (a new deployment clears the old one). |
| Sorlag | Acid Spit / Acid Fiend | `CHAMPION_ABILITY_ACID` | Two acid grenades (`nova_acid`) plus a visible 6 s acid pool (`medium_sphere.md3`, green light). Acid/pool damage and DoT bypass Sorlag/Klesk/Toxin via classname+duration check; enemies get a 2.6 s acid burn. Bunny-hop CPMA profile. |
| Clutch | Barrier / Acceleration | `CHAMPION_ABILITY_BARRIER` | 5 s barrier halves incoming damage, spawns a visible `models/powerups/shield/shield.md3` shield, and fires a mining laser at the best enemy in front every 260 ms (7 damage, rail trail + firing sound). Acceleration passive includes double-tap directional air/ground dodge dash. |
| Scalebearer | Bull Rush / Heavyweight | `CHAMPION_ABILITY_RUSH` | 2.6 s rush at 700 speed, 2/3 incoming damage during rush, speed-scaled body-check damage/knockback; Heavyweight collision damage after two ground steps. |
| Keel | Grenade Swarm / Reinforced + Stockpile | `CHAMPION_ABILITY_GRENADES` | Fires a 5-grenade shoulder burst. Reinforced keeps 10% splash damage resistance. Stockpile: ammo pickups reduce cooldown by 3 s. |
| Sarge | Fortify / Armor Plating | `CHAMPION_ABILITY_FORTIFY` | Restores 50 armor up to the champion armor cap with the new per-champion ability sound/event (no `EV_POWERUP_REGEN` misuse); armor plating regen profile retained. |
| Klesk, the Hollow | Acid Web / Hollow Hide | `CHAMPION_ABILITY_ACID` | Acid volley + visible corrosive pool; complete acid/pool/DoT immunity via Hollow Hide. |
| Orbb, the Watcher | All-Seeing Eye / Silent Steps | `CHAMPION_ABILITY_SIGHT` | 5 s through-wall sight (cgame wall-hack markers + reports). Silent footsteps flag and reduced fall damage. |
| Uriel, the Judged | Wrath Ward / Judgement | `CHAMPION_ABILITY_BARRIER` | Barrier shield halves incoming damage for 5 s; heavy frame knockback resistance and extra armor/armor regen. |
| Samuel Hayden | Sentinel Turret / Argent Plating | `CHAMPION_ABILITY_TURRET` | Same 125 HP infinite-lifetime overriding sentry as Eisen, with armor regen passive. |
| VEGA | Tactical Scan / Predictive Logic | `CHAMPION_ABILITY_SCAN` | Reports nearby visible enemy distance/direction; 25% faster cooldown interval. |
| Cyberdemon | Rocket Barrage / Hellforged | `CHAMPION_ABILITY_GRENADES` | 5-grenade spread and 20% explosive (grenade/rocket/plasma splash) resistance. |
| Khan Maykr | Solar Flare / Maykr Flight | `CHAMPION_ABILITY_FLAME` | 3 burning fireballs with trails; slow fall (`gravityScale 0.86`) and full lava immunity. |
| Blink | Phase Shift / Slipstream | `CHAMPION_ABILITY_PHASE` | **Override:** 3 s 70% invisibility via `EF_CHAMPION_INVIS70` (rendered with partial alpha/ghost shader). Can shoot normally; no invulnerability, no telefrag, no `PW_INVIS` full invisibility. Passive second jump press starts an ascend/hover (~3вЂ“4 normal jumps / ~165 u, 50% movement control) instead of a double-jump impulse; tunable `pmove_BlinkHover*` cvars. |
| Toxin | Toxic Flood / Contamination | `CHAMPION_ABILITY_ACID` | Acid grenades + lingering pool with full acid/DoT immunity. |
| Bulwark | Aegis / Hold the Line | `CHAMPION_ABILITY_BARRIER` | Barrier shield halves incoming damage; 15% damage reduction while standing still / slow. |
| Magican (new) | Mirror clone / Arcane Echo | `CHAMPION_ABILITY_CLONE` | First press spawns one visible player-model copy (ET_PLAYER using owner's model via `clientNum = owner`) 34 u ahead moving straight forward at 520 u/s; copy blocks/hits like a player proxy and is destroyed by enemy damage or enemy contact, revealing that enemy through `G_PointOfInterest` and chat/team scan. Second press while active switches the single copy into sync mode: it mirrors the owner's position, view angles, legs/torso animations and weapon every tick. Copy expires after 8 s, during its own cooldown (45 s), and is cleaned up on owner death, disconnect, champion switch and round/spawn reset. Model fallback: `xaero`. |

## Ability event, sounds and HUD

- Activation sends `EV_CHAMPION_ABILITY` with the champion ID. Cgame plays a per-champion ability sound and
  (for the local player) a per-champion QL voice line registered from `sound/player/<model>/*` in `pak00.pk3`,
  drives the Anarki medkit / Athena grapple viewmodel animations and sets the server torso-attack use window.
- Per-champion ability sounds are registered lazily in `cg_championmenu.c` from existing pak00 assets; every
  referenced sound was verified present in `pak00.pk3` (no missing-asset warnings).
- The ability HUD shows for every champion ID (including Recruit's disabled badge): champion icon (fallback
  colored short badge), champion-specific accent color and short code, the actual bound ability key hint,
  `READY` highlight/active pulse, charge pips for Athena, an hourglass glyph plus falling-sand sweep and
  numeric seconds while cooling. Replicated state lives in `STAT_ABILITY_COOLDOWN` (centiseconds) and
  `STAT_ABILITY_STATE` (low nibble charges, bit 4 active). `MAX_STATS` is 16.
- Default bind: `V` is bound to `ability` only when unbound; Settings -> Input has a "Champion Ability" row.

## Notes

- All 29 IDs in `bg_public.h`/`bg_misc.c` are implemented; `GT_MAX_GAME_TYPE` is untouched so the separate
  Wipeout/Slipgate work can be layered on later.
- Magican is an original IRON VEIL champion using the QL `xaero` model fallback; his clone does not copy
  health, weapons' ammo or firing input вЂ” it is a decoy/mirror entity that reveals attackers and can be shot
  or touched.
- Classic rules (`g_champions 0`) leave normal Q3 movement/behavior; Live Champions and `g_characterAbilities`
  gate the champion logic as before.
