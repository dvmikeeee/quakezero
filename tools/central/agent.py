#!/usr/bin/env python3
"""IRON VEIL server-side central sidecar agent (stdlib only).

Responsibilities:
  * register the game server with a one-time bootstrap code and persist credentials
  * heartbeat (hostname/ip/port/region/rulesets/build/module hashes/plugin version/map/players/load)
  * poll matchmaking assignments, run an RCON command template (or spool a changelevel line) and ack
  * watch a spool directory for match reports and POST them signed with HMAC-SHA256
    (offline-safe: reports stay in the spool until the backend accepts them)
  * verify (sha256 + HMAC signature), atomically install and roll back plugins

Example:
  python tools/central/agent.py --url http://127.0.0.1:8787 --bootstrap-code DEV-BOOTSTRAP \
      --hostname eu-1 --region eu --rulesets default --modes duel --port 27960 --once
"""
from __future__ import annotations

import argparse
import hashlib
import hmac
import io
import json
import os
import secrets
import shutil
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile
from collections import defaultdict
from pathlib import Path

AGENT_VERSION = "0.1.0-mvp"

DEFAULTS = {
    "server_url": "http://127.0.0.1:8787",
    "bootstrap_code": "DEV-BOOTSTRAP",
    "state_file": "",
    "hostname": "",
    "name": "",
    "public_ip": "127.0.0.1",
    "port": 27960,
    "region": "eu",
    "rulesets": ["default"],
    "modes": ["duel"],
    "build_hash": "dev-build",
    "module_hashes": {},
    "plugin_version": "0.1.0",
    "map": "ironveil",
    "players": 0,
    "max_players": 16,
    "load": 0.0,
    "ranked_enabled": True,
    "heartbeat_interval": 10.0,
    "ack_state": "ready",
    "rcon_cmd": "",
    "rcon_spool": "",
    "report_spool_dir": "",
    "plugin_dir": "",
    "install_plugins": [],
    "spool_dir": "",
    "http_timeout": 10.0,
}


class AgentError(Exception):
    pass


