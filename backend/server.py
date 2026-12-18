#!/usr/bin/env python3
"""IRON VEIL central server -- stdlib HTTP JSON API.

Run:  python backend/server.py [--host 127.0.0.1] [--port 8787] [--db path]
TLS is terminated by a reverse proxy (nginx/caddy) in production; see
docs/CENTRAL_ARCHITECTURE.md.
"""
from __future__ import annotations

import argparse
import hmac
import json
import os
import sys
import threading
import time
import traceback
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from store import (  # noqa: E402
    ApiError, CentralStore, DEFAULT_DEV_ADMIN_KEY, DEFAULT_DEV_BOOTSTRAP, iso, now, to_bool,
)

SERVICE_NAME = "ironveil-central"
SERVICE_VERSION = "0.1.0-mvp"
DEFAULT_SECRET = "ironveil-dev-secret-CHANGE-ME"
DEV_BOOTSTRAP = DEFAULT_DEV_BOOTSTRAP
DEV_ADMIN_KEY = DEFAULT_DEV_ADMIN_KEY


def load_config(env: dict | None = None, db_override: str | None = None) -> dict:
    env = os.environ if env is None else env
    env_name = (env.get("CENTRAL_ENV") or "dev").strip().lower()
    dev_mode = env.get("CENTRAL_DEV_MODE", "1").strip() != "0" and env_name not in ("prod", "production")
    secret = env.get("CENTRAL_SECRET") or DEFAULT_SECRET
    if env_name in ("prod", "production") and secret == DEFAULT_SECRET:
        raise RuntimeError("CENTRAL_SECRET must be set to a strong secret when CENTRAL_ENV=production")
    bootstrap_codes = [c.strip() for c in (env.get("CENTRAL_BOOTSTRAP_CODES") or "").split(",") if c.strip()]
    admin_key = env.get("CENTRAL_ADMIN_KEY") or (DEV_ADMIN_KEY if dev_mode else None)
    return {
        "host": env.get("CENTRAL_HOST", "127.0.0.1"),
        "port": int(env.get("CENTRAL_PORT", "8787")),
        "db_path": db_override or env.get("CENTRAL_DB") or str(HERE / "data" / "central.db"),
        "env_name": env_name,
        "dev_mode": dev_mode,
        "secret": secret,
        "bootstrap_codes": bootstrap_codes,
        "dev_bootstrap_code": env.get("CENTRAL_DEV_BOOTSTRAP_CODE") or DEV_BOOTSTRAP,
        "admin_key": admin_key,
        "allowed_builds": env.get("CENTRAL_ALLOWED_BUILDS", ""),
        "steam_api_key": env.get("STEAM_WEB_API_KEY", ""),
        "steam_app_id": env.get("STEAM_APP_ID", "0"),
        "session_ttl": int(env.get("CENTRAL_SESSION_TTL", str(24 * 3600))),
        "attest_ttl": int(env.get("CENTRAL_ATTEST_TTL", "300")),
        "heartbeat_interval": float(env.get("CENTRAL_HEARTBEAT_INTERVAL", "10")),
        "stale_after": float(env.get("CENTRAL_HEARTBEAT_STALE", "45")),
        "queue_timeout": float(env.get("CENTRAL_QUEUE_TIMEOUT", "120")),
        "queue_interval": float(env.get("CENTRAL_QUEUE_INTERVAL", "0.3")),
        "queue_expand_after": float(env.get("CENTRAL_QUEUE_EXPAND_AFTER", "15")),
        "rating_window": float(env.get("CENTRAL_RATING_WINDOW", "200")),
        "ticket_ttl": float(env.get("CENTRAL_TICKET_TTL", "300")),
        "elo_k": float(env.get("CENTRAL_ELO_K", "32")),
        "default_team_size": int(env.get("CENTRAL_DEFAULT_TEAM_SIZE", "1")),
        "mode_team_sizes": env.get("CENTRAL_MODE_TEAM_SIZES", ""),
        "unknown_ping": float(env.get("CENTRAL_UNKNOWN_PING", "120")),
        "region_penalty": float(env.get("CENTRAL_REGION_PENALTY", "60")),
        "spread_weight": float(env.get("CENTRAL_SPREAD_WEIGHT", "1.0")),
        "default_map": env.get("CENTRAL_DEFAULT_MAP", "ironveil"),
        "max_body": int(env.get("CENTRAL_MAX_BODY", str(4 * 1024 * 1024))),
        "quiet": env.get("CENTRAL_QUIET", "0") == "1",
    }


# ---------------------------------------------------------------------------
# HTTP handler
# ---------------------------------------------------------------------------


class CentralHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "IronVeilCentral/" + SERVICE_VERSION
    app = None  # set by make_server: namespace(store=..., cfg=...)

    # -- low-level I/O ---------------------------------------------------------
    def log_message(self, fmt: str, *args) -> None:  # noqa: A003
        if not self.app.cfg.get("quiet"):
            sys.stderr.write("[central] %s - %s\n" % (self.address_string(), fmt % args))

    def _client_ip(self) -> str:
        xff = self.headers.get("X-Forwarded-For")
        if xff:
            return xff.split(",")[0].strip()
        return self.client_address[0] if self.client_address else ""

    def _bearer(self) -> str | None:
        h = self.headers.get("Authorization") or ""
        if h.lower().startswith("bearer "):
            return h[7:].strip() or None
        return None

    def _read_raw(self) -> bytes:
        length = self.headers.get("Content-Length")
        try:
            n = int(length or 0)
        except ValueError:
            raise ApiError(400, "invalid_content_length", "bad Content-Length")
        if n < 0 or n > int(self.app.cfg["max_body"]):
            raise ApiError(413, "payload_too_large", "request body exceeds limit")
        return self.rfile.read(n) if n else b""

    @staticmethod
    def _parse_json(raw: bytes, allow_empty: bool = True) -> dict:
        if not raw:
            return {} if allow_empty else (_ for _ in ()).throw(ApiError(400, "empty_body", "JSON body required"))
        try:
            data = json.loads(raw.decode("utf-8"))
        except Exception as exc:
            raise ApiError(400, "invalid_json", f"body is not valid JSON: {exc}")
        if not isinstance(data, dict):
            raise ApiError(400, "invalid_json", "JSON body must be an object")
        return data

    def _send_json(self, status: int, obj: dict, extra_headers: dict | None = None) -> None:
        data = json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        self._send_raw(status, data, "application/json; charset=utf-8", extra_headers)

    def _send_raw(self, status: int, data: bytes, content_type: str, extra_headers: dict | None = None) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Headers", "Authorization, Content-Type, X-Central-Signature, X-Central-Server-Id, X-Admin-Key")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        if extra_headers:
            for k, v in extra_headers.items():
                self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(data)

    # -- dispatch --------------------------------------------------------------
    def do_OPTIONS(self) -> None:  # noqa: N802
        self._send_raw(204, b"", "text/plain")

    def do_GET(self) -> None:  # noqa: N802
        self._handle("GET")

    def do_POST(self) -> None:  # noqa: N802
        self._handle("POST")

    def do_DELETE(self) -> None:  # noqa: N802
        self._send_json(405, {"ok": False, "error": "method_not_allowed", "message": "DELETE is not supported"})

    def do_PUT(self) -> None:  # noqa: N802
        self._send_json(405, {"ok": False, "error": "method_not_allowed", "message": "PUT is not supported"})

    def do_PATCH(self) -> None:  # noqa: N802
        self._send_json(405, {"ok": False, "error": "method_not_allowed", "message": "PATCH is not supported"})

    def _admin(self) -> str:
        key = self.app.cfg.get("admin_key")
        if not key:
            raise ApiError(503, "admin_disabled", "admin API disabled (CENTRAL_ADMIN_KEY not configured)")
        supplied = self.headers.get("X-Admin-Key") or ""
        if not hmac.compare_digest(str(key), str(supplied)):
            raise ApiError(401, "invalid_admin_key", "X-Admin-Key missing or wrong")
        return "admin"

    def _route(self, method: str, segs: list[str], q: dict) -> tuple[int, dict, dict | None]:
        st: CentralStore = self.app.store
        cfg = self.app.cfg
        ip = self._client_ip()
        extra = None

        if segs == [] or segs == ["health"]:
            if method == "GET":
                return 200, {"ok": True, "service": SERVICE_NAME, "version": SERVICE_VERSION, "time": iso(now())}, None
            raise ApiError(405, "method_not_allowed", "use GET")
        if len(segs) < 3 or segs[0] != "api" or segs[1] != "v1":
            raise ApiError(404, "not_found", "unknown route")
        r = segs[2:]
        n = len(r)

        # ---- health / meta ----
        if r == ["health"] and method == "GET":
            return 200, {
                "ok": True, "service": SERVICE_NAME, "version": SERVICE_VERSION, "env": cfg["env_name"],
                "dev_mode": cfg["dev_mode"], "time": iso(now()), "stats": st.stats_overview(), "api": "v1",
            }, None
        if r == ["health"] and method != "GET":
            raise ApiError(405, "method_not_allowed", "use GET")

        # ---- auth ----
        if r == ["auth", "steam"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            body = self._parse_json(self._read_raw())
            return 200, st.auth_steam(body, ip), None
        if r == ["auth", "dev"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            body = self._parse_json(self._read_raw())
            return 200, st.auth_dev(body, ip), None

        # ---- players / leaderboards ----
        if n == 2 and r[0] == "players" and method == "GET":
            return 200, st.player_public(r[1]), None
        if r == ["leaderboards"] and method == "GET":
            limit = 50
            try:
                limit = int(q.get("limit") or 50)
            except ValueError:
                raise ApiError(400, "invalid_limit", "limit must be an integer")
            return 200, st.leaderboard(q.get("mode"), q.get("ruleset"), q.get("region"), limit), None

        # ---- attestation ----
        if r == ["attest", "config"] and method == "GET":
            return 200, st.attest_config(), None
        if r == ["attest", "client"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            body = self._parse_json(self._read_raw())
            session = None
            bearer = self._bearer()
            if bearer:
                session = st.verify_session(bearer)
            return 200, st.attest_client(body, session, ip), None
        if r == ["attest", "verify"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            body = self._parse_json(self._read_raw())
            return 200, st.verify_attestation(body), None

        # ---- servers ----
        if r == ["servers", "register"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            body = self._parse_json(self._read_raw())
            return 201, st.register_server(body, ip), None
        if r == ["servers", "heartbeat"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            body = self._parse_json(self._read_raw())
            return 200, st.heartbeat(self._bearer(), body, ip), None
        if r == ["servers", "assignments"] and method == "GET":
            row = st.auth_server(self._bearer())
            assignments = st.assignments_for_server(row["server_id"])
            return 200, {"ok": True, "server_id": row["server_id"], "assignments": assignments,
                         "count": len(assignments), "time": iso(now())}, None
        if n == 4 and r[0] == "servers" and r[1] == "assignments" and r[3] == "ack":
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            row = st.auth_server(self._bearer())
            body = self._parse_json(self._read_raw())
            return 200, st.ack_assignment(row, r[2], body, ip), None
        if r == ["servers"] and method == "GET":
            ranked = None
            if q.get("ranked") not in (None, ""):
                ranked = to_bool(q.get("ranked"), True)
            return 200, st.directory(
                region=q.get("region") or None, ruleset=q.get("ruleset") or None, mode=q.get("mode") or None,
                ranked=ranked, include_stale=to_bool(q.get("include_stale"), False),
                limit=int(q.get("limit") or 100) if str(q.get("limit") or "100").isdigit() else 100,
            ), None

        # ---- matches ----
        if r == ["matches", "report"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            raw = self._read_raw()
            server_row = st.auth_server(self._bearer())
            server_id = server_row["server_id"]
            sig_header = (self.headers.get("X-Central-Signature") or "").strip().lower()
            if sig_header.startswith("sha256="):
                sig_header = sig_header[len("sha256="):]
            expected = hmac.new(bytes.fromhex(st.report_key_for(server_id)), raw, "sha256").hexdigest()
            if not sig_header or not hmac.compare_digest(expected, sig_header):
                raise ApiError(403, "invalid_signature", "X-Central-Signature HMAC-SHA256 over raw body does not match server report key")
            body = self._parse_json(raw, allow_empty=False)
            status, result = st.report_match(server_row, body, ip)
            return status, result, None
        if n == 2 and r[0] == "matches" and method == "GET":
            return 200, st.match_public(r[1], self._bearer()), None

        # ---- queue ----
        if r == ["queue", "join"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            session = st.verify_session(self._bearer())
            body = self._parse_json(self._read_raw())
            return 200, st.queue_join(session, body, ip), None
        if r == ["queue", "leave"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            session = st.verify_session(self._bearer())
            body = self._parse_json(self._read_raw())
            return 200, st.queue_leave(session, body, ip), None
        if r == ["queue", "status"] and method == "GET":
            session = st.verify_session(self._bearer())
            return 200, st.queue_status(session), None
        if r == ["queue", "process"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            created = st.process_queue()
            return 200, {"ok": True, "created": created, "count": len(created)}, None

        # ---- plugins ----
        if r == ["plugins", "manifest"] and method == "GET":
            manifest = st.plugin_manifest()
            manifest["verify_key"] = st.plugin_key_hex()
            return 200, manifest, None
        if n == 3 and r[0] == "plugins" and method == "GET":
            return 200, st.get_plugin(r[1], r[2]), None
        # ---- admin ----
        if r == ["admin", "bootstrap-codes"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            actor = self._admin()
            body = self._parse_json(self._read_raw())
            return 201, st.mint_bootstrap_codes(body, actor, ip), None
        if r == ["admin", "plugins", "publish"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            actor = self._admin()
            body = self._parse_json(self._read_raw())
            return 201, st.publish_plugin(body, actor, ip), None
        if r == ["admin", "plugins", "revoke"]:
            if method != "POST":
                raise ApiError(405, "method_not_allowed", "use POST")
            actor = self._admin()
            body = self._parse_json(self._read_raw())
            return 200, st.revoke_plugin(body, actor, ip), None
        if r == ["admin", "audit"] and method == "GET":
            self._admin()
            limit = int(q.get("limit") or 100) if str(q.get("limit") or "100").isdigit() else 100
            return 200, {"ok": True, "audit": st.list_audit(limit)}, None
        if r == ["admin", "bootstrap-codes"] and method == "GET":
            self._admin()
            return 200, {"ok": True, "note": "codes are only returned once at mint time; register consumes them"}, None

        raise ApiError(404, "not_found", "unknown route: " + "/".join(segs))

    # special-case raw download responses
    def _handle(self, method: str) -> None:  # type: ignore[override]
        try:
            parsed = urllib.parse.urlsplit(self.path)
            segs = [urllib.parse.unquote(s) for s in parsed.path.split("/") if s]
            query = {k: v[-1] for k, v in urllib.parse.parse_qs(parsed.query, keep_blank_values=True).items()}
            if method == "GET" and len(segs) == 6 and segs[:3] == ["api", "v1", "plugins"] and segs[5] == "download":
                content, filename, sha = self.app.store.download_plugin(segs[3], segs[4])
                self._send_raw(200, content, "application/octet-stream", {
                    "Content-Disposition": f'attachment; filename="{filename}"',
                    "X-Content-SHA256": sha,
                })
                return
            status, payload, extra = self._route(method, segs, query)
            self._send_json(status, payload, extra)
        except ApiError as exc:
            try:
                self._send_json(exc.status, exc.to_dict())
            except Exception:
                pass
        except (BrokenPipeError, ConnectionResetError):
            pass
        except Exception:
            traceback.print_exc()
            try:
                self._send_json(500, {"ok": False, "error": "internal_error", "message": "unexpected server error"})
            except Exception:
                pass


# ---------------------------------------------------------------------------
# server bootstrap
# ---------------------------------------------------------------------------


class CentralServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def make_server(cfg: dict) -> CentralServer:
    store = CentralStore(cfg)
    handler = type("BoundCentralHandler", (CentralHandler,), {})
    handler.app = type("App", (), {"store": store, "cfg": cfg})()
    httpd = CentralServer((cfg["host"], int(cfg["port"])), handler)
    httpd.store = store  # type: ignore[attr-defined]
    return httpd


def background_loop(store: CentralStore, stop: threading.Event, interval: float) -> None:
    last_cleanup = 0.0
    while not stop.wait(max(0.05, interval)):
        try:
            store.process_queue()
            ts = now()
            if ts - last_cleanup > 30:
                store.cleanup()
                last_cleanup = ts
        except Exception:
            traceback.print_exc()
            time.sleep(0.5)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="IRON VEIL central backend (stdlib HTTP + SQLite)")
    ap.add_argument("--host", default=None)
    ap.add_argument("--port", type=int, default=None)
    ap.add_argument("--db", default=None, help="SQLite path (default backend/data/central.db or CENTRAL_DB)")
    ap.add_argument("--no-worker", action="store_true", help="disable background matchmaking thread")
    args = ap.parse_args(argv)
    cfg = load_config()
    if args.host:
        cfg["host"] = args.host
    if args.port is not None:
        cfg["port"] = args.port
    if args.db:
        cfg["db_path"] = args.db
    httpd = make_server(cfg)
    stop = threading.Event()
    worker = None
    if not args.no_worker:
        worker = threading.Thread(target=background_loop, args=(httpd.store, stop, cfg["queue_interval"]), daemon=True, name="matchmaker")
        worker.start()
    host, port = httpd.server_address[0], httpd.server_address[1]
    print(f"[central] {SERVICE_NAME} {SERVICE_VERSION} listening on http://{host}:{port} "
          f"db={cfg['db_path']} dev_mode={cfg['dev_mode']} env={cfg['env_name']}", flush=True)
    if cfg["secret"] == DEFAULT_SECRET:
        print("[central] WARNING: using built-in development secret; set CENTRAL_SECRET in production", flush=True)
    try:
        httpd.serve_forever(poll_interval=0.2)
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        httpd.shutdown()
        httpd.server_close()
        try:
            httpd.store.cleanup()
        except Exception:
            pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
