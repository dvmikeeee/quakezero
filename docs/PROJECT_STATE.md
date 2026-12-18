# IRON VEIL — Project State & Development Notes

Last updated: 2026-12-18
Current version: **1.3.34** (`NOVA_CLIENT_VERSION` in `code/qcommon/q_shared.h`).

## Workflow rule (important)

Whenever a global change or fix is made:
1. Bump `NOVA_CLIENT_VERSION` and update the release notes in `CHANGELOG.md`.
2. Update this file (`docs/PROJECT_STATE.md`) and the relevant feature doc under `docs/`.
3. Sync changed files to the build clone before building:
   - canonical repo: `C:\Users\promi\.local\share\opencode\worktree\87af77\mighty-wolf`
   - build/test clone: `D:\prj\newquake`
4. Stop `quakezero*` before rebuilding DLLs (avoid `LNK1104`).
5. Build with MSVC v143:
   ```powershell
   msbuild misc\msvc\<project>.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /m /v:minimal
   ```
   Relevant projects: `quakezero.vcxproj`, `ui.vcxproj`, `cgame.vcxproj`,
   `qagame.vcxproj`, `opengl1.vcxproj`, `opengl2.vcxproj`, `vulkan.vcxproj`.
6. Run smoke/feature checks and leave the game stopped after tests.

## Runtime layout