def http_request(method: str, url: str, body: bytes | dict | None = None, headers: dict | None = None,
                 timeout: float = 10.0) -> tuple[int, bytes, dict]:
    hdrs = dict(headers or {})
    data: bytes | None
    if body is None:
        data = None
    elif isinstance(body, (bytes, bytearray)):
        data = bytes(body)
    else:
        data = json.dumps(body, separators=(",", ":")).encode("utf-8")
        hdrs.setdefault("Content-Type", "application/json")
    req = urllib.request.Request(url, data=data, headers=hdrs, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, resp.read(), dict(resp.headers.items())
    except urllib.error.HTTPError as exc:
        try:
            raw = exc.read()
        except Exception:
            raw = b""
        return exc.code, raw, dict(exc.headers.items()) if exc.headers else {}


def parse_json(raw: bytes) -> dict | None:
    try:
        data = json.loads(raw.decode("utf-8"))
        return data if isinstance(data, dict) else None
    except Exception:
        return None


class Agent:
    def __init__(self, cfg: dict):
        c = dict(DEFAULTS)
        c.update({k: v for k, v in (cfg or {}).items() if v is not None})
        self.cfg = c
        if not c["state_file"]:
            c["state_file"] = str(Path.home() / ".ironveil" / "agent_state.json")
        self.state_file = Path(c["state_file"]).resolve()
        base = self.state_file.parent
        c["spool_dir"] = c["spool_dir"] or str(base / "spool")
        c["rcon_spool"] = c["rcon_spool"] or str(Path(c["spool_dir"]) / "rcon_commands.log")
        c["report_spool_dir"] = c["report_spool_dir"] or str(Path(c["spool_dir"]) / "reports")
        c["plugin_dir"] = c["plugin_dir"] or str(base / "plugins")
        if not c["hostname"]:
            c["hostname"] = socket.gethostname() or "ironveil-server"
        if isinstance(c["rulesets"], str):
            c["rulesets"] = [x.strip() for x in c["rulesets"].split(",") if x.strip()]
        if isinstance(c["modes"], str):
            c["modes"] = [x.strip() for x in c["modes"].split(",") if x.strip()]
        if isinstance(c["install_plugins"], str):
            c["install_plugins"] = [x.strip() for x in c["install_plugins"].split(",") if x.strip()]
        self.state = self.load_state()

    # -- state ------------------------------------------------------------------
    def load_state(self) -> dict:
        if self.state_file.exists():
            try:
                data = json.loads(self.state_file.read_text(encoding="utf-8"))
                if isinstance(data, dict):
                    data.setdefault("acked_assignments", [])
                    data.setdefault("plugins", {})
                    return data
            except Exception as exc:
                raise AgentError(f"state file {self.state_file} is unreadable: {exc}")
        return {"acked_assignments": [], "plugins": {}}

    def save_state(self) -> None:
        self.state_file.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.state_file.with_suffix(self.state_file.suffix + f".tmp{os.getpid()}")
        tmp.write_text(json.dumps(self.state, indent=2, sort_keys=True), encoding="utf-8")
        os.replace(tmp, self.state_file)

    # -- HTTP helpers ---------------------------------------------------------------
    def url(self, path: str) -> str:
        if path.startswith("http://") or path.startswith("https://"):
            return path
        return self.cfg["server_url"].rstrip("/") + "/" + path.lstrip("/")

    def _auth_headers(self, json_body: bool = True) -> dict:
        h = {"Authorization": "Bearer " + str(self.state.get("server_token") or ""), "User-Agent": f"ironveil-agent/{AGENT_VERSION}"}
        if json_body:
            h["Content-Type"] = "application/json"
        return h

    # -- profile / registration / heartbeat --------------------------------------------
    def profile_payload(self) -> dict:
        c = self.cfg
        players = c.get("players", 0)
        if isinstance(players, list):
            players = len(players)
        return {
            "hostname": c["hostname"],
            "name": c.get("name") or c["hostname"],
            "ip": c.get("public_ip") or "127.0.0.1",
            "port": int(c["port"]),
            "region": c["region"],
            "rulesets": list(c["rulesets"]),
            "modes": list(c["modes"]),
            "build_hash": c["build_hash"],
            "module_hashes": c.get("module_hashes") or {},
            "plugin_version": c["plugin_version"],
            "map": c["map"],
            "players": int(players),
            "max_players": int(c["max_players"]),
            "load": float(c["load"]),
            "ranked_enabled": bool(c["ranked_enabled"]),
        }

    def register(self) -> dict:
        payload = self.profile_payload()
        payload["bootstrap_code"] = self.cfg["bootstrap_code"]
        status, raw, _ = http_request("POST", self.url("/api/v1/servers/register"), payload,
                                      {"Content-Type": "application/json", "User-Agent": f"ironveil-agent/{AGENT_VERSION}"},
                                      timeout=float(self.cfg["http_timeout"]))
        data = parse_json(raw) or {}
        if status not in (200, 201) or not data.get("server_id"):
            raise AgentError(f"server registration failed ({status}): {data.get('error') or raw[:200]!r}")
        self.state.update({
            "server_id": data["server_id"],
            "server_token": data["server_token"],
            "report_key": data["report_key"],
            "plugin_verify_key": data.get("plugin_verify_key"),
            "server_url": self.cfg["server_url"],
            "registered_at": time.time(),
        })
        self.save_state()
        return data

    def heartbeat(self) -> dict:
        payload = self.profile_payload()
        status, raw, _ = http_request("POST", self.url("/api/v1/servers/heartbeat"), payload,
                                      self._auth_headers(), timeout=float(self.cfg["http_timeout"]))
        data = parse_json(raw) or {}
        if status != 200:
            raise AgentError(f"heartbeat failed ({status}): {data.get('error') or raw[:200]!r}")
        if data.get("plugins_key"):
            self.state["plugin_verify_key"] = data["plugins_key"]
        self.save_state()
        return data

    def fetch_assignments(self) -> list[dict]:
        status, raw, _ = http_request("GET", self.url("/api/v1/servers/assignments"), None, self._auth_headers(False),
                                      timeout=float(self.cfg["http_timeout"]))
        data = parse_json(raw) or {}
        if status != 200:
            raise AgentError(f"assignments poll failed ({status}): {data.get('error') or raw[:200]!r}")
        return list(data.get("assignments") or [])

    # -- assignments / RCON ---------------------------------------------------------------
    def _format_cmd(self, template: str, ctx: dict) -> str:
        class _Safe(defaultdict):
            def __missing__(self, key):  # type: ignore[override]
                return "{" + key + "}"
        return template.format_map(_Safe(str, ctx))

    def handle_assignment(self, asg: dict) -> dict:
        aid = asg.get("assignment_id") or ""
        if not aid:
            return {"assignment_id": None, "skipped": "missing assignment_id"}
        if aid in self.state.get("acked_assignments", []):
            return {"assignment_id": aid, "skipped": "already_acked"}
        ctx = {
            "map": asg.get("map") or self.cfg["map"],
            "match_id": asg.get("match_id") or "",
            "match_guid": asg.get("match_guid") or "",
            "server_id": asg.get("server_id") or self.state.get("server_id") or "",
            "assignment_id": aid,
            "mode": asg.get("mode") or "",
            "ruleset": asg.get("ruleset") or "",
            "teams": json.dumps(asg.get("teams") or []),
        }
        template = self.cfg.get("rcon_cmd") or "changelevel {map}"
        command = self._format_cmd(template, ctx)
        ts = time.time()
        record: dict = {"assignment_id": aid, "match_id": ctx["match_id"], "map": ctx["map"], "command": command, "ts": ts}
        spool = Path(self.cfg["rcon_spool"])
        spool.parent.mkdir(parents=True, exist_ok=True)
        with spool.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps({"ts": ts, "command": command, "assignment": asg}) + "\n")
        if self.cfg.get("rcon_cmd"):
            try:
                proc = subprocess.run(command, shell=True, capture_output=True, text=True, timeout=20)
                record.update({"returncode": proc.returncode, "stdout": proc.stdout[-500:], "stderr": proc.stderr[-500:]})
                record["executed"] = proc.returncode == 0
            except Exception as exc:
                record.update({"executed": False, "error": str(exc)})
        else:
            record["executed"] = "spooled"
        # ack to backend (idempotent server-side)
        status, raw, _ = http_request(
            "POST", self.url(f"/api/v1/servers/assignments/{aid}/ack"),
            {"match_id": ctx["match_id"], "ok": True, "state": self.cfg.get("ack_state", "ready")},
            self._auth_headers(), timeout=float(self.cfg["http_timeout"]),
        )
        data = parse_json(raw) or {}
        record["ack_status"] = status
        record["ack"] = data
        if status == 200 and data.get("ok"):
            acked = self.state.setdefault("acked_assignments", [])
            acked.append(aid)
            self.state["acked_assignments"] = acked[-500:]
            record["acked"] = True
            self.save_state()
        else:
            record["acked"] = False
            record["error"] = f"ack failed ({status}): {data.get('error') or raw[:200]!r}"
        return record

    # -- match reports spool ------------------------------------------------------------------
    def enqueue_report(self, path: str | Path) -> Path:
        src = Path(path)
        if not src.is_file():
            raise AgentError(f"report file not found: {src}")
        raw = src.read_bytes()
        json.loads(raw.decode("utf-8"))  # validate JSON before enqueueing
        spool = Path(self.cfg["report_spool_dir"])
        spool.mkdir(parents=True, exist_ok=True)
        name = f"{int(time.time() * 1000)}-{secrets.token_hex(4)}-{src.name}"
        dst = spool / (name if name.endswith(".json") else name + ".json")
        dst.write_bytes(raw)
        return dst

    def process_reports(self) -> dict:
        spool = Path(self.cfg["report_spool_dir"])
        processed_dir = spool / "processed"
        rejected_dir = spool / "rejected"
        spool.mkdir(parents=True, exist_ok=True)
        result: dict = {"accepted": [], "rejected": [], "retry": [], "errors": []}
        report_key = self.state.get("report_key")
        if not report_key:
            result["errors"].append("no report_key in state; register first")
            return result
        key_bytes = bytes.fromhex(report_key)
        for f in sorted(p for p in spool.iterdir() if p.is_file() and p.suffix == ".json"):
            raw = f.read_bytes()
            try:
                json.loads(raw.decode("utf-8"))
            except Exception as exc:
                rejected_dir.mkdir(parents=True, exist_ok=True)
                target = rejected_dir / f.name
                shutil.move(str(f), str(target))
                result["rejected"].append({"file": f.name, "error": f"invalid JSON: {exc}"})
                continue
            sig = hmac.new(key_bytes, raw, hashlib.sha256).hexdigest()
            headers = {
                "Authorization": "Bearer " + str(self.state.get("server_token") or ""),
                "Content-Type": "application/json",
                "X-Central-Server-Id": str(self.state.get("server_id") or ""),
                "X-Central-Signature": sig,
                "User-Agent": f"ironveil-agent/{AGENT_VERSION}",
            }
            try:
                status, resp_raw, _ = http_request("POST", self.url("/api/v1/matches/report"), raw, headers,
                                                   timeout=float(self.cfg["http_timeout"]))
            except Exception as exc:
                result["retry"].append({"file": f.name, "error": str(exc)})
                continue
            data = parse_json(resp_raw) or {}
            if status in (200, 201):
                processed_dir.mkdir(parents=True, exist_ok=True)
                shutil.move(str(f), str(processed_dir / f.name))
                result["accepted"].append({"file": f.name, "status": status, "match_id": data.get("match_id"),
                                           "duplicate": data.get("duplicate", False)})
            elif status in (408, 429) or status >= 500:
                result["retry"].append({"file": f.name, "status": status, "error": data.get("error") or resp_raw[:200].decode("utf-8", "replace")})
            else:
                rejected_dir.mkdir(parents=True, exist_ok=True)
                shutil.move(str(f), str(rejected_dir / f.name))
                result["rejected"].append({"file": f.name, "status": status, "error": data.get("error") or resp_raw[:200].decode("utf-8", "replace")})
        return result

    # -- plugins ----------------------------------------------------------------------------------
    def _fetch_plugin_bytes(self, entry: dict) -> bytes:
        url = entry.get("url")
        if not url:
            url = f"/api/v1/plugins/{entry['name']}/{entry['version']}/download"
        status, raw, _ = http_request("GET", self.url(url), None, {"User-Agent": f"ironveil-agent/{AGENT_VERSION}"},
                                      timeout=float(self.cfg["http_timeout"]))
        if status != 200:
            data = parse_json(raw) or {}
            raise AgentError(f"plugin download failed ({status}): {data.get('error') or raw[:120]!r}")
        return raw

    @staticmethod
    def verify_plugin(entry: dict, content: bytes, verify_key_hex: str) -> None:
        sha = hashlib.sha256(content).hexdigest()
        if sha != str(entry.get("sha256") or "").lower():
            raise AgentError(f"sha256 mismatch for {entry.get('name')}@{entry.get('version')}: got {sha}")
        if not verify_key_hex:
            raise AgentError("no plugin verify key available")
        signing_string = f"{entry['name']}|{entry['version']}|{sha}"
        expected = hmac.new(bytes.fromhex(verify_key_hex), signing_string.encode("utf-8"), hashlib.sha256).hexdigest()
        if not hmac.compare_digest(expected, str(entry.get("signature") or "").lower()):
            raise AgentError(f"invalid plugin signature for {entry['name']}@{entry['version']}")

    @staticmethod
    def _safe_extract_zip(content: bytes, dest: Path) -> list[str]:
        names = []
        with zipfile.ZipFile(io.BytesIO(content)) as zf:
            for info in zf.infolist():
                name = info.filename.replace("\\", "/")
                if name.startswith("/") or ".." in Path(name).parts or ":" in name:
                    raise AgentError(f"unsafe path in plugin archive: {info.filename}")
                target = (dest / name).resolve()
                if not str(target).startswith(str(dest.resolve())):
                    raise AgentError(f"unsafe path in plugin archive: {info.filename}")
            zf.extractall(dest)
            names = [i.filename for i in zf.infolist()]
        return names

    def install_plugin(self, entry: dict, verify_key_hex: str) -> dict:
        name, version = entry["name"], entry["version"]
        content = self._fetch_plugin_bytes(entry)
        self.verify_plugin(entry, content, verify_key_hex)
        root = Path(self.cfg["plugin_dir"])
        staging = root / ".staging" / f"{name}-{version}-{secrets.token_hex(4)}"
        current = root / name
        history_root = root / ".history" / name
        staging.mkdir(parents=True, exist_ok=True)
        (staging / "payload.bin").write_bytes(content)
        manifest = dict(entry)
        manifest["installed_at"] = time.time()
        manifest["agent_version"] = AGENT_VERSION
        (staging / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf-8")
        if content[:2] == b"PK":
            files_dir = staging / "files"
            files_dir.mkdir(exist_ok=True)
            manifest["files"] = self._safe_extract_zip(content, files_dir)
            (staging / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf-8")
        previous = self.state.get("plugins", {}).get(name)
        backup_path: Path | None = None
        try:
            if current.exists():
                history_root.mkdir(parents=True, exist_ok=True)
                backup_path = history_root / f"{previous.get('version', 'unknown') if previous else 'unknown'}-{int(time.time() * 1000)}"
                shutil.move(str(current), str(backup_path))
            parent = current.parent
            parent.mkdir(parents=True, exist_ok=True)
            os.replace(staging, current)
            # activation sanity check: installed manifest must match
            check = json.loads((current / "manifest.json").read_text(encoding="utf-8"))
            if check.get("sha256") != entry["sha256"] or check.get("version") != version:
                raise AgentError("post-install verification failed")
        except Exception:
            # rollback: remove partial install, restore backup
            try:
                if current.exists():
                    shutil.rmtree(current, ignore_errors=True)
                if backup_path is not None and backup_path.exists():
                    os.replace(backup_path, current)
            except Exception:
                pass
            raise
        history = list((previous or {}).get("history") or [])
        if backup_path is not None and previous:
            history.append({"version": previous.get("version"), "sha256": previous.get("sha256"), "path": str(backup_path)})
        self.state.setdefault("plugins", {})[name] = {
            "version": version, "sha256": entry["sha256"], "installed_at": time.time(), "history": history,
        }
        self.save_state()
        return {"action": "installed", "name": name, "version": version, "previous": previous.get("version") if previous else None,
                "path": str(current)}

    def rollback_plugin(self, name: str, reason: str = "manual") -> dict:
        root = Path(self.cfg["plugin_dir"])
        current = root / name
        info = (self.state.get("plugins") or {}).get(name)
        if not info:
            return {"action": "rollback_skipped", "name": name, "reason": "not installed"}
        old_version = info.get("version")
        history = list(info.get("history") or [])
        history_root = root / ".history" / name
        history_root.mkdir(parents=True, exist_ok=True)
        if history:
            prev = history.pop()
            backup = Path(prev["path"])
            if not backup.exists():
                return {"action": "rollback_failed", "name": name, "reason": f"backup missing: {backup}"}
            if current.exists():
                shutil.move(str(current), str(history_root / f"{old_version}-revoked-{int(time.time() * 1000)}"))
            os.replace(backup, current)
            self.state["plugins"][name] = {
                "version": prev.get("version"), "sha256": prev.get("sha256"), "installed_at": time.time(),
                "history": history, "rolled_back_from": old_version, "rolled_back_reason": reason,
            }
            self.save_state()
            return {"action": "rolled_back", "name": name, "from": old_version, "to": prev.get("version"), "reason": reason}
        # no previous version: disable/remove active plugin
        if current.exists():
            dest = history_root / f"{old_version}-revoked-{int(time.time() * 1000)}"
            shutil.move(str(current), str(dest))
        self.state["plugins"].pop(name, None)
        self.state.setdefault("disabled_plugins", {})[name] = {"version": old_version, "reason": reason, "ts": time.time()}
        self.save_state()
        return {"action": "disabled", "name": name, "from": old_version, "to": None, "reason": reason}

    def process_plugins(self, hb: dict) -> list[dict]:
        actions: list[dict] = []
        payload = hb.get("plugins") if isinstance(hb.get("plugins"), dict) else {}
        entries = payload.get("plugins") or []
        revocations = payload.get("revocations") or []
        verify_key = hb.get("plugins_key") or self.state.get("plugin_verify_key") or ""
        if verify_key:
            self.state["plugin_verify_key"] = verify_key
        for rev in revocations:
            name, version = rev.get("name"), rev.get("version")
            info = (self.state.get("plugins") or {}).get(name)
            if info and info.get("version") == version:
                try:
                    actions.append(self.rollback_plugin(name, f"revoked {version}: {rev.get('reason') or 'revoked'}"))
                except Exception as exc:
                    actions.append({"action": "rollback_failed", "name": name, "error": str(exc)})
        requested = self.cfg.get("install_plugins") or []
        if requested:
            by_name: dict[str, list[dict]] = {}
            for e in entries:
                by_name.setdefault(e.get("name"), []).append(e)
            for req in requested:
                if isinstance(req, dict):
                    name, version = req.get("name"), req.get("version")
                elif "@" in str(req):
                    name, version = str(req).split("@", 1)
                else:
                    name, version = str(req), None
                candidates = by_name.get(name) or []
                if version:
                    chosen = next((e for e in candidates if e.get("version") == version), None)
                else:
                    active = [e for e in candidates if not e.get("revoked")]
                    active.sort(key=lambda e: (e.get("created_at") or 0, e.get("version") or ""))
                    chosen = active[-1] if active else None
                if chosen is None:
                    actions.append({"action": "install_skipped", "name": name, "version": version, "reason": "not found in manifest"})
                    continue
                if chosen.get("revoked"):
                    actions.append({"action": "install_denied", "name": name, "version": chosen.get("version"), "reason": "revoked"})
                    continue
                installed = (self.state.get("plugins") or {}).get(name)
                if installed and installed.get("version") == chosen.get("version"):
                    continue
                try:
                    actions.append(self.install_plugin(chosen, verify_key))
                except Exception as exc:
                    actions.append({"action": "install_failed", "name": name, "version": chosen.get("version"), "error": str(exc)})
        return actions

    # -- main cycle ------------------------------------------------------------------------------------
    def run_once(self) -> dict:
        result: dict = {"ok": True, "ts": time.time(), "registered": False, "heartbeat": False,
                        "assignments": [], "reports": None, "plugins": [], "errors": []}
        hb: dict | None = None
        try:
            if not self.state.get("server_token"):
                self.register()
                result["registered"] = True
            hb = self.heartbeat()
            result["heartbeat"] = True
            result["server_id"] = hb.get("server_id") or self.state.get("server_id")
        except Exception as exc:
            result["errors"].append(str(exc))
        if hb is not None:
            try:
                result["plugins"] = self.process_plugins(hb)
            except Exception as exc:
                result["errors"].append(f"plugins: {exc}")
            assignments: dict[str, dict] = {}
            for a in hb.get("pending_assignments") or hb.get("assignments") or []:
                if a.get("assignment_id"):
                    assignments[a["assignment_id"]] = a
            try:
                for a in self.fetch_assignments():
                    if a.get("assignment_id"):
                        assignments[a["assignment_id"]] = a
            except Exception as exc:
                result["errors"].append(f"assignments poll: {exc}")
            for a in assignments.values():
                try:
                    rec = self.handle_assignment(a)
                    result["assignments"].append(rec)
                    if rec.get("error"):
                        result["errors"].append(rec["error"])
                except Exception as exc:
                    result["errors"].append(f"assignment {a.get('assignment_id')}: {exc}")
        # reports are attempted even when the heartbeat failed (offline retry from spool)
        if self.state.get("server_token") and self.state.get("report_key"):
            try:
                result["reports"] = self.process_reports()
                if result["reports"].get("errors"):
                    result["errors"].extend(result["reports"]["errors"])
            except Exception as exc:
                result["errors"].append(f"reports: {exc}")
        result["ok"] = not result["errors"]
        return result


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def load_agent_config(args: argparse.Namespace) -> dict:
    cfg: dict = {}
    if args.config:
        cfg.update(json.loads(Path(args.config).read_text(encoding="utf-8")))
    for key in ("url", "bootstrap_code", "state", "hostname", "name", "ip", "port", "region", "build_hash",
                "plugin_version", "map", "players", "rcon_cmd", "rcon_spool", "report_spool", "plugin_dir",
                "interval", "ack_state", "load", "max_players"):
        val = getattr(args, key, None)
        if val is not None:
            target = {"url": "server_url", "ip": "public_ip", "state": "state_file",
                      "report_spool": "report_spool_dir", "interval": "heartbeat_interval"}.get(key, key)
            cfg[target] = val
    if args.rulesets is not None:
        cfg["rulesets"] = args.rulesets
    if args.modes is not None:
        cfg["modes"] = args.modes
    if args.ranked is not None:
        cfg["ranked_enabled"] = args.ranked
    if args.install_plugin:
        cfg["install_plugins"] = list(args.install_plugin)
    return cfg


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description="IRON VEIL central sidecar agent")
    ap.add_argument("--config", help="JSON config file")
    ap.add_argument("--url", help="central backend base URL")
    ap.add_argument("--bootstrap-code", help="one-time server bootstrap code (first run only)")
    ap.add_argument("--state", help="state file (credentials, acked assignments, plugins)")
    ap.add_argument("--hostname")
    ap.add_argument("--name")
    ap.add_argument("--ip", help="public IP advertised to clients")
    ap.add_argument("--port", type=int)
    ap.add_argument("--region")
    ap.add_argument("--rulesets", help="comma separated rulesets (default: default)")
    ap.add_argument("--modes", help="comma separated modes (duel,2v2,tdm,...)")
    ap.add_argument("--build-hash")
    ap.add_argument("--plugin-version")
    ap.add_argument("--map")
    ap.add_argument("--players", type=int)
    ap.add_argument("--max-players", type=int)
    ap.add_argument("--load", type=float)
    ap.add_argument("--ranked", dest="ranked", action="store_true", default=None)
    ap.add_argument("--unranked", dest="ranked", action="store_false")
    ap.add_argument("--rcon-cmd", help="command template run on assignment; placeholders {map} {match_id} {server_id} {match_guid}")
    ap.add_argument("--rcon-spool", help="file where executed/queued RCON commands are logged")
    ap.add_argument("--report-spool", help="directory scanned for *.json match reports")
    ap.add_argument("--plugin-dir", help="plugin install root")
    ap.add_argument("--install-plugin", action="append", help="name or name@version to install from manifest (repeatable)")
    ap.add_argument("--ack-state", choices=["ready", "live", "started"], help="match state sent with assignment ack")
    ap.add_argument("--interval", type=float, help="heartbeat interval seconds (daemon mode)")
    ap.add_argument("--once", action="store_true", help="run one cycle and exit")
    ap.add_argument("--enqueue-report", help="copy a JSON report file into the report spool and exit")
    ap.add_argument("--rollback-plugin", help="roll back an installed plugin to its previous version and exit")
    ap.add_argument("--show-state", action="store_true", help="print sanitized state and exit")
    return ap


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        cfg = load_agent_config(args)
        agent = Agent(cfg)
    except Exception as exc:
        print(json.dumps({"ok": False, "error": str(exc)}))
        return 2
    if args.enqueue_report:
        try:
            dst = agent.enqueue_report(args.enqueue_report)
            print(json.dumps({"ok": True, "queued": str(dst)}))
            return 0
        except Exception as exc:
            print(json.dumps({"ok": False, "error": str(exc)}))
            return 2
    if args.rollback_plugin:
        res = agent.rollback_plugin(args.rollback_plugin, "manual")
        print(json.dumps({"ok": res.get("action") in ("rolled_back", "disabled"), "result": res}))
        return 0 if res.get("action") in ("rolled_back", "disabled") else 1
    if args.show_state:
        safe = json.loads(json.dumps(agent.state))
        for k in ("server_token", "report_key", "plugin_verify_key"):
            if safe.get(k):
                safe[k] = "***"
        print(json.dumps({"ok": True, "state_file": str(agent.state_file), "state": safe}, indent=2))
        return 0
    if args.once:
        res = agent.run_once()
        print(json.dumps(res, ensure_ascii=False))
        return 0 if res.get("ok") else 1
    interval = max(0.5, float(agent.cfg.get("heartbeat_interval") or 10.0))
    print(json.dumps({"ok": True, "msg": "agent daemon started", "interval": interval,
                      "state_file": str(agent.state_file)}), flush=True)
    while True:
        res = agent.run_once()
        print(json.dumps(res, ensure_ascii=False), flush=True)
        time.sleep(interval)


if __name__ == "__main__":
    raise SystemExit(main())
