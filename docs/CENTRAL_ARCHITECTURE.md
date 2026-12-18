# IRON VEIL Central Architecture / Архитектура центрального сервера

MVP: Python 3.10+ standard library only (`sqlite3`, `http.server.ThreadingHTTPServer`, `hmac`, `hashlib`,
`urllib`, `zipfile`). No third-party packages are required; `python backend/server.py` works out of the box.
TLS terminates at a reverse proxy (nginx/Caddy/Traefik) in production.

## 1. Components / Компоненты

| File | Role |
|---|---|
| `backend/server.py` | HTTP JSON API v1, routing, HMAC report signature check, background matchmaking thread |
| `backend/store.py` | `CentralStore`: SQLite schema, tokens, auth, players/ratings, servers, queue, Elo, attestation, plugins, audit |
| `tools/central/agent.py` | Sidecar for game servers: bootstrap register, heartbeat, assignment poll/ack + RCON command, report spool, plugin install/rollback |
| `tools/central/test_central.py` | End-to-end `unittest` suite (starts backend on ephemeral port, fake servers/clients + real agent CLI) |
| `backend/requirements.txt` | Runtime: stdlib only; optional upgrade deps commented |
| `backend/Dockerfile`, `backend/docker-compose.yml` | Container + Postgres/Redis cluster scaffolding |
| `tools/central/agent.example.json` | Sidecar config example |

Design: single process, one shared SQLite connection guarded by `threading.RLock` (`WAL`, `busy_timeout`).
Status lives in the DB only; the app is stateless apart from the DB and can run behind a load balancer
once a shared database adapter is used.

## 2. Run / Запуск

```powershell
# backend (dev defaults)
python backend/server.py --host 127.0.0.1 --port 8787 --db backend/data/central.db

# tests (spawns its own backend + temp DB)
python tools/central/test_central.py -v

# sidecar: one cycle, then daemon
python tools/central/agent.py --config tools/central/agent.example.json --once
python tools/central/agent.py --config tools/central/agent.example.json

# helper: enqueue a JSON report into the agent report spool / manual rollback
python tools/central/agent.py --config tools/central/agent.example.json --enqueue-report report.json
python tools/central/agent.py --config tools/central/agent.example.json --rollback-plugin sidecar-demo
```

Dev quick flow: get tokens via `POST /api/v1/auth/dev {"steamid":"alice","name":"Alice"}`; register a server with
`bootstrap_code: "DEV-BOOTSTRAP"`; queue with `ping_samples: {server_id: rtt}`; poll heartbeat/assignments;
post a signed report.

## 3. Environment / Переменные окружения

