# Changelog

All notable changes to **IRON VEIL** are recorded here.

## [1.3.34] - 2026-12-18

### Fixed
- **Champion ability key hints**: the ability HUD badge and the Champions screen now show the actual key bound to the `ability` command instead of hardcoding `V`; unbound state is shown clearly. Server info text no longer claims the ability is on `V` by default.
- **Athena grapple recharge**: the 3-charge grapple now recharges every charge at the full 15 s interval (45 s total), instead of shortening later charges to 5 s.
- Champion docs corrected: actual bound ability hint, `MAX_STATS` 16, and sentry turret line-of-sight requirement.

## [1.3.33] - 2026-12-18

### Added
- **Pause menu players and friends**: below CONTROL TIPS the pause menu now lists players on the server and online Steam friends. Right-click a friend for the original Steam context menu (Join Match, Send Message, Send Invite, View Statistics, View Achievements, Show Steam Profile) and right-click a server player for View Profile, Add Friend, Toggle Mute and Vote Kick. Left-click a friend uses the original Join/Profile action; left-click a player opens their Steam profile.

## [1.3.32] - 2026-12-18

### Fixed
- **Pause menu control tips**: the in-game pause menu now shows the actual bound keys for scoreboard (`+scores`), operator quick select (`champmenu`), active ability (`ability`) and close panel (`togglemenu`, falling back to ESC), instead of hardcoded TAB / H / V / ESC.

## [1.3.31] - 2026-12-18

### Added
- **Twitch channel chat**: set **Settings > Streaming > Twitch Channel** (`cl_twitchChannel`) to a channel login or `twitch.tv` URL. The client connects to Twitch IRC over a background WebSocket, shows messages only in the local player's chat overlay (never sent to the game server), and prefixes each line with a Twitch badge and `: nickname - text`. Empty disables it; connection status is available in `cl_twitchStatus`.

### Fixed
- **Worker threads**: `Sys_ThreadCreate` no longer uses a fixed 16-slot array, so later background workers (central queue polling, web images, updates, Twitch chat) start even when the job worker pool filled all slots on high-core machines.

## [1.3.30] - 2026-12-18

### Fixed
- **End-match vote input freeze**: `CG_DrawIntermission` no longer strips `KEYCATCH_UI`/`KEYCATCH_CONSOLE` every frame while the map vote panel is visible. It now only adds `KEYCATCH_CGAME` when no UI, console, chat or cgame input is active, so ESC, the pause menu and the console stay usable during and after voting and the game no longer freezes with `cl_paused` stuck.
- **Fullscreen cursor**: `IN_ReleaseMouse` and `IN_DeactivateMouse` always show the cursor when releasing relative mouse mode, including in fullscreen menus, console and intermission.

## [1.3.29] - 2026-12-18

### Added
- **Video presets**: Settings > Video > **Video Preset** now offers **Low**, **Medium**, **High**, **Very High** and **Ultra** presets, applying texture detail/filtering, anisotropic filtering, antialiasing, vertex lighting, dynamic lights, player shadows, skybox, water distortion and post-processing/bloom/vignette in one choice; resolution, display mode, brightness and FOV are left untouched. The row detects the matching preset from the current cvars or shows **Custom**, and the chosen preset is stored in `r_videoPreset`.

## [1.3.28] - 2026-12-18

### Changed
- **Direct rocket camera speed**: the replay now flies for the rocket's actual recorded flight duration (hit time minus launch time, with a distance/1000 ups fallback) instead of a fixed 2.6-second slide, followed by a short 220 ms impact hold. The console line logs the replay flight time in milliseconds.

## [1.3.27] - 2026-12-18

