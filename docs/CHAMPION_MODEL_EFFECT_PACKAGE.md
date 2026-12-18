# IRON VEIL - champion model, animation and effect package

This document is the production plan for replacing placeholder QL assets with a
consistent per-champion package. It is intentionally data-driven: one model set,
one icon set, one effect family per champion.

## Asset contract

For every champion ID:

```
models/players/<model>/lower.md3
models/players/<model>/upper.md3
models/players/<model>/head.md3
models/players/<model>/lower_default.skin
models/players/<model>/upper_default.skin
models/players/<model>/head_default.skin
models/players/<model>/icon_default.tga
models/players/<model>/animation.cfg
```

Optional per-champion effects:

```
models/champions/<champion>/<ability>_projectile.md3
models/champions/<champion>/<ability>_impact.md3
gfx/champions/<champion>/<ability>_trail.tga
gfx/champions/<champion>/<ability>_flash.tga
sound/champions/<champion>/<ability>.ogg
```

## Current 29 champion mapping (including Magican)

| Champion | Model | Icon | Signature effect |
|---|---|---|---|
| Recruit | bitterman | bitterman/default | none |
| Ranger | ranger | ranger/default | blue orb + teleport flash |
| Anarki | anarki | anarki/default | injection needle + green pulse |
| Nyx | mynx | mynx/default | ghost smoke + wall-jump dust |
| Slash | slash | slash/default | plasma trail + delayed explosion |
| Athena | james | james/default | grapple hook + ladder jump dust |
| Visor | visor | visor/default | wall-hack pulse rings |
| Galena | lucy | lucy/default | totem beam + poison ring |
| B.J. Blazkowicz | biker | biker/default | dual muzzle flashes |
| DOOM Slayer | doom | doom/default | berserk red screen + gauntlet trail |
| Strogg & Peeker | klesk | klesk/default | flying Peeker + fire trail |
| Death Knight | bones | bones/default | fireball trail + lava immunity glow |
| Eisen | hunter | hunter/default | turret deploy + machinegun sparks |
| Sorlag | sorlag | sorlag/default | acid spit + acid pool |
| Clutch | tankjr | tankjr/default | barrier shield mesh + dash streak |
| Scalebearer | grunt | grunt/default | bull-rush dust + impact shockwave |
| Keel | keel | keel/default | sequential grenade tosses |
| Sarge | sarge | sarge/default | fortify armor flash |
| Magican | xaero | xaero/default | mirror clone player-model proxy |

## Effect families

- **Projectile**: mesh + trail texture + impact decal + sound.
- **Beam**: additive cylinder/ribbon, start/end points, fade in 0.2 s.
- **Aura**: translucent sphere/ring following owner; pulse every 0.5 s.
- **Deployable**: turret/totem/drone mesh, idle spin, deploy and death effects.
- **Trail**: ribbon or particle emitter, lifetime and color per ability.
- **Wall-hack**: through-wall silhouette + distance ring; only in Live Champions.

## Ten new champion designs

These are designed for the existing IRON VEIL systems and reuse the current
ability framework until dedicated models are produced.

1. **Klesk, the Hollow** (Quake 3 lore) - model `klesk` variant.
   Active: `ACID` - corrosive spit and pool.
   Passive: reduced acid damage, faster crouch movement.
2. **Orbb, the Watcher** (Quake 3 lore) - model `orbb`.
   Active: `SIGHT` - eye-beam wall-hack for 5 s.
   Passive: silent footsteps and reduced fall damage.
3. **Uriel, the Judged** (Quake 3 lore) - model `uriel`.
   Active: `BARRIER` - divine shield, 50% damage reduction.
   Passive: slower knockback, brighter outline.
4. **Samuel Hayden** (DOOM lore) - model `sarge` variant.
   Active: `TURRET` - Argent sentry.
   Passive: armor regeneration out of combat.
5. **VEGA** (DOOM lore) - model `orbb` variant.
   Active: `SCAN` - tactical enemy scan.
   Passive: faster ability cooldown recovery.
6. **Cyberdemon** (DOOM lore) - model `bones` variant.
   Active: `GRENADES` - triple rocket barrage.
   Passive: 20% explosive resistance, heavy weight.
7. **Khan Maykr** (DOOM lore) - model `james` variant.
   Active: `FLAME` - solar fireballs with trail.
   Passive: slow fall, reduced lava damage.
8. **Blink** (Tracer-inspired) - model `mynx` variant.
   Active: `GHOST` - short phase and telefrag.
   Passive: one air dash per jump.
9. **Toxin** (Caustic-inspired) - model `lucy` variant.
   Active: `ACID` - gas trap and damage pool.
   Passive: immunity to own gas, faster reload.
10. **Bulwark** (Gibraltar-inspired) - model `tankjr` variant.
    Active: `BARRIER` - dome shield for the team.
    Passive: 15% damage reduction while standing still.

## Implemented fallback assets (IRON VEIL Live Champions)

The current build does not ship new binary models; implemented abilities request existing Quake Live pak00 assets through

`G_ModelIndex` / cgame registration:

- Slash Plasma Trail segment: `models/powerups/orb/b_orb.md3` + blue constant light.
- Death Knight fire trail segment: `models/powerups/orb/r_orb.md3` + orange light.
- Galena Unholy Totem: `models/powerups/holdable/teleporter.md3` + green light.
- Eisen/Samuel Hayden Sentry Turret: `models/weapons2/machinegun/machinegun.md3` + warm light, machinegun firing sound/impact FX.
- Strogg Peeker drone: `models/powerups/orb/r_orb.md3` + orange light.
- Clutch Barrier: `models/powerups/shield/shield.md3` + blue light.
- Acid pool: `models/powerups/health/medium_sphere.md3` + green light.
- Anarki Injection: `models/powerups/holdable/medkit.md3` (first-person procedural raise/inject/lower viewmodel and third-person usage model) + `sound/items/use_medkit.ogg`.
- Athena Grapple: `models/weapons2/grapple/grapple_hook.md3` (hook entity), `models/weapons2/grapple/grapple.md3` (viewmodel), QL chain rope shader, `sound/weapons/grapple/grfire.ogg`. 
- Magican clone: reuses owner player model (`ET_PLAYER`, `clientNum = owner`); Magican fallback model is `xaero` (`models/players/xaero/icon_default.png` exists in pak00).

Per-champion ability and voice sounds are registered lazily in `code/cgame/cg_championmenu.c` using paths verified in `pak00.pk3`.

## Implementation note

Adding unique champions requires a champion ID independent of the player model,
because the current system derives the champion from `model` and the base QL
asset set has fewer than 28 unique models. The next step is:

- add `champion` to userinfo / playerState;
- select champion by ID in UI/H overlay;
- keep `model` as a cosmetic field only in Classic;
- in Live Champions force the canonical champion model.