| Variable | Default | Meaning |
|---|---|---|
| `CENTRAL_HOST` / `CENTRAL_PORT` | `127.0.0.1` / `8787` | listen address (CLI `--host/--port` override) |
| `CENTRAL_DB` | `backend/data/central.db` | SQLite path (`--db` overrides) |
| `CENTRAL_ENV` / `CENTRAL_DEV_MODE` | `dev` / `1` | `production`/`prod` or `DEV_MODE=0` disables dev tickets, dev bootstrap code, dev admin key, accept-all builds; production requires explicit `CENTRAL_SECRET` |
| `CENTRAL_SECRET` | dev default (warned) | master key; all token/HMAC keys are derived via `HMAC-SHA256(secret, "ironveil:<purpose>")` |
| `CENTRAL_BOOTSTRAP_CODES` | empty | comma-separated one-time env codes; `DEV-BOOTSTRAP` reusable only in dev mode |
| `CENTRAL_DEV_BOOTSTRAP_CODE` | `DEV-BOOTSTRAP` | dev bootstrap code |
| `CENTRAL_ADMIN_KEY` | `dev-admin-key` in dev, none in prod | `X-Admin-Key` for admin endpoints |
| `CENTRAL_ALLOWED_BUILDS` | empty (dev accept all) | JSON `["digest",...]` or `{"allowed_digests":[...],"hashes":{"exe":[...],...}}` |
| `STEAM_WEB_API_KEY`, `STEAM_APP_ID` | empty / `0` | enables real `AuthenticateUserTicket` verification for non-`dev` tickets |
| `CENTRAL_SESSION_TTL` | `86400` | session token lifetime (s) |
| `CENTRAL_ATTEST_TTL` | `300` | attestation token lifetime (s) |
| `CENTRAL_HEARTBEAT_INTERVAL` / `CENTRAL_HEARTBEAT_STALE` | `10` / `45` | heartbeat hint and stale-server cutoff (s) |
| `CENTRAL_QUEUE_TIMEOUT` | `120` | max wait before waiting entry becomes `timeout` |
| `CENTRAL_QUEUE_INTERVAL` | `0.3` | background matchmaker period (s) |
| `CENTRAL_RATING_WINDOW` / `CENTRAL_QUEUE_EXPAND_AFTER` | `200` / `15` | Elo window; doubles after 15 s wait, unlimited after 30 s |
| `CENTRAL_TICKET_TTL` | `300` | assignment / join ticket validity (s) |
| `CENTRAL_ELO_K` | `32` | Elo K-factor |
| `CENTRAL_MODE_TEAM_SIZES` | built-in | JSON e.g. `{"duel":1,"2v2":2,"tdm":4,"ctf":5,"ffa":1}` |
| `CENTRAL_DEFAULT_TEAM_SIZE` | `1` | team size for unknown modes |
| `CENTRAL_UNKNOWN_PING` / `CENTRAL_REGION_PENALTY` / `CENTRAL_SPREAD_WEIGHT` | `120` / `60` / `1.0` | server-selection fallbacks |
| `CENTRAL_DEFAULT_MAP` | `ironveil` | map if server advertises none |
| `CENTRAL_MAX_BODY` | `4194304` | max request body bytes |
| `CENTRAL_QUIET` | `0` | `1` disables access logs |

Every token is `prefix.base64url(payload).base64url(HMAC-SHA256(derived_key, "prefix.payload"))`:
session `ivs1` (claims `typ,steamid,name,iat,exp,jti`), attestation `iva1` (`typ,steamid,build_digest,hashes,iat,exp,nonce,jti`),
match-join ticket `ivj1` (`typ,match_id,match_guid,server_id,mode,ruleset,map,teams,steamids,iat,exp,jti`).
Per-purpose keys prevent cross-use. Report signing key: `hex(HMAC(secret, "ironveil:server-report|<server_id>"))`,
returned once at registration as `report_key`; the server token itself is stored only as `sha256(token)`.

## 4. API (JSON, prefix `/api/v1`)