### Changed
- **Follow killer**: `cg_followKillerDelay` default is now **10000 ms (10 s)** (range up to 20000 ms); config migration v13 upgrades the previous default value `6000` to `10000`. While spectating, any frag schedules a switch to the player who got it; if the camera is already on that player it stays there and pending switches are cancelled. After switching to the killer the camera stays until the next frag.
- **Direct rocket camera**: during the replay the victim player model is drawn at the impact point so the rocket visibly hits the opponent instead of empty space. Removed the `with love` overlay label, moved the camera closer behind and slightly above the rocket, added a short hold at impact, and after the replay finishes (or is closed) the spectator camera switches to the player who fired the rocket.
- **HUD/help text**: updated Follow Killer / Follow Killer Delay descriptions and cvar/command help for the 10-second default and automatic attacker switch.

## [1.3.26] - 2026-12-18

### Added
- **Spectator HUD styles**: `cg_spectatorHud` (Settings > HUD > Spectator HUD) selects **Broadcast**, **Minimal** or **Classic QL**. Broadcast and Minimal use the IRON dark-glass HUD with match card, kill feed, followed-player portrait/vitals and weapon/ammo cards; Classic QL keeps the native spectator menus. Players automatically use their normal in-game HUD when playing.
- **Follow killer delay**: `cg_followKiller` now defaults to enabled; `cg_followKillerDelay` (default 6000 ms) delays the spectator follow-killer switch after a frag; the pending switch shows a countdown in the spectator HUD. `cg_followKiller` is now archived/replicated so the choice persists.
- **Direct rocket camera**: a direct `MOD_ROCKET` frag at or beyond `cg_directRocketMinDist` (default 512 units) offers a replay from behind the rocket; press the bind for `rocketcam` when the bottom prompt appears. The replay draws a `with love` label near the rocket, hides the first-person weapon/crosshair, and can be cancelled with the same key. Rocket entities preserve their owner via `otherEntityNum2` for accurate tracking.

### Changed
- **Lightning color live/robust**: GL1/GL2/VK `RT_LIGHTNING` tinting now applies to every stage that does not use entity color (`rgbGen vertex`/`exactVertex` stages included), so `cg_lightningColor` changes apply immediately without `vid_restart` and no longer fall back to stock color on affected lightning styles.
- **HUD fixes**: Layout 3 no longer draws the duplicate current-weapon bar below the weapon bar while the weapon bar is enabled; HP/AP bars and chips use amount-based green/yellow/red/blue colors and stronger center chips; weapon-bar icons and tile heights are compacted to match their ammo digits.
- **Duel fight card header**: header rows are spaced above the fighter corner banners so `// map` / `TAB / RELEASE` no longer overlap the fighter names.
- **Pause menu**: aligned IRON VEIL logo, separated MATCH CONTROL from PAUSED, replaced the Team button with **JOIN MATCH**, **RED**, **BLUE**, **SPECTATE** quick actions (plus ADD BOT/CALL VOTE/ADMIN on the second row); actions send `team free/red/blue/spectator`.

### Fixed
- **Config saving**: `writeconfig` single-file and split outputs now write all writable variables (`Cvar_WriteAllVariables`, skipping ROM/INIT/TEMP/NORESTART and passwords and using latched values); quitting the game now always writes the latest split config immediately instead of waiting for the archive flag or in-play delay.

## [1.3.25] - 2026-12-18

### Changed
- **Display Refresh list**: **Settings → Video → Display Refresh** now lists every unique refresh rate reported by the current display through SDL (`r_availableRefresh`), plus the current `r_displayRefresh` value and `Automatic`, instead of only 60/120/144 Hz. Falls back to a built-in list when display reporting is unavailable.

## [1.3.24] - 2026-12-18

### Changed
- **Duel fight card icon sizing**: weapon-table and pickup-item icons now match the 16-unit text cell height (`SB_DUEL_ICON_SIZE`) and are vertically centered with their text values; weapon rows use a 16-unit pitch and stat columns shifted right to fit the larger icons. Applies to both fighters.

## [1.3.23] - 2026-12-18