- Executable: `D:\prj\newquake\build\Release\x64\quakezero.x86_64.exe`
- Runtime dir: `D:\prj\newquake\build\Release\x64\baseqz\`
- Main modules: `uix86_64.dll`, `cgamex86_64.dll`, `qagamex86_64.dll`,
  `pak01.pk3` (generated from `content\pak01`), `qzbin.pk3`.
- Logs/artifacts: `qbrowser` console log `baseqz\qconsole.log`, crash reports
  `baseqz\crash.txt`; screenshots in `screenshots\`.
- Test helper: `C:\Users\promi\AppData\Local\Temp\opencode\gp.ps1`
  (`shot`, `click`, `key`, `keydown`, `keyup`, `move`); screenshots land in
  `screenshots\<name>.png`.

## Product / architecture overview

### Client identity
- Brand: **IRON VEIL**, version 1.3.34.
- `PRODUCT_NAME "ironveil"`; `PRODUCT_NAME_LEGACY "ioquakelive"` retained
  for classic Quake Live compatibility.
- Home paths: `ironveil` / `.ironveil`; legacy `ioquakelive` migration
  retained. `BASEGAME "baseqz"`, Steam paths and internal MSVC/Makefile
  filenames (`quakezero`) intentionally preserved for compatibility.
- Source of user identity macros: `code/qcommon/q_shared.h`.

### Live Champions
- 29 champions defined in `code/game/bg_public.h`, `bg_misc.c`, implemented
  in `code/game/g_champions.c`; cgame/UI in `cg_championmenu.c`, `ui_champions.c`.
- Key rules/overrides and data: `docs/QUAKE_CHAMPIONS_PHYSICS.md`,
  `docs/QUAKE_CHAMPIONS_ANALOGUES.md`, `docs/CHAMPION_MODEL_EFFECT_PACKAGE.md`.
- Ability-use default bind configurable in settings; HUD shows ability icon,
  cooldown state, hourglass/sweep, seconds, and charge pips.
- Wire compatibility: `MAX_STATS` 16 and classic entity/player eFlags widths
  preserved; ability cooldown packed in `STAT_JUMPTIME` (`STAT_ABILITY_COOLDOWN`).

### Game modes
- Core modes: FFA, Duel, Race, TDM, CA, CTF, 1FCTF, Harvester, Freeze Tag,
  Domination, Attack/Defend, Red Rover.
- **Wipeout** (`GT_WIPEOUT=13`) and **Slipgate** (`GT_SLIPGATE=14`):
  `code/game/g_gametype_wipeout.c`, `code/game/g_gametype_slipgate.c`,
  rules in `docs/WIPEOUT_SLIPGATE.md`.
- **ql/qc rulesets**: `map <map> <factory> [ql|qc]`;
  `code/server/sv_rulesets.c`, `content/pak01/scripts/rulesets.json`,
  docs `docs/QL_QC_RULESETS.md`. `g_ruleset` published in serverinfo and
  match stats; Ranked ratings keyed by `(mode, ruleset)`.

### Central backend & protected community servers
- `backend/`: stdlib HTTP JSON API v1 + SQLite MVP (`store.py`, `server.py`);
  tests `tools/central/test_central.py`; docs `docs/CENTRAL_ARCHITECTURE.md`.
- `tools/central/agent.py`: sidecar for server registration, heartbeat,
  assignments, report spooling/retry, plugin verification/update/rollback.
- `code/client/cl_central.c`: client auth/queue/status/attestation commands
  and background polling; `docs/CENTRAL_CLIENT.md`.
- CVars: `cl_centralEnable` (default 0), `cl_centralUrl`, `cl_centralToken`,
  `cl_centralDevAuth`, `cl_centralPollMs`, `cl_centralRegion`,
  `cl_centralTicket`, `cl_centralStatus`, `cl_centralAttestToken`.
- MVP uses HMAC-SHA256 and SQLite; production path: TLS reverse proxy,
  PostgreSQL + Redis, Ed25519 signing, clustering (see architecture doc).

### UI / visual system
- Shared animation core in `code/ui/ui_web.c/.h`: `SM_AnimTime`, `SM_AnimDt`,
  `SM_Ease`, `SM_Approach`, `SM_Hover`, `SM_AnimPageChanged`.
- Top navigation bar and dropdowns in `ui_home.c` (`UI_Home_Banner`,
  `UI_Home_DrawColumn`, `UI_Home_DrawDropdown`); closes on outside click or
  page change; drawn late on all menu pages.
- Categories in Settings: Gameplay, Video, Audio, Controls, HUD,
  Scoreboard, Interface, with compact sub-tabs and scrollable pane.
- Intro splash: `UI_Home_DrawIntro()` in `ui_home.c` (4.2 s fade/skip);
  skip via `cl_skipIntro 1` or direct-connect `cl_introSkipped`.
- Logo asset: `content/pak01/ui/assets/iron_logo.png`.

### In-Game HUD (IRON VEIL)
- `code/cgame/cg_ironhud.c`: clean dark-glass / cool-blue in-game HUD
  using Barlow fonts (`fonts/Barlow-Regular.ttf`, `fonts/Barlow-Bold.ttf`),
  glass panels, accent strips, vital/ammo bars, powerup/holdable/key/rune/flag
  pills, kill feed and chat.
- `cg_hudStyle` (default `0`, archived, Settings > HUD > HUD Layout):
  - `0` IRON Minimal — slim centered bottom bar, top-left match pill.
  - `1` Classic Compact — three bottom glass pills, top-left match strip.
  - `2` Corner Cards — bottom-left vitals/badges, bottom-right weapon card,
    top-center match card.
  - `3` Centered Esports — HP/AP chips under crosshair, compact bottom weapon
    bar, top-center match card.
  - `4` Tournament Top Bar — top vitals/match/weapon cards, left powerup strip
    and kill feed, bottom free.
  - `5` Legacy Menu HUD — original editable `cg_hudFiles` menus and HUD editor.
- Covers FFA/Duel/TDM/CTF/CA/round modes/Race (timer, score/limit, rank,
  rounds, overtime, checkpoints); health overmax and armor tiered/overmax bars;
  infinite/low/zero ammo; Slipgate HUD stays independent. `cg_hudFiles` is now
  exposed as Legacy HUD Size.

### Bottom-right frag score (1.3.8)
- Every IRON HUD player layout draws a compact glass score chip in the bottom-right corner with only `own : enemy` frag counts: team modes use own/enemy team frags (`cgs.scores1/2` ordered by local team), FFA/Duel use your score against the highest enemy score. No extra stats or labels are shown.

### Low-latency audio & 1000 FPS defaults (1.3.6)
- Fresh configurations default to `r_mode 23` (1920x1080) in GL1/GL2/Vulkan, `s_audioQuality 2` (Studio 48 kHz / 16-bit), `s_mixahead 0.02`, `s_mixPreStep 0.004`, and `com_maxfps 1000` (engine and cgame registrations). Existing archived configs keep their saved values.

### Compact match clock (1.3.1)
- All five IRON layouts draw a compact translucent match-clock chip centred just below the crosshair (`y=286..308` in 640x480 space) with a restrained glass style: timer, round/context, score/limit, overtime and race rank/checkpoint info. It never pulses or blocks the aim area. In active matches after warmup the chip is timer-only: no context, score or other labels are drawn beside the clock. The left vertical accent bar is omitted; only the thin border remains around the translucent timer chip. The top match card (rank, timer, score/limit) is spectator-only and is not drawn in player mode. The bottom-right champion ability/portrait HUD is shown only when the server has Live Champions enabled (`g_champions` non-zero and abilities not explicitly disabled); on classic QL servers it is hidden.
- The extra live info strip (`SPD`, `PING`, `K/D`, `ACC`, armor tier/overmax markers) was removed in 1.3.1: the clock is the only added HUD element; vitals, weapon, ammo, status and ability displays remain as before.
- Layout 3 centre HP/AP chips stay at `y=326` to keep separation from the clock.

### Champion polish (1.3.34)
- Ability HUD badge (`cg_championmenu.c`) sizes itself to the actual key bound to `ability` (via `CG_KeyNameForCommand`) and renders it uppercase, instead of a hardcoded `V`; the Champions screen detail/quick guide (`ui_champions.c`) resolves the same binding with `trap_Key_GetBindingBuf`/`KeynumToStringBuf`, showing `UNBOUND` guidance when missing. Server champion info message no longer says `V by default`.
- Athena's 3-charge grapple (`g_champions.c` `G_ChampionTick`) now recharges 15 s per charge (45 s total) instead of adding only `interval / 3` after the first charge.
- Docs: `QUAKE_CHAMPIONS_ANALOGUES.md` (`MAX_STATS` 16, dynamic ability hint), `QUAKE_CHAMPIONS_PHYSICS.md` (sentry line-of-sight, dynamic hint).

### Pause menu players, online friends and right-click context menu (1.3.33)
- Right info rail below CONTROL TIPS lists `PLAYING ON SERVER` (CS_PLAYERS, team colour, YOU/tag, up to 6 rows plus `+N more`) and `STEAM FRIENDS ONLINE` (trap_SteamFriendCount/Get, online/same-game ordering, avatar/nickname/doing, up to 9 rows). Lists refresh every 1.5 s / 2 s.
- Right-clicking a friend opens the original Steam context menu (Join Match, Send Message, Send Invite, View Statistics, View Achievements, Show Steam Profile); right-clicking a player opens View Profile, Add Friend, Toggle Mute, Vote Kick (self only gets View Profile). Left-click friend uses original Join/Profile action; left-click player opens Steam profile. Context closes on ESC, outside click or right-click.

### Pause menu control tips (1.3.32)
- `UI_Ingame_Paint` now resolves the actual key bindings for `+scores`, `champmenu`, `ability` and `togglemenu` via `trap_Key_GetBindingBuf` / `trap_Key_KeynumToStringBuf` instead of showing hardcoded TAB/H/V/ESC; missing bindings show `UNBOUND` (close panel falls back to ESC). Keys are aligned in their own column.

### Twitch channel chat (1.3.31)
- `cl_twitchChannel` (Settings > Streaming > Twitch Channel, archived/user-saved; accepts a channel login or `twitch.tv` URL, empty disables) starts a local background WinHTTP WebSocket connection to `wss://irc-ws.chat.twitch.tv:443` in `code/client/cl_central.c`; `cl_twitchStatus` reports status. Messages are queued thread-safely and drained from `CL_CentralFrame` into cgame via the local `twitchchat` console command only while a cgame is active, so nothing is sent to the game server or visible to other players. `CG_AddTwitchChat`/`CG_TwitchChat_f` format each line as a procedural purple Twitch badge followed by `: nickname - text` in the normal cgame chat feed/history; no protocol/server changes.
- `Sys_ThreadCreate` (`code/sys/sys_win32.c`, `code/sys/sys_unix.c`) now allocates each thread-start record dynamically and frees it in the thread entry instead of using a fixed 16-slot array. On 16-thread CPUs the job worker pool could fill all slots and make every later background thread (central queue, web images, updates, Twitch) fail to start.