| Method & path | Auth | Notes |
|---|---|---|
| `GET /health` | none | service, version, env, dev_mode, counts |
| `POST /auth/steam` | none | `{steamid, ticket:"dev"|steamTicket, name?}` -> `{token, expires_in, dev}`; real ticket checked against Steam Web API if `STEAM_WEB_API_KEY` set |
| `POST /auth/dev` | none (dev only) | `{steamid, name?}` shorthand |
| `GET /players/{steamid}` | none | profile, `names`/`name_history` (source auth/match), `stats.by_mode` + `totals`, `ratings[]` per `(mode,ruleset,region)` with elo/peak/matches/wins/losses/draws |
| `GET /leaderboards?mode=&ruleset=&region=&limit=` | none | sorted elo desc, one row per steamid (best region if region omitted), default limit 50 max 200 |
| `POST /servers/register` | bootstrap code | consumes one-time code, returns `server_id, server_token, report_key, plugin_verify_key, config`; token stored hashed |
| `POST /servers/heartbeat` | server bearer | updates hostname/ip/port/region/rulesets/modes/build_hash/module_hashes/plugin_version/map/players/max_players/load/ranked_enabled/last_seen; returns `config`, `plugins` manifest + `revocations`, `plugins_key`, `pending_assignments` |
| `GET /servers?region=&ruleset=&mode=&ranked=&include_stale=&limit=` | none | client directory; excludes stale (`last_seen` older than `stale_after`) unless `include_stale=1`; no secrets |
| `GET /servers/assignments` | server bearer | pending & unexpired assignments for this server |
| `POST /servers/assignments/{id}/ack` | server bearer | `{match_id, ok:true, state:"ready"|"live"}`; idempotent; wrong server 404, expired 409; `ok:false` cancels |
| `POST /matches/report` | server bearer + `X-Central-Signature` | signature = hex `HMAC-SHA256(report_key, raw_body)`; idempotent by `MATCH_GUID`; updates stats/Elo if `RANKED` |
| `GET /matches/{id}` | optional | match + players + assignment; `ticket` only for participant session token or owning server token |
| `POST /queue/join` | player bearer | `{mode, ruleset?, ranked=true, party?, regions?, ping_samples?}`; replaces this leader's waiting entry, runs pairing on demand |
| `POST /queue/leave` | player bearer | `{queue_id?}` -> marks waiting entry `left` |
| `GET /queue/status` | player bearer | latest entry state (`idle|waiting|matched|timeout|left|cancelled`), position, wait, `match_id`, assignment (incl. `ticket` when matched) |
| `POST /queue/process` | none | force matchmaking pass (also runs in background thread and on join/status) |
| `GET /attest/config` | none | required hashes, allowed digest/hash policy, TTL |
| `POST /attest/client` | player bearer optional (dev may pass `steamid`) | `{build:{exe,cgame,ui,paks,manifest}, nonce?}` -> signed short-lived `iva1` token or 403 `build_not_allowed`; nonce replay -> 409 |
| `POST /attest/verify` | none | `{token, steamid?, build_digest?}` -> valid claims or 401/403 |
| `GET /plugins/manifest` | none | all versions with `sha256, size, url, signature, algorithm, revoked`, `revocations[]`, `verify_key` |
| `GET /plugins/{name}/{version}` / `.../download` | none | metadata JSON / raw bytes (`application/octet-stream`, `X-Content-SHA256`) |
| `POST /admin/bootstrap-codes` | `X-Admin-Key` | `{count<=50, note?, reusable?}` -> plaintext codes once |
| `POST /admin/plugins/publish` | `X-Admin-Key` | `{name, version, content_b64?|url?, sha256?, filename?, manifest?}`; computes sha256 for uploaded content, signs |
| `POST /admin/plugins/revoke` | `X-Admin-Key` | `{name, version, reason?}` |
| `GET /admin/audit?limit=` | `X-Admin-Key` | append-only audit log |

Errors: `{"ok":false,"error":"code","message":"..."}` with proper 400/401/403/404/409/413/405 statuses.
Audit table records auth, server registration, queue join/leave, match creation/report/duplicate, assignment ack, plugin publish/revoke, bootstrap minting, attestation.

## 5. SQLite schema

`bootstrap_codes` (code_hash PK, reusable, used_at, used_by, note) · `servers` (server_id PK, token_hash, profile fields, last_seen, last_heartbeat, disabled) ·
`players` (steamid PK, last_auth_name) · `player_names` (steamid, name, source, first/last_seen; unique per pair) ·
`player_stats` (steamid, mode, ruleset PK: matches/wins/losses/draws/kills/deaths/assists/score) ·
`ratings` (steamid, mode, ruleset, region PK: elo, peak, matches, wins, losses, draws) ·
`matches` (match_id PK, guid UNIQUE, game_type, factory, ruleset, mode, map, ranked, region, server_id, state, source, timestamps, raw_report, team_scores, winners, rating_applied) ·
`match_players` (match_id, idx, steamid, name, team, kills, deaths, assists, score, win, rank, rating_before/after, delta) ·
`assignments` (id PK, match_id, server_id, state pending/acked/expired/rejected, payload JSON, ticket, created_at, expires_at, acked_at, detail) ·
`queue_entries` (id PK, leader_steamid, mode, ruleset, ranked, party JSON, regions JSON, ping_samples JSON, rating, joined_at, expires_at, state, match_id) ·
`attested_nonces` (jti PK, nonce, steamid, expires_at) · `attest_events` (allowed/reason/hashes history) ·
`plugins` (name, version PK, sha256, size, content BLOB, url, filename, signature, algorithm, manifest, revoked, revoked_reason) ·
`audit_log` (ts, actor, action, target, detail JSON, ip).