### Changed
- **Duel fight card mirror layout**: the right fighter's corner accent, nickname, `YOU` tag, portrait and K/D + accuracy/damage/ping lines now mirror the left fighter and anchor to the outer right edge. Frags are no longer repeated inline; each fighter's score is drawn as a large center-facing number roughly the height of the portrait.
- **Settings placement**: `cg_lightningColor` is now **Lightning Gun Color** in **Settings → Interface**, directly under **Rail Color**; the duplicate row in the Weapons tab was removed.

## [1.3.22] - 2026-12-18

### Fixed
- **Vulkan pipeline cache startup crash**: a corrupted or rejected pipeline cache file could make `vkCreatePipelineCache` return an error code (`Vulkan: res returned code ...`) and abort startup. Now the cache header is validated before use, failed cached-data creation logs a warning and retries with an empty cache, and any remaining failure continues with `VK_NULL_HANDLE` pipeline cache instead of crashing; the stale cache file is cleared so it self-heals on the next shutdown. Renderer cache writes now use a `.tmp` file and replace the target, avoiding partially written cache files.

## [1.3.21] - 2026-12-18

### Added
- **Lightning gun color**: new `cg_lightningColor` RGB setting (Weapons tab, `0xFFFFFFFF` default keeps stock beam colors) tints the lightning beam and lightning-bolt event beam; implemented consistently in the GL1, GL2 and Vulkan renderers via `shaderRGBA` tinting of `RT_LIGHTNING` stages while preserving alpha/opacity and shader wave animation. Vulkan pipeline cache filename now includes client version and `pipelineCacheUUID` to avoid stale cache reuse.

## [1.3.20] - 2026-12-18

### Fixed
- **Champion/bot model fallback**: `ClientUserinfoChanged` no longer writes `(null)/default` for bots or clients without a valid champion; absent/NONE champion maps from the player model via `BG_ChampionForModel`, and if no champion model exists the original model/headmodel is kept. Restores bot scoreboard head icons and player sounds.
- **Duel item pickup icons**: `SB_DuelItemIcon` now looks up `bg_itemlist` by `classname` (`item_armor_body`, `item_armor_combat`, `item_armor_jacket`, `item_health_mega`) instead of `pickup_name`, restoring RA/YA/GA/MH icons next to pickup counts.

## [1.3.19] - 2026-12-18

### Changed
- **Clickable end-match map vote**: `CG_MapVoteKeyEvent` now handles left mouse clicks (`K_MOUSE1`) on the three vote cards using `cgs.cursorX/Y` and the card hitboxes (x=24 + i*200, y=376..468, 192x92); shared `MV_SubmitVote` path preserves voting-open/cooldown/duplicate-vote checks. Keyboard `1-3` remains active.

## [1.3.18] - 2026-12-18

### Changed
- **Sound memory for float DSP**: `com_soundMegs` default raised from 96 to 192 MB to preserve the previous cached-sound duration now that stored samples are 4-byte floats; config migration v12 doubles existing `com_soundMegs` values once (`96 -> 192`) and allocation failure is still reported as a fatal error.

## [1.3.17] - 2026-12-18

### Changed
- **Scoreboard cleanup**: removed the duplicate nickname under the portrait on the Duel fight card (the top corner banner remains the single nickname); removed `// SCOREBOARD` beside the IRON VEIL header and the `IRON VEIL // TAB` footer label from the main scoreboard.

## [1.3.16] - 2026-12-18

### Changed
- **Full float DSP audio path**: decoded sound chunks (`sndBuffer`), resampler output, `portable_samplepair_t` mix buffer, raw/voice sample queues and HRTF input/output now use normalized 32-bit float samples instead of 16-bit `short`/fixed-point integers.
- `ResampleSfx` writes linear-interpolated float samples; `S_PaintChannelFrom16_scalar` mixes in normalized float with the same gain calibration; HRTF convolution feeds normalized float and preserves previous loudness scaling.
- `S_TransferPaintBuffer` converts normalized float mix to the active SDL output format (32-bit float, 16-bit PCM or 8-bit PCM), including AVI 16-bit stereo capture; `s_testsound` and raw/voice paths are float-native.
- `com_soundMegs` remains an actual-MB cap; because each stored sample is now 4 bytes instead of 2, the same setting holds roughly half the sample duration (raise it if long 192 kHz sessions are used).