### End-match vote input and fullscreen cursor (1.3.30)
- `cg_draw.c` `CG_DrawIntermission` only adds `KEYCATCH_CGAME` when `CG_MapVoteActive()` and no `KEYCATCH_UI`, `KEYCATCH_CONSOLE`, `KEYCATCH_MESSAGE` or `KEYCATCH_CGAME` is already set; it no longer clears UI/console every frame, fixing stuck `cl_paused`, frozen intermission and unresponsive ESC/console/menu.
- `sdl_input.c` `IN_ReleaseMouse()`/`IN_DeactivateMouse()` always call `SDL_ShowCursor()` when releasing relative mouse mode, including fullscreen menus/intermission/console.

### Video presets (1.3.29)
- Settings > Video > **Video Preset** (`r_videoPreset`, registered in `cl_main.c`, archived/user-saved) offers **Low, Medium, High, Very High, Ultra**. Selecting a preset applies: `r_vertexlight`, `r_picmip`, `r_texturemode`, `r_ext_multisample`, `r_ext_texture_filter_anisotropic`, `r_ext_max_anisotropy`, `r_dynamiclight`, `cg_shadows`, `r_fastsky`, `cg_waterwarp`, `r_enablepostprocess`, `r_enablecolorcorrect`, `r_enablebloom`, `cg_vignette`; resolution/display mode/brightness/FOV are not changed. The row detects the current matching preset or shows **Custom**. Restart with **Apply video settings** for latched renderer cvars.

