# IRON VEIL FPS Limit Gameplay Impact Test

Date: 14.12.2026
Build: `D:\prj\newquake\build\Release\x64\quakezero.x86_64.exe`, `cgamex86_64.dll` / `uix86_64.dll` (MSVC v143).
Map: `campgrounds`, mode `ffa`, `g_champions 1`.
Method: instrumented `cgame` (`cg_fpsProbe 1`) wrote 25–35 ms samples of `fps / cmdrate / speed / position / viewangles / pm_type / groundEntityNum / health` to `qconsole.log`; screenshots and system loopback audio (WASAPI, 48 kHz, stereo) were captured in parallel.

All runs explicitly disabled background limiters:
`com_maxfpsUnfocused 0`, `com_maxfpsMinimized 0` (defaults are 60 and 10 and, on focus loss, drop any high cap to ~60 FPS).

## Measurement Summary

| `com_maxfps` | Median FPS | Command rate (cmd/s) | `cl_cmdPerFrame` | Jump height (units) | Acceleration 0→≥300 u/s | Max ground speed | Turn: 10×30 px | Turn: single 150 px flick |
|---|---|---|---|---|---|---|---|---|
| 60 | 60.6 | 60.6 | 0 | 47.3 | 134 ms | 320 | 16.3° | 9.0° |
| 125 | 125.0 | 125.0 | 0 | 47.3 | 160 ms | 320 | 16.7° | 9.8° |
| 250 | 250.0 | 250.0 | 0 | 47.2 | 168 ms | 320 | 17.5° | 12.2° |
| 500 | 500.0 | 240.0 | 0 | 47.3 | 156 ms | 320 | 19.1° | 16.6° |
| 1000 | 1000.0 | 240.0 | 0 | 47.3 | 183 ms | 320 | 22.8° | 25.3° |
| unlimited (`0`) | ~2560 | 240.0 | 0 | 47.2 | 175 ms | 320 | 22.8° | 25.3° |

Raw logs: `screenshots/fpsdata/{60,125,250,500,1000,unlimited}.log`.
Final-frame screenshots for each run: `screenshots/130-fps-*-final.png`.

## 1. Movement Physics

- **Vertical jump from standstill**: jump height is 47.2–47.3 units at every limit, spread 0.1 unit (log resolution). Initial jump velocity and gravity do not depend on FPS.
- **Running on ground**: maximum horizontal speed is 320 u/s at every limit. Time to reach ≥300 u/s varies from 134–183 ms, but there is no monotonic dependence on FPS — it is log sampling noise (samples every 25–35 ms) plus differences in measurement start time.
- **Falling**: when walking off a ledge, vertical speed gain is the same in all runs (≈ −800 u/s², step ≈ −42 u/s per ~52 ms); horizontal speed in air can rise to 328–355 u/s due to air acceleration/slope, unrelated to FPS.
- **Simulation rate**: up to 250 FPS, sent `usercmd` rate equals FPS. At 500/1000/unlimited it is capped at 240–250 commands/s: `CL_CreateNewCommands` (`code/client/cl_input.c`) creates a new command no more often than `CL_CMD_MSEC = 4` ms (~250 Hz). With `cl_cmdPerFrame 0` (default), frames above 250 FPS do not advance physics — only rendering and view-angle updates do.
- This fork has no `pmove_fixed`/`pmove_msec`: `Pmove` integrates by command time, but for the measured basic movements (jump, straight running) the result does not depend on FPS.
- **Not tested**: strafe-jumps, ramp-jumps, rocket-jumps, exact forward jump distance — finer differences from integration steps are possible there.

## 2. Mouse

A **real FPS-dependent sensitivity effect** was found with `cl_mouseAccel` enabled (test config: `cl_sensitivity 2.4`, `cl_mouseAccel 0.035`, power 2, offset 0, `m_yaw 0.022`).

