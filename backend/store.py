"""IRON VEIL central backend core (stdlib only: sqlite3 + HMAC + threads).

All state lives in SQLite (default ``backend/data/central.db``).  Every public
method is thread-safe: a single re-entrant lock guards the shared connection.
The schema is deliberately portable (TEXT/REAL/INTEGER/BLOB) so a Postgres
adapter can replace :class:`CentralStore` without touching the HTTP layer.
"""
from __future__ import annotations

import base64
import hashlib
import hmac
import json
import os
import secrets
import sqlite3
import threading
import time
import uuid
from datetime import datetime, timezone
from typing import Any

# ---------------------------------------------------------------------------
# errors / helpers
# ---------------------------------------------------------------------------


class ApiError(Exception):
    def __init__(self, status: int, code: str, message: str = "", **extra: Any):
        super().__init__(f"{status} {code}: {message}")
        self.status = status
        self.code = code
        self.message = message
        self.extra = extra

    def to_dict(self) -> dict:
        d = {"ok": False, "error": self.code, "message": self.message or self.code}
        d.update(self.extra)
        return d


def now() -> float:
    return time.time()


def iso(ts: float | None) -> str | None:
    if ts is None:
        return None
    return datetime.fromtimestamp(float(ts), timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def norm(value: Any) -> str:
    return str(value if value is not None else "").strip().lower()


def norm_key(value: Any, default: str = "default") -> str:
    v = norm(value)
    return v or default


def to_bool(value: Any, default: bool = False) -> bool:
    if value is None:
        return default
    if isinstance(value, bool):
        return value
    if isinstance(value, (int, float)):
        return bool(value)
    return str(value).strip().lower() in ("1", "true", "yes", "y", "on", "ranked")


def to_int(value: Any, default: int | None = 0) -> int | None:
    try:
        if isinstance(value, bool):
            return int(value)
        if isinstance(value, float):
            return int(round(value))
        if value is None or value == "":
            return default
        return int(float(str(value)))
    except (TypeError, ValueError):
        return default


def to_float(value: Any, default: float = 0.0) -> float:
    try:
        if value is None or value == "":
            return default
        return float(value)
    except (TypeError, ValueError):
        return default


def b64u_encode(raw: bytes) -> str:
    return base64.urlsafe_b64encode(raw).rstrip(b"=").decode("ascii")


def b64u_decode(text: str) -> bytes:
    pad = "=" * (-len(text) % 4)
    return base64.urlsafe_b64decode(text + pad)


def sha256_hex(data: bytes | str) -> str:
    if isinstance(data, str):
        data = data.encode("utf-8")
    return hashlib.sha256(data).hexdigest()


def _pick(d: dict, *keys: str) -> Any:
    for k in keys:
        if k in d and d[k] is not None:
            return d[k]
    return None


def _norm_list(value: Any) -> list[str]:
    if value is None:
        return []
    if isinstance(value, str):
        items = [x for x in value.replace(";", ",").split(",")]
    elif isinstance(value, (list, tuple, set)):
        items = list(value)
    else:
        items = [value]
    out: list[str] = []
    for x in items:
        v = norm(x)
        if v and v not in out:
            out.append(v)
    return out


VALID_STEAMID_CHARS = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:-.")


def validate_steamid(steamid: Any) -> str:
    sid = str(steamid or "").strip()
    if not sid or len(sid) > 64 or any(c not in VALID_STEAMID_CHARS for c in sid):
        raise ApiError(400, "invalid_steamid", "steamid must be 1-64 chars [A-Za-z0-9_:-.]")
    return sid


# ---------------------------------------------------------------------------
# schema
# ---------------------------------------------------------------------------

SCHEMA = """
CREATE TABLE IF NOT EXISTS bootstrap_codes (
    code_hash TEXT PRIMARY KEY,
    note TEXT,
    reusable INTEGER NOT NULL DEFAULT 0,
    created_at REAL NOT NULL,
    used_at REAL,
    used_by TEXT
);
CREATE TABLE IF NOT EXISTS servers (
    server_id TEXT PRIMARY KEY,
    token_hash TEXT NOT NULL,
    hostname TEXT,
    name TEXT,
    ip TEXT,
    port INTEGER,
    region TEXT,
    rulesets TEXT NOT NULL DEFAULT '[]',
    modes TEXT NOT NULL DEFAULT '[]',
    build_hash TEXT,
    module_hashes TEXT NOT NULL DEFAULT '{}',
    plugin_version TEXT,
    map TEXT,
    players INTEGER NOT NULL DEFAULT 0,
    max_players INTEGER NOT NULL DEFAULT 16,
    load REAL NOT NULL DEFAULT 0,
    ranked_enabled INTEGER NOT NULL DEFAULT 1,
    registered_at REAL NOT NULL,
    last_seen REAL NOT NULL,
    last_heartbeat TEXT NOT NULL DEFAULT '{}',
    disabled INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_servers_token ON servers(token_hash);
CREATE TABLE IF NOT EXISTS players (
    steamid TEXT PRIMARY KEY,
    created_at REAL NOT NULL,
    last_seen REAL NOT NULL,
    last_auth_name TEXT,
    extra TEXT NOT NULL DEFAULT '{}'
);
CREATE TABLE IF NOT EXISTS player_names (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    steamid TEXT NOT NULL,
    name TEXT NOT NULL,
    source TEXT NOT NULL DEFAULT 'match',
    first_seen REAL NOT NULL,
    last_seen REAL NOT NULL,
    UNIQUE(steamid, name)
);
CREATE TABLE IF NOT EXISTS player_stats (
    steamid TEXT NOT NULL,
    mode TEXT NOT NULL,
    ruleset TEXT NOT NULL,
    matches INTEGER NOT NULL DEFAULT 0,
    wins INTEGER NOT NULL DEFAULT 0,
    losses INTEGER NOT NULL DEFAULT 0,
    draws INTEGER NOT NULL DEFAULT 0,
    kills INTEGER NOT NULL DEFAULT 0,
    deaths INTEGER NOT NULL DEFAULT 0,
    assists INTEGER NOT NULL DEFAULT 0,
    score INTEGER NOT NULL DEFAULT 0,
    updated_at REAL NOT NULL,
    PRIMARY KEY (steamid, mode, ruleset)
);
CREATE TABLE IF NOT EXISTS ratings (
    steamid TEXT NOT NULL,
    mode TEXT NOT NULL,
    ruleset TEXT NOT NULL,
    region TEXT NOT NULL,
    elo REAL NOT NULL,
    peak REAL NOT NULL,
    matches INTEGER NOT NULL DEFAULT 0,
    wins INTEGER NOT NULL DEFAULT 0,
    losses INTEGER NOT NULL DEFAULT 0,
    draws INTEGER NOT NULL DEFAULT 0,
    updated_at REAL NOT NULL,
    PRIMARY KEY (steamid, mode, ruleset, region)
);
CREATE TABLE IF NOT EXISTS matches (
    match_id TEXT PRIMARY KEY,
    guid TEXT NOT NULL UNIQUE,
    game_type TEXT,
    factory TEXT,
    ruleset TEXT,
    mode TEXT,
    map TEXT,
    ranked INTEGER NOT NULL DEFAULT 0,
    region TEXT,
    server_id TEXT,
    state TEXT NOT NULL,
    source TEXT NOT NULL,
    created_at REAL NOT NULL,
    updated_at REAL NOT NULL,
    ended_at REAL,
    raw_report TEXT,
    team_scores TEXT,
    winners TEXT,
    rating_applied INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS match_players (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    match_id TEXT NOT NULL,
    idx INTEGER NOT NULL,
    steamid TEXT,
    name TEXT,
    team TEXT,
    kills INTEGER NOT NULL DEFAULT 0,
    deaths INTEGER NOT NULL DEFAULT 0,
    assists INTEGER NOT NULL DEFAULT 0,
    score INTEGER NOT NULL DEFAULT 0,
    win REAL,
    rank INTEGER,
    rating_before REAL,
    rating_after REAL,
    delta REAL
);
CREATE INDEX IF NOT EXISTS idx_match_players_match ON match_players(match_id);
CREATE TABLE IF NOT EXISTS assignments (
    id TEXT PRIMARY KEY,
    match_id TEXT NOT NULL,
    server_id TEXT NOT NULL,
    state TEXT NOT NULL,
    payload TEXT NOT NULL,
    ticket TEXT NOT NULL,
    created_at REAL NOT NULL,
    expires_at REAL NOT NULL,
    acked_at REAL,
    detail TEXT
);
CREATE INDEX IF NOT EXISTS idx_assignments_server ON assignments(server_id, state);
CREATE TABLE IF NOT EXISTS queue_entries (
    id TEXT PRIMARY KEY,
    leader_steamid TEXT NOT NULL,
    mode TEXT NOT NULL,
    ruleset TEXT NOT NULL,
    ranked INTEGER NOT NULL DEFAULT 1,
    party TEXT NOT NULL,
    regions TEXT NOT NULL DEFAULT '[]',
    ping_samples TEXT NOT NULL DEFAULT '{}',
    rating REAL NOT NULL DEFAULT 1000,
    joined_at REAL NOT NULL,
    expires_at REAL NOT NULL,
    state TEXT NOT NULL DEFAULT 'waiting',
    match_id TEXT,
    updated_at REAL NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_queue_state ON queue_entries(state, mode, ruleset, joined_at);
CREATE TABLE IF NOT EXISTS attested_nonces (
    jti TEXT PRIMARY KEY,
    steamid TEXT,
    build_digest TEXT,
    nonce TEXT,
    issued_at REAL NOT NULL,
    expires_at REAL NOT NULL
);
CREATE TABLE IF NOT EXISTS attest_events (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    steamid TEXT,
    build_digest TEXT,
    hashes TEXT,
    allowed INTEGER NOT NULL,
    reason TEXT,
    ts REAL NOT NULL,
    ip TEXT
);
CREATE TABLE IF NOT EXISTS plugins (
    name TEXT NOT NULL,
    version TEXT NOT NULL,
    sha256 TEXT NOT NULL,
    size INTEGER NOT NULL DEFAULT 0,
    content BLOB,
    url TEXT,
    filename TEXT,
    signature TEXT NOT NULL,
    algorithm TEXT NOT NULL DEFAULT 'HMAC-SHA256',
    manifest TEXT NOT NULL DEFAULT '{}',
    revoked INTEGER NOT NULL DEFAULT 0,
    revoked_at REAL,
    revoked_reason TEXT,
    created_at REAL NOT NULL,
    PRIMARY KEY (name, version)
);
CREATE TABLE IF NOT EXISTS audit_log (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    ts REAL NOT NULL,
    actor TEXT,
    action TEXT NOT NULL,
    target TEXT,
    detail TEXT,
    ip TEXT
);
"""

PLUGIN_NAME_RE = __import__("re").compile(r"^[A-Za-z0-9_.-]{1,64}$")
BUILD_KEYS = ("exe", "cgame", "ui", "paks", "manifest")
DEFAULT_DEV_BOOTSTRAP = "DEV-BOOTSTRAP"
DEFAULT_DEV_ADMIN_KEY = "dev-admin-key"


# ---------------------------------------------------------------------------
# store
# ---------------------------------------------------------------------------


class CentralStore:
    def __init__(self, cfg: dict):
        self.cfg = cfg
        self.lock = threading.RLock()
        db_path = cfg["db_path"]
        if db_path != ":memory:":
            parent = os.path.dirname(os.path.abspath(db_path))
            os.makedirs(parent, exist_ok=True)
        self.conn = sqlite3.connect(db_path, check_same_thread=False, timeout=30)
        self.conn.row_factory = sqlite3.Row
        with self.lock:
            self.conn.execute("PRAGMA journal_mode=WAL")
            self.conn.execute("PRAGMA foreign_keys=ON")
            self.conn.execute("PRAGMA busy_timeout=5000")
            self.conn.executescript(SCHEMA)
            self.conn.commit()
        self.master = cfg["secret"].encode("utf-8")
        self._load_build_policy()
        self._load_mode_sizes()

    # -- config-derived helpers ------------------------------------------------
    def _derived(self, purpose: str) -> bytes:
        return hmac.new(self.master, ("ironveil:" + purpose).encode("utf-8"), hashlib.sha256).digest()

    def report_key_hex(self, server_id: str) -> str:
        return self._derived("server-report|" + server_id).hex()

    def plugin_key_hex(self) -> str:
        return self._derived("plugin-signing").hex()

    def _load_build_policy(self) -> None:
        raw = (self.cfg.get("allowed_builds") or "").strip()
        self.build_policy_raw = raw
        self.allowed_digests: list[str] = []
        self.allowed_hashes: dict[str, list[str]] = {}
        self.build_policy_configured = False
        if not raw:
            return
        try:
            data = json.loads(raw)
        except Exception as exc:
            raise RuntimeError(f"CENTRAL_ALLOWED_BUILDS is not valid JSON: {exc}") from exc
        self.build_policy_configured = True
        if isinstance(data, list):
            self.allowed_digests = [str(x).strip().lower() for x in data if str(x).strip()]
        elif isinstance(data, dict):
            digests = data.get("allowed_digests", data.get("digests", []))
            if isinstance(digests, str):
                digests = [digests]
            self.allowed_digests = [str(x).strip().lower() for x in (digests or []) if str(x).strip()]
            hashes = data.get("hashes", data.get("allowed_hashes", {})) or {}
            if isinstance(hashes, dict):
                for k, v in hashes.items():
                    if norm(k) not in BUILD_KEYS:
                        continue
                    vals = [v] if isinstance(v, str) else list(v or [])
                    vals = [str(x).strip().lower() for x in vals if str(x).strip()]
                    if vals:
                        self.allowed_hashes[norm(k)] = vals
        else:
            raise RuntimeError("CENTRAL_ALLOWED_BUILDS must be a JSON list or object")

    def _load_mode_sizes(self) -> None:
        sizes = {"duel": 1, "1v1": 1, "2v2": 2, "3v3": 3, "tdm": 4, "ctf": 5}
        raw = self.cfg.get("mode_team_sizes")
        if raw:
            try:
                parsed = json.loads(raw) if isinstance(raw, str) else raw
                if isinstance(parsed, dict):
                    for k, v in parsed.items():
                        iv = to_int(v, None)
                        if iv is not None and iv >= 1:
                            sizes[norm(k)] = iv
            except Exception:
                pass
        self.mode_team_sizes = sizes

    # -- generic db helpers ----------------------------------------------------
    def _audit(self, actor: str | None, action: str, target: str | None = None, detail: Any = None, ip: str | None = None) -> None:
        self.conn.execute(
            "INSERT INTO audit_log(ts, actor, action, target, detail, ip) VALUES (?,?,?,?,?,?)",
            (now(), actor, action, target, json.dumps(detail, default=str) if detail is not None else None, ip),
        )

    def list_audit(self, limit: int = 100) -> list[dict]:
        with self.lock:
            rows = self.conn.execute("SELECT * FROM audit_log ORDER BY id DESC LIMIT ?", (max(1, min(limit, 500)),)).fetchall()
            return [
                {
                    "id": r["id"],
                    "ts": r["ts"],
                    "time": iso(r["ts"]),
                    "actor": r["actor"],
                    "action": r["action"],
                    "target": r["target"],
                    "detail": json.loads(r["detail"]) if r["detail"] else None,
                    "ip": r["ip"],
                }
                for r in rows
            ]

    # -- tokens -----------------------------------------------------------------
    def sign_token(self, purpose: str, prefix: str, claims: dict) -> str:
        key = self._derived("token:" + purpose)
        payload = b64u_encode(json.dumps(claims, separators=(",", ":"), sort_keys=True).encode("utf-8"))
        sig = b64u_encode(hmac.new(key, f"{prefix}.{payload}".encode("ascii"), hashlib.sha256).digest())
        return f"{prefix}.{payload}.{sig}"

    def verify_token(self, token: str | None, purpose: str, prefix: str) -> dict:
        if not token or not isinstance(token, str):
            raise ApiError(401, "missing_token", "missing bearer token")
        parts = token.split(".")
        if len(parts) != 3 or parts[0] != prefix:
            raise ApiError(401, "invalid_token", "malformed token")
        key = self._derived("token:" + purpose)
        expected = b64u_encode(hmac.new(key, f"{parts[0]}.{parts[1]}".encode("ascii"), hashlib.sha256).digest())
        if not hmac.compare_digest(expected, parts[2]):
            raise ApiError(401, "invalid_token", "bad token signature")
        try:
            claims = json.loads(b64u_decode(parts[1]).decode("utf-8"))
        except Exception:
            raise ApiError(401, "invalid_token", "unreadable token payload")
        if not isinstance(claims, dict) or claims.get("typ") != purpose:
            raise ApiError(401, "invalid_token", "wrong token purpose")
        if to_float(claims.get("exp"), 0) <= now():
            raise ApiError(401, "token_expired", "token expired")
        return claims

    def verify_session(self, token: str | None) -> dict:
        return self.verify_token(token, "session", "ivs1")

    def verify_attest_token(self, token: str | None) -> dict:
        return self.verify_token(token, "attest", "iva1")

    def verify_join_token(self, token: str | None) -> dict:
        return self.verify_token(token, "match-join", "ivj1")

    # -- players / names ---------------------------------------------------------
    def _touch_player(self, steamid: str, name: str | None = None, source: str = "match", auth: bool = False) -> None:
        ts = now()
        row = self.conn.execute("SELECT steamid FROM players WHERE steamid=?", (steamid,)).fetchone()
        if row is None:
            self.conn.execute(
                "INSERT INTO players(steamid, created_at, last_seen, last_auth_name) VALUES (?,?,?,?)",
                (steamid, ts, ts, name if auth else None),
            )
        else:
            if auth and name:
                self.conn.execute("UPDATE players SET last_seen=?, last_auth_name=? WHERE steamid=?", (ts, name, steamid))
            else:
                self.conn.execute("UPDATE players SET last_seen=? WHERE steamid=?", (ts, steamid))
        if name:
            nrow = self.conn.execute("SELECT id FROM player_names WHERE steamid=? AND name=?", (steamid, name)).fetchone()
            if nrow:
                self.conn.execute("UPDATE player_names SET last_seen=?, source=? WHERE id=?", (ts, source, nrow["id"]))
            else:
                self.conn.execute(
                    "INSERT INTO player_names(steamid, name, source, first_seen, last_seen) VALUES (?,?,?,?,?)",
                    (steamid, name, source, ts, ts),
                )

    def _last_name(self, steamid: str) -> str | None:
        r = self.conn.execute(
            "SELECT name FROM player_names WHERE steamid=? ORDER BY last_seen DESC, id DESC LIMIT 1", (steamid,)
        ).fetchone()
        if r:
            return r["name"]
        p = self.conn.execute("SELECT last_auth_name FROM players WHERE steamid=?", (steamid,)).fetchone()
        return p["last_auth_name"] if p else None

    # -- auth -----------------------------------------------------------------------
    def _verify_steam_ticket(self, steamid: str, ticket: str) -> None:
        key = self.cfg.get("steam_api_key") or ""
        if not key:
            raise ApiError(401, "steam_key_not_configured", "STEAM_WEB_API_KEY is not configured; only dev tickets work")
        import urllib.parse
        import urllib.request

        appid = self.cfg.get("steam_app_id") or "0"
        url = "https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/?" + urllib.parse.urlencode(
            {"key": key, "appid": appid, "ticket": ticket}
        )
        try:
            with urllib.request.urlopen(url, timeout=8) as resp:
                data = json.loads(resp.read().decode("utf-8"))
        except Exception as exc:
            raise ApiError(401, "steam_verify_failed", f"Steam ticket verification failed: {exc}")
        params = (data.get("response") or {}).get("params") or {}
        if params.get("result") != "OK" or str(params.get("steamid")) != str(steamid):
            raise ApiError(401, "steam_ticket_invalid", "Steam rejected the ticket for this steamid")

    def auth_steam(self, body: dict, ip: str | None = None) -> dict:
        steamid = validate_steamid(body.get("steamid") or body.get("steam_id"))
        ticket = str(body.get("ticket") or "").strip()
        name = str(body["name"]).strip()[:64] if body.get("name") else None
        if not ticket:
            raise ApiError(400, "missing_ticket", "ticket is required (use 'dev' in development)")
        if ticket == "dev":
            if not self.cfg["dev_mode"]:
                raise ApiError(401, "dev_ticket_disabled", "dev tickets are disabled on this server")
        else:
            self._verify_steam_ticket(steamid, ticket)
        ts = now()
        ttl = int(self.cfg["session_ttl"])
        claims = {"typ": "session", "steamid": steamid, "name": name, "iat": ts, "exp": ts + ttl, "jti": uuid.uuid4().hex}
        token = self.sign_token("session", "ivs1", claims)
        with self.lock:
            self._touch_player(steamid, name=name, source="auth", auth=True)
            self._audit(steamid, "auth_steam", steamid, {"dev": ticket == "dev"}, ip)
            self.conn.commit()
        return {
            "ok": True,
            "steamid": steamid,
            "name": name or self._last_name(steamid),
            "token": token,
            "token_type": "Bearer",
            "expires_in": ttl,
            "expires_at": iso(ts + ttl),
            "dev": ticket == "dev",
        }

    def auth_dev(self, body: dict, ip: str | None = None) -> dict:
        if not self.cfg["dev_mode"]:
            raise ApiError(403, "dev_auth_disabled", "dev auth is disabled on this server")
        b = dict(body)
        b["ticket"] = "dev"
        return self.auth_steam(b, ip)

    def player_public(self, steamid: str) -> dict:
        steamid = validate_steamid(steamid)
        with self.lock:
            p = self.conn.execute("SELECT * FROM players WHERE steamid=?", (steamid,)).fetchone()
            if p is None:
                raise ApiError(404, "player_not_found", "unknown player")
            names = [
                {"name": r["name"], "source": r["source"], "first_seen": r["first_seen"], "last_seen": r["last_seen"],
                 "first_seen_iso": iso(r["first_seen"]), "last_seen_iso": iso(r["last_seen"])}
                for r in self.conn.execute(
                    "SELECT * FROM player_names WHERE steamid=? ORDER BY last_seen DESC, id DESC", (steamid,)
                ).fetchall()
            ]
            stats_rows = self.conn.execute(
                "SELECT * FROM player_stats WHERE steamid=? ORDER BY mode, ruleset", (steamid,)
            ).fetchall()
            ratings_rows = self.conn.execute(
                "SELECT * FROM ratings WHERE steamid=? ORDER BY mode, ruleset, region", (steamid,)
            ).fetchall()
        stats = []
        totals = {"matches": 0, "wins": 0, "losses": 0, "draws": 0, "kills": 0, "deaths": 0, "assists": 0, "score": 0}
        for r in stats_rows:
            d = {
                "mode": r["mode"], "ruleset": r["ruleset"], "matches": r["matches"], "wins": r["wins"],
                "losses": r["losses"], "draws": r["draws"], "kills": r["kills"], "deaths": r["deaths"],
                "assists": r["assists"], "score": r["score"],
                "kd_ratio": round(r["kills"] / r["deaths"], 2) if r["deaths"] else float(r["kills"]),
                "updated_at": r["updated_at"], "updated_at_iso": iso(r["updated_at"]),
            }
            stats.append(d)
            for k in totals:
                totals[k] += int(d[k])
        totals["kd_ratio"] = round(totals["kills"] / totals["deaths"], 2) if totals["deaths"] else float(totals["kills"])
        ratings = [
            {
                "mode": r["mode"], "ruleset": r["ruleset"], "region": r["region"], "elo": r["elo"],
                "peak": r["peak"], "matches": r["matches"], "wins": r["wins"], "losses": r["losses"],
                "draws": r["draws"], "updated_at": r["updated_at"], "updated_at_iso": iso(r["updated_at"]),
            }
            for r in ratings_rows
        ]
        last_name = names[0]["name"] if names else p["last_auth_name"]
        return {
            "ok": True,
            "steamid": steamid,
            "profile": {
                "steamid": steamid,
                "name": last_name,
                "created_at": p["created_at"],
                "last_seen": p["last_seen"],
                "created_at_iso": iso(p["created_at"]),
                "last_seen_iso": iso(p["last_seen"]),
            },
            "names": names,
            "name_history": names,
            "stats": {"by_mode": stats, "totals": totals, "summary": totals},
            "ratings": ratings,
        }

    def leaderboard(self, mode: str | None, ruleset: str | None, region: str | None, limit: int) -> dict:
        mode_n = norm(mode) if mode else None
        ruleset_n = norm(ruleset) if ruleset else None
        region_n = norm(region) if region else None
        limit = max(1, min(int(limit or 50), 200))
        where, args = [], []
        if mode_n:
            where.append("mode=?")
            args.append(mode_n)
        if ruleset_n:
            where.append("ruleset=?")
            args.append(ruleset_n)
        if region_n:
            where.append("region=?")
            args.append(region_n)
        sql = "SELECT * FROM ratings" + (" WHERE " + " AND ".join(where) if where else "") + " ORDER BY elo DESC, updated_at ASC, steamid ASC"
        with self.lock:
            rows = self.conn.execute(sql, args).fetchall()
            out, seen = [], set()
            for r in rows:
                if r["steamid"] in seen:
                    continue
                seen.add(r["steamid"])
                out.append(
                    {
                        "rank": len(out) + 1,
                        "steamid": r["steamid"],
                        "name": self._last_name(r["steamid"]) or r["steamid"],
                        "mode": r["mode"],
                        "ruleset": r["ruleset"],
                        "region": r["region"],
                        "elo": r["elo"],
                        "peak": r["peak"],
                        "matches": r["matches"],
                        "wins": r["wins"],
                        "losses": r["losses"],
                        "draws": r["draws"],
                        "updated_at": r["updated_at"],
                    }
                )
                if len(out) >= limit:
                    break
        return {
            "ok": True, "leaderboard": out, "entries": out, "count": len(out),
            "mode": mode_n, "ruleset": ruleset_n, "region": region_n, "generated_at": iso(now()),
        }

    # -- servers --------------------------------------------------------------------
    def _server_row(self, server_id: str) -> sqlite3.Row:
        r = self.conn.execute("SELECT * FROM servers WHERE server_id=?", (server_id,)).fetchone()
        if r is None:
            raise ApiError(404, "server_not_found", "unknown server")
        return r

    def auth_server(self, token: str | None) -> sqlite3.Row:
        if not token:
            raise ApiError(401, "missing_server_token", "server bearer token required")
        th = sha256_hex(token)
        with self.lock:
            r = self.conn.execute("SELECT * FROM servers WHERE token_hash=? AND disabled=0", (th,)).fetchone()
        if r is None:
            raise ApiError(401, "invalid_server_token", "unknown or revoked server token")
        return r

    def _check_bootstrap_code(self, code: str, actor: str | None = None, ip: str | None = None) -> None:
        code = str(code or "").strip()
        if not code:
            raise ApiError(401, "bootstrap_code_required", "bootstrap_code is required")
        env_codes = self.cfg.get("bootstrap_codes") or []
        dev_code = self.cfg.get("dev_bootstrap_code") or DEFAULT_DEV_BOOTSTRAP
        ch = sha256_hex(code)
        ts = now()
        if env_codes and code in env_codes:
            row = self.conn.execute("SELECT * FROM bootstrap_codes WHERE code_hash=?", (ch,)).fetchone()
            if row is not None and row["used_at"] is not None and not row["reusable"]:
                raise ApiError(401, "bootstrap_code_used", "bootstrap code was already used")
            if row is None:
                self.conn.execute(
                    "INSERT INTO bootstrap_codes(code_hash, note, reusable, created_at, used_at, used_by) VALUES (?,?,?,?,?,?)",
                    (ch, "env", 0, ts, ts, actor),
                )
            else:
                self.conn.execute("UPDATE bootstrap_codes SET used_at=?, used_by=? WHERE code_hash=?", (ts, actor, ch))
            return
        if self.cfg["dev_mode"] and code == dev_code:
            return  # dev bootstrap code is reusable in dev mode
        row = self.conn.execute("SELECT * FROM bootstrap_codes WHERE code_hash=?", (ch,)).fetchone()
        if row is not None and not row["reusable"] and row["used_at"] is None:
            self.conn.execute("UPDATE bootstrap_codes SET used_at=?, used_by=? WHERE code_hash=?", (ts, actor, ch))
            return
        if row is not None and row["reusable"]:
            self.conn.execute("UPDATE bootstrap_codes SET used_at=?, used_by=? WHERE code_hash=?", (ts, actor, ch))
            return
        if row is not None and row["used_at"] is not None:
            raise ApiError(401, "bootstrap_code_used", "bootstrap code was already used")
        raise ApiError(401, "invalid_bootstrap_code", "bootstrap code is not valid")

    def register_server(self, body: dict, ip: str | None = None) -> dict:
        code = str(body.get("bootstrap_code") or "").strip()
        hostname = str(body.get("hostname") or "").strip()[:128]
        if not hostname:
            raise ApiError(400, "missing_hostname", "hostname is required")
        server_id = "srv_" + uuid.uuid4().hex[:12]
        token = "ivsrv_" + secrets.token_urlsafe(32)
        ts = now()
        region = norm_key(body.get("region"), "global")
        rulesets = _norm_list(body.get("rulesets", body.get("ruleset")))
        modes = _norm_list(body.get("modes"))
        module_hashes = body.get("module_hashes") or {}
        if not isinstance(module_hashes, dict):
            raise ApiError(400, "invalid_module_hashes", "module_hashes must be an object")
        with self.lock:
            self._check_bootstrap_code(code, actor=hostname, ip=ip)
            self.conn.execute(
                """INSERT INTO servers(server_id, token_hash, hostname, name, ip, port, region, rulesets, modes, build_hash,
                       module_hashes, plugin_version, map, players, max_players, load, ranked_enabled, registered_at, last_seen)
                   VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)""",
                (
                    server_id, sha256_hex(token), hostname, str(body.get("name") or hostname)[:128],
                    str(body.get("ip") or ip or "127.0.0.1"), to_int(body.get("port"), 27960), region,
                    json.dumps(rulesets), json.dumps(modes), str(body.get("build_hash") or "unknown"),
                    json.dumps(module_hashes), str(body.get("plugin_version") or "0.0.0"), str(body.get("map") or "unknown"),
                    to_int(body.get("players"), 0), to_int(body.get("max_players"), 16), to_float(body.get("load"), 0.0),
                    1 if to_bool(body.get("ranked_enabled"), True) else 0, ts, ts,
                ),
            )
            self._audit(hostname, "server_register", server_id, {"hostname": hostname, "region": region}, ip)
            self.conn.commit()
            row = self._server_row(server_id)
        return {
            "ok": True,
            "server_id": server_id,
            "server_token": token,
            "report_key": self.report_key_hex(server_id),
            "plugin_verify_key": self.plugin_key_hex(),
            "heartbeat_interval": self.cfg["heartbeat_interval"],
            "stale_after": self.cfg["stale_after"],
            "config": self._public_config(),
            "server": self._server_public(row, ts),
        }

    def _public_config(self) -> dict:
        return {
            "heartbeat_interval": self.cfg["heartbeat_interval"],
            "stale_after": self.cfg["stale_after"],
            "queue_timeout": self.cfg["queue_timeout"],
            "ticket_ttl": self.cfg["ticket_ttl"],
            "attestation": {
                "dev_accept_all": bool(self.cfg["dev_mode"] and not self.build_policy_configured),
                "policy_configured": self.build_policy_configured,
                "required_keys": list(BUILD_KEYS),
                "token_ttl": self.cfg["attest_ttl"],
            },
            "report_signature": "hex(HMAC-SHA256(report_key, raw_body)) in X-Central-Signature",
            "plugins_signature": "hex(HMAC-SHA256(plugin_key, name|version|sha256))",
        }

    def heartbeat(self, token: str | None, body: dict, ip: str | None = None) -> dict:
        row = self.auth_server(token)
        sid = row["server_id"]
        ts = now()
        hb = body if isinstance(body, dict) else {}
        with self.lock:
            fields = {
                "hostname": (str(hb["hostname"])[:128] if hb.get("hostname") else row["hostname"]),
                "name": (str(hb["name"])[:128] if hb.get("name") else row["name"]),
                "ip": (str(hb["ip"]) if hb.get("ip") else row["ip"]),
                "port": (to_int(hb.get("port"), row["port"]) if hb.get("port") is not None else row["port"]),
                "region": (norm_key(hb.get("region"), row["region"]) if hb.get("region") else row["region"]),
                "rulesets": (json.dumps(_norm_list(hb.get("rulesets"))) if hb.get("rulesets") is not None else row["rulesets"]),
                "modes": (json.dumps(_norm_list(hb.get("modes"))) if hb.get("modes") is not None else row["modes"]),
                "build_hash": (str(hb["build_hash"]) if hb.get("build_hash") is not None else row["build_hash"]),
                "module_hashes": (json.dumps(hb.get("module_hashes") or {}) if hb.get("module_hashes") is not None else row["module_hashes"]),
                "plugin_version": (str(hb["plugin_version"]) if hb.get("plugin_version") is not None else row["plugin_version"]),
                "map": (str(hb["map"]) if hb.get("map") is not None else row["map"]),
                "players": (to_int(hb.get("players"), row["players"]) if hb.get("players") is not None else row["players"]),
                "max_players": (to_int(hb.get("max_players"), row["max_players"]) if hb.get("max_players") is not None else row["max_players"]),
                "load": (to_float(hb.get("load"), row["load"]) if hb.get("load") is not None else row["load"]),
                "ranked_enabled": (1 if to_bool(hb.get("ranked_enabled"), True) else 0) if hb.get("ranked_enabled") is not None else row["ranked_enabled"],
            }
            self.conn.execute(
                """UPDATE servers SET hostname=?, name=?, ip=?, port=?, region=?, rulesets=?, modes=?, build_hash=?,
                       module_hashes=?, plugin_version=?, map=?, players=?, max_players=?, load=?, ranked_enabled=?,
                       last_seen=?, last_heartbeat=? WHERE server_id=?""",
                (
                    fields["hostname"], fields["name"], fields["ip"], fields["port"], fields["region"], fields["rulesets"],
                    fields["modes"], fields["build_hash"], fields["module_hashes"], fields["plugin_version"], fields["map"],
                    fields["players"], fields["max_players"], fields["load"], fields["ranked_enabled"], ts,
                    json.dumps({k: v for k, v in hb.items() if k not in ("bootstrap_code", "server_token")}), sid,
                ),
            )
            self.conn.commit()
            pending = self.assignments_for_server(sid, commit=True)
            plugins = self.plugin_manifest()
        return {
            "ok": True,
            "server_id": sid,
            "time": ts,
            "time_iso": iso(ts),
            "heartbeat_interval": self.cfg["heartbeat_interval"],
            "stale_after": self.cfg["stale_after"],
            "config": self._public_config(),
            "plugins": plugins,
            "plugins_key": self.plugin_key_hex(),
            "pending_assignments": pending,
            "assignments": pending,
        }

    def _server_public(self, r: sqlite3.Row, ts: float | None = None, include_stale: bool = False) -> dict:
        ts = now() if ts is None else ts
        last_seen = r["last_seen"]
        stale = (ts - last_seen) > float(self.cfg["stale_after"])
        return {
            "server_id": r["server_id"],
            "name": r["name"] or r["hostname"],
            "hostname": r["hostname"],
            "ip": r["ip"],
            "port": r["port"],
            "address": f"{r['ip']}:{r['port']}",
            "region": r["region"],
            "rulesets": json.loads(r["rulesets"] or "[]"),
            "modes": json.loads(r["modes"] or "[]"),
            "map": r["map"],
            "players": r["players"],
            "max_players": r["max_players"],
            "load": r["load"],
            "ranked_enabled": bool(r["ranked_enabled"]),
            "plugin_version": r["plugin_version"],
            "build_hash": r["build_hash"],
            "last_seen": last_seen,
            "last_seen_iso": iso(last_seen),
            "age_seconds": round(max(0.0, ts - last_seen), 3),
            "stale": stale,
        }

    def directory(self, region: str | None = None, ruleset: str | None = None, mode: str | None = None,
                  ranked: bool | None = None, include_stale: bool = False, limit: int = 100) -> dict:
        ts = now()
        with self.lock:
            rows = self.conn.execute("SELECT * FROM servers WHERE disabled=0 ORDER BY server_id").fetchall()
        out = []
        for r in rows:
            pub = self._server_public(r, ts)
            if pub["stale"] and not include_stale:
                continue
            if region and pub["region"] != norm(region):
                continue
            if ruleset and norm(ruleset) not in pub["rulesets"]:
                continue
            if mode and pub["modes"] and norm(mode) not in pub["modes"]:
                continue
            if ranked is not None and pub["ranked_enabled"] != bool(ranked):
                continue
            out.append(pub)
        out = out[: max(1, min(int(limit or 100), 500))]
        return {
            "ok": True, "servers": out, "count": len(out), "stale_after": self.cfg["stale_after"],
            "generated_at": iso(ts), "generated_at_ts": ts,
        }

    # -- plugins ------------------------------------------------------------------------
    def _plugin_signature(self, name: str, version: str, sha: str) -> str:
        key = bytes.fromhex(self.plugin_key_hex())
        return hmac.new(key, f"{name}|{version}|{sha}".encode("utf-8"), hashlib.sha256).hexdigest()

    def _plugin_public(self, r: sqlite3.Row, base_url: str = "") -> dict:
        url = r["url"]
        if not url and r["content"] is not None:
            url = f"/api/v1/plugins/{r['name']}/{r['version']}/download"
        return {
            "name": r["name"],
            "version": r["version"],
            "sha256": r["sha256"],
            "size": r["size"],
            "url": url,
            "filename": r["filename"],
            "signature": r["signature"],
            "algorithm": r["algorithm"],
            "manifest": json.loads(r["manifest"] or "{}"),
            "revoked": bool(r["revoked"]),
            "revoked_at": r["revoked_at"],
            "revoked_reason": r["revoked_reason"],
            "created_at": r["created_at"],
            "signing_string": f"{r['name']}|{r['version']}|{r['sha256']}",
        }

    def plugin_manifest(self) -> dict:
        with self.lock:
            rows = self.conn.execute("SELECT * FROM plugins ORDER BY name, version").fetchall()
        plugins = [self._plugin_public(r) for r in rows]
        revocations = [
            {"name": p["name"], "version": p["version"], "reason": p["revoked_reason"], "revoked_at": p["revoked_at"]}
            for p in plugins if p["revoked"]
        ]
        return {
            "ok": True,
            "plugins": plugins,
            "revocations": revocations,
            "count": len(plugins),
            "updated_at": iso(now()),
            "signature_algorithm": "HMAC-SHA256",
            "signature_format": "hex(HMAC-SHA256(plugin_key, '{name}|{version}|{sha256}'))",
        }

    def publish_plugin(self, body: dict, actor: str = "admin", ip: str | None = None) -> dict:
        name = str(body.get("name") or "").strip()
        version = str(body.get("version") or "").strip()
        if not PLUGIN_NAME_RE.match(name) or not PLUGIN_NAME_RE.match(version):
            raise ApiError(400, "invalid_plugin_name", "name and version must match [A-Za-z0-9_.-]{1,64}")
        content = None
        if body.get("content_b64") is not None:
            try:
                content = base64.b64decode(body["content_b64"])
            except Exception:
                raise ApiError(400, "invalid_content_b64", "content_b64 is not valid base64")
        sha = str(body.get("sha256") or "").strip().lower()
        if content is not None:
            computed = sha256_hex(content)
            if sha and sha != computed:
                raise ApiError(400, "sha256_mismatch", "provided sha256 does not match content")
            sha = computed
        if not sha:
            raise ApiError(400, "missing_sha256", "provide content_b64 or sha256")
        url = body.get("url")
        if not content and not url:
            raise ApiError(400, "missing_content_or_url", "provide content_b64 or url")
        filename = body.get("filename") or f"{name}-{version}.bin"
        manifest = body.get("manifest") if isinstance(body.get("manifest"), dict) else {}
        ts = now()
        sig = self._plugin_signature(name, version, sha)
        with self.lock:
            existing = self.conn.execute("SELECT 1 FROM plugins WHERE name=? AND version=?", (name, version)).fetchone()
            if existing:
                raise ApiError(409, "plugin_version_exists", "plugin version already published")
            self.conn.execute(
                """INSERT INTO plugins(name, version, sha256, size, content, url, filename, signature, algorithm, manifest, revoked, created_at)
                   VALUES (?,?,?,?,?,?,?,?,?,?,0,?)""",
                (name, version, sha, len(content) if content is not None else to_int(body.get("size"), 0), content, url,
                 filename, sig, "HMAC-SHA256", json.dumps(manifest), ts),
            )
            self._audit(actor, "plugin_publish", f"{name}@{version}", {"sha256": sha, "size": len(content) if content else 0}, ip)
            self.conn.commit()
            row = self.conn.execute("SELECT * FROM plugins WHERE name=? AND version=?", (name, version)).fetchone()
        return {"ok": True, "plugin": self._plugin_public(row), "verify_key": self.plugin_key_hex()}

    def get_plugin(self, name: str, version: str) -> dict:
        with self.lock:
            row = self.conn.execute("SELECT * FROM plugins WHERE name=? AND version=?", (name, version)).fetchone()
        if row is None:
            raise ApiError(404, "plugin_not_found", "unknown plugin version")
        return {"ok": True, "plugin": self._plugin_public(row)}

    def download_plugin(self, name: str, version: str) -> tuple[bytes, str, str]:
        with self.lock:
            row = self.conn.execute("SELECT * FROM plugins WHERE name=? AND version=?", (name, version)).fetchone()
        if row is None:
            raise ApiError(404, "plugin_not_found", "unknown plugin version")
        if row["content"] is None:
            raise ApiError(404, "plugin_no_content", "plugin is published by URL only", url=row["url"])
        return bytes(row["content"]), row["filename"] or f"{name}-{version}.bin", row["sha256"]

    def revoke_plugin(self, body: dict, actor: str = "admin", ip: str | None = None) -> dict:
        name = str(body.get("name") or "").strip()
        version = str(body.get("version") or "").strip()
        reason = str(body.get("reason") or "revoked").strip()[:256]
        ts = now()
        with self.lock:
            row = self.conn.execute("SELECT * FROM plugins WHERE name=? AND version=?", (name, version)).fetchone()
            if row is None:
                raise ApiError(404, "plugin_not_found", "unknown plugin version")
            self.conn.execute("UPDATE plugins SET revoked=1, revoked_at=?, revoked_reason=? WHERE name=? AND version=?",
                              (ts, reason, name, version))
            self._audit(actor, "plugin_revoke", f"{name}@{version}", {"reason": reason}, ip)
            self.conn.commit()
            row = self.conn.execute("SELECT * FROM plugins WHERE name=? AND version=?", (name, version)).fetchone()
        return {"ok": True, "plugin": self._plugin_public(row)}

    # -- attestation ---------------------------------------------------------------------
    def attest_config(self) -> dict:
        return {
            "ok": True,
            "dev_mode": self.cfg["dev_mode"],
            "policy_configured": self.build_policy_configured,
            "dev_accept_all": bool(self.cfg["dev_mode"] and not self.build_policy_configured),
            "allowed_digests": self.allowed_digests,
            "hashes": self.allowed_hashes,
            "required_keys": list(BUILD_KEYS),
            "token_ttl": self.cfg["attest_ttl"],
            "hash_algorithm": "sha256",
            "build_digest_format": "sha256(json.dumps({exe,cgame,ui,paks,manifest}, sort_keys=True, separators=(',',':')))",
        }

    @staticmethod
    def normalize_build(raw: Any) -> tuple[dict, str]:
        if not isinstance(raw, dict):
            raise ApiError(400, "invalid_build", "build must be an object with exe/cgame/ui/paks/manifest hashes")
        hashes: dict[str, str] = {}
        missing = []
        for k in BUILD_KEYS:
            v = raw.get(k)
            if isinstance(v, (list, tuple)):
                v = v[0] if v else ""
            v = str(v or "").strip()
            if not v:
                missing.append(k)
            hashes[k] = v
        if missing:
            raise ApiError(400, "missing_build_hashes", "missing build hashes: " + ",".join(missing), missing=missing)
        canonical = json.dumps({k: hashes[k] for k in BUILD_KEYS}, sort_keys=True, separators=(",", ":"))
        return hashes, sha256_hex(canonical)

    def attest_client(self, body: dict, session: dict | None = None, ip: str | None = None) -> dict:
        steamid = session["steamid"] if session else (str(body.get("steamid")).strip() if body.get("steamid") else None)
        if steamid:
            steamid = validate_steamid(steamid)
        hashes, digest = self.normalize_build(body.get("build"))
        ts = now()
        allowed = False
        reason = ""
        if self.build_policy_configured:
            if digest in self.allowed_digests:
                allowed, reason = True, "digest_allowed"
            elif self.allowed_hashes:
                matched = all(
                    hashes.get(key, "").lower() in [x.lower() for x in vals]
                    for key, vals in self.allowed_hashes.items()
                )
                if matched:
                    allowed, reason = True, "hashes_allowed"
                else:
                    reason = "hashes_not_allowed"
            else:
                reason = "digest_not_allowed"
        elif self.cfg["dev_mode"]:
            allowed, reason = True, "dev_accept_all"
        else:
            reason = "no_build_policy_configured"
        with self.lock:
            self.conn.execute(
                "INSERT INTO attest_events(steamid, build_digest, hashes, allowed, reason, ts, ip) VALUES (?,?,?,?,?,?,?)",
                (steamid, digest, json.dumps(hashes), 1 if allowed else 0, reason, ts, ip),
            )
            self.conn.commit()
        if not allowed:
            raise ApiError(403, "build_not_allowed", "client build is not in the allowed list", build_digest=digest, reason=reason)
        nonce = str(body.get("nonce") or "").strip() or secrets.token_hex(8)
        ttl = int(self.cfg["attest_ttl"])
        jti = uuid.uuid4().hex
        exp = ts + ttl
        with self.lock:
            prev = self.conn.execute("SELECT jti, expires_at FROM attested_nonces WHERE nonce=? AND COALESCE(steamid,'')=? ORDER BY issued_at DESC LIMIT 1",
                                     (nonce, steamid or "")).fetchone()
            if prev is not None and prev["expires_at"] > ts:
                raise ApiError(409, "nonce_replayed", "nonce was already used for an unexpired attestation")
            self.conn.execute("INSERT INTO attested_nonces(jti, steamid, build_digest, nonce, issued_at, expires_at) VALUES (?,?,?,?,?,?)",
                              (jti, steamid, digest, nonce, ts, exp))
            self._audit(steamid, "attest_client", digest, {"reason": reason, "jti": jti}, ip)
            self.conn.commit()
        claims = {
            "typ": "attest", "steamid": steamid, "build_digest": digest, "hashes": hashes,
            "iat": ts, "exp": exp, "nonce": nonce, "jti": jti,
        }
        token = self.sign_token("attest", "iva1", claims)
        return {
            "ok": True, "token": token, "token_type": "IV-Attest", "expires_in": ttl, "expires_at": iso(exp),
            "steamid": steamid, "build_digest": digest, "nonce": nonce, "jti": jti,
            "dev_mode": (reason == "dev_accept_all"), "reason": reason, "algorithm": "HMAC-SHA256",
        }

    def verify_attestation(self, body: dict) -> dict:
        claims = self.verify_attest_token(body.get("token"))
        if body.get("steamid") is not None and claims.get("steamid") != body.get("steamid"):
            raise ApiError(403, "steamid_mismatch", "token is bound to a different steamid")
        if body.get("build_digest") is not None and claims.get("build_digest") != body.get("build_digest"):
            raise ApiError(403, "build_digest_mismatch", "token is bound to a different build digest")
        return {"ok": True, "valid": True, "claims": claims, "expires_at": iso(claims["exp"])}

    # -- matches ---------------------------------------------------------------------
    def match_public(self, match_id: str, bearer: str | None = None) -> dict:
        with self.lock:
            m = self.conn.execute("SELECT * FROM matches WHERE match_id=?", (match_id,)).fetchone()
            if m is None:
                raise ApiError(404, "match_not_found", "unknown match")
            players = self.conn.execute("SELECT * FROM match_players WHERE match_id=? ORDER BY idx", (match_id,)).fetchall()
            asg = self.conn.execute("SELECT * FROM assignments WHERE match_id=? ORDER BY created_at DESC LIMIT 1", (match_id,)).fetchone()
        include_ticket = False
        steamid = None
        if bearer:
            try:
                claims = self.verify_session(bearer)
                steamid = claims["steamid"]
                if any(p["steamid"] == steamid for p in players):
                    include_ticket = True
            except ApiError:
                try:
                    srv = self.auth_server(bearer)
                    if asg is not None and srv["server_id"] == asg["server_id"]:
                        include_ticket = True
                except ApiError:
                    pass
        out = {
            "ok": True,
            "match_id": m["match_id"],
            "guid": m["guid"],
            "game_type": m["game_type"],
            "factory": m["factory"],
            "mode": m["mode"],
            "ruleset": m["ruleset"],
            "map": m["map"],
            "ranked": bool(m["ranked"]),
            "region": m["region"],
            "server_id": m["server_id"],
            "state": m["state"],
            "source": m["source"],
            "created_at": m["created_at"],
            "updated_at": m["updated_at"],
            "ended_at": m["ended_at"],
            "rating_applied": bool(m["rating_applied"]),
            "winners": json.loads(m["winners"]) if m["winners"] else [],
            "team_scores": json.loads(m["team_scores"]) if m["team_scores"] else None,
            "players": [
                {
                    "steamid": p["steamid"], "name": p["name"], "team": p["team"], "kills": p["kills"],
                    "deaths": p["deaths"], "assists": p["assists"], "score": p["score"], "win": p["win"],
                    "rank": p["rank"], "rating_before": p["rating_before"], "rating_after": p["rating_after"],
                    "delta": p["delta"],
                }
                for p in players
            ],
        }
        if asg is not None:
            payload = json.loads(asg["payload"])
            assignment = {
                "assignment_id": asg["id"], "match_id": asg["match_id"], "server_id": asg["server_id"],
                "state": asg["state"], "mission": payload.get("mode"), "mode": payload.get("mode"),
                "ruleset": payload.get("ruleset"), "map": payload.get("map"), "ranked": payload.get("ranked"),
                "teams": payload.get("teams"), "created_at": asg["created_at"], "expires_at": asg["expires_at"],
                "acked_at": asg["acked_at"], "detail": json.loads(asg["detail"]) if asg["detail"] else None,
            }
            if include_ticket:
                assignment["ticket"] = asg["ticket"]
            out["assignment"] = assignment
        out["players_rated"] = [
            {"steamid": p["steamid"], "before": p["rating_before"], "after": p["rating_after"], "delta": p["delta"]}
            for p in players if p["rating_before"] is not None
        ]
        return out

    def report_key_for(self, server_id: str) -> str:
        return self.report_key_hex(server_id)

    def _empty_rating_updates(self, match_id: str) -> list[dict]:
        rows = self.conn.execute(
            "SELECT * FROM match_players WHERE match_id=? AND rating_before IS NOT NULL ORDER BY idx", (match_id,)
        ).fetchall()
        return [
            {"steamid": r["steamid"], "before": r["rating_before"], "after": r["rating_after"], "delta": r["delta"]}
            for r in rows
        ]

    def report_match(self, server: sqlite3.Row, body: dict, ip: str | None = None) -> tuple[int, dict]:
        server_id = server["server_id"]
        if not isinstance(body, dict):
            raise ApiError(400, "invalid_report", "report body must be a JSON object")
        rep = body.get("match") if isinstance(body.get("match"), dict) else body
        players_raw = _pick(rep, "PLAYERS", "players")
        if players_raw is None:
            players_raw = _pick(body, "PLAYERS", "players")
        guid = str(_pick(rep, "MATCH_GUID", "match_guid", "MATCHGUID", "guid") or _pick(body, "MATCH_GUID", "match_guid", "guid") or "").strip()
        if not guid:
            raise ApiError(400, "missing_match_guid", "MATCH_GUID is required for idempotent reporting")
        game_type = norm_key(_pick(rep, "GAME_TYPE", "game_type", "gametype", "MODE", "mode"), "unknown")
        factory = str(_pick(rep, "FACTORY", "factory", "MOD", "mod") or "base")
        ruleset = norm_key(_pick(rep, "RULESET", "ruleset"), "default")
        map_name = str(_pick(rep, "MAP", "map") or server["map"] or "unknown")
        ranked = to_bool(_pick(rep, "RANKED", "ranked"), False)
        region = norm_key(_pick(rep, "REGION", "region") or server["region"], "global")
        team_scores_raw = _pick(rep, "TEAM_SCORES", "team_scores")
        team_scores = team_scores_raw if isinstance(team_scores_raw, dict) else None
        ts = now()

        with self.lock:
            existing = self.conn.execute("SELECT * FROM matches WHERE guid=?", (guid,)).fetchone()
            if existing is not None:
                if existing["source"] == "matchmaking" and not existing["raw_report"] and not existing["rating_applied"]:
                    match_id = existing["match_id"]  # completing a queue-created match in place
                    update_existing = True
                else:
                    self._audit("server:" + server_id, "match_report_duplicate", existing["match_id"], {"guid": guid}, ip)
                    self.conn.commit()
                    return 200, {
                        "ok": True, "duplicate": True, "match_id": existing["match_id"], "guid": guid,
                        "state": existing["state"], "ranked": bool(existing["ranked"]),
                        "rating_updates": self._empty_rating_updates(existing["match_id"]),
                        "winners": json.loads(existing["winners"]) if existing["winners"] else [],
                    }
            else:
                match_id = "m_" + uuid.uuid4().hex[:12]
                update_existing = False

            # --- normalize players ---
            if isinstance(players_raw, dict):
                tmp = []
                for k, v in players_raw.items():
                    if isinstance(v, dict):
                        item = dict(v)
                        item.setdefault("steamid", k)
                        tmp.append(item)
                players_raw = tmp
            if not isinstance(players_raw, list):
                players_raw = []
            players: list[dict] = []
            for p in players_raw:
                if not isinstance(p, dict):
                    continue
                sid = str(_pick(p, "steamid", "STEAMID", "steam_id", "STEAM_ID", "player_id", "PLAYER_ID") or "").strip()
                if sid.upper().startswith("BOT") or sid.lower() in ("none", "null", "-1"):
                    sid = ""
                if sid and (len(sid) > 64 or any(c not in VALID_STEAMID_CHARS for c in sid)):
                    sid = ""
                name = str(_pick(p, "name", "NAME", "player_name", "nick", "PLAYER_NAME") or sid or f"player_{len(players)+1}")[:64]
                team_raw = _pick(p, "team", "TEAM", "side", "SIDE")
                team = None if team_raw is None else str(team_raw).strip()
                kills = to_int(_pick(p, "kills", "KILLS", "kills_total"), 0) or 0
                deaths = to_int(_pick(p, "deaths", "DEATHS", "deaths_total"), 0) or 0
                assists = to_int(_pick(p, "assists", "ASSISTS", "assists_total"), 0) or 0
                score = to_int(_pick(p, "score", "SCORE", "frags", "FRAGS", "points"), kills)
                win_raw = _pick(p, "win", "WIN", "winner", "WINNER")
                win = None if win_raw is None else to_bool(win_raw)
                rank = to_int(_pick(p, "rank", "RANK", "placement", "PLACEMENT", "position"), None)
                players.append({
                    "idx": len(players), "steamid": sid, "name": name, "team": team,
                    "kills": kills, "deaths": deaths, "assists": assists, "score": int(score if score is not None else 0),
                    "win": win, "rank": rank,
                })

            outcomes = self._compute_outcomes(rep, players, team_scores)
            winners = [p["steamid"] or p["name"] for i, p in enumerate(players) if outcomes[i] == 1.0]

            # --- ratings (pre-match values) ---
            K = float(self.cfg["elo_k"])
            real = [i for i, p in enumerate(players) if p["steamid"]]
            before: dict[int, float] = {}
            for i in real:
                r = self.conn.execute(
                    "SELECT elo FROM ratings WHERE steamid=? AND mode=? AND ruleset=? AND region=?",
                    (players[i]["steamid"], game_type, ruleset, region),
                ).fetchone()
                before[i] = float(r["elo"]) if r else 1000.0
            after: dict[int, float] = {}
            deltas: dict[int, float] = {}
            for i in real:
                terms = []
                for j in real:
                    if i == j:
                        continue
                    oi, oj = outcomes[i], outcomes[j]
                    if oi == oj and oi != 0.5:
                        continue  # teammates / same outcome: no Elo exchange
                    si = 0.5 if (oi == oj == 0.5) else (1.0 if oi > oj else 0.0)
                    ea = 1.0 / (1.0 + 10.0 ** ((before[j] - before[i]) / 400.0))
                    terms.append(si - ea)
                delta = (K * sum(terms) / len(terms)) if terms else 0.0
                deltas[i] = delta
                after[i] = round(before[i] + delta, 1)

            if update_existing:
                self.conn.execute("DELETE FROM match_players WHERE match_id=?", (match_id,))
                self.conn.execute(
                    """UPDATE matches SET game_type=?, factory=?, ruleset=?, mode=?, map=?, ranked=?, region=?, state='completed',
                           ended_at=?, raw_report=?, team_scores=?, winners=?, rating_applied=?, updated_at=? WHERE match_id=?""",
                    (game_type, factory, ruleset, game_type, map_name, 1 if ranked else 0, region or server["region"], ts,
                     json.dumps(body), json.dumps(team_scores) if team_scores is not None else None,
                     json.dumps(winners), 1 if ranked else 0, ts, match_id),
                )
            else:
                self.conn.execute(
                    """INSERT INTO matches(match_id, guid, game_type, factory, ruleset, mode, map, ranked, region, server_id,
                           state, source, created_at, updated_at, ended_at, raw_report, team_scores, winners, rating_applied)
                       VALUES (?,?,?,?,?,?,?,?,?,?,'completed','report',?,?,?,?,?,?,?)""",
                    (match_id, guid, game_type, factory, ruleset, game_type, map_name, 1 if ranked else 0, region,
                     server_id, ts, ts, ts, json.dumps(body), json.dumps(team_scores) if team_scores is not None else None,
                     json.dumps(winners), 1 if ranked else 0),
                )

            # --- persist players, stats, ratings ---
            rating_updates: list[dict] = []
            for i, p in enumerate(players):
                sid = p["steamid"]
                win_val = outcomes[i] if i < len(outcomes) else None
                rb = ra = dl = None
                self.conn.execute(
                    """INSERT INTO match_players(match_id, idx, steamid, name, team, kills, deaths, assists, score, win, rank,
                           rating_before, rating_after, delta) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)""",
                    (match_id, i, sid or None, p["name"], p["team"], p["kills"], p["deaths"], p["assists"], p["score"],
                     win_val, p["rank"], None, None, None),
                )
                if not sid:
                    continue
                self._touch_player(sid, name=p["name"], source="match")
                win_int = 1 if win_val == 1.0 else 0
                loss_int = 1 if win_val == 0.0 else 0
                draw_int = 1 if win_val == 0.5 else 0
                self._bump_stats(sid, game_type, ruleset, p["kills"], p["deaths"], p["assists"], p["score"], win_int, loss_int, draw_int, ts)
                if ranked:
                    rb, ra, dl = before[i], after[i], round(deltas[i], 2)
                    self.conn.execute(
                        "UPDATE match_players SET rating_before=?, rating_after=?, delta=? WHERE match_id=? AND idx=?",
                        (rb, ra, dl, match_id, i),
                    )
                    self._upsert_rating(sid, game_type, ruleset, region, ra, win_int, loss_int, draw_int, ts)
                    rating_updates.append({"steamid": sid, "mode": game_type, "ruleset": ruleset, "region": region,
                                           "before": rb, "after": ra, "delta": dl})
            self._audit("server:" + server_id, "match_report", match_id,
                        {"guid": guid, "ranked": ranked, "players": len(players), "new": not update_existing}, ip)
            self.conn.commit()
        return (200 if update_existing else 201), {
            "ok": True, "duplicate": False, "completed_existing": update_existing, "match_id": match_id, "guid": guid,
            "state": "completed", "ranked": ranked, "mode": game_type, "ruleset": ruleset, "region": region,
            "rating_updates": rating_updates, "winners": winners,
        }

    def _bump_stats(self, steamid: str, mode: str, ruleset: str, kills: int, deaths: int, assists: int, score: int,
                    win: int, loss: int, draw: int, ts: float) -> None:
        row = self.conn.execute("SELECT 1 FROM player_stats WHERE steamid=? AND mode=? AND ruleset=?", (steamid, mode, ruleset)).fetchone()
        if row:
            self.conn.execute(
                """UPDATE player_stats SET matches=matches+1, wins=wins+?, losses=losses+?, draws=draws+?, kills=kills+?,
                       deaths=deaths+?, assists=assists+?, score=score+?, updated_at=? WHERE steamid=? AND mode=? AND ruleset=?""",
                (win, loss, draw, kills, deaths, assists, score, ts, steamid, mode, ruleset),
            )
        else:
            self.conn.execute(
                """INSERT INTO player_stats(steamid, mode, ruleset, matches, wins, losses, draws, kills, deaths, assists, score, updated_at)
                   VALUES (?,?,?,1,?,?,?,?,?,?,?,?)""",
                (steamid, mode, ruleset, win, loss, draw, kills, deaths, assists, score, ts),
            )

    def _upsert_rating(self, steamid: str, mode: str, ruleset: str, region: str, elo: float,
                       win: int, loss: int, draw: int, ts: float) -> None:
        row = self.conn.execute(
            "SELECT * FROM ratings WHERE steamid=? AND mode=? AND ruleset=? AND region=?", (steamid, mode, ruleset, region)
        ).fetchone()
        if row:
            self.conn.execute(
                """UPDATE ratings SET elo=?, peak=MAX(peak, ?), matches=matches+1, wins=wins+?, losses=losses+?,
                       draws=draws+?, updated_at=? WHERE steamid=? AND mode=? AND ruleset=? AND region=?""",
                (elo, elo, win, loss, draw, ts, steamid, mode, ruleset, region),
            )
        else:
            self.conn.execute(
                """INSERT INTO ratings(steamid, mode, ruleset, region, elo, peak, matches, wins, losses, draws, updated_at)
                   VALUES (?,?,?,?,?,?,1,?,?,?,?)""",
                (steamid, mode, ruleset, region, elo, elo, win, loss, draw, ts),
            )

    def _compute_outcomes(self, rep: dict, players: list[dict], team_scores: dict | None) -> list[float]:
        n = len(players)
        if n == 0:
            return []
        # 1) explicit per-player win flags
        if all(p["win"] is not None for p in players):
            return [1.0 if p["win"] else 0.0 for p in players]
        # 2) team scores
        if isinstance(team_scores, dict) and team_scores:
            numeric = {}
            for k, v in team_scores.items():
                fv = to_float(v, None)  # type: ignore[arg-type]
                if fv is not None:
                    numeric[str(k).strip()] = fv
            if numeric:
                best = max(numeric.values())
                best_teams = {k for k, v in numeric.items() if v == best}
                if len(numeric) > 1:
                    res = []
                    for p in players:
                        t = str(p["team"]).strip() if p["team"] is not None else ""
                        if t in best_teams and len(best_teams) == 1:
                            res.append(1.0)
                        elif t in numeric and t not in best_teams:
                            res.append(0.0)
                        elif len(best_teams) > 1 and t in best_teams:
                            res.append(0.5)
                        else:
                            res.append(None)  # type: ignore[arg-type]
                    if all(x is not None for x in res):
                        return res  # type: ignore[return-value]
        # 3) winner team name
        winner = _pick(rep, "WINNER", "winner", "TEAM_WINNER", "winning_team")
        if isinstance(winner, str) and any(p["team"] is not None for p in players):
            wt = winner.strip().lower()
            if any(str(p["team"]).strip().lower() == wt for p in players):
                return [1.0 if p["team"] is not None and str(p["team"]).strip().lower() == wt else 0.0 for p in players]
        # 4) placement / rank
        ranks = [p["rank"] for p in players]
        if any(r is not None for r in ranks):
            best_rank = min(r for r in ranks if r is not None)
            top = [i for i, r in enumerate(ranks) if r == best_rank]
            return [(0.5 if len(top) > 1 else 1.0) if i in top else 0.0 for i in range(n)]
        # 5) score / kills fallback (FFA style)
        metric = "score" if any(p["score"] != 0 for p in players) else "kills"
        vals = [p[metric] for p in players]
        best = max(vals)
        top = [i for i, v in enumerate(vals) if v == best]
        if len(top) == n:
            return [0.5] * n
        return [(0.5 if len(top) > 1 else 1.0) if i in top else 0.0 for i in range(n)]

    # -- matchmaking queue -----------------------------------------------------------
    def _current_rating(self, steamid: str, mode: str, ruleset: str) -> float:
        r = self.conn.execute(
            "SELECT elo FROM ratings WHERE steamid=? AND mode=? AND ruleset=? ORDER BY updated_at DESC LIMIT 1",
            (steamid, mode, ruleset),
        ).fetchone()
        return float(r["elo"]) if r else 1000.0

    def _entry_public(self, r: sqlite3.Row) -> dict:
        return {
            "queue_id": r["id"], "leader_steamid": r["leader_steamid"], "mode": r["mode"], "ruleset": r["ruleset"],
            "ranked": bool(r["ranked"]), "party": json.loads(r["party"]), "regions": json.loads(r["regions"]),
            "ping_samples": json.loads(r["ping_samples"]), "rating": r["rating"], "joined_at": r["joined_at"],
            "joined_at_iso": iso(r["joined_at"]), "expires_at": r["expires_at"], "expires_at_iso": iso(r["expires_at"]),
            "state": r["state"], "match_id": r["match_id"], "updated_at": r["updated_at"],
        }

    def queue_join(self, session: dict, body: dict, ip: str | None = None) -> dict:
        steamid = session["steamid"]
        mode = norm_key(body.get("mode"), "")
        if not mode:
            raise ApiError(400, "missing_mode", "mode is required")
        ruleset = norm_key(body.get("ruleset"), "default")
        ranked = to_bool(body.get("ranked"), True)
        party_raw = body.get("party") or [steamid]
        if not isinstance(party_raw, list):
            raise ApiError(400, "invalid_party", "party must be a list of steamids")
        party: list[str] = []
        for x in party_raw:
            sid = validate_steamid(x)
            if sid not in party:
                party.append(sid)
        if steamid not in party:
            party.insert(0, steamid)
        if len(party) > 16:
            raise ApiError(400, "party_too_large", "party is limited to 16 players")
        regions = _norm_list(body.get("regions"))
        ps_raw = body.get("ping_samples") or {}
        if not isinstance(ps_raw, dict):
            raise ApiError(400, "invalid_ping_samples", "ping_samples must be an object {server_id: rtt_ms}")
        ping_samples: dict[str, float] = {}
        for k, v in ps_raw.items():
            fv = to_float(v, None)  # type: ignore[arg-type]
            if fv is None or fv < 0 or fv > 60000:
                raise ApiError(400, "invalid_ping_samples", f"ping for {k} must be 0..60000")
            ping_samples[str(k)] = round(fv, 1)
        ts = now()
        rating = sum(self._current_rating(m, mode, ruleset) for m in party) / len(party)
        entry_id = "q_" + uuid.uuid4().hex[:12]
        with self.lock:
            self.conn.execute(
                "UPDATE queue_entries SET state='cancelled', updated_at=? WHERE leader_steamid=? AND state='waiting'",
                (ts, steamid),
            )
            self.conn.execute(
                """INSERT INTO queue_entries(id, leader_steamid, mode, ruleset, ranked, party, regions, ping_samples, rating,
                       joined_at, expires_at, state, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,'waiting',?)""",
                (entry_id, steamid, mode, ruleset, 1 if ranked else 0, json.dumps(party), json.dumps(regions),
                 json.dumps(ping_samples), round(rating, 2), ts, ts + float(self.cfg["queue_timeout"]), ts),
            )
            self._audit(steamid, "queue_join", entry_id, {"mode": mode, "ruleset": ruleset, "party": party}, ip)
            self.conn.commit()
        self.process_queue()
        status = self.queue_status({"steamid": steamid, "typ": "session"})
        if status.get("queue_id") != entry_id and status.get("state") != "idle":
            # status may reflect a newer entry; return this entry at minimum
            with self.lock:
                r = self.conn.execute("SELECT * FROM queue_entries WHERE id=?", (entry_id,)).fetchone()
            if r is not None and status.get("queue_id") != entry_id:
                status["queue_id"] = entry_id
                status["entry"] = self._entry_public(r)
                status["state"] = r["state"]
        status["ok"] = True
        status["queue_id"] = entry_id
        return status

    def queue_leave(self, session: dict, body: dict, ip: str | None = None) -> dict:
        steamid = session["steamid"]
        queue_id = body.get("queue_id")
        ts = now()
        with self.lock:
            if queue_id:
                row = self.conn.execute("SELECT * FROM queue_entries WHERE id=? AND leader_steamid=?", (str(queue_id), steamid)).fetchone()
                if row is None:
                    raise ApiError(404, "queue_entry_not_found", "unknown queue entry")
                cur = self.conn.execute("UPDATE queue_entries SET state='left', updated_at=? WHERE id=? AND state='waiting'", (ts, row["id"]))
                left = cur.rowcount
                state = row["state"] if left == 0 else "left"
            else:
                cur = self.conn.execute("UPDATE queue_entries SET state='left', updated_at=? WHERE leader_steamid=? AND state='waiting'", (ts, steamid))
                left = cur.rowcount
                row = self.conn.execute("SELECT * FROM queue_entries WHERE leader_steamid=? ORDER BY joined_at DESC LIMIT 1", (steamid,)).fetchone()
                state = row["state"] if row else "idle"
            self._audit(steamid, "queue_leave", str(queue_id) if queue_id else None, {"left": left}, ip)
            self.conn.commit()
        return {"ok": True, "left": left, "state": state, "queue_id": queue_id}

    def queue_status(self, session: dict) -> dict:
        steamid = session["steamid"]
        self.process_queue()
        with self.lock:
            r = self.conn.execute(
                "SELECT * FROM queue_entries WHERE leader_steamid=? ORDER BY joined_at DESC, id DESC LIMIT 1", (steamid,)
            ).fetchone()
            if r is None:
                return {"ok": True, "state": "idle", "queue_id": None, "entry": None, "steamid": steamid}
            entry = self._entry_public(r)
            position = None
            queue_size = 0
            if r["state"] == "waiting":
                waiting = self.conn.execute(
                    "SELECT id FROM queue_entries WHERE state='waiting' AND mode=? AND ruleset=? ORDER BY joined_at, id",
                    (r["mode"], r["ruleset"]),
                ).fetchall()
                ids = [x["id"] for x in waiting]
                queue_size = len(ids)
                position = ids.index(r["id"]) + 1 if r["id"] in ids else None
            m = asg_row = None
            if r["match_id"]:
                m = self.conn.execute("SELECT * FROM matches WHERE match_id=?", (r["match_id"],)).fetchone()
                asg_row = self.conn.execute(
                    "SELECT * FROM assignments WHERE match_id=? ORDER BY created_at DESC LIMIT 1", (r["match_id"],)
                ).fetchone()
        out: dict[str, Any] = {
            "ok": True, "state": r["state"], "queue_id": r["id"], "entry": entry, "steamid": steamid,
            "position": position, "queue_size": queue_size,
            "wait_seconds": round(max(0.0, now() - r["joined_at"]), 2),
            "timeout_seconds": self.cfg["queue_timeout"], "match_id": r["match_id"],
        }
        if m is not None:
            public_match = self._match_summary(m, asg_row)
            out["match"] = public_match
            out["assignment"] = public_match.get("assignment")
        return out

    def _match_summary(self, m: sqlite3.Row, asg_row: sqlite3.Row | None) -> dict:
        out = {
            "match_id": m["match_id"], "guid": m["guid"], "state": m["state"], "mode": m["mode"],
            "ruleset": m["ruleset"], "map": m["map"], "ranked": bool(m["ranked"]), "region": m["region"],
            "server_id": m["server_id"], "source": m["source"], "created_at": m["created_at"],
        }
        if asg_row is not None:
            payload = json.loads(asg_row["payload"])
            summary = {
                "assignment_id": asg_row["id"], "match_id": asg_row["match_id"], "match_guid": payload.get("match_guid", m["guid"]),
                "server_id": asg_row["server_id"], "state": asg_row["state"], "mode": payload.get("mode"),
                "ruleset": payload.get("ruleset"), "map": payload.get("map"), "ranked": payload.get("ranked"),
                "region": payload.get("region"), "teams": payload.get("teams"), "parties": payload.get("parties"),
                "players": payload.get("players"), "ticket": asg_row["ticket"], "created_at": asg_row["created_at"],
                "expires_at": asg_row["expires_at"], "acked_at": asg_row["acked_at"],
            }
            out["assignment"] = summary
        return out

    # -- assignment helpers ----------------------------------------------------------
    def _assignment_payload(self, asg: sqlite3.Row) -> dict:
        payload = json.loads(asg["payload"])
        payload["assignment_id"] = asg["id"]
        payload["match_id"] = asg["match_id"]
        payload["match_guid"] = payload.get("match_guid")
        payload["server_id"] = asg["server_id"]
        payload["state"] = asg["state"]
        payload["ticket"] = asg["ticket"]
        payload["created_at"] = asg["created_at"]
        payload["expires_at"] = asg["expires_at"]
        payload["acked_at"] = asg["acked_at"]
        return payload

    def assignments_for_server(self, server_id: str, commit: bool = True) -> list[dict]:
        ts = now()
        with self.lock:
            rows = self.conn.execute(
                "SELECT * FROM assignments WHERE server_id=? AND state='pending' ORDER BY created_at, id", (server_id,)
            ).fetchall()
            out = []
            for a in rows:
                if a["expires_at"] <= ts:
                    self.conn.execute("UPDATE assignments SET state='expired' WHERE id=?", (a["id"],))
                    self.conn.execute(
                        "UPDATE matches SET state='expired', updated_at=? WHERE match_id=? AND state IN ('assigned','ready')",
                        (ts, a["match_id"]),
                    )
                    continue
                out.append(self._assignment_payload(a))
            if commit:
                self.conn.commit()
        return out

    def ack_assignment(self, server_row: sqlite3.Row, assignment_id: str, body: dict, ip: str | None = None) -> dict:
        server_id = server_row["server_id"]
        ts = now()
        with self.lock:
            a = self.conn.execute("SELECT * FROM assignments WHERE id=? AND server_id=?", (assignment_id, server_id)).fetchone()
            if a is None:
                raise ApiError(404, "assignment_not_found", "unknown assignment for this server")
            if a["state"] == "acked":
                return {"ok": True, "duplicate": True, "assignment_id": a["id"], "match_id": a["match_id"],
                        "state": "acked", "acked_at": a["acked_at"]}
            if a["state"] != "pending":
                raise ApiError(409, "assignment_not_pending", f"assignment is {a['state']}")
            if a["expires_at"] <= ts:
                self.conn.execute("UPDATE assignments SET state='expired' WHERE id=?", (a["id"],))
                self.conn.execute("UPDATE matches SET state='expired', updated_at=? WHERE match_id=?", (ts, a["match_id"]))
                self.conn.commit()
                raise ApiError(409, "assignment_expired", "assignment ticket expired")
            ok = to_bool(body.get("ok", True), True)
            if not ok or norm(body.get("status")) in ("reject", "rejected", "failed", "declined"):
                self.conn.execute("UPDATE assignments SET state='rejected', detail=?, acked_at=? WHERE id=?",
                                  (json.dumps(body), ts, a["id"]))
                self.conn.execute("UPDATE matches SET state='cancelled', updated_at=? WHERE match_id=?", (ts, a["match_id"]))
                self.conn.execute("UPDATE queue_entries SET state='timeout', updated_at=? WHERE match_id=?", (ts, a["match_id"]))
                self._audit("server:" + server_id, "assignment_rejected", a["id"], {"match_id": a["match_id"]}, ip)
                self.conn.commit()
                return {"ok": True, "assignment_id": a["id"], "match_id": a["match_id"], "state": "rejected",
                        "match_state": "cancelled"}
            requested = norm(body.get("state", body.get("status")))
            match_state = "live" if requested in ("live", "started", "running") else "ready"
            self.conn.execute("UPDATE assignments SET state='acked', acked_at=?, detail=? WHERE id=?",
                              (ts, json.dumps(body), a["id"]))
            self.conn.execute("UPDATE matches SET state=?, updated_at=? WHERE match_id=?", (match_state, ts, a["match_id"]))
            self._audit("server:" + server_id, "assignment_ack", a["id"], {"match_id": a["match_id"], "state": match_state}, ip)
            self.conn.commit()
        return {"ok": True, "assignment_id": assignment_id, "match_id": a["match_id"], "state": "acked",
                "match_state": match_state, "acked_at": ts, "acked_at_iso": iso(ts)}

    # -- matchmaking core --------------------------------------------------------------
    def expire_queue(self) -> int:
        ts = now()
        with self.lock:
            cur = self.conn.execute("UPDATE queue_entries SET state='timeout', updated_at=? WHERE state='waiting' AND expires_at<=?", (ts, ts))
            self.conn.commit()
            return cur.rowcount

    @staticmethod
    def _partition_parties(parties: list[dict], team_size: int) -> list[list[int]] | None:
        """Split party indices into two teams of exactly team_size, party 0 in team A."""
        n = len(parties)
        # chosen parties excluding anchor; subset-sum to team_size - size(anchor)
        anchor_size = len(parties[0]["party"])
        target = team_size - anchor_size
        if target < 0:
            return None
        if target == 0:
            team_a = [0]
            team_b = list(range(1, n))
            return [team_a, team_b]
        best: list[int] | None = None

        def dfs(start: int, acc: int, chosen: list[int]) -> bool:
            nonlocal best
            if acc == target:
                best = list(chosen)
                return True
            if acc > target:
                return False
            for i in range(start, n):
                size = len(parties[i]["party"])
                if acc + size > target:
                    continue
                chosen.append(i)
                if dfs(i + 1, acc + size, chosen):
                    return True
                chosen.pop()
            return False

        if not dfs(1, 0, []):
            return None
        assert best is not None
        team_a = [0] + best
        chosen_set = set(team_a)
        team_b = [i for i in range(n) if i not in chosen_set]
        return [team_a, team_b]

    def _find_combination(self, anchor: sqlite3.Row, candidates: list[sqlite3.Row], need: int,
                          team_size: int) -> tuple[list[sqlite3.Row], list[list[int]]] | None:
        anchor_size = len(json.loads(anchor["party"]))
        if anchor_size > need:
            return None
        sizes = [len(json.loads(c["party"])) for c in candidates]
        result: list[tuple[list[sqlite3.Row], list[list[int]]]] = []

        def dfs(start: int, chosen: list[sqlite3.Row], total: int) -> bool:
            if total == need:
                parties = [{"party": json.loads(anchor["party"])}] + [{"party": json.loads(c["party"])} for c in chosen]
                part = self._partition_parties(parties, team_size)
                if part is not None:
                    result.append((list(chosen), part))
                    return True
                return False
            for i in range(start, len(candidates)):
                if total + sizes[i] > need:
                    continue
                chosen.append(candidates[i])
                if dfs(i + 1, chosen, total + sizes[i]):
                    return True
                chosen.pop()
            return False

        if not dfs(0, [], anchor_size):
            return None
        chosen, part = result[0]
        return [anchor] + chosen, part

    def _select_server(self, mode: str, ruleset: str, ranked: bool, steamids: list[str],
                       player_info: dict[str, dict]) -> sqlite3.Row | None:
        ts = now()
        rows = self.conn.execute("SELECT * FROM servers WHERE disabled=0").fetchall()
        best: tuple | None = None
        best_row: sqlite3.Row | None = None
        fallback_ping = float(self.cfg["unknown_ping"])
        region_pen = float(self.cfg["region_penalty"])
        spread_weight = float(self.cfg["spread_weight"])
        for s in rows:
            if ts - s["last_seen"] > float(self.cfg["stale_after"]):
                continue
            if ruleset not in json.loads(s["rulesets"] or "[]"):
                continue
            s_modes = json.loads(s["modes"] or "[]")
            if s_modes and mode not in s_modes:
                continue
            if ranked and not s["ranked_enabled"]:
                continue
            rtts: list[float] = []
            for sid in steamids:
                info = player_info.get(sid, {})
                samples = info.get("ping_samples") or {}
                val = samples.get(s["server_id"])
                if isinstance(val, (int, float)) and val >= 0:
                    rtts.append(float(val))
                else:
                    base = fallback_ping + max(0, len(rtts)) * 7.5  # deterministic fill for unknown players
                    regions = info.get("regions") or []
                    if regions and s["region"] not in regions:
                        base += region_pen
                    rtts.append(base)
            max_ping = max(rtts) if rtts else fallback_ping
            spread = (max(rtts) - min(rtts)) if rtts else 0.0
            score = max_ping + spread_weight * spread
            key = (round(score, 3), round(max_ping, 3), s["server_id"])
            if best is None or key < best:
                best = key
                best_row = s
        return best_row

    def process_queue(self) -> list[str]:
        with self.lock:
            ts = now()
            self.conn.execute("UPDATE queue_entries SET state='timeout', updated_at=? WHERE state='waiting' AND expires_at<=?", (ts, ts))
            entries = self.conn.execute("SELECT * FROM queue_entries WHERE state='waiting' ORDER BY joined_at, id").fetchall()
            used: set[str] = set()
            created: list[str] = []
            default_team = int(self.cfg["default_team_size"])
            base_window = float(self.cfg["rating_window"])
            expand_after = float(self.cfg["queue_expand_after"])
            for idx, anchor in enumerate(entries):
                if anchor["id"] in used:
                    continue
                mode, ruleset, ranked = anchor["mode"], anchor["ruleset"], bool(anchor["ranked"])
                team_size = int(self.mode_team_sizes.get(mode, default_team))
                need = team_size * 2
                wait_s = ts - anchor["joined_at"]
                window = base_window
                if wait_s > expand_after * 2:
                    window = float("inf")
                elif wait_s > expand_after:
                    window = base_window * 2
                anchor_party = json.loads(anchor["party"])
                if len(anchor_party) > need:
                    continue
                candidates = []
                for other in entries[idx + 1:]:
                    if other["id"] in used:
                        continue
                    if other["mode"] != mode or other["ruleset"] != ruleset or bool(other["ranked"]) != ranked:
                        continue
                    if other["expires_at"] <= ts:
                        continue
                    if abs(float(other["rating"]) - float(anchor["rating"])) > window:
                        continue
                    candidates.append(other)
                    if len(candidates) >= 24:
                        break
                combo = self._find_combination(anchor, candidates, need, team_size)
                if combo is None:
                    continue
                chosen, partition = combo
                # merge per-player ping/region info from each party leader
                player_info: dict[str, dict] = {}
                all_steamids: list[str] = []
                for e in chosen:
                    party = json.loads(e["party"])
                    for sid in party:
                        all_steamids.append(sid)
                        player_info[sid] = {
                            "ping_samples": json.loads(e["ping_samples"] or "{}"),
                            "regions": json.loads(e["regions"] or "[]"),
                        }
                server = self._select_server(mode, ruleset, ranked, all_steamids, player_info)
                if server is None:
                    continue
                match_id = "m_" + uuid.uuid4().hex[:12]
                guid = "queue-" + uuid.uuid4().hex[:16]
                assignment_id = "asg_" + uuid.uuid4().hex[:12]
                map_name = server["map"] or self.cfg["default_map"]
                teams: list[list[str]] = []
                parties_payload = []
                for team in partition:
                    team_ids: list[str] = []
                    for pidx in team:
                        e = chosen[pidx]
                        party = json.loads(e["party"])
                        team_ids.extend(party)
                        parties_payload.append({
                            "queue_id": e["id"], "leader_steamid": e["leader_steamid"], "party": party,
                            "rating": e["rating"], "team": len(teams),
                        })
                    teams.append(team_ids)
                exp = ts + float(self.cfg["ticket_ttl"])
                ticket_claims = {
                    "typ": "match-join", "match_id": match_id, "match_guid": guid, "server_id": server["server_id"],
                    "mode": mode, "ruleset": ruleset, "map": map_name, "teams": teams, "steamids": all_steamids,
                    "iat": ts, "exp": exp, "jti": assignment_id,
                }
                ticket = self.sign_token("match-join", "ivj1", ticket_claims)
                players_payload = [
                    {"steamid": sid, "name": self._last_name(sid) or sid,
                     "team": "0" if sid in teams[0] else "1", "rating": self._current_rating(sid, mode, ruleset)}
                    for sid in all_steamids
                ]
                payload = {
                    "assignment_id": assignment_id, "match_id": match_id, "match_guid": guid,
                    "server_id": server["server_id"], "mode": mode, "ruleset": ruleset, "map": map_name,
                    "ranked": ranked, "region": server["region"], "teams": teams, "parties": parties_payload,
                    "players": players_payload,
                }
                self.conn.execute(
                    """INSERT INTO matches(match_id, guid, game_type, factory, ruleset, mode, map, ranked, region, server_id,
                           state, source, created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,'assigned','matchmaking',?,?)""",
                    (match_id, guid, mode, "matchmaking", ruleset, mode, map_name, 1 if ranked else 0, server["region"],
                     server["server_id"], ts, ts),
                )
                self.conn.execute(
                    """INSERT INTO assignments(id, match_id, server_id, state, payload, ticket, created_at, expires_at)
                       VALUES (?,?,?,'pending',?,?,?,?)""",
                    (assignment_id, match_id, server["server_id"], json.dumps(payload), ticket, ts, exp),
                )
                for pidx, p in enumerate(players_payload):
                    self.conn.execute(
                        """INSERT INTO match_players(match_id, idx, steamid, name, team, kills, deaths, assists, score)
                           VALUES (?,?,?,?,?,0,0,0,0)""",
                        (match_id, pidx, p["steamid"], p["name"], p["team"]),
                    )
                for e in chosen:
                    used.add(e["id"])
                    self.conn.execute("UPDATE queue_entries SET state='matched', match_id=?, updated_at=? WHERE id=?",
                                      (match_id, ts, e["id"]))
                self._audit("matchmaker", "match_created", match_id,
                            {"server_id": server["server_id"], "mode": mode, "ruleset": ruleset,
                             "players": all_steamids, "team_size": team_size, "rating_window": None if window == float("inf") else window})
                created.append(match_id)
            self.conn.commit()
            return created

    # -- admin -------------------------------------------------------------------------
    def mint_bootstrap_codes(self, body: dict, actor: str = "admin", ip: str | None = None) -> dict:
        count = to_int(body.get("count"), 1) or 1
        count = max(1, min(count, 50))
        note = str(body.get("note") or "")[:200]
        reusable = to_bool(body.get("reusable"), False)
        ts = now()
        codes = []
        with self.lock:
            for _ in range(count):
                code = "IVB-" + secrets.token_urlsafe(12)
                self.conn.execute(
                    "INSERT INTO bootstrap_codes(code_hash, note, reusable, created_at) VALUES (?,?,?,?)",
                    (sha256_hex(code), note, 1 if reusable else 0, ts),
                )
                codes.append(code)
            self._audit(actor, "bootstrap_codes_mint", None, {"count": count, "note": note, "reusable": reusable}, ip)
            self.conn.commit()
        return {"ok": True, "codes": codes, "count": len(codes), "one_time": not reusable, "note": note}

    def cleanup(self) -> None:
        ts = now()
        with self.lock:
            self.conn.execute("DELETE FROM attested_nonces WHERE expires_at < ?", (ts,))
            self.conn.commit()

    def stats_overview(self) -> dict:
        with self.lock:
            def count(table: str) -> int:
                return int(self.conn.execute(f"SELECT COUNT(*) AS c FROM {table}").fetchone()["c"])
            return {
                "servers": count("servers"), "players": count("players"), "matches": count("matches"),
                "queue_entries": count("queue_entries"), "plugins": count("plugins"), "audit_events": count("audit_log"),
            }