### Spectator HUD, follow killer delay and direct rocket camera (1.3.26, updated 1.3.27)
- `cg_spectatorHud` (Settings > HUD > Spectator HUD): `0` Broadcast, `1` Minimal, `2` Classic QL. Broadcast/Minimal are drawn by `CG_DrawIronSpectatorHud()` in `cg_ironhud.c` (match card, kill feed, followed-player card with portrait + amount-colored HP/AP, weapon/ammo card, follow-killer countdown, free-spectator hint) and suppress the duplicate weapon bar/crosshair as needed; player mode automatically returns to `cg_hudStyle`.
- `cg_followKillerDelay` (default **10000 ms**, range 0..20000; config migration v13 upgrades the old default `6000` to `10000`) delays the follow-killer switch scheduled from `CG_Obituary`, checked by `CG_CheckAutoFollow`. While spectating, any frag schedules the player who got it; if already watching that player the camera stays and pending switches are cancelled; after switching it stays on the killer until the next frag. `cg_followKiller` is enabled by default and archived/replicated.
- Direct rocket camera: `CG_RocketCam*` in `cg_effects.c` tracks `WP_ROCKET_LAUNCHER` missiles (`otherEntityNum2` owner added in `fire_rocket`), records direct `EV_MISSILE_HIT` hits, offers a replay on direct `MOD_ROCKET` frags at distance >= `cg_directRocketMinDist` (default 512), bound via `rocketcam`; bottom prompt `Press <key> for a direct rocket`. The replay flies at the rocket's actual recorded flight duration (`hitTime - startTime`, fallback distance / 1000 ups) with a 220 ms impact hold, camera positioned closer behind and slightly above the rocket. The victim player model is rendered at the impact origin so the rocket visibly strikes the opponent; no overlay label. When the replay ends or is closed, the camera automatically switches to the attacker (via `CG_RocketCamFinishReplay` -> `autoFollowClient`/`CG_CheckAutoFollow`). Hides first-person weapon/crosshair.

### HUD and weapon-bar refinements (1.3.26)
- Layout 3 skips the duplicate current-weapon bar when the weapon bar is enabled.
- HP/AP colors use remaining amount tiers (HP green/blue/yellow/red, AP blue/soft/yellow/red); center chips have stronger top/bottom accents, larger values and thicker bars.
- Weapon-bar icons (10 units) and tile heights (horizontal 18, vertical 16) now match the ammo digits; vertical step 18.
- Duel fight card header reserves 42 units above fighter corner banners, so context and `TAB / RELEASE` no longer overlap names.
- Pause menu (`ui_ingame.c`): IRON/VEIL baseline alignment, MATCH CONTROL separated from PAUSED, quick actions JOIN MATCH/RED/BLUE/SPECTATE and ADD BOT/CALL VOTE/ADMIN (TEAM removed); buttons send `team free/red/blue/spectator`.
- Config: `Cvar_WriteAllVariables` writes all writable non-ROM/INIT/TEMP/NORESTART variables for single-file `writeconfig`; quitting calls `Com_WriteArchive(qtrue)` to save the latest split config immediately (archive/replicate values).
- Lightning tinting in GL1/GL2/VK now skips only `CGEN_ENTITY`/`CGEN_ONE_MINUS_ENTITY`, so vertex/exact-vertex lightning stages also honor `cg_lightningColor` live without `vid_restart`.