All columns are portable SQL types; replace `CentralStore` with a Postgres adapter to scale out.

## 6. Matchmaking / Подбор

1. Queue join normalizes `mode`/`ruleset` to lowercase; party defaults to `[self]`, leader must be in party (max 16).
   Entry rating = mean of each member's latest rating for `(mode,ruleset)` (default 1000).
2. On each pass (background thread every 0.3 s, plus on join/status): waiting entries sorted by `(joined_at,id)`.
   Anchor matches later entries with same `(mode,ruleset,ranked)` whose rating is within `window`:
   200 for first 15 s, 400 from 15 s, unlimited after 30 s. Expired entries become `timeout`.
3. Team size from `CENTRAL_MODE_TEAM_SIZES` (`duel/1v1=1`, `2v2=2`, `3v3=3`, `tdm=4`, `ctf=5`; default 1).
   Deterministic depth-first search picks the earliest parties whose sizes sum to `2*team_size` and can be split into
   two equal teams without splitting a party (anchor party always team A). FFA-style modes are modeled as team size 1.
4. Server selection among fresh servers matching ruleset, server modes (if advertised) and `ranked_enabled` (for ranked queues):
   each player's RTT comes from their `ping_samples[server_id]`; missing RTT = `120 + 7.5*i` (+60 if player regions are set and
   exclude the server region). Score = `max_ping + 1.0*spread`; choose min `(score, max_ping, server_id)`.
5. Result: `matches` row (`state=assigned`, `source=matchmaking`, guid `queue-<hex>`), `assignments` row with signed `ivj1` ticket
   (binds match/server/map/teams/steamids, TTL 300 s), queue entries become `matched`. Server sees it via heartbeat or
   `GET /servers/assignments`, sidecar executes RCON template and calls ack (`ready`/`live`); unacked tickets expire.
   If no server is eligible the entry keeps waiting until timeout.

## 7. Match reports and Elo

Accepted report shapes: flat `{MATCH_GUID, GAME_TYPE, FACTORY, RULESET, MAP, RANKED, REGION, TEAM_SCORES?, PLAYERS:[...]}` or wrapped under `"match"`/`"players"`.
Player keys accept upper/lower case aliases: `steamid|STEAMID|steam_id`, `name|NAME`, `team|TEAM`, `kills`, `deaths`, `assists`,
`score|frags`, `win|WIN`, `rank|placement`. Bot/empty steamids are stored but never rated. `PLAYERS` may be a list or `{steamid: stats}` map.

Outcome resolution order: explicit per-player `win` flags → `TEAM_SCORES` (highest team total, tie = draw) → string `WINNER` team name →
`rank`/`placement` (rank 1 wins) → higher `score` (or `kills`) wins, tie = all draw. `GAME_TYPE` is stored as `mode`.

Elo: rating key `(steamid, mode, ruleset, region)` (`region` = report `REGION` else server region), start 1000, K=32.
For each player, opponents are all other rated players whose outcome differs (same-outcome players are skipped; draws exchange 0.5);
`delta = K * mean(S - E)` with standard logistic expectation; new = round(old + delta, 1), peak tracks max.
Only applied when `RANKED` is true. Stats (matches/wins/losses/draws/kills/deaths/assists/score) update for ranked and unranked.
Idempotency: unique `MATCH_GUID`; duplicates return `{duplicate:true, rating_updates}` without touching ratings. A report whose guid equals a
pending matchmaking match (same guid delivered in assignment) completes that match in place (`completed_existing:true`, HTTP 200; new reports 201).
Agent signs the exact raw bytes; modified body with same guid is still a duplicate.