## [1.3.15] - 2026-12-18

### Changed
- **Async WAV loading**: `S_LoadSoundAsync` now decodes `.wav` files in the worker pool via `S_WAV_DecodeMemory` alongside OGG; main-thread resampling stays unchanged and memory accounting/codec stats count WAV separately.
- **Background updater extraction**: `CL_UpdateExtract` moved to a dedicated worker thread; the main frame updates `cl_updateProgress` from atomic file counts and never blocks on unzip, using thread-safe path construction instead of global `va`.
- **Shader caches**: GL2 stores/loads `GL_ARB_get_program_binary` binaries under `glslcache/<hash>.bin` keyed by shader source, renderer and client version; Vulkan loads/saves a device/driver-specific `VkPipelineCache` in `vulkan_pipeline_<hash>.bin`.
- **Default renderer**: fresh configs and the legacy default migration now select `opengl2` (with existing fallback path to GL2 if a renderer fails).
- **High-rate audio**: HRTF limits raised to 512 taps / 256 delay so 96 kHz and 192 kHz outputs work (tested 244 taps @ 96 kHz and 488 taps @ 192 kHz); 32-bit float SDL3 output retained.
- **Vulkan texture caps**: Vulkan now caps at 8192 (was effectively 2048 via 32 MB chunk size); images larger than the chunk size get dedicated device-local allocations.

## [1.3.14] - 2026-12-18

### Changed
- **Sound memory accounting**: `com_soundMegs` now allocates the actual requested megabytes (previously `1536 * sizeof(sndBuffer)` per unit, roughly 6 MB per "meg"); default is 96 MB with config migration v11 preserving old capacity (`x6`); allocation failure is reported instead of crashing.
- **Audio resampling**: `ResampleSfx` uses linear interpolation with correct interleaved channel indexing (nearest/integer step and stereo channel misalignment removed).
- **Snapshot overflow diagnostics**: server entity-cap drops and client snapshot truncation now emit rate-limited normal-log warnings instead of developer-only output; protocol 91 limits are unchanged.

## [1.3.13] - 2026-12-18

### Changed
- **Frame limiter**: high-resolution waitable-timer sleep now covers single-player, listen and dedicated loops, leaving only a short spin tail near the frame deadline. `com_maxfpsUnfocused` and `com_maxfpsMinimized` now default/migrate to **125** (avoiding background sound glitches at lower FPS).
- **Renderer modernization**: GL1/VK texture limit raised from 2048 to 8192 with dynamically allocated resampler rows; GL2 anisotropy now defaults to enabled (8x, previously disabled/2x); `ironveil_default.cfg` uses 8x anisotropy; GL2 `r_displayRefresh` accepts up to 500 Hz.
- **Engine safety**: background worker cap raised from 8 to 16; config migration v10 updates auto anisotropy values; updater WinHTTP adds GitHub JSON Accept header (User-Agent was already present).

### Fixed
- **Server rate typo**: `SV_RateMsec` now corrects `sv_maxRate` instead of writing a nonexistent `sv_MaxRate` cvar.

## [1.3.12] - 2026-12-18

### Changed
- **Duel fight card**: corner banners now show player nicknames instead of RED/BLUE CORNER; stats are larger high-contrast TTF with `FRAGS` replacing `PTS` (FRAGS, K/D, ACC, DMG, PING).
- **Duel map wins series**: server tracks per-map wins across map changes in `g_duelMapWins` and publishes `CS_DUEL_MAPSCORE`; Duel header displays `MAP WINS A - B`.

## [1.3.11] - 2026-12-17

### Changed
- **IRON VEIL weapon bar**: standard `CG_DrawWeaponBar` restyled in the
  dark-glass/cool-blue language with Barlow TTF ammo counts, per-slot glass
  tiles, selected accent bar, muted unowned/full-bar icons, and
  low/empty/infinite ammo states while preserving all `cg_weaponBar` modes.