### Dynamic Display Refresh list (1.3.25)
- `GLimp_DetectAvailableModes` (`code/sdl/sdl_glimp.c`) now also reads `refresh_rate` from the desktop mode and every SDL fullscreen display mode, deduplicates and sorts the rounded Hz values, logs `Available refresh rates: '...'`, and stores them in the ROM cvar `r_availableRefresh` (tested display: `50 60 70 72 75 120 144 165 200 240 300 360 390`).
- `ui_settings.c` special-cases `r_displayRefresh`: Settings → Video → Display Refresh shows `Automatic` plus every rate in `r_availableRefresh`, inserts the current cvar value if missing, and falls back to a built-in list (`50..500` common rates) when the cvar is empty. Existing scrolling dropdown handles the longer list.
- Added `r_availableRefresh` cvar help entry.

### Duel fight card icons (1.3.24)
- Weapon-table icons and pickup item icons use `SB_DUEL_ICON_SIZE` (16 design units, matching `SMALLCHAR_HEIGHT`) and share the text cell's top (`ry` for weapon rows, `y + 1.5` for items), so icons and values are centered on the same row.
- Weapon row pitch is `SB_DUEL_ROW_STEP` (16 units) and columns move to `WPN`/icon x+8, label x+28, H/A x+70, ACC x+132, DMG x+182, K x+250 to fit the larger icons without overlap; `sideH` and `itemY` use the same row-step constant.

### Duel fight card mirror layout (1.3.23)
- `SB_DrawDuelFighter` mirrors the right fighter's corner accent, nickname, `YOU` tag, 44-unit portrait and K/D + ACC/DMG/PING lines to the outer right edge; all right-side text is measured and right-aligned with `CG_DrawTextWidth`/`SB_SmallRight`. Weapon table and item rows remain left-aligned.
- Frag count is drawn as a large center-facing number (`~portraitSize * sbS` cap height) on the inside of each fighter's top block, removing `FRAGS` from the inline stat line.
- `cg_lightningColor` is exposed as **Lightning Gun Color** (`ST_RGB`) in **Settings → Interface** directly below `Rail Color` (moved from the Weapons tab in 1.3.23).

### Vulkan pipeline cache stability (1.3.22)
- Startup no longer aborts when loading a corrupt/stale Vulkan pipeline cache: cache header fields (`headerSize`, version, vendor/device IDs, UUID) are validated, a failed `vkCreatePipelineCache` with cached data logs and retries empty, and a final failure warns and continues with `VK_NULL_HANDLE` pipeline cache. The bad cache file is zeroed so it is not reused.
- `FS_PutCacheFile` writes non-append cache files to `path.tmp` and replaces the target only after a complete `fwrite`/`fclose`, preventing partially written Vulkan/shader/texture/match caches on killed processes. Append caches are unchanged.

### Lightning gun color setting (1.3.21)
- `cg_lightningColor` (packed `0xRRGGBBFF`, default `0xFFFFFFFF`) is registered in `cg_main.c`, exposed as **Lightning Gun Color** (`ST_RGB`) in Settings → Interface directly below Rail Color (moved from Weapons in 1.3.23), and applied via `CG_LightningBeamColor` to `CG_LightningBolt` and `CG_LightningBoltBeam` as `shaderRGBA`.
- GL1/GL2/VK tint `RT_LIGHTNING` stage colors by `shaderRGBA` RGB for non-entity/vertex color-gen stages, preserving shader wave animation and alpha/opacity; white keeps the original beam appearance.
- Vulkan pipeline cache filename now includes `pipelineCacheUUID` and `NOVA_CLIENT_VERSION` in addition to device/driver properties, preventing stale cache reuse after renderer/client updates.

### Scoreboard icon fixes (1.3.20)
- `code/game/g_client.c` `ClientUserinfoChanged`: champion lookup now treats `CHAMPION_NONE` (including absent `champion` userinfo) as unspecified and resolves via `BG_ChampionForModel(model)`; model/headmodel override is applied only when the resolved champion has a non-NULL model. Fixes `(null)/default` models for bots, restoring bot head icons in all scoreboards and `sound/player/<model>` sounds.
- `SB_DuelItemIcon` now searches `bg_itemlist` by `classname` instead of calling `BG_FindItem` (which expects `pickup_name`), restoring RA/YA/GA/MH item icons in the Duel fight card.

