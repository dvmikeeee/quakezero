#!/usr/bin/env python3
"""End-to-end tests for the IRON VEIL central backend + sidecar agent.

Uses only the Python standard library.  A real backend subprocess is started on
an ephemeral localhost port with a temporary SQLite database, then fake game
servers / clients / the real agent CLI are exercised against it.

Run:  python tools/central/test_central.py -v
"""
from __future__ import annotations

import base64
import hashlib
import hmac
import io
import json
import os
import secrets
import shutil
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BACKEND = ROOT / "backend" / "server.py"
AGENT = HERE / "agent.py"
sys.path.insert(0, str(HERE))

import agent as agent_mod  # noqa: E402

ADMIN_KEY = "test-admin-key"
SECRET = "test-secret-" + secrets.token_hex(16)
ENV_BOOTSTRAP = "ENV-ONE-TIME-CODE"
ALLOWED_HASHES = {
    "exe": hashlib.sha256(b"ironveil-exe-build-1").hexdigest(),
    "cgame": hashlib.sha256(b"ironveil-cgame-build-1").hexdigest(),
    "ui": hashlib.sha256(b"ironveil-ui-build-1").hexdigest(),
    "paks": hashlib.sha256(b"ironveil-paks-build-1").hexdigest(),
    "manifest": hashlib.sha256(b"ironveil-manifest-build-1").hexdigest(),
}


