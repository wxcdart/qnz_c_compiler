"""Immutable pass tickets on a trusted Git remote; no local refs are updated."""
import datetime as dt
import json
import os
import re
import subprocess

ID = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9._-]{0,63}\Z")
KEY = re.compile(r"[0-9a-f]{64}\Z")
OID = re.compile(rb"(?:[0-9a-f]{40}|[0-9a-f]{64})\Z")
TTL = dt.timedelta(days=21)
LIMIT = 8192


def ref_name(gate, digest):
    if not ID.fullmatch(gate) or ".." in gate or gate.endswith((".", ".lock")):
        raise ValueError("invalid gate name")
    if not KEY.fullmatch(digest):
        raise ValueError("invalid input digest")
    return f"refs/gatecache/{digest}/{gate}"


def utc_now():
    return dt.datetime.now(dt.timezone.utc).replace(microsecond=0)


def validate(obj, gate, digest, toolchain, now):
    expected = {"version", "status", "gate", "input_digest", "toolchain_id",
                "runner_id", "duration_ms", "timestamp", "counts"}
    if not isinstance(obj, dict) or set(obj) != expected:
        return None
    if (type(obj["version"]) is not int or obj["version"] != 1
            or obj["status"] != "pass" or obj["gate"] != gate
            or obj["input_digest"] != digest or obj["toolchain_id"] != toolchain):
        return None
    if (not isinstance(obj["runner_id"], str) or not ID.fullmatch(obj["runner_id"])
            or type(obj["duration_ms"]) is not int or not 0 <= obj["duration_ms"] <= 86_400_000
            or not isinstance(obj["timestamp"], str)
            or not re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z", obj["timestamp"])):
        return None
    if (not isinstance(obj["counts"], list) or len(obj["counts"]) > 8
            or not all(isinstance(x, str) and 0 < len(x) <= 256 and x.isprintable()
                       for x in obj["counts"])):
        return None
    try:
        date = dt.datetime.fromisoformat(obj["timestamp"][:-1] + "+00:00")
    except ValueError:
        return None
    return obj if now - TTL <= date <= now + dt.timedelta(minutes=2) else None


def unique_object(pairs):
    obj = dict(pairs)
    if len(obj) != len(pairs):
        raise ValueError("duplicate ticket field")
    return obj


class GitTickets:
    def __init__(self, root, remote="origin"):
        self.root = root
        self.remote = remote

    def git(self, *args, data=None):
        return subprocess.run(["git", "-c", "credential.interactive=false", *args],
                              cwd=self.root, input=data, capture_output=True, timeout=12,
                              check=True, env={**os.environ,
                                               "GIT_TERMINAL_PROMPT": "0"}).stdout

    def lookup(self, gate, digest, toolchain, *, now=None):
        ref = ref_name(gate, digest)
        try:
            fields = self.git("ls-remote", "--refs", "--exit-code", "--",
                              self.remote, ref).split()
            if len(fields) != 2 or fields[1] != ref.encode() or not OID.fullmatch(fields[0]):
                return None
            oid = fields[0].decode("ascii")
            self.git("fetch", "--no-write-fetch-head", "--no-tags", "--",
                     self.remote, ref)
            if not 0 < int(self.git("cat-file", "-s", oid)) <= LIMIT:
                return None
            raw = self.git("cat-file", "blob", oid)
            data = json.loads(raw, object_pairs_hook=unique_object)
            return validate(data, gate, digest, toolchain, now or utc_now())
        except (OSError, ValueError, RecursionError, subprocess.SubprocessError):
            return None

    def publish(self, gate, digest, toolchain, runner, duration_ms, counts, *, now=None):
        ref = ref_name(gate, digest)
        now = now or utc_now()
        obj = {"version": 1, "status": "pass", "gate": gate,
               "input_digest": digest, "toolchain_id": toolchain,
               "runner_id": runner, "duration_ms": duration_ms, "counts": counts,
               "timestamp": now.isoformat(timespec="seconds").replace("+00:00", "Z")}
        if not validate(obj, gate, digest, toolchain, now):
            return False
        encoded = json.dumps(obj, sort_keys=True, separators=(",", ":")).encode()
        if len(encoded) > LIMIT:
            return False
        try:
            oid = self.git("hash-object", "-w", "--stdin", data=encoded).strip()
            if not OID.fullmatch(oid):
                return False
            self.git("push", f"--force-with-lease={ref}:", "--", self.remote,
                     f"{oid.decode('ascii')}:{ref}")
            return True
        except (OSError, subprocess.SubprocessError):
            return False