### Clickable map vote cards (1.3.19)
- End-match map vote panel responds to left-clicks on cards 1–3 via `CG_MapVoteKeyEvent(K_MOUSE1)` using normalized cursor coordinates (`cgs.cursorX/Y`) and card hitboxes (`cardStartX=24`, `cardY=376`, `192x92`, gap `8`); shared `MV_SubmitVote` enforces open voting, cooldown and map validity. Keyboard `1-3` still works.

### Sound memory default 192 MB (1.3.18)
- `com_soundMegs` now defaults to **192 MB** to keep roughly the previous sound-cache duration with 4-byte float samples; config migration v12 doubles existing `com_soundMegs` values once (96 → 192) to preserve capacity. Allocation is a single up-front 192 MB heap block with explicit `Com_Error` on failure; safe on 64-bit systems, and can be lowered manually for low-memory machines.

### Scoreboard cleanup (1.3.17)
- Duel fight card: nickname is drawn only once, in the top corner banner; the duplicate TTF name next to the portrait is removed (portrait and stats remain).
- Main scoreboard: removed `// SCOREBOARD` beside the `IRON VEIL` header and removed the footer `IRON VEIL // TAB` label; header, map/mode line, mode selector and player count remain.

### Full float DSP audio (1.3.16)
- Decoded `sndBuffer` chunks, `ResampleSfx`, `portable_samplepair_t` paint buffer, HRTF convolution, raw samples and voice channels now store/process normalized 32-bit floats from resampling through mixing.
- `S_TransferPaintBuffer` converts normalized float output to SDL's active format: 32-bit float (`s_audioQuality 3/4`), 16-bit PCM (0/1/2) or 8-bit; AVI 16-bit stereo capture writes the converted buffer. Gain calibration (channel spatial volume, `s_volume`, voice/raw volumes, HRTF scaling) matches previous fixed-point loudness.
- `com_soundMegs` is still actual MB; float storage doubles bytes/sample so the same limit caches about half the previous sample seconds.

### Async WAV, updater extraction, shader caches and high-rate HRTF (1.3.15)
- `S_LoadSoundAsync` supports `.wav` via `S_WAV_DecodeMemory`; WAV header parsing/PCM extraction runs on worker threads, with load statistics accounting (`s_loadWav` vs `s_loadOgg`).
- Updater zip extraction runs in `CL_UpdateExtractThread`; `CL_UpdateDownloadFrame` polls atomic `clExtractState`/file counters and updates `cl_updateStatus=installing`/`cl_updateProgress`; extraction avoids global `va` buffers.
- GL2 program-binary cache: `glslcache/<hash>.bin` with `QGLCACHE` header, validated by link status and version/renderer/source hash; fallback to source compile on stale/invalid binaries. Measured first shader init ~1.11 s, cached map-init ~0.03 s.
- Vulkan `VkPipelineCache` persisted per device/driver at `%LOCALAPPDATA%/ironveil/vulkan_pipeline_<hash>.bin` (tested 347 KB cache write/read); Vulkan max texture now 8192 (effective 2048 removed) with dedicated allocations for oversized textures.
- Default `cl_renderer` is now `opengl2`; `cl_rendererDefault` migration switches existing default `opengl1` configs to `opengl2`.
- HRTF: `HRTF_MAX_TAPS 512`, `HRTF_MAX_DELAY 256`; 96 kHz float output loaded 244 taps, 192 kHz float output loaded 488 taps. SDL3 high-quality output remains 32-bit float; sample RAM/mix pipeline remains 16-bit source/portable internal format.

### Sound memory, resampling and snapshot diagnostics (1.3.14)
- `com_soundMegs` now allocates actual requested megabytes instead of `1536 * sizeof(sndBuffer)` per unit (~6 MB per "meg"). Default is 96 MB; config migration v11 multiplies old values by 6 to preserve previous capacity; allocation failure reports a fatal error cleanly.
- `ResampleSfx` in `code/client/snd_mem.c` uses linear interpolation with proper interleaved channel framing (`base * channels + j`), fixing nearest-step aliasing and stereo channel misalignment.
- Snapshot entity-cap drops on the server (`sv_snapshot.c`) and client truncation (`cl_cgame.c`) emit rate-limited `Com_Printf` warnings in normal logs; official protocol 91 limits remain unchanged.