### Fixed
- **End-match map vote selection**: during active intermission map voting the
  cgame catcher now forcibly owns keys (`KEYCATCH_CGAME`, clearing stale UI /
  console bits) so `1`/`2`/`3` reliably cast votes while the map cards are
  displayed.

## [1.3.10] - 2026-12-17

### Changed
- **Duel fight-card items**: the pickup counts for Red Armor, Yellow Armor,
  Green Armor and Mega Health were moved to the bottom of each fighter's
  card and now use their item icons (with quantities beside them) instead of
  `RA / YA / GA / MH` text labels. Controlled by `cg_scoreboardShowItems`.

## [1.3.9] - 2026-12-17

### Added
- **Duel scoreboard weapons & items**: per-weapon table can list every weapon
  present on the map immediately from the start (even with zero usage), and
  each fighter shows pickup counts for Red/Yellow/Green Armor and Mega Health.
- **Scoreboard settings**: new toggles under Scoreboard → Columns:
  `Show Weapon Stats` (`cg_scoreboardShowWeaponStats`),
  `Show All Map Weapons` (`cg_scoreboardShowAllWeapons`),
  `Show Picked Items` (`cg_scoreboardShowItems`).

### Changed
- **Join menu as a choice**: the join menu is no longer auto-closed when the
  player spawns or joins a team; it remains visible until explicitly closed via
  JOIN/SPECTATE or ESC/close.

## [1.3.8] - 2026-12-17

### Added
- **Bottom-right frag score**: all IRON HUD player layouts show a compact
  dark-glass score chip in the bottom-right corner with only two frag counts
  (`own : enemy`). Team modes use own/enemy team frags; FFA/Duel use your
  frags against the best enemy score.

## [1.3.7] - 2026-12-17

### Changed
- **Default resolution mode**: fresh configurations now default to
  `r_mode 23` (1920x1080) in the OpenGL1, OpenGL2 and Vulkan renderers.

## [1.3.6] - 2026-12-17

### Changed
- **Low-latency audio & 1000 FPS defaults** for fresh/new configurations:
  - `s_audioQuality` default `2` (Studio 48 kHz / 16-bit);
  - `s_mixahead` default `0.02`;
  - `s_mixPreStep` default `0.004`;
  - `com_maxfps` default `1000` (engine and cgame registrations).

## [1.3.5] - 2026-12-17

### Fixed
- **Classic QL ability icon**: the bottom-right champion ability/portrait HUD
  is now hidden when the server runs without Live Champions
  (`g_champions 0` or absent) or with character abilities disabled. It is
  shown only on Live Champions servers.

## [1.3.4] - 2026-12-17

### Changed
- **HUD in player mode**: the top match card (rank, match timer, score/limit)
  is no longer drawn while playing; it is only kept for spectator mode. The
  compact clock under the crosshair remains the only match-time indicator.

## [1.3.3] - 2026-12-17

### Changed
- **HUD clock**: removed the vertical accent bar on the left edge of the
  centered clock chip; the timer now sits in a plain bordered translucent chip.

## [1.3.2] - 2026-12-17

### Changed
- **HUD clock in active matches**: after warmup the centred clock chip shows
  only the timer digits. Context/round, score/limit and other labels beside
  the clock are hidden while the match is live; warmup keeps its WARMUP/info
  display.

## [1.3.1] - 2026-12-17

### Changed
- **HUD cleanup**: removed the live info strip (`SPD`, `PING`, `K/D`,
  `ACC`, armor tier/overmax markers) from every IRON HUD layout. The compact
  translucent match-clock chip below the crosshair remains the only added
  HUD element; existing vitals, weapon, ammo, status and ability displays are
  unchanged.

## [1.3.0] - 2026-12-17