Formula from `CL_MouseMove` (`code/client/cl_input.c`):
`rate = |delta| / max(frame_msec, 1)`, `effective_sensitivity = 2.4 + 0.035 * rate` (power = 2 → exponent 1).

If movement arrives in a single frame (fast flick or batched input), higher FPS means smaller `frame_msec`, larger `rate`, and sharply higher effective sensitivity. The measured 150 px flick matches the formula exactly:

| FPS | `frame_msec` | `rate` | Effective sensitivity | Calculated turn | Measured |
|---|---|---|---|---|---|
| 60 | 16 | 9.4 | 2.73 | 9.0° | 9.0° |
| 125 | 8 | 18.75 | 3.06 | 10.1° | 9.8° |
| 250 | 4 | 37.5 | 3.71 | 12.25° | 12.2° |
| 500 | 2 | 75 | 5.03 | 16.6° | 16.6° |
| 1000 / unlimited | 1 (clamp) | 150 | 7.65 | 25.2° | 25.3° |

For a series of 10 batches of 30 px, the formula also matches the measured 16.3° / 16.7° / 17.5° / 19.1° / 22.8° exactly.

Additionally: `frame_msec` in `CL_CreateNewCommands` is clamped from below at 1 ms, and when `frame_msec == 0` (`cl_stillFrame`) `CL_MouseMove` with acceleration enabled skips the frame (deltas accumulate until the next frame). Therefore, 1000 FPS and unlimited gave identical angles — mouse processing effectively hits the millisecond grid of `com_frameTime` (~1000 Hz), even though rendering runs faster.

With smooth uniform physical mouse movement, per-frame delta scales with `frame_msec`, so `rate` is roughly constant — but short sharp movements and input quantization still produce FPS-dependent "extra turn" at high FPS. For stable aim between 60 and 1000 FPS, use either `cl_mouseAccel 0` or a fixed FPS.

## 3. Sound

- In code, mixing (`S_Update` → `S_GetSoundtime` in `code/client/snd_dma.c`) follows the DMA buffer position (audio clock), not render frame time. FPS does not change sample rate, pitch, speed, or duration of sounds.
- FPS affects only the **start latency of a new sound event**: an event arriving from a snapshot/input is queued on the next frame, i.e. latency up to one frame: ≤16.7 ms at 60 FPS, ≤8 ms at 125, ≤4 ms at 250, ≤1 ms at 1000+.
- Practical WASAPI loopback recordings (`screenshots/audio_*.wav`, 5 shots 1 s apart, click markers in `*.clicks.txt`): all limits show clear shot bursts of ~350–420 ms with peaks from −6 to −27 dB; no FPS-related dropouts or pitch/tempo changes were found. In the 250 run, after two loud shots the following ones were quiet (−59 dB) — likely a change in combat situation/position; this does not affect the conclusion that mixing is FPS-independent.
- The exact start-latency difference of 5–16 ms could not be isolated in the recordings: loopback buffer latency and 1 ms envelope resolution exceed it, and background map ambient sound interferes.

## Additional Check: LG Hit Sound at 250 vs 1000 FPS

Checked separately after feedback that the Lightning Gun hit sound is "slightly different" at 1000 FPS.

- With `cg_hitBeep 2`, an LG hit (damage 6 → `DamageTier = 0`) always plays `sound/feedback/hit0.ogg` (duration 0.1239 s); there are no other variants.
- LG fires every 50 ms. During continuous hits, `hit0.ogg` overlaps itself (2–3 copies at once), so timbre depends on exact intervals between ticks.
- Measured `EV_FIRE_WEAPON` event intervals (`FIREPROBE` on `cgtime`):
  - 250 FPS: intervals strictly alternate **48/52 ms** (47 and 48 samples, mean 50.02 ms) — overlap of copies is periodic and stable;
  - 1000 FPS: intervals **47–53 ms** with jitter (49:20, 50:32, 51:13, 52:11, 53:4, etc., mean 50.02 ms) — the overlap phase differs slightly each time.