### Engine performance and renderer fixes (1.3.13)
- **Frame timing**: `code/qcommon/common.c` uses the high-resolution waitable timer down to a short ~200 us tail for 1000 FPS and listen/dedicated loops, reducing idle CPU load; measured ~52-54% of one core at 1000 FPS versus busy-spin. `com_maxfpsUnfocused` and `com_maxfpsMinimized` default/migrate to 125; config migration v10 updates auto anisotropy values.
- **Textures/GPU**: GL1 (`renderergl1/tr_local.h`, `tr_init.c`) and Vulkan (`renderervk/tr_local.h`, `tr_init.c`) now cap at 8192 instead of 2048; `ResampleTexture` allocates `p1/p2` dynamically. GL2 anisotropy defaults to enabled 8x (previously 0/2), `ironveil_default.cfg` uses 8, and `r_displayRefresh` max is 500 Hz.
- **Workers/updater/server fix**: `COM_MAX_WORKERS` raised to 16; WinHTTP updater sends `Accept: application/vnd.github+json` (User-Agent `IRON VEIL` already present); `SV_RateMsec` typo fixed from `sv_MaxRate` to `sv_maxRate`.
- Official QL protocol 91 limits (`MAX_CLIENTS`, `MAX_ENTITIES`, snapshot/event sizes, `sv_fps`, `rate`/`cl_maxpackets` clamps) are intentionally unchanged; fork-only tickrate/rate/entity expansion remains deferred until moving to new servers.

### Duel fight card labels and map wins (1.3.12)
- `SB_DrawDuelFighter` shows the fighter nickname in the corner banner (fallback RED/BLUE CORNER for empty slots) and uses larger Barlow TTF stats: `FRAGS`, K/D, ACC, DMG, PING.
- Duel map series wins persist in server cvar `g_duelMapWins` across map changes, publish via `CS_DUEL_MAPSCORE` and display as `MAP WINS A - B` in the fight-card header.

### Weapon bar and map-vote input (1.3.11)
- `code/cgame/cg_weapons.c` `CG_DrawWeaponBar()` now renders per-slot dark-glass tiles with cool-blue selected accent, muted unowned/full-bar icons, Barlow TTF ammo counts, and preserved low/empty/infinite ammo indicators across `cg_weaponBar` modes 0-4.
- `code/cgame/cg_draw.c` `CG_DrawIntermission()` forces `KEYCATCH_CGAME` during active end-match map voting (clearing stale UI/console catcher bits) so `1`/`2`/`3` cast votes reliably while cards are shown.

### Duel item pickup icons (1.3.10)
- Red Armor / Yellow Armor / Green Armor / Mega Health pickup counts are drawn at the bottom of each fighter card using item icons from `cg_items[]` (`BG_FindItem` + `CG_RegisterItemVisuals`) with the quantity beside each icon, instead of `RA/YA/GA/MH` text labels. Toggle: `cg_scoreboardShowItems`.

### Duel weapon table, map weapons and picked items (1.3.9)
- `cg_scoreboardShowWeaponStats` (default 1): shows/hides the per-weapon table on the Duel fight card.
- `cg_scoreboardShowAllWeapons` (default 1): lists all weapons present on the current map from the start using `cg.weaponAvailability` (registered map weapon items), even when usage stats are zero; falling back to used weapons if availability is unknown.
- `cg_scoreboardShowItems` (default 1): shows `RA / YA / GA / MH` pickup counts (Red/Yellow/Green Armor, Mega Health) per fighter.
- Join menu (`CG_UpdateJoinMenu`) no longer auto-closes on spawn/team join; it remains as a choice until explicit JOIN/SPECTATE or ESC/close.

### Duel fight-card scoreboard
- `code/cgame/cg_scoreboard.c`: `SB_DrawDuelScoreboard()`/`SB_DuelWeaponRows()`/`SB_DrawDuelFighter()` render Duel as a two-corner fight card with red/blue bands, `YOU` marker, PTS/K-D/ACC/DMG, per-weapon rows (WPN icon/name, H/A, ACC%, DMG, K), center VS divider, spectator/queue list and local spectator row. Uses `cg.duelScores[0..1]` when `duelScoresValid`; falls back safely when stats unavailable. Respects scoreboard scale/alpha/theme/compact/show* cvars.

### Scoreboard / chat / names
- `code/cgame/cg_scoreboard.c`: dynamic columns ACC, BEST, RDY, DEALT, RECV,
  SCORE, PING, TIME; toggles under Scoreboard settings; local `YOU` row;
  spectator/queue markers `S`/`(N)`; chat drawn on TAB via `CG_DrawChat`.