### Added
- **Informative IRON VEIL HUD**: every IRON HUD layout now shows live match
  context (speed, ping, K/D, accuracy, armor tier/overmax markers) and a
  compact translucent match-clock chip centered just below the crosshair so
  the timer stays in view without blocking aim or concentration. Layout 3
  center chips moved down to make room for the clock.
- **End-match map vote panel**: servers with map voting now display three
  selectable next-map cards (preview with fallbacks, title, mode, map name,
  vote counts/statuses and remaining time). Keys `1`–`3` cast votes; the
  scoreboard shifts clear of the panel during intermission. Server map-pool
  selection now deduplicates entries and correctly honours
  `sv_includeCurrentMapInVote`.

### Changed
- **Scoreboard player icons and ping**: player avatars are significantly
  larger (up to 25 px in rows, 44 px portraits on the Duel fight card). PING
  is now a mandatory column in all scoreboards and is shown on the Duel card,
  regardless of the old `cg_scoreboardShowPing` toggle.

## [1.2.0] - 2026-12-17

### Added
- **IRON VEIL in-game HUD + HUD layouts**: new dark-glass/cool-blue HUD in
  `code/cgame/cg_ironhud.c` with five selectable layouts (`cg_hudStyle` 0-4:
  IRON Minimal, Classic Compact, Corner Cards, Centered Esports, Tournament
  Top Bar) plus Legacy Menu HUD (`5`), selectable in Settings > HUD > HUD
  Layout; includes powerup/holdable/key/rune/flag strips, kill feed, overmax
  health/armor bars, infinite/low/zero ammo states and race/round/overtime
  match info.
- **Duel fight-card scoreboard**: split two-corner duel scoreboard with
  red/blue corner bands, YOU marker, points/K-D/accuracy/damage, per-weapon
  breakdown (icon, hits/attempts, accuracy, damage, kills), spectators/queue
  list, and responsive height/scaling.
- **Upstream ports**: safer 501-1000 FPS time accumulation and microsecond
  packet pacing, merged mouse events, deferred config writes in-match,
  Windows power-throttling disable, pending game event queue, Cyrillic
  ZeroGothic fallback, cl_skipIntro/direct-connect splash skip, larger
  call-vote map limit, plus IRON VEIL rebranding of visible client strings.

## [1.1.0] - 2026-12-17

### Added
- **Live Champions**: 29 champions with abilities, passives, cooldowns, stats,
  unique sounds/FX, champion selection, ability HUD with cooldown hourglass,
  and select-menu name display.
- Champion-specific behavior: Ranger self-rocket resistance with unchanged
  rocket-jump height, Eisen autonomous 125 HP sentry, Nyx wall-bounce passive,
  Blink partial invisibility + hover passive, Athena grapple/swing hooks,
  Strogg manual Peeker drone control, Anarki injection animation, and the new
  Magican clone champion.
- **Wipeout** and **Slipgate** game modes integrated into game, UI, factories,
  ranked flow, and server rules.
- **ql / qc server rulesets**: `map <map> <factory> [ql|qc]` profiles with
  separate physics, champion, gameplay, and stats/ruleset tagging.
- **Central server MVP** (`backend/`) with SQLite storage, auth, profiles,
  name history, leaderboards, server directory, queue/matchmaking, Elo per
  mode/ruleset, attestation, plugins, audit log, and end-to-end tests.
- **Community server sidecar** (`tools/central/agent.py`) for registration,
  heartbeat, assignment handling, signed report spooling, and verified plugin
  updates/rollback.
- **Client central integration** (`code/client/cl_central.c`): `central_auth`,
  `central_queue`, `central_cancel`, `central_status`, `central_attest`,
  polling thread, and Ranked UI integration when `cl_centralEnable` is set.
- **Spawn Peek / Item Timers**: server spawn/item feed, item respawn timers,
  ghost models, probability labels, heat map, location names, BSP/demo fallback,
  and Training Center Spawn Trainer map picker.
- **Scoreboard**: chat on TAB, accuracy, best weapon, ready status, damage
  dealt/received, local player `YOU` row, spectator/queue markers, damage
  columns, and dedicated Scoreboard settings tab.