- Simulating overlap of the real `hit0.ogg` with these interval sequences yields a spectral difference (normalized distance ~0.85) and level difference (~0.7 dB); synthetic playback of `hit0.ogg` every 50 ms via cgame at 250 and 1000 FPS gave ~0.45 spectral distance and ~0.3 dB RMS difference with equally no dropouts/clicks (peaks −28…−39 dB in both cases).
- Conclusion: this is not a mixer failure or sound loss, but a difference in interference of overlapping copies of the short hit-beep caused by different quantization/jitter of LG ticks at 250 vs 1000 FPS. Additionally, when hitting walls the game plays a random one of `lg_hit.ogg / lg_hit2.ogg / lg_hit3.ogg`, which can also subjectively change the "hit sound".
- For identical sound, either fix 250 FPS or tie LG damage/sound pacing to a fixed 50 ms timer in code instead of accumulating `weaponTime` from command durations.

## 4. Network: Server and Opponent Impact

- **Command stream above 250 FPS**: with `cl_cmdPerFrame 0` (default), `CL_CreateNewCommands` creates at most ~250 `usercmd`/s (`CL_CMD_MSEC = 4` ms), so at 500/1000/unlimited FPS the server receives the same command stream as at 250 FPS (packets are additionally limited by `cl_maxpackets`, max 125/s). For an official server this is protocol-equivalent to 250 FPS and acceptable.
- **`cl_cmdPerFrame 1`**: with `com_maxfps > 250` the client creates a command every frame (up to 1000+ `usercmd`/s). This raises network/CPU load and may trigger anti-flood limits, packet drops, or a kick on an official server — not recommended.
- **Server simulation**: the server authoritatively processes `usercmd` at its own tick rate (`sv_fps`, default 40 Hz in this fork); client render rate has no direct effect on it.
- **Client rendering is local**: FPS, resolution, and graphics are not transmitted to the server. An opponent on an older client receives only server snapshots (positions, events, shots), not your FPS or rendered frames.
- **Indirect channels**: FPS-dependent mouse acceleration changes the view angles sent to the server (confirmed in section 2); potential FPS-dependent movement physics would change `usercmd`; CPU/network overload or excessive command rate can cause lag and packet loss. The number of rendered frames itself does not affect the server or the opponent.

## Conclusions and Recommendations

1. **Basic movement physics (jump, run, fall) is identical** at 60/125/250/500/1000/unlimited. Above 250 FPS simulation still runs at ~240–250 Hz, so 500/1000/unlimited only add image smoothness (and higher load).
2. **Mouse with `cl_mouseAccel != 0` depends on FPS**: higher FPS means stronger acceleration on sharp movements (a 150 px flick turn grew from 9.0° to 25.3°). For competitive consistency — use `cl_mouseAccel 0` or the same FPS for everyone.
3. **Sound does not degrade with FPS**; only a small start-latency difference (up to one frame) is possible, up to ~17 ms at 60 FPS.
4. **Background limiter**: on focus loss `com_maxfpsUnfocused 60` (default) drops a high cap to 60; for tests and stable behavior set `com_maxfpsUnfocused 0`.
5. Optional: `cl_cmdPerFrame 1` allows sending commands every frame above 250 FPS, but increases network/CPU load and physics step rate — not tested in this round.

## Artifacts

- Instrumentation: `code/cgame/cg_main.c` (`cg_fpsProbe`), `code/cgame/cg_local.h`, `code/cgame/cg_draw.c` (`CG_FPSProbeLog`). Disabled by default (`cg_fpsProbe 0`).
- Logs: `screenshots/fpsdata/*.log`.
- Screenshots: `screenshots/130-fps-*-final.png`.
- Audio: `screenshots/audio_*.wav`, `screenshots/audio_*.wav.clicks.txt`.