- New scoreboard cvars: `cg_scoreboardShowAccuracy`, `...BestWeapon`,
  `...Ready`, `...DamageDealt`, `...DamageReceived`, `...Queue`.
- UTF-8/Cyrillic-safe name truncation and color codes `^0`–`^9`, `^a`–`^z`;
  shared helpers in `q_shared.c/.h`; server `ClientCleanName` updated.

- Scoreboard icons: enlarged player avatars (up to 25 px in rows, 44 px on the Duel fight card), with row/name offsets adjusted automatically.
- PING is mandatory in all scoreboards and shown on the Duel card (`--` for invalid ping); `cg_scoreboardShowPing` is intentionally ignored.
- End-match map vote (`CG_DrawMapVotePanel` in `cg_scoreboard.c`): parses `CS_ROTATIONMAPS` / `CS_ROTATIONVOTES`, draws three cards with previews/titles/modes/votes/statuses/timer, keys `1`–`3` vote, fallback `NO PREVIEW`; server `SV_SetNextMaps` deduplicates and handles `sv_includeCurrentMapInVote`.

### Spawn Peek / Item Timers
- `code/game/g_spawnpeek.c`: server feed (`spawnpeek 1|0`, `speekg`,
  `speekgen`, `speekp`, `speeki`, `speekoff`); spawn/item lists, location
  tags, timer every 150 ms, spectator or `sv_cheats` visibility.
- `code/cgame/cg_spawnpeek.c`: rendering ghosts, heat map, labels,
  probability panel, BSP/demo fallback; cvars `cg_spawnPeek*`.
- Training Center: Spawn Trainer card, DUEL/TDM map picker from arenas,
  launches `devmap <map> duel|tdm` with overlay enabled.
- Shader: `content/pak01/scripts/spawnpeek.shader`; card art:
  `content/pak01/webui/img/training/spawntrainer.jpg`.

### Audio
- SDL3 backend on Windows (`code/sdl/sdl_snd.c`), presets Classic 22.05 kHz,
  CD 44.1 kHz, Studio 48 kHz, Hi-Res 96k/32f, Hi-Res 192k/32f; device
  enumeration/selection (`s_audioDevice`, `s_audioQuality`) via UI and
  `S_AudioDeviceCount/Name` syscalls.
- Latency fix: `sdlQueuedSamples` from `SDL_GetAudioStreamQueued()` subtracted
  in `SNDDMA_GetDMAPos()`; reduced sample frames; HRTF guard above 48 kHz.

### Compatibility & upstream ports
- Classic QL protocol compatibility preserved (`MAX_STATS 16`, eFlags widths,
  `ioquakelive` legacy checks, Steam/QL paths).
- Safe upstream ports: microsecond packet pacing, 501–1000 FPS timing,
  SE_MOUSE event merging, deferred config archive writes, Windows power
  throttling disable, pending game events queue, Freeze Tag HUD fix,
  Cyrillic font fallback (`zerogothic-cyrillic.ttf`), Call Vote map limit,
  `cl_skipIntro`/direct-connect skip.
- Do not blindly merge upstream UI/audio redesign commits (this fork has custom
  SDL3 audio and IRON VEIL UI).

## Key docs
- `CHANGELOG.md` — release history; update on every global change/fix.
- `docs/QL_QC_RULESETS.md`, `docs/WIPEOUT_SLIPGATE.md` — server modes.
- `docs/CENTRAL_ARCHITECTURE.md`, `docs/CENTRAL_CLIENT.md` — central product.
- `docs/QUAKE_CHAMPIONS_*.md`, `docs/CHAMPION_MODEL_EFFECT_PACKAGE.md`,
  `docs/FPS_LIMITS_TEST_REPORT*.md`.

## Known limitations / next steps
- Updater and Discord URLs point to placeholder `ironveil/ironveil` paths until
  own release feed/asset hosting is configured.
- Central backend MVP needs production deployment hardening (TLS proxy,
  PostgreSQL/Redis adapters, Ed25519 signing, real Steam Web API key).
- Engine-side server ticket enforcement for ranked assignment not wired yet;
  client receives ticket but connect does not forward it.
- Some champion FX/sounds reuse fallback QL assets; new custom art/audio can be
  added under `content/pak01/models|gfx|sound/champions/...`.
- Changing `q_shared.h`/protocol-adjacent headers requires rebuilding all
  modules together; keep client/server versions matched.