## 8. Attestation

Client posts five hashes. `build_digest = sha256(json.dumps({exe,cgame,ui,paks,manifest}, sort_keys=True, separators=(",",":")))`.
Policy from `CENTRAL_ALLOWED_BUILDS`:
`{"allowed_digests":["<hex>"],"hashes":{"exe":["<sha>"],"cgame":["..."],"ui":["..."],"paks":["..."],"manifest":["..."]}}`
(accept if digest listed OR every configured hash key matches). Unset + dev mode = accept any complete five-hash set (`dev_accept_all`);
unset + production = deny all. Response token claims `{typ:"attest", steamid, build_digest, hashes, iat, exp, nonce, jti}`,
TTL 300 s; nonce reuse for an unexpired token is 409. `POST /attest/verify` validates signature, expiry and optional bound claims.
This is launch-integrity gating only — **not runtime anti-cheat** (a cheater can still inject after launch; pair with server-side
module hashes, demos, server plugins and behavioral checks).

## 9. Plugins / Плагины

Admin publishes version (upload base64 content or external URL) → backend computes/validates `sha256`, stores blob,
signature `hex(HMAC-SHA256(plugin_key, "{name}|{version}|{sha256}"))` where `plugin_key = HMAC(secret,"ironveil:plugin-signing")`
(also exposed as `verify_key`/`plugins_key` from registration, heartbeat and manifest). Manifest lists all versions + revocations.
Sidecar on each heartbeat: rolls back active version if revoked; for each configured `install_plugins` (`name` or `name@version`)
picks entry, refuses revoked, downloads bytes, verifies sha256 + HMAC signature, then:
unpack zip safely (no absolute/`..` paths) into `.staging/<name>-<version>-<rand>/` with `payload.bin` + `manifest.json`
(plus `files/` for zips), move existing `<plugin_dir>/<name>` to `.history/<name>/<version>-<ts>`, `os.replace` staging into place,
check manifest; on any activation failure remove partial dir and restore backup. State records installed version + history stack;
revocation or `--rollback-plugin name` restores the previous version or disables the plugin (moves to history) when none exists.

## 10. Sidecar agent / Sidecar

`tools/central/agent.py` (stdlib): config JSON (`--config`) + CLI overrides. State file stores `server_id, server_token, report_key,
plugin_verify_key, acked_assignments, plugins`. Flow per cycle (`--once` or daemon loop at `heartbeat_interval`):
if no token → `POST /servers/register` with bootstrap code; heartbeat with full profile; process plugins; collect assignments from
heartbeat + `GET /servers/assignments`; for each new assignment format `rcon_cmd` template with `{map} {match_id} {match_guid} {server_id}
{assignment_id} {mode} {ruleset} {teams}` (default `changelevel {map}`; without `rcon_cmd` the command is only appended to `rcon_spool`),
append JSON line to `rcon_spool`, optionally run via shell, then ack; finally process `report_spool_dir/*.json` — sign raw bytes with
`report_key`, POST; 2xx moves file to `processed/`, 4xx to `rejected/`, 5xx/network errors leave it in place for offline retry
(reports are still attempted when heartbeat fails).

## 11. Integration with ql/qc profiles / Интеграция