def build_digest(hashes: dict) -> str:
    canonical = json.dumps({k: hashes[k] for k in ("exe", "cgame", "ui", "paks", "manifest")}, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(canonical.encode("utf-8")).hexdigest()


def free_port() -> int:
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def make_zip(files: dict) -> bytes:
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as zf:
        for name, content in files.items():
            zf.writestr(name, content)
    return buf.getvalue()


class CentralE2ETest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = Path(tempfile.mkdtemp(prefix="ironveil-central-test-"))
        cls.db_path = cls.tmp / "central.db"
        cls.log_path = cls.tmp / "backend.log"
        cls.port = free_port()
        cls.base = f"http://127.0.0.1:{cls.port}"
        cls.proc = None
        cls._start_backend()

    @classmethod
    def _start_backend(cls, extra_env: dict | None = None):
        env = dict(os.environ)
        env.pop("STEAM_WEB_API_KEY", None)
        env.update({
            "CENTRAL_DB": str(cls.db_path),
            "CENTRAL_SECRET": SECRET,
            "CENTRAL_ENV": "dev",
            "CENTRAL_DEV_MODE": "1",
            "CENTRAL_ADMIN_KEY": ADMIN_KEY,
            "CENTRAL_BOOTSTRAP_CODES": ENV_BOOTSTRAP,
            "CENTRAL_ALLOWED_BUILDS": json.dumps({"allowed_digests": [build_digest(ALLOWED_HASHES)]}),
            "CENTRAL_HEARTBEAT_STALE": "600",
            "CENTRAL_QUEUE_TIMEOUT": "120",
            "CENTRAL_ELO_K": "32",
            "CENTRAL_QUIET": "1",
        })
        if extra_env:
            env.update(extra_env)
        cls.log_fh = open(cls.log_path, "ab")
        cls.proc = subprocess.Popen(
            [sys.executable, str(BACKEND), "--host", "127.0.0.1", "--port", str(cls.port), "--db", str(cls.db_path)],
            cwd=str(ROOT), env=env, stdout=cls.log_fh, stderr=subprocess.STDOUT,
        )
        deadline = time.time() + 15
        last_err = None
        while time.time() < deadline:
            if cls.proc.poll() is not None:
                break
            try:
                status, data = cls.call("GET", "/api/v1/health")
                if status == 200 and data.get("ok"):
                    return
            except Exception as exc:
                last_err = exc
            time.sleep(0.1)
        log = cls.log_path.read_text(encoding="utf-8", errors="replace") if cls.log_path.exists() else ""
        raise RuntimeError(f"backend failed to start (rc={cls.proc.poll()}, err={last_err}):\n{log}")

    @classmethod
    def tearDownClass(cls):
        try:
            if cls.proc and cls.proc.poll() is None:
                cls.proc.terminate()
                try:
                    cls.proc.wait(timeout=8)
                except subprocess.TimeoutExpired:
                    cls.proc.kill()
        finally:
            try:
                cls.log_fh.close()
            except Exception:
                pass
            # keep temp dir when a test failed and IV_KEEP_TEST_TMP=1
            if os.environ.get("IV_KEEP_TEST_TMP") != "1":
                shutil.rmtree(cls.tmp, ignore_errors=True)

    # -- HTTP helpers -----------------------------------------------------------
    @classmethod
    def call(cls, method, path, body=None, token=None, headers=None, raw_body=None, want_headers=False, timeout=10):
        hdrs = dict(headers or {})
        if token:
            hdrs["Authorization"] = "Bearer " + token
        data = None
        if raw_body is not None:
            data = raw_body if isinstance(raw_body, bytes) else raw_body.encode("utf-8")
            hdrs.setdefault("Content-Type", "application/json")
        elif body is not None:
            data = json.dumps(body).encode("utf-8")
            hdrs.setdefault("Content-Type", "application/json")
        req = urllib.request.Request(cls.base + path, data=data, headers=hdrs, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                content = resp.read()
                status = resp.status
                rh = dict(resp.headers.items())
        except urllib.error.HTTPError as exc:
            content = exc.read()
            status = exc.code
            rh = dict(exc.headers.items()) if exc.headers else {}
        if want_headers:
            return status, content, rh
        try:
            parsed = json.loads(content.decode("utf-8") or "{}")
        except Exception:
            parsed = {"_raw": content.decode("utf-8", "replace")}
        return status, parsed

    def register(self, hostname, region="eu", rulesets=("default",), modes=("duel",), port=27960,
                 ranked=True, code="DEV-BOOTSTRAP", map_name="ironveil", **extra):
        body = {
            "bootstrap_code": code, "hostname": hostname, "name": hostname, "ip": "203.0.113.10", "port": port,
            "region": region, "rulesets": list(rulesets), "modes": list(modes), "build_hash": "test-build",
            "module_hashes": {"server.so": "abc123"}, "plugin_version": "0.1.0", "map": map_name,
            "players": 0, "max_players": 16, "load": 0.1, "ranked_enabled": ranked,
        }
        body.update(extra)
        return self.call("POST", "/api/v1/servers/register", body)

    def post_report(self, server, report, key_hex=None, token=None, sig=None):
        raw = json.dumps(report, separators=(",", ":")).encode("utf-8")
        key = bytes.fromhex(key_hex if key_hex is not None else server["report_key"])
        signature = sig if sig is not None else hmac.new(key, raw, hashlib.sha256).hexdigest()
        return self.call("POST", "/api/v1/matches/report", raw_body=raw, token=token or server["server_token"],
                         headers={"X-Central-Signature": signature, "X-Central-Server-Id": server["server_id"]})

    def admin(self, method, path, body=None, key=ADMIN_KEY):
        return self.call(method, path, body=body, headers={"X-Admin-Key": key})

    def offline_db(self, sql, args=()):
        con = sqlite3.connect(str(self.db_path), timeout=10)
        try:
            cur = con.execute(sql, args)
            con.commit()
            return cur.fetchall()
        finally:
            con.close()

    def run_agent(self, cfg_path, extra=None, timeout=60):
        cmd = [sys.executable, str(AGENT), "--config", str(cfg_path)] + list(extra or []) + ["--once"]
        proc = subprocess.run(cmd, cwd=str(ROOT), capture_output=True, text=True, timeout=timeout)
        lines = [ln for ln in (proc.stdout or "").splitlines() if ln.strip()]
        data = None
        if lines:
            try:
                data = json.loads(lines[-1])
            except Exception:
                data = {"_raw": lines[-1]}
        return proc.returncode, data, proc.stdout, proc.stderr

    # -- tests --------------------------------------------------------------------
    def test_01_health_and_auth(self):
        status, data = self.call("GET", "/api/v1/health")
        self.assertEqual(status, 200)
        self.assertTrue(data["ok"])
        self.assertTrue(data["dev_mode"])
        self.assertEqual(data["service"], "ironveil-central")

        # dev auth endpoint
        status, cls_alice = self.call("POST", "/api/v1/auth/dev", {"steamid": "alice", "name": "Alice"})
        self.assertEqual(status, 200, cls_alice)
        self.assertTrue(cls_alice["token"].startswith("ivs1."))
        type(self).alice_token = cls_alice["token"]

        # steam ticket dev flow
        status, cls_alice2 = self.call("POST", "/api/v1/auth/steam", {"steamid": "alice", "ticket": "dev", "name": "Alice"})
        self.assertEqual(status, 200, cls_alice2)
        self.assertTrue(cls_alice2["dev"])
        self.assertEqual(cls_alice2["steamid"], "alice")

        status, data = self.call("POST", "/api/v1/auth/steam", {"steamid": "alice", "ticket": ""})
        self.assertEqual(status, 400, data)
        status, data = self.call("POST", "/api/v1/auth/steam", {"steamid": "", "ticket": "dev"})
        self.assertEqual(status, 400, data)

        # other players
        tokens = {"alice": cls_alice["token"]}
        for sid, name in (("bob", "Bob"), ("carol", "Carol"), ("dave", "Dave")):
            status, data = self.call("POST", "/api/v1/auth/steam", {"steamid": sid, "ticket": "dev", "name": name})
            self.assertEqual(status, 200, data)
            tokens[sid] = data["token"]
        type(self).tokens = tokens

        # malformed json / unknown route
        status, data = self.call("POST", "/api/v1/auth/dev", raw_body=b"{not json", headers={"Content-Type": "application/json"})
        self.assertEqual(status, 400, data)
        self.assertEqual(data["error"], "invalid_json")
        status, data = self.call("GET", "/api/v1/nope")
        self.assertEqual(status, 404, data)

    def test_02_server_register_heartbeat_directory(self):
        # env bootstrap code is one-time
        status, s_env = self.register("env-server", rulesets=("default", "ql"), modes=("duel", "2v2"), port=27970, code=ENV_BOOTSTRAP, map_name="dm_env")
        self.assertEqual(status, 201, s_env)
        self.assertTrue(s_env["server_token"].startswith("ivsrv_"))
        self.assertEqual(len(s_env["report_key"]), 64)
        self.assertEqual(len(s_env["plugin_verify_key"]), 64)
        status, data = self.register("env-server-2", code=ENV_BOOTSTRAP)
        self.assertEqual(status, 401, data)
        self.assertEqual(data["error"], "bootstrap_code_used")
        status, data = self.register("bad-code-server", code="NOPE")
        self.assertEqual(status, 401, data)
        self.assertEqual(data["error"], "invalid_bootstrap_code")

        # token is stored hashed only
        rows = self.offline_db("SELECT token_hash FROM servers WHERE server_id=?", (s_env["server_id"],))
        self.assertEqual(len(rows), 1)
        self.assertNotEqual(rows[0][0], s_env["server_token"])
        self.assertEqual(rows[0][0], hashlib.sha256(s_env["server_token"].encode()).hexdigest())

        # DEV-BOOTSTRAP is reusable in dev mode
        status, s_a = self.register("eu-best", rulesets=("default",), modes=("duel",), port=27961, map_name="dm_best")
        self.assertEqual(status, 201, s_a)
        status, s_b = self.register("eu-worse", rulesets=("default",), modes=("duel",), port=27962, map_name="dm_worse")
        self.assertEqual(status, 201, s_b)
        status, s_c = self.register("us-far", region="us", rulesets=("default",), modes=("duel",), port=27963, map_name="dm_us")
        self.assertEqual(status, 201, s_c)
        status, s_ur = self.register("eu-unranked", rulesets=("default",), modes=("duel",), port=27964, ranked=False, map_name="dm_unranked")
        self.assertEqual(status, 201, s_ur)
        status, s_tmp = self.register("stale-server", rulesets=("default",), modes=("duel",), port=27965, map_name="dm_stale")
        self.assertEqual(status, 201, s_tmp)
        type(self).s_env, type(self).s_a, type(self).s_b, type(self).s_c = s_env, s_a, s_b, s_c
        type(self).s_ur, type(self).s_tmp = s_ur, s_tmp

        # heartbeat updates profile and advertises state
        hb = {"hostname": "eu-best", "ip": "198.51.100.7", "port": 27961, "region": "eu", "rulesets": ["default"],
              "modes": ["duel"], "build_hash": "test-build-2", "module_hashes": {"server.so": "def456"},
              "plugin_version": "0.1.1", "map": "dm_best", "players": 3, "load": 0.42, "ranked_enabled": True}
        status, data = self.call("POST", "/api/v1/servers/heartbeat", hb, token=s_a["server_token"])
        self.assertEqual(status, 200, data)
        self.assertTrue(data["ok"])
        self.assertEqual(data["pending_assignments"], [])
        self.assertIn("config", data)
        self.assertIn("plugins", data)
        self.assertEqual(data["config"]["heartbeat_interval"], 10.0)
        self.assertIn("revocations", data["plugins"])
        self.assertEqual(data["plugins_key"], s_a["plugin_verify_key"])

        status, data = self.call("POST", "/api/v1/servers/heartbeat", hb, token="wrong-token")
        self.assertEqual(status, 401, data)
        status, data = self.call("POST", "/api/v1/servers/heartbeat", hb)
        self.assertEqual(status, 401, data)

        # directory lists fresh servers and filters
        status, d = self.call("GET", "/api/v1/servers")
        self.assertEqual(status, 200, d)
        ids = {s["server_id"]: s for s in d["servers"]}
        self.assertIn(s_a["server_id"], ids)
        self.assertEqual(ids[s_a["server_id"]]["ip"], "198.51.100.7")
        self.assertEqual(ids[s_a["server_id"]]["players"], 3)
        self.assertEqual(ids[s_a["server_id"]]["map"], "dm_best")
        self.assertNotIn("server_token", ids[s_a["server_id"]])
        self.assertNotIn("report_key", ids[s_a["server_id"]])
        status, d = self.call("GET", "/api/v1/servers?ruleset=ql")
        self.assertEqual([s["server_id"] for s in d["servers"]], [s_env["server_id"]])
        status, d = self.call("GET", "/api/v1/servers?region=us&ruleset=default")
        self.assertEqual([s["server_id"] for s in d["servers"]], [s_c["server_id"]])
        status, d = self.call("GET", "/api/v1/servers?ranked=true&ruleset=default")
        self.assertNotIn(s_ur["server_id"], [s["server_id"] for s in d["servers"]])
        status, d = self.call("GET", "/api/v1/servers?ranked=false")
        self.assertEqual([s["server_id"] for s in d["servers"]], [s_ur["server_id"]])

        # stale filtering: age the stale server's last_seen in SQLite
        old = time.time() - 5000
        self.offline_db("UPDATE servers SET last_seen=? WHERE server_id=?", (old, s_tmp["server_id"]))
        status, d = self.call("GET", "/api/v1/servers")
        self.assertNotIn(s_tmp["server_id"], [s["server_id"] for s in d["servers"]])
        status, d = self.call("GET", "/api/v1/servers?include_stale=1")
        stale_map = {s["server_id"]: s for s in d["servers"]}
        self.assertIn(s_tmp["server_id"], stale_map)
        self.assertTrue(stale_map[s_tmp["server_id"]]["stale"])
        self.assertGreater(stale_map[s_tmp["server_id"]]["age_seconds"], 600)

    def test_03_matchmaking_queue_assignment_ack(self):
        tok = self.tokens
        # alice alone waits
        status, q = self.call("POST", "/api/v1/queue/join", {"mode": "duel", "ruleset": "default", "ranked": True}, token=tok["alice"])
        self.assertEqual(status, 200, q)
        self.assertTrue(q["ok"])
        self.assertEqual(q["state"], "waiting")
        self.assertEqual(q["position"], 1)
        self.assertEqual(q["queue_id"], q["entry"]["queue_id"])

        # invalid auth
        status, data = self.call("POST", "/api/v1/queue/join", {"mode": "duel"}, token="ivs1.bad.token")
        self.assertEqual(status, 401, data)
        status, data = self.call("POST", "/api/v1/queue/join", {"mode": "duel"})
        self.assertEqual(status, 401, data)

        # alice leaves
        status, data = self.call("POST", "/api/v1/queue/leave", {}, token=tok["alice"])
        self.assertEqual(status, 200, data)
        self.assertEqual(data["left"], 1)
        status, data = self.call("GET", "/api/v1/queue/status", token=tok["alice"])
        self.assertEqual(data["state"], "left")

        # queue timeout: join, force expiry, process
        status, q = self.call("POST", "/api/v1/queue/join", {"mode": "duel", "ruleset": "default"}, token=tok["alice"])
        self.assertEqual(q["state"], "waiting")
        self.offline_db("UPDATE queue_entries SET expires_at=? WHERE id=?", (time.time() - 5, q["queue_id"]))
        status, data = self.call("POST", "/api/v1/queue/process")
        self.assertEqual(status, 200, data)
        status, data = self.call("GET", "/api/v1/queue/status", token=tok["alice"])
        self.assertEqual(data["state"], "timeout", data)

        # carol waits, then dave joins -> paired on lowest (max_ping + spread) server = s_a
        carol_pings = {self.s_a["server_id"]: 20, self.s_b["server_id"]: 10, self.s_c["server_id"]: 150}
        dave_pings = {self.s_a["server_id"]: 25, self.s_b["server_id"]: 90, self.s_c["server_id"]: 140}
        # s_a: max=25 spread=5 -> 30 ; s_b: max=90 spread=80 -> 170 ; s_c: max=150 spread=10 -> 160
        status, q1 = self.call("POST", "/api/v1/queue/join", {
            "mode": "duel", "ruleset": "default", "ranked": True, "regions": ["eu"], "ping_samples": carol_pings,
        }, token=tok["carol"])
        self.assertEqual(status, 200, q1)
        self.assertEqual(q1["state"], "waiting", q1)
        status, q2 = self.call("POST", "/api/v1/queue/join", {
            "mode": "duel", "ruleset": "default", "ranked": True, "regions": ["eu"], "ping_samples": dave_pings,
        }, token=tok["dave"])
        self.assertEqual(status, 200, q2)
        self.assertEqual(q2["state"], "matched", q2)
        self.assertIsNotNone(q2["match_id"])
        match_id = q2["match_id"]
        asg = q2["assignment"]
        self.assertEqual(asg["server_id"], self.s_a["server_id"])
        self.assertEqual(asg["map"], "dm_best")
        self.assertEqual(asg["teams"], [["carol"], ["dave"]])
        self.assertTrue(asg["ticket"].startswith("ivj1."))
        self.assertEqual(asg["state"], "pending")
        self.assertEqual(asg["region"], "eu")

        # status from the first party also shows matched, with ticket
        status, qs = self.call("GET", "/api/v1/queue/status", token=tok["carol"])
        self.assertEqual(qs["state"], "matched", qs)
        self.assertEqual(qs["match_id"], match_id)
        self.assertEqual(qs["assignment"]["server_id"], self.s_a["server_id"])
        self.assertTrue(qs["assignment"]["ticket"].startswith("ivj1."))

        # match details: ticket only for participants/server, not anonymous or other players
        status, m = self.call("GET", f"/api/v1/matches/{match_id}", token=tok["carol"])
        self.assertEqual(status, 200, m)
        self.assertEqual(m["state"], "assigned")
        self.assertEqual(m["guid"], asg["match_guid"])
        self.assertIn("ticket", m["assignment"])
        self.assertEqual(m["assignment"]["map"], "dm_best")
        status, m_anon = self.call("GET", f"/api/v1/matches/{match_id}")
        self.assertNotIn("ticket", m_anon["assignment"])
        status, m_other = self.call("GET", f"/api/v1/matches/{match_id}", token=tok["alice"])
        self.assertNotIn("ticket", m_other["assignment"])
        type(self).queue_match = m

        # only the selected server sees the pending assignment
        status, data = self.call("GET", "/api/v1/servers/assignments", token=self.s_a["server_token"])
        self.assertEqual(status, 200, data)
        self.assertEqual(data["count"], 1)
        pend = data["assignments"][0]
        self.assertEqual(pend["match_id"], match_id)
        self.assertEqual(pend["assignment_id"], asg["assignment_id"])
        self.assertEqual(pend["ticket"], asg["ticket"])
        self.assertEqual(pend["teams"], [["carol"], ["dave"]])
        status, data = self.call("GET", "/api/v1/servers/assignments", token=self.s_b["server_token"])
        self.assertEqual(data["count"], 0)
        status, _ = self.call("GET", "/api/v1/servers/assignments")
        self.assertEqual(status, 401)

        # heartbeat also advertises the pending assignment
        status, hb = self.call("POST", "/api/v1/servers/heartbeat", {"hostname": "eu-best", "map": "dm_best"}, token=self.s_a["server_token"])
        self.assertEqual(len(hb["pending_assignments"]), 1)
        self.assertEqual(hb["pending_assignments"][0]["assignment_id"], asg["assignment_id"])

        # wrong server cannot ack; right server acks idempotently
        status, data = self.call("POST", f"/api/v1/servers/assignments/{asg['assignment_id']}/ack", {"match_id": match_id, "ok": True}, token=self.s_b["server_token"])
        self.assertEqual(status, 404, data)
        status, data = self.call("POST", f"/api/v1/servers/assignments/{asg['assignment_id']}/ack", {"match_id": match_id, "ok": True, "state": "ready"}, token=self.s_a["server_token"])
        self.assertEqual(status, 200, data)
        self.assertEqual(data["state"], "acked")
        self.assertEqual(data["match_state"], "ready")
        status, data = self.call("POST", f"/api/v1/servers/assignments/{asg['assignment_id']}/ack", {"match_id": match_id, "ok": True}, token=self.s_a["server_token"])
        self.assertEqual(status, 200, data)
        self.assertTrue(data.get("duplicate"))
        status, m = self.call("GET", f"/api/v1/matches/{match_id}")
        self.assertEqual(m["state"], "ready")
        status, data = self.call("GET", "/api/v1/servers/assignments", token=self.s_a["server_token"])
        self.assertEqual(data["count"], 0)

        # signed join ticket can be verified with the central token key (HMAC MVP)
        ticket = pend["ticket"]
        prefix, payload_b64, sig_b64 = ticket.split(".")
        key = hmac.new(SECRET.encode(), b"ironveil:token:match-join", hashlib.sha256).digest()
        expected = base64.urlsafe_b64encode(hmac.new(key, f"{prefix}.{payload_b64}".encode(), hashlib.sha256).digest()).rstrip(b"=").decode()
        self.assertEqual(sig_b64, expected)
        claims = json.loads(base64.urlsafe_b64decode(payload_b64 + "=" * (-len(payload_b64) % 4)))
        self.assertEqual(claims["match_id"], match_id)
        self.assertEqual(claims["steamids"], ["carol", "dave"])

    def test_04_match_report_elo_idempotency_and_signatures(self):
        m = self.queue_match
        s_a = self.s_a
        report = {
            "MATCH_GUID": m["guid"], "GAME_TYPE": "duel", "FACTORY": "base", "RULESET": "default",
            "MAP": "dm_best", "RANKED": True, "REGION": "eu", "TEAM_SCORES": {"0": 10, "1": 7},
            "PLAYERS": [
                {"steamid": "carol", "name": "Carol", "team": "0", "score": 10, "kills": 10, "deaths": 7, "assists": 1, "win": True},
                {"steamid": "dave", "name": "Dave", "team": "1", "score": 7, "kills": 7, "deaths": 10, "assists": 0, "win": False},
            ],
        }
        # forged / missing signatures and bad tokens rejected
        status, data = self.post_report(s_a, report, key_hex=self.s_b["report_key"])
        self.assertEqual(status, 403, data)
        self.assertEqual(data["error"], "invalid_signature")
        status, data = self.post_report(s_a, report, sig="00" * 32)
        self.assertEqual(status, 403, data)
        status, data = self.post_report(s_a, report, token=self.s_b["server_token"], key_hex=self.s_a["report_key"])
        self.assertEqual(status, 403, data)  # s_b token + s_a key fails
        status, data = self.post_report(s_a, report, token="bogus", key_hex=self.s_a["report_key"])
        self.assertEqual(status, 401, data)
        status, data = self.call("POST", "/api/v1/matches/report", raw_body=json.dumps(report), token=s_a["server_token"])
        self.assertEqual(status, 403, data)  # missing signature header

        # completing the queue-created match in place
        status, data = self.post_report(s_a, report)
        self.assertEqual(status, 200, data)
        self.assertFalse(data["duplicate"])
        self.assertTrue(data["completed_existing"])
        self.assertEqual(data["match_id"], m["match_id"])
        self.assertEqual(data["winners"], ["carol"])
        ru = {u["steamid"]: u for u in data["rating_updates"]}
        self.assertEqual(ru["carol"]["before"], 1000.0)
        self.assertEqual(ru["carol"]["after"], 1016.0)
        self.assertEqual(ru["carol"]["delta"], 16.0)
        self.assertEqual(ru["dave"]["after"], 984.0)
        self.assertEqual(ru["dave"]["delta"], -16.0)

        status, mm = self.call("GET", f"/api/v1/matches/{m['match_id']}")
        self.assertEqual(mm["state"], "completed")
        self.assertTrue(mm["rating_applied"])
        self.assertEqual(mm["winners"], ["carol"])
        players = {p["steamid"]: p for p in mm["players"]}
        self.assertEqual(players["carol"]["rating_after"], 1016.0)
        self.assertEqual(players["carol"]["kills"], 10)
        self.assertEqual(players["dave"]["delta"], -16.0)

        # idempotent replay (same body and modified body): no double Elo
        status, dup = self.post_report(s_a, report)
        self.assertEqual(status, 200, dup)
        self.assertTrue(dup["duplicate"])
        self.assertEqual(dup["match_id"], m["match_id"])
        self.assertEqual({u["steamid"]: u["after"] for u in dup["rating_updates"]}, {"carol": 1016.0, "dave": 984.0})
        changed = dict(report)
        changed["TEAM_SCORES"] = {"0": 99, "1": 0}
        status, dup2 = self.post_report(s_a, changed)
        self.assertEqual(status, 200)
        self.assertTrue(dup2["duplicate"])

        # generic uppercase report, no explicit win flags -> higher score wins; name change tracked
        report2 = {
            "MATCH_GUID": "guid-report-2", "GAME_TYPE": "duel", "FACTORY": "base", "RULESET": "default",
            "MAP": "dm_test", "RANKED": True,
            "PLAYERS": [
                {"STEAMID": "carol", "NAME": "Carol2", "kills": 5, "deaths": 12, "score": 5},
                {"STEAMID": "dave", "NAME": "Dave", "kills": 12, "deaths": 5, "score": 12},
            ],
        }
        status, data = self.post_report(self.s_b, report2)
        self.assertEqual(status, 201, data)
        self.assertFalse(data["duplicate"])
        ru = {u["steamid"]: u for u in data["rating_updates"]}
        self.assertEqual(ru["carol"]["before"], 1016.0)
        self.assertEqual(ru["carol"]["after"], 998.5)   # 1016 + 32 * (0 - 0.5459) = 998.53
        self.assertEqual(ru["dave"]["before"], 984.0)
        self.assertEqual(ru["dave"]["after"], 1001.5)
        self.assertEqual(data["winners"], ["dave"])
        self.assertEqual(data["region"], "eu")  # taken from reporting server s_b
        type(self).report2 = data

        # team report 2v2 unranked server but ranked flag in report -> team Elo
        report3 = {
            "MATCH_GUID": "guid-team-3", "GAME_TYPE": "2v2", "RULESET": "default", "MAP": "dm_team",
            "RANKED": True, "REGION": "eu",
            "PLAYERS": [
                {"steamid": "team_a1", "name": "A1", "team": "red", "kills": 20, "deaths": 10, "win": True},
                {"steamid": "team_a2", "name": "A2", "team": "red", "kills": 15, "deaths": 12, "win": True},
                {"steamid": "team_b1", "name": "B1", "team": "blue", "kills": 10, "deaths": 20, "win": False},
                {"steamid": "BOT1", "name": "Bot", "team": "blue", "kills": 2, "deaths": 15, "win": False},
                {"steamid": "team_b2", "name": "B2", "team": "blue", "kills": 12, "deaths": 15, "win": False},
            ],
        }
        status, data = self.post_report(self.s_ur, report3)
        self.assertEqual(status, 201, data)
        ru = {u["steamid"]: u for u in data["rating_updates"]}
        self.assertNotIn("BOT1", ru)
        self.assertEqual(len(ru), 4)
        for sid in ("team_a1", "team_a2"):
            self.assertEqual(ru[sid]["after"], 1016.0)
        for sid in ("team_b1", "team_b2"):
            self.assertEqual(ru[sid]["after"], 984.0)
        self.assertEqual(sorted(data["winners"]), ["team_a1", "team_a2"])

        # unranked report updates stats but not ratings
        report4 = {
            "MATCH_GUID": "guid-unranked-4", "GAME_TYPE": "duel", "RULESET": "default", "MAP": "dm_x", "RANKED": False,
            "PLAYERS": [{"steamid": "carol", "name": "Carol", "kills": 3, "deaths": 1, "score": 3},
                        {"steamid": "dave", "name": "Dave", "kills": 1, "deaths": 3, "score": 1}],
        }
        status, data = self.post_report(self.s_a, report4)
        self.assertEqual(status, 201, data)
        self.assertEqual(data["rating_updates"], [])
        status, prof = self.call("GET", "/api/v1/players/carol")
        duel_rating = next(r for r in prof["ratings"] if r["mode"] == "duel" and r["ruleset"] == "default")
        self.assertEqual(duel_rating["elo"], 998.5)
        self.assertEqual(duel_rating["matches"], 2)
        self.assertEqual(prof["stats"]["totals"]["matches"], 3)

        # missing guid / malformed signed report
        status, data = self.post_report(self.s_a, {"RANKED": True, "PLAYERS": []})
        self.assertEqual(status, 400, data)
        self.assertEqual(data["error"], "missing_match_guid")

    def test_05_profiles_and_leaderboards(self):
        status, prof = self.call("GET", "/api/v1/players/carol")
        self.assertEqual(status, 200, prof)
        self.assertEqual(prof["steamid"], "carol")
        self.assertEqual(prof["profile"]["name"], "Carol")  # most recently seen name (report4 used "Carol")
        names = [n["name"] for n in prof["names"]]
        self.assertEqual(len(names), len(set(names)))
        self.assertIn("Carol", names)
        self.assertIn("Carol2", names)
        self.assertIn("Carol", [n["name"] for n in prof["name_history"]])
        duel = next(r for r in prof["ratings"] if r["mode"] == "duel" and r["ruleset"] == "default")
        self.assertEqual(duel["mode"], "duel")
        self.assertEqual(duel["ruleset"], "default")
        self.assertEqual(duel["region"], "eu")
        self.assertEqual(duel["elo"], 998.5)
        self.assertEqual(duel["peak"], 1016.0)
        self.assertEqual(duel["wins"], 1)
        self.assertEqual(duel["losses"], 1)
        by_mode = {(s["mode"], s["ruleset"]): s for s in prof["stats"]["by_mode"]}
        self.assertEqual(by_mode[("duel", "default")]["kills"], 18)
        self.assertEqual(prof["stats"]["totals"]["matches"], 3)
        self.assertEqual(prof["stats"]["totals"]["wins"], 2)
        self.assertEqual(prof["stats"]["totals"]["losses"], 1)

        status, prof_d = self.call("GET", "/api/v1/players/dave")
        self.assertEqual(prof_d["ratings"][0]["elo"], 1001.5)
        self.assertEqual(prof_d["stats"]["totals"]["matches"], 3)

        status, data = self.call("GET", "/api/v1/players/does-not-exist")
        self.assertEqual(status, 404, data)
        status, data = self.call("GET", "/api/v1/players/" + "x" * 100)
        self.assertEqual(status, 400, data)

        status, lb = self.call("GET", "/api/v1/leaderboards?mode=duel&ruleset=default")
        self.assertEqual(status, 200, lb)
        entries = {e["steamid"]: e for e in lb["leaderboard"]}
        self.assertIn("carol", entries)
        self.assertIn("dave", entries)
        self.assertEqual(entries["carol"]["elo"], 998.5)
        self.assertEqual(entries["dave"]["elo"], 1001.5)
        self.assertEqual([e["steamid"] for e in lb["leaderboard"][:2]], ["dave", "carol"])
        self.assertEqual([e["rank"] for e in lb["leaderboard"]], list(range(1, len(lb["leaderboard"]) + 1)))
        self.assertEqual([e["name"] for e in lb["leaderboard"] if e["steamid"] == "carol"], ["Carol"])
        status, lb1 = self.call("GET", "/api/v1/leaderboards?mode=duel&ruleset=default&limit=1")
        self.assertEqual(lb1["count"], 1)
        status, lb2 = self.call("GET", "/api/v1/leaderboards?mode=2v2&ruleset=default&region=eu")
        self.assertEqual(lb2["count"], 4)
        self.assertEqual({e["elo"] for e in lb2["leaderboard"]}, {1016.0, 984.0})

    def test_06_attestation(self):
        status, cfg = self.call("GET", "/api/v1/attest/config")
        self.assertEqual(status, 200, cfg)
        self.assertTrue(cfg["policy_configured"])
        self.assertFalse(cfg["dev_accept_all"])
        self.assertEqual(cfg["required_keys"], ["exe", "cgame", "ui", "paks", "manifest"])

        status, data = self.call("POST", "/api/v1/attest/client", {"build": ALLOWED_HASHES, "nonce": "n-1"}, token=self.tokens["alice"])
        self.assertEqual(status, 200, data)
        self.assertTrue(data["ok"])
        self.assertTrue(data["token"].startswith("iva1."))
        self.assertEqual(data["steamid"], "alice")
        self.assertEqual(data["steamid"], "alice")
        self.assertEqual(data["build_digest"], build_digest(ALLOWED_HASHES))
        self.assertEqual(data["nonce"], "n-1")
        self.assertFalse(data["dev_mode"])
        token = data["token"]

        # verify accepted
        status, v = self.call("POST", "/api/v1/attest/verify", {"token": token, "steamid": "alice", "build_digest": build_digest(ALLOWED_HASHES)})
        self.assertEqual(status, 200, v)
        self.assertTrue(v["valid"])
        self.assertEqual(v["claims"]["steamid"], "alice")
        self.assertEqual(v["claims"]["build_digest"], build_digest(ALLOWED_HASHES))
        self.assertEqual(v["claims"]["nonce"], "n-1")
        self.assertIn("jti", v["claims"])
        self.assertIn("exp", v["claims"])
        self.assertGreater(v["claims"]["exp"], time.time())

        # bound claims enforced
        status, v = self.call("POST", "/api/v1/attest/verify", {"token": token, "steamid": "bob"})
        self.assertEqual(status, 403, v)
        status, v = self.call("POST", "/api/v1/attest/verify", {"token": token, "build_digest": "0" * 64})
        self.assertEqual(status, 403, v)
        # tampered signature denied
        tampered = token[:-2] + ("AA" if not token.endswith("AA") else "BB")
        status, v = self.call("POST", "/api/v1/attest/verify", {"token": tampered})
        self.assertEqual(status, 401, v)
        self.assertEqual(v["error"], "invalid_token")
        # session token is not an attestation token
        status, v = self.call("POST", "/api/v1/attest/verify", {"token": self.tokens["alice"]})
        self.assertEqual(status, 401, v)

        # nonce replay denied for unexpired attestation
        status, data = self.call("POST", "/api/v1/attest/client", {"build": ALLOWED_HASHES, "nonce": "n-1"}, token=self.tokens["alice"])
        self.assertEqual(status, 409, data)
        self.assertEqual(data["error"], "nonce_replayed")

        # disallowed build denied
        bad_build = dict(ALLOWED_HASHES)
        bad_build["exe"] = hashlib.sha256(b"tampered-exe").hexdigest()
        status, data = self.call("POST", "/api/v1/attest/client", {"build": bad_build, "nonce": "n-bad"}, token=self.tokens["alice"])
        self.assertEqual(status, 403, data)
        self.assertEqual(data["error"], "build_not_allowed")
        self.assertEqual(data["build_digest"], build_digest(bad_build))

        # incomplete build denied
        status, data = self.call("POST", "/api/v1/attest/client", {"build": {"exe": "aa"}}, token=self.tokens["alice"])
        self.assertEqual(status, 400, data)
        self.assertEqual(data["error"], "missing_build_hashes")

        # unauthenticated dev attestation binds whatever steamid is supplied (or null)
        status, data = self.call("POST", "/api/v1/attest/client", {"steamid": "bob", "build": ALLOWED_HASHES, "nonce": "n-bob"})
        self.assertEqual(status, 200, data)
        self.assertEqual(data["steamid"], "bob")
        status, v = self.call("POST", "/api/v1/attest/verify", {"token": data["token"]})
        self.assertEqual(status, 200, v)
        self.assertEqual(v["claims"]["steamid"], "bob")
        # bad session token on attest endpoint -> 401
        status, data = self.call("POST", "/api/v1/attest/client", {"build": ALLOWED_HASHES}, token="ivs1.bad.token")
        self.assertEqual(status, 401, data)

        # attestation events recorded in audit
        status, audit = self.admin("GET", "/api/v1/admin/audit?limit=50")
        self.assertEqual(status, 200, audit)
        self.assertTrue(any(a["action"] == "attest_client" for a in audit["audit"]))

    def test_07_plugins_manifest_signature_revoke(self):
        content = b"print('demo plugin v1')\n"
        payload = {
            "name": "demo", "version": "1.0.0", "content_b64": base64.b64encode(content).decode(),
            "filename": "demo.lua", "manifest": {"entry": "demo.lua", "api": 1},
        }
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", payload, key="wrong-key")
        self.assertEqual(status, 401, data)
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", payload)
        self.assertEqual(status, 201, data)
        plug = data["plugin"]
        sha = hashlib.sha256(content).hexdigest()
        self.assertEqual(plug["sha256"], sha)
        self.assertEqual(plug["size"], len(content))
        self.assertEqual(plug["algorithm"], "HMAC-SHA256")
        verify_key = data["verify_key"]
        expected_sig = hmac.new(bytes.fromhex(verify_key), f"demo|1.0.0|{sha}".encode(), hashlib.sha256).hexdigest()
        self.assertEqual(plug["signature"], expected_sig)
        self.assertEqual(plug["url"], "/api/v1/plugins/demo/1.0.0/download")

        # duplicate version, bad sha, bad base64 rejected
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", payload)
        self.assertEqual(status, 409, data)
        bad = dict(payload, version="1.0.1", sha256="0" * 64)
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", bad)
        self.assertEqual(status, 400, data)
        self.assertEqual(data["error"], "sha256_mismatch")
        bad2 = dict(payload, version="1.0.2", content_b64="!!!notbase64!!!")
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", bad2)
        self.assertEqual(status, 400, data)

        # second version (zip payload)
        zbytes = make_zip({"init.lua": "return 2\n", "lib/util.lua": "return {}\n"})
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", {
            "name": "demo", "version": "2.0.0", "content_b64": base64.b64encode(zbytes).decode(), "filename": "demo.zip",
        })
        self.assertEqual(status, 201, data)

        # public manifest with signature and verify key
        status, manifest = self.call("GET", "/api/v1/plugins/manifest")
        self.assertEqual(status, 200, manifest)
        self.assertEqual(manifest["signature_algorithm"], "HMAC-SHA256")
        self.assertEqual(manifest["verify_key"], verify_key)
        by_key = {(p["name"], p["version"]): p for p in manifest["plugins"]}
        self.assertIn(("demo", "1.0.0"), by_key)
        self.assertIn(("demo", "2.0.0"), by_key)
        entry = by_key[("demo", "1.0.0")]
        self.assertEqual(entry["signature"], expected_sig)
        self.assertFalse(entry["revoked"])
        self.assertNotIn("content", entry)
        self.assertEqual(manifest["revocations"], [])

        # metadata + download
        status, meta = self.call("GET", "/api/v1/plugins/demo/1.0.0")
        self.assertEqual(status, 200, meta)
        self.assertEqual(meta["plugin"]["signature"], expected_sig)
        status, raw, hdrs = self.call("GET", "/api/v1/plugins/demo/1.0.0/download", want_headers=True)
        self.assertEqual(status, 200)
        self.assertEqual(raw, content)
        self.assertEqual(hdrs.get("X-Content-SHA256"), sha)
        self.assertEqual(hdrs.get("Content-Type"), "application/octet-stream")
        status, data = self.call("GET", "/api/v1/plugins/demo/9.9.9")
        self.assertEqual(status, 404, data)
        status, data = self.call("GET", "/api/v1/plugins/demo/9.9.9/download")
        self.assertEqual(status, 404, data)

        # revoke 1.0.0 -> manifest + heartbeat revocations
        status, data = self.admin("POST", "/api/v1/admin/plugins/revoke", {"name": "demo", "version": "1.0.0", "reason": "security test"})
        self.assertEqual(status, 200, data)
        self.assertTrue(data["plugin"]["revoked"])
        status, data = self.admin("POST", "/api/v1/admin/plugins/revoke", {"name": "demo", "version": "9.9.9"})
        self.assertEqual(status, 404, data)
        status, manifest = self.call("GET", "/api/v1/plugins/manifest")
        revoked = [p for p in manifest["plugins"] if p["name"] == "demo" and p["version"] == "1.0.0"][0]
        self.assertTrue(revoked["revoked"])
        self.assertIn({"name": "demo", "version": "1.0.0"}, [{"name": r["name"], "version": r["version"]} for r in manifest["revocations"]])
        status, hb = self.call("POST", "/api/v1/servers/heartbeat", {"hostname": "eu-best"}, token=self.s_a["server_token"])
        self.assertEqual([{"name": r["name"], "version": r["version"]} for r in hb["plugins"]["revocations"]],
                         [{"name": "demo", "version": "1.0.0"}])
        self.assertEqual(hb["plugins_key"], verify_key)

        # agent-side verification helpers reject bad content/signature
        good_entry = dict(by_key[("demo", "2.0.0")])
        agent_mod.Agent.verify_plugin(good_entry, zbytes, verify_key)
        with self.assertRaises(agent_mod.AgentError):
            agent_mod.Agent.verify_plugin(good_entry, zbytes + b"x", verify_key)
        bad_entry = dict(good_entry, signature="00" * 32)
        with self.assertRaises(agent_mod.AgentError):
            agent_mod.Agent.verify_plugin(bad_entry, zbytes, verify_key)

    def test_08_agent_sidecar_end_to_end(self):
        # one-time code minted via admin API
        status, minted = self.admin("POST", "/api/v1/admin/bootstrap-codes", {"count": 1, "note": "agent-eu-1"})
        self.assertEqual(status, 201, minted)
        code1 = minted["codes"][0]
        self.assertTrue(code1.startswith("IVB-"))
        status, minted2 = self.admin("POST", "/api/v1/admin/bootstrap-codes", {"count": 1, "note": "agent-eu-2"})
        code2 = minted2["codes"][0]

        # publish plugins for the agent to install/rollback
        v1 = make_zip({"init.lua": "return 'sidecar v1'\n"})
        v2 = make_zip({"init.lua": "return 'sidecar v2'\n"})
        for ver, blob in (("1.0.0", v1), ("2.0.0", v2)):
            status, data = self.admin("POST", "/api/v1/admin/plugins/publish", {
                "name": "sidecar-demo", "version": ver, "content_b64": base64.b64encode(blob).decode(), "filename": "sidecar.zip",
            })
            self.assertEqual(status, 201, data)
        # a revoked plugin that must never install on a fresh agent
        status, data = self.admin("POST", "/api/v1/admin/plugins/publish", {
            "name": "blocked-demo", "version": "1.0.0", "content_b64": base64.b64encode(b"bad").decode(),
        })
        self.assertEqual(status, 201, data)
        status, data = self.admin("POST", "/api/v1/admin/plugins/revoke", {"name": "blocked-demo", "version": "1.0.0", "reason": "malware"})
        self.assertEqual(status, 200, data)

        agent_dir = self.tmp / "agent"
        state_file = agent_dir / "state" / "agent.json"
        rcon_spool = agent_dir / "spool" / "rcon_commands.log"
        report_spool = agent_dir / "spool" / "reports"
        plugin_dir = agent_dir / "plugins"
        cfg = {
            "server_url": self.base, "bootstrap_code": code1, "state_file": str(state_file),
            "hostname": "agent-eu-1", "name": "Agent EU 1", "public_ip": "10.0.0.5", "port": 27961, "region": "eu",
            "rulesets": ["default"], "modes": ["duel"], "build_hash": "agent-build-hash",
            "module_hashes": {"server.so": "abc", "cgame.so": "def"}, "plugin_version": "0.2.0",
            "map": "dm_agent", "players": 0, "max_players": 16, "load": 0.05, "ranked_enabled": True,
            "rcon_spool": str(rcon_spool), "report_spool_dir": str(report_spool), "plugin_dir": str(plugin_dir),
            "install_plugins": ["sidecar-demo@1.0.0"], "ack_state": "ready",
        }
        cfg_path = agent_dir / "agent.json"
        agent_dir.mkdir(parents=True, exist_ok=True)
        cfg_path.write_text(json.dumps(cfg, indent=2), encoding="utf-8")

        # first cycle: register + heartbeat + install plugin v1
        rc, out, stdout, stderr = self.run_agent(cfg_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        self.assertTrue(out["ok"])
        self.assertTrue(out["registered"])
        self.assertTrue(out["heartbeat"])
        inst = [a for a in out["plugins"] if a.get("action") == "installed"]
        self.assertEqual(len(inst), 1)
        self.assertEqual(inst[0]["version"], "1.0.0")
        state = json.loads(state_file.read_text(encoding="utf-8"))
        for k in ("server_id", "server_token", "report_key", "plugin_verify_key"):
            self.assertTrue(state.get(k))
        agent_id = state["server_id"]
        self.assertEqual(json.loads((plugin_dir / "sidecar-demo" / "manifest.json").read_text())["version"], "1.0.0")
        self.assertIn("sidecar v1", (plugin_dir / "sidecar-demo" / "files" / "init.lua").read_text())

        # directory exposes the agent's registered server profile
        status, d = self.call("GET", "/api/v1/servers?ruleset=default&region=eu")
        entry = next(s for s in d["servers"] if s["server_id"] == agent_id)
        self.assertEqual(entry["ip"], "10.0.0.5")
        self.assertEqual(entry["port"], 27961)
        self.assertEqual(entry["map"], "dm_agent")
        self.assertEqual(entry["plugin_version"], "0.2.0")

        # one-time code cannot be reused by a second agent
        bad_dir = self.tmp / "agent_bad"
        bad_state = bad_dir / "state.json"
        bad_cfg = dict(cfg, state_file=str(bad_state), hostname="agent-bad", bootstrap_code=code1,
                       rcon_spool=str(bad_dir / "rcon.log"), report_spool_dir=str(bad_dir / "reports"),
                       plugin_dir=str(bad_dir / "plugins"), install_plugins=[])
        bad_path = bad_dir / "agent_cfg.json"
        bad_dir.mkdir(parents=True, exist_ok=True)
        bad_path.write_text(json.dumps(bad_cfg), encoding="utf-8")
        rc, out, stdout, stderr = self.run_agent(bad_path)
        self.assertEqual(rc, 1, out)
        self.assertFalse(out["ok"])
        self.assertTrue(any("registration failed (401)" in e for e in out["errors"]), out)
        self.assertFalse(bad_state.exists())

        # second agent for RCON command-template test + revoked plugin install denial
        a2_dir = self.tmp / "agent2"
        marker = a2_dir / "rcon_marker.txt"
        a2_cfg = {
            "server_url": self.base, "bootstrap_code": code2, "state_file": str(a2_dir / "agent.json"),
            "hostname": "agent-eu-2", "public_ip": "10.0.0.6", "port": 27962, "region": "eu",
            "rulesets": ["default"], "modes": ["duel"], "map": "dm_agent2", "build_hash": "agent-build-2",
            "module_hashes": {"server.so": "abc"}, "plugin_version": "0.2.0", "players": 1, "load": 0.1,
            "ranked_enabled": True, "rcon_cmd": f'echo changelevel {{map}} {{match_id}} > "{marker}"',
            "rcon_spool": str(a2_dir / "rcon.log"), "report_spool_dir": str(a2_dir / "reports"),
            "plugin_dir": str(a2_dir / "plugins"), "install_plugins": ["blocked-demo@1.0.0"],
        }
        a2_path = a2_dir / "agent.json"
        a2_dir.mkdir(parents=True, exist_ok=True)
        a2_path.write_text(json.dumps(a2_cfg, indent=2), encoding="utf-8")
        rc, out, stdout, stderr = self.run_agent(a2_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        self.assertTrue(out["registered"])
        self.assertTrue(any(a.get("action") == "install_denied" and a.get("reason") == "revoked" for a in out["plugins"]), out["plugins"])
        self.assertFalse((a2_dir / "plugins" / "blocked-demo").exists())
        a2_state = json.loads((a2_dir / "agent.json").read_text(encoding="utf-8"))
        a2_id = a2_state["server_id"]

        # --- queue match for agent2 (grace vs heidi), lowest ping = agent2 server ---
        for sid, name in (("grace", "Grace"), ("heidi", "Heidi")):
            status, data = self.call("POST", "/api/v1/auth/steam", {"steamid": sid, "ticket": "dev", "name": name})
            self.assertEqual(status, 200, data)
            self.tokens[sid] = data["token"]
        # give the two players ratings so they pair with each other: fresh accounts both 1000
        status, q = self.call("POST", "/api/v1/queue/join", {
            "mode": "duel", "ruleset": "default", "ranked": True, "ping_samples": {a2_id: 12},
        }, token=self.tokens["grace"])
        self.assertEqual(q["state"], "waiting", q)
        status, q2 = self.call("POST", "/api/v1/queue/join", {
            "mode": "duel", "ruleset": "default", "ranked": True, "ping_samples": {a2_id: 14},
        }, token=self.tokens["heidi"])
        self.assertEqual(q2["state"], "matched", q2)
        m2_id = q2["match_id"]
        self.assertEqual(q2["assignment"]["server_id"], a2_id)
        self.assertEqual(q2["assignment"]["map"], "dm_agent2")

        # agent2 one cycle: executes rcon_cmd, writes spool log, acks
        rc, out, stdout, stderr = self.run_agent(a2_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        acks = [a for a in out["assignments"] if a.get("acked")]
        self.assertEqual(len(acks), 1, out)
        self.assertEqual(acks[0]["match_id"], m2_id)
        self.assertIn(f"changelevel dm_agent2 {m2_id}", marker.read_text(encoding="utf-8"))
        self.assertTrue(rcon_spool.exists() or (a2_dir / "rcon.log").exists())
        status, m2 = self.call("GET", f"/api/v1/matches/{m2_id}")
        self.assertEqual(m2["state"], "ready")
        self.assertEqual(m2["assignment"]["state"], "acked")
        status, qs = self.call("GET", "/api/v1/queue/status", token=self.tokens["grace"])
        self.assertEqual(qs["state"], "matched")
        self.assertEqual(qs["assignment"]["server_id"], a2_id)
        # second agent cycle is a no-op for the already acked assignment
        rc, out, stdout, stderr = self.run_agent(a2_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        self.assertEqual(out["assignments"], [])

        # --- queue match for agent1 (erin vs frank) ---
        for sid, name in (("erin", "Erin"), ("frank", "Frank")):
            status, data = self.call("POST", "/api/v1/auth/steam", {"steamid": sid, "ticket": "dev", "name": name})
            self.assertEqual(status, 200, data)
            self.tokens[sid] = data["token"]
        status, q = self.call("POST", "/api/v1/queue/join", {
            "mode": "duel", "ruleset": "default", "ranked": True, "ping_samples": {agent_id: 15},
        }, token=self.tokens["erin"])
        self.assertEqual(q["state"], "waiting", q)
        status, q2 = self.call("POST", "/api/v1/queue/join", {
            "mode": "duel", "ruleset": "default", "ranked": True, "ping_samples": {agent_id: 18},
        }, token=self.tokens["frank"])
        self.assertEqual(q2["state"], "matched", q2)
        m1_id = q2["match_id"]
        self.assertEqual(q2["assignment"]["server_id"], agent_id)
        self.assertEqual(q2["assignment"]["map"], "dm_agent")
        match_guid = q2["assignment"]["match_guid"]
        self.assertEqual(q2["assignment"]["teams"], [["erin"], ["frank"]])

        rc, out, stdout, stderr = self.run_agent(cfg_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        acks = [a for a in out["assignments"] if a.get("acked")]
        self.assertEqual(len(acks), 1, out)
        self.assertEqual(acks[0]["command"], "changelevel dm_agent")
        self.assertIn("changelevel dm_agent", rcon_spool.read_text(encoding="utf-8"))
        self.assertIn(m1_id, rcon_spool.read_text(encoding="utf-8"))
        status, m1 = self.call("GET", f"/api/v1/matches/{m1_id}")
        self.assertEqual(m1["state"], "ready")

        # --- report spool: offline retry keeps the file, then delivery completes the match ---
        report = {
            "MATCH_GUID": match_guid, "GAME_TYPE": "duel", "FACTORY": "base", "RULESET": "default",
            "MAP": "dm_agent", "RANKED": True, "REGION": "eu",
            "PLAYERS": [
                {"steamid": "erin", "name": "Erin", "team": "0", "kills": 11, "deaths": 4, "score": 11, "win": True},
                {"steamid": "frank", "name": "Frank", "team": "1", "kills": 4, "deaths": 11, "score": 4, "win": False},
            ],
        }
        report_file = agent_dir / "incoming_report.json"
        report_file.write_text(json.dumps(report), encoding="utf-8")
        proc = subprocess.run([sys.executable, str(AGENT), "--config", str(cfg_path), "--enqueue-report", str(report_file)],
                              cwd=str(ROOT), capture_output=True, text=True, timeout=30)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        queued = list(report_spool.glob("*.json"))
        self.assertEqual(len(queued), 1)

        # offline run (dead port): heartbeat + report fail, report stays in spool
        rc, out, stdout, stderr = self.run_agent(cfg_path, extra=["--url", "http://127.0.0.1:9"])
        self.assertEqual(rc, 1, out)
        self.assertFalse(out["ok"])
        self.assertEqual(len(list(report_spool.glob("*.json"))), 1)
        self.assertTrue(out["reports"]["retry"])

        # online run: report signed with report_key, accepted, match completed, Elo applied
        rc, out, stdout, stderr = self.run_agent(cfg_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        self.assertEqual(len(out["reports"]["accepted"]), 1, out)
        self.assertEqual(out["reports"]["accepted"][0]["match_id"], m1_id)
        self.assertEqual(list(report_spool.glob("*.json")), [])
        self.assertEqual(len(list((report_spool / "processed").glob("*.json"))), 1)
        status, m1 = self.call("GET", f"/api/v1/matches/{m1_id}")
        self.assertEqual(m1["state"], "completed")
        self.assertEqual(m1["rating_applied"], True)
        self.assertEqual(m1["winners"], ["erin"])
        status, prof = self.call("GET", "/api/v1/players/erin")
        self.assertEqual(prof["ratings"][0]["elo"], 1016.0)
        status, prof = self.call("GET", "/api/v1/players/frank")
        self.assertEqual(prof["ratings"][0]["elo"], 984.0)

        # --- plugin upgrade + revocation rollback ---
        cfg["install_plugins"] = ["sidecar-demo@2.0.0"]
        cfg_path.write_text(json.dumps(cfg, indent=2), encoding="utf-8")
        rc, out, stdout, stderr = self.run_agent(cfg_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        self.assertTrue(any(a.get("action") == "installed" and a.get("version") == "2.0.0" for a in out["plugins"]), out["plugins"])
        self.assertEqual(json.loads((plugin_dir / "sidecar-demo" / "manifest.json").read_text())["version"], "2.0.0")
        self.assertIn("sidecar v2", (plugin_dir / "sidecar-demo" / "files" / "init.lua").read_text())

        status, data = self.admin("POST", "/api/v1/admin/plugins/revoke", {"name": "sidecar-demo", "version": "2.0.0", "reason": "bad build"})
        self.assertEqual(status, 200, data)
        rc, out, stdout, stderr = self.run_agent(cfg_path)
        self.assertEqual(rc, 0, f"stdout={stdout}\nstderr={stderr}")
        rollbacks = [a for a in out["plugins"] if a.get("action") == "rolled_back"]
        self.assertEqual(len(rollbacks), 1, out["plugins"])
        self.assertEqual(rollbacks[0]["from"], "2.0.0")
        self.assertEqual(rollbacks[0]["to"], "1.0.0")
        self.assertEqual(json.loads((plugin_dir / "sidecar-demo" / "manifest.json").read_text())["version"], "1.0.0")
        self.assertIn("sidecar v1", (plugin_dir / "sidecar-demo" / "files" / "init.lua").read_text())

    def test_09_admin_audit_and_errors(self):
        status, data = self.admin("GET", "/api/v1/admin/audit?limit=100", key="nope")
        self.assertEqual(status, 401, data)
        status, data = self.call("GET", "/api/v1/admin/audit")
        self.assertEqual(status, 401, data)
        status, audit = self.admin("GET", "/api/v1/admin/audit?limit=200")
        self.assertEqual(status, 200, audit)
        actions = {a["action"] for a in audit["audit"]}
        for expected in ("server_register", "match_created", "assignment_ack", "match_report", "plugin_publish", "plugin_revoke", "bootstrap_codes_mint", "queue_join"):
            self.assertIn(expected, actions)
        # audit log is append-only JSON detail
        report_events = [a for a in audit["audit"] if a["action"] == "match_report"]
        self.assertTrue(all(isinstance(a["detail"], dict) for a in report_events))
        # health stats reflect state
        status, h = self.call("GET", "/api/v1/health")
        self.assertGreaterEqual(h["stats"]["matches"], 5)
        self.assertGreaterEqual(h["stats"]["servers"], 5)
        self.assertGreaterEqual(h["stats"]["players"], 6)
        # unsupported method
        status, data = self.call("DELETE", "/api/v1/health")
        self.assertIn(status, (404, 405))


if __name__ == "__main__":
    unittest.main(verbosity=2)
