# IRON VEIL central server — client integration (MVP)

Client-side implementation lives in `code/client/cl_central.c` and is hooked from
`CL_Init()`, `CL_Frame()`, and `CL_Shutdown()` in `code/client/cl_main.c`.
The ranked menu (`code/ui/ui_ranked.c`) uses it when `cl_centralEnable` is set,
while `cl_centralEnable 0` keeps the existing local mock queue unchanged.

The backend API is documented in `docs/CENTRAL_ARCHITECTURE.md` and implemented
in `backend/server.py` + `backend/store.py`.

## CVars

| cvar | default | flags | meaning |
| --- | --- | --- | --- |
| `cl_centralEnable` | `0` | archive, usersave | `1` enables central queue polling/UI integration |
| `cl_centralUrl` | `http://127.0.0.1:8787` | archive, usersave | central base URL (`http://` for local dev, `https://` in production) |
| `cl_centralToken` | empty | archive | bearer session JWT returned by `central_auth` |
| `cl_centralDevAuth` | `1` | archive, usersave | use dev auth (`POST /api/v1/auth/dev`) when no token exists |
| `cl_centralPollMs` | `1000` | archive, usersave, range 200..60000 | queue status poll interval |
| `cl_centralRegion` | `eu` | archive, usersave | preferred region sent on queue join |
| `cl_centralPingSamples` | `{}` | archive | JSON object `{server_id: rtt_ms}` sent on queue join |
| `cl_centralSteamTicket` | empty | temp | Steam auth ticket for `central_auth` when dev auth is disabled |
| `cl_centralTicket` | empty | ROM (runtime) | current queue ticket id (`q_...`); cleared on match/timeout/cancel |
| `cl_centralStatus` | empty | ROM (runtime) | last UI-facing status (`waiting 1/2`, `matched: connecting host:port`, `error ...`) |
| `cl_centralAttestToken` | empty | ROM (runtime) | last `IV-Attest` token returned by `central_attest` |
| `cl_centralBuildDigest` | empty | ROM (runtime) | last build digest returned by `central_attest` |

Steam id comes from `cl_steamId` (or Steam `Steam_ClientSteamID()` when available);
when neither is set the dev default `76561198000000001` is used. The legacy
typo alias `cl_centraSteamTicket` is also read if `cl_centralSteamTicket` is empty.

## Commands

- `central_auth` — authenticates and stores the bearer token in `cl_centralToken`.
  - `cl_centralDevAuth 1`: `POST /api/v1/auth/dev` with `{steamid, name}`.
  - `cl_centralDevAuth 0`: `POST /api/v1/auth/steam` with `{steamid, ticket, name}`;
    uses `cl_centralSteamTicket` (or `cl_centraSteamTicket`), otherwise tries
    `Steam_AuthTicket()` hex, otherwise prints an explanatory error.
- `central_queue <mode> <ql|qc>` — ensures auth, then
  `POST /api/v1/queue/join` with party `[steamid]`, regions `[cl_centralRegion]`,
  and `ping_samples` from `cl_centralPingSamples`. Stores `queue_id` in
  `cl_centralTicket` and starts background polling.
- `central_cancel` — `POST /api/v1/queue/leave` with `{queue_id}` (or `{}`),
  clears the ticket and stops polling. A 404 clears the local ticket too.
- `central_status` — synchronous `GET /api/v1/queue/status`; prints state,
  ticket, queue position, and (when matched) server/match/assignment info.
- `central_attest` — computes five SHA-256 hashes and posts
  `POST /api/v1/attest/client` with the bearer token:
  - `exe`: hash of `Sys_BinaryPath()/Sys_BinaryName()`
  - `cgame`, `ui`: hash of `cgame.*` / `ui.*` (`.dll`, `.so`, `.dylib`, `.qvm`)
    found in `baseqz`/`baseq3` under `fs_basepath`/`fs_homepath`
  - `paks`: hash of first 4 MiB of `pak00.pk3` (else `pak01.pk3`)
  - `manifest`: hash of `qzbin.pk3` (else `manifest.json`)
  Missing binaries fall back to a deterministic version-string hash so a
  complete five-hash build is still sent (dev mode accepts any complete set).
  The returned token/digest are stored in `cl_centralAttestToken` /
  `cl_centralBuildDigest` (tokens are not printed in full).

## Backend endpoint mapping

| client operation | backend route | auth |
| --- | --- | --- |
| `central_auth` (dev) | `POST /api/v1/auth/dev` | none |
| `central_auth` (steam) | `POST /api/v1/auth/steam` | none |
| `central_queue` | `POST /api/v1/queue/join` | `Authorization: Bearer <session>` |
| `central_cancel` | `POST /api/v1/queue/leave` | bearer |
| polling / `central_status` | `GET /api/v1/queue/status` | bearer |
| match server lookup | `GET /api/v1/servers?include_stale=1&limit=500` | none |
| `central_attest` | `POST /api/v1/attest/client` | bearer (optional server-side, sent when available) |

The backend status route is keyed by the bearer session, not by a query
`ticket`; `cl_centralTicket` is the queue entry id sent to `/queue/leave` and
shown in the UI. When `state == "matched"`, the client reads the assignment
(`server_id`, `match_id`, `map`, join ticket), resolves `server_id` to
`address` (or `ip:port`) from the server directory, prints the connection info,
clears the queue ticket, and issues `connect <address>`. The signed `ivj1`
match-join ticket is received and reported as present, but is not printed or
forwarded yet because game-server ticket enforcement is not wired into the
engine/server handshake in this MVP.

## Threading / timeouts

- HTTP requests use WinHTTP on Windows and dynamically loaded libcurl on Unix.
- Timeouts are short: 1500 ms connect, 3000 ms total; both `http://` (local
  dev) and `https://` URLs are accepted.
- Queue polling runs on a single persistent background worker thread; the
  main frame only consumes completed results, so a down backend does not stall
  rendering. Poll errors keep the ticket, set `cl_centralStatus` to
  `offline (retrying)`, and log at most once per status change / 15 seconds.
- Explicit console commands run synchronously for immediate feedback.

## UI flow

With `cl_centralEnable 1`, clicking **QUEUE MATCH** in the Ranked page runs
`central_queue <factory> <ql|qc>` instead of the local 3-second mock match.
Cancelling (button or Escape) runs `central_cancel`. The queue overlay shows
`cl_centralStatus` and `cl_centralTicket`. With `cl_centralEnable 0` the local
mock queue is unchanged.

## Local test

```powershell
# terminal 1: start backend (dev mode)
python backend/server.py --host 127.0.0.1 --port 8787 --db backend/data/central-client-test.db

# in the game console
cl_centralEnable 1
cl_centralUrl http://127.0.0.1:8787
cl_centralDevAuth 1
central_auth
central_attest
central_queue duel ql
central_status
central_cancel
```

To exercise matchmaking against a registered dev server, register/run the
sidecar or seed via the test helpers, then join with a second client (or second
`cl_steamId`) using the same mode/ruleset. Check `/api/v1/servers` returns a
non-stale server with a reachable `address`.