Engine/game files are untouched. Servers advertise `rulesets` such as `["ql","qc","default"]` and `modes`
(`duel`, `2v2`, `tdm`, `ctf`, ...) plus `build_hash`, `module_hashes`, `plugin_version` in register/heartbeat.
Clients queue with `mode`/`ruleset` matching those names and send measured RTTs per `server_id` from the directory.
The sidecar's `rcon_cmd` is the integration point to the existing server console/RCON bridge (e.g. a local ZMQ RCON relay,
stdin pipe or spool watcher for `ql`/`qc` profiles): on assignment run `changelevel {map}` (or mode-specific config, e.g.
`exec ql_duel.cfg` / `exec qc_duel.cfg`), then ack. After the match the profile/plugin writes a JSON report (with `MATCH_GUID`,
`GAME_TYPE`, `RULESET`, `RANKED`, `PLAYERS`) into `report_spool_dir`; the sidecar signs and delivers it, reliably retrying offline.
Ranked queues only land on servers with `ranked_enabled=true`; `ql`/`qc` rulesets are isolated rating buckets by design.

## 12. Deployment, cluster, security / Развёртывание и безопасность

- **TLS**: run uvicorn-style plain HTTP only on loopback/Docker network; terminate HTTPS at nginx/Caddy (`proxy_pass http://127.0.0.1:8787;`
  and pass `X-Forwarded-For`). Use `https://` URLs in agent config and clients. No TLS code in the MVP.
- **Compose**: `backend/docker-compose.yml` runs one `central` service with a SQLite volume; `--profile data` adds Postgres 16 + Redis 7
  scaffolding. `backend/Dockerfile` copies `backend/`, `tools/central/` and this doc.
- **Scale-out path**: app is stateless, so run N replicas behind a LB once the store is Postgres (`CENTRAL_PG_DSN`, e.g.
  `postgresql://user:pass@host:5432/ironveil`; port schema/queries, use `SELECT ... FOR UPDATE`/advisory locks or a `matchmaker`
  leader lock in Redis `CENTRAL_REDIS_URL`). Background matchmaker thread must be single-writer: acquire a Redis lock per pass or run
  one dedicated worker (`--no-worker` on API replicas). SQLite mode must stay single-instance (WAL is single-writer).
- **Outbox/eventing**: for clustered deployments write match report + Elo updates + audit in one DB transaction and emit an outbox row
  (match.completed, rating.changed, plugin.revoked) for async consumers; Redis can carry rate-limit counters and queue wakeups.
- **Secrets**: set long random `CENTRAL_SECRET`, `CENTRAL_ADMIN_KEY`, explicit one-time `CENTRAL_BOOTSTRAP_CODES`; run with
  `CENTRAL_ENV=production CENTRAL_DEV_MODE=0`; restrict `/api/v1/admin/*` at proxy as well; back up DB/volume (`sqlite3 .backup`).
- **HMAC MVP vs Ed25519 prod**: all signatures/tokens currently use symmetric HMAC-SHA256. Any holder of the secret or the
  sidecar's `plugin_verify_key` could forge signatures; report keys are per-server derived (a leaked server token alone cannot sign reports
  without `report_key`, which agent stores). Upgrade path: use `cryptography` Ed25519 — central signs session/attestation/join tokens with
  an offline/rotated signing key and publishes public keys (JWKS-like `GET /api/v1/keys`), servers generate keypairs and register the public
  key (reports signed with Ed25519, `X-Central-Signature` + key id), plugins signed with an offline release key whose public key is embedded
  in the sidecar. HMAC code paths (`sign_token`, report verification, plugin signature) are isolated in `store.py`/`server.py` for replacement.
- **Replay / abuse**: nonce cache for attestation; reports are idempotent by `MATCH_GUID` (add optional timestamp header + replay window in
  prod); rate-limit auth/queue/report at proxy; validate bodies (`CENTRAL_MAX_BODY`); never expose raw tokens in logs; Steam tickets must
  use `STEAM_WEB_API_KEY` in prod (`ticket:"dev"` rejected when dev mode off).
- **Trust caveat**: attestation, server heartbeats, module hashes and plugin signatures raise the bar but do not make a client or server
  trusted; ranked integrity still needs server-authoritative stats, demo storage and anti-cheat policy.