- **Settings UI**: clean categorized settings layout (Gameplay/Video/Audio/
  Controls/HUD/Scoreboard/Interface), animation/hover system, and new settings
  for scoreboard, audio device, audio quality, and champion ability bind.
- **Audio**: SDL3 Windows backend, playback device selection, local
  `s_audioDevice`/`s_audioQuality` presets up to 32-bit float / 192 kHz,
  automatic fallback, HRTF guard, and reduced mixer latency.
- **UI**: animated top navigation bar/dropdowns, page transitions, ambient
  backdrop, hover/press animations, IRON VEIL intro splash with skip support,
  and responsive clean dark visual design.
- **Upstream-compatible fixes/features**: `cl_skipIntro`, microsecond packet
  pacing, 501–1000 FPS frame timing, mouse event merging, deferred config
  writes in match, Windows power-throttling opt-out, pending game events queue,
  Freeze Tag HUD fix, Cyrillic font fallback (`zerogothic-cyrillic.ttf`), and
  larger Call Vote map limit.

### Changed
- Rebranded client identity to **IRON VEIL 1.1.0**: product name `ironveil`,
  protocol handler, home paths, launcher/env/mutex/join names, crash/error
  messages, Windows resource product name, copyright headers, factories, and
  tooling. `quakezero_default.cfg` renamed to `ironveil_default.cfg`.
- Kept compatibility identifiers where required: `PRODUCT_NAME_LEGACY
  "ioquakelive"`, classic Quake Live base-game paths/files, Steam app id, and
  internal MSVC/Makefile project filenames.
- Removed manual ESC → Controls entry; controls remain available from main
  menu/settings.
- Improved scoreboard/name rendering: UTF-8/Cyrillic-safe truncation and
  `^1`–`^9`/`^a`–`^z` color code rendering, proper strip helpers, and safe text
  measurement across UI.

### Fixed
- Fixed stuck/uncloseable second join menu and ESC→Settings overlay behavior.
- Fixed mouse acceleration FPS dependence with fixed-window velocity estimator.
- Fixed classic Quake Live `invalid entityState field count` protocol
  incompatibility by restoring wire field counts and packing ability stats.
- Fixed SDL audio audible latency bug (`sdlQueuedSamples` playback position).
- Fixed Magican second activation crash (`NULL ent->think`) and made clone
  mirror movement, aim, jumps, firing, animations, weapon, and champion flags
  relative to a preserved world offset.
- Fixed Eisen turret targeting to work autonomously with LOS/wall checks,
  125 HP, and no owner-position/FOV restriction.
- Fixed Nyx wall behavior to a jump-press-triggered shelf bounce only.
- Fixed slash trail/fire/acid/classic champion ability edge cases; fixed
  Cg/cGame settings crash caused by `SM_TextInside` NULL clip; fixed various
  HUD/audio/scoreboard/name/encoding issues.
- Fixed multiple updater/locale/rendering/input bugs inherited from upstream.

### Compatibility / Notes
- Updater feed and Discord image URLs were rebranded to placeholder
  `ironveil/ironveil` paths and require real hosting.
- New clients/servers use `com_gamename` `ironveil`; classic Quake Live
  compatibility via `ioquakelive` remains. Legacy upstream `quakezero`
  servers are not treated as the new brand.
- Spawn Peek overlay is visible to spectators, demos, or when `sv_cheats != 0`
  (`devmap` in Spawn Trainer).
- Central backend MVP uses SQLite + HMAC tokens; production deployment should
  use TLS reverse proxy, PostgreSQL/Redis, and Ed25519 signing as documented in
  `docs/CENTRAL_ARCHITECTURE.md`.

## [1.0.0] - 2026-12-14

### Added
- Initial IRON VEIL client/server fork baseline, Quake Live compatibility,
  base HUD, join flow, audio settings, and project build system.

[1.1.0]: ../../CHANGELOG.md
