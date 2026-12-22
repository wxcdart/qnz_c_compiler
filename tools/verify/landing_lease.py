#!/usr/bin/env python3
"""Opt-in FIFO landing queue and fenced fast-forward for participating lanes."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import uuid

LOCK = "refs/locks/develop"
MAIN = "refs/heads/main"
OID = re.compile(r"[0-9a-f]{40}(?:[0-9a-f]{24})?\Z")
TOKEN = re.compile(r"[0-9a-f]{32}\Z")
LABEL = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9._-]{0,47}\Z")
MAX_TICKETS = 128
MAX_STATE = 65_536
MAX_LEASE = 1800
WAIT = 7200


class Refused(Exception):
    """No valid transition was established."""


def token():
    return uuid.uuid4().hex


def matches(pattern, value):
    return isinstance(value, str) and pattern.fullmatch(value) is not None


def validate(state):
    if not isinstance(state, dict) or set(state) != {"version", "generation", "queue", "lease"}:
        raise Refused("unrecognized queue state")
    if type(state["version"]) is not int or state["version"] != 1 or not matches(TOKEN, state["generation"]):
        raise Refused("unrecognized queue version or generation")
    queue = state["queue"]
    if not isinstance(queue, list) or len(queue) > MAX_TICKETS:
        raise Refused("invalid queue length")
    ids, lanes = set(), set()
    for entry in queue:
        if not isinstance(entry, dict) or set(entry) != {"id", "owner", "lane", "until"}:
            raise Refused("invalid queue entry")
        if (not matches(TOKEN, entry["id"]) or not matches(LABEL, entry["owner"])
                or not matches(LABEL, entry["lane"]) or type(entry["until"]) is not int
                or not 0 < entry["until"] < 2**40 or entry["id"] in ids or entry["lane"] in lanes):
            raise Refused("invalid or duplicate queue entry")
        ids.add(entry["id"])
        lanes.add(entry["lane"])
    lease = state["lease"]
    if lease is not None:
        if (not isinstance(lease, dict) or set(lease) != {"ticket", "fence", "until"}
                or not queue or lease["ticket"] != queue[0]["id"]
                or not matches(TOKEN, lease["fence"]) or type(lease["until"]) is not int
                or not 0 < lease["until"] <= queue[0]["until"]):
            raise Refused("invalid lease")


def unique_fields(pairs):
    obj = dict(pairs)
    if len(pairs) != len(obj):
        raise Refused("duplicate state field")
    return obj


class LandingQueue:
    def __init__(self, root, remote="origin", clock=time.time):
        if not matches(LABEL, remote):
            raise Refused("select a configured remote by name")
        self.root = root
        self.remote = remote
        self.clock = clock
        # A split fetch/push destination would make the observed state non-authoritative.
        read = self.git("remote", "get-url", "--all", remote).splitlines()
        write = self.git("remote", "get-url", "--push", "--all", remote).splitlines()
        if len(read) != 1 or read != write:
            raise Refused("remote must have exactly one identical fetch/push URL")

    def git(self, *args, data=None):
        try:
            return subprocess.run(["git", "-c", "credential.interactive=false", *args],
                                  cwd=self.root, input=data, capture_output=True,
                                  env={**os.environ, "GIT_TERMINAL_PROMPT": "0"},
                                  timeout=30, check=True).stdout
        except (OSError, subprocess.SubprocessError) as exc:
            raise Refused(f"Git {args[0]} did not confirm success; read current remote state") from exc

    def ref(self, name):
        out = self.git("ls-remote", "--refs", "--", self.remote, name).decode("ascii")
        if not out:
            return ""
        fields = out.split()
        if len(fields) != 2 or fields[1] != name or not matches(OID, fields[0]):
            raise Refused("malformed remote ref response")
        return fields[0]

    def read(self):
        oid = self.ref(LOCK)
        if not oid:
            return oid, {"version": 1, "generation": "0" * 32, "queue": [], "lease": None}
        self.git("fetch", "--no-tags", "--no-write-fetch-head", "--", self.remote, LOCK)
        size = self.git("cat-file", "-s", oid)
        if not size.strip().isdigit() or not 0 < int(size) <= MAX_STATE:
            raise Refused("invalid queue state size")
        try:
            state = json.loads(self.git("cat-file", "blob", oid), object_pairs_hook=unique_fields)
        except (ValueError, RecursionError) as exc:
            raise Refused("invalid queue state JSON") from exc
        validate(state)
        return oid, state

    def write(self, old, state, *, head=None, deadline=None):
        state["generation"] = token()  # Make even a release a non-no-op CAS update.
        validate(state)
        obj = json.dumps(state, sort_keys=True, separators=(",", ":")).encode()
        if len(obj) > MAX_STATE:
            raise Refused("queue state too large")
        new = self.git("hash-object", "-w", "--stdin", data=obj).strip().decode("ascii")
        if not matches(OID, new) or new == old:
            raise Refused("queue update could not be fenced")
        if deadline is not None and self.clock() >= deadline:
            raise Refused("lease expired before push")
        updates = [f"{new}:{LOCK}"]
        if head is not None:
            updates.append(f"{head}:{MAIN}")  # No force flag or +refspec for main.
        self.git("push", "--atomic", "--no-follow-tags", f"--force-with-lease={LOCK}:{old}",
                 "--", self.remote, *updates)

    @staticmethod
    def prune(state, now):
        lease = state["lease"]
        if lease is not None and lease["until"] <= now:
            state["lease"] = None
            # A crashed holder cannot stall the next lane. Only an explicit
            # retry before expiry keeps the ticket in the same FIFO position.
            del state["queue"][0]
        state["queue"] = [entry for entry in state["queue"] if entry["until"] > now]

    def enqueue(self, owner, lane, ticket):
        if not matches(LABEL, owner) or not matches(LABEL, lane) or not matches(TOKEN, ticket):
            raise Refused("invalid owner, lane or ticket")
        old, state = self.read()
        now = int(self.clock())
        self.prune(state, now)
        for i, entry in enumerate(state["queue"]):
            if entry["id"] == ticket and (entry["owner"], entry["lane"]) == (owner, lane):
                return {"ticket": ticket, "position": i + 1, "until": entry["until"]}
            if entry["id"] == ticket or entry["lane"] == lane:
                raise Refused("ticket or lane already queued under a different identity")
        if len(state["queue"]) >= MAX_TICKETS:
            raise Refused("queue full")
        state["queue"].append({"id": ticket, "owner": owner, "lane": lane, "until": now + WAIT})
        self.write(old, state)
        return {"ticket": ticket, "position": len(state["queue"]), "until": now + WAIT}

    def acquire(self, ticket, seconds):
        if type(seconds) is not int or not 10 <= seconds <= MAX_LEASE:
            raise Refused("lease duration must be between 10 and 1800 seconds")
        old, state = self.read()
        now = int(self.clock())
        self.prune(state, now)
        if not state["queue"] or state["queue"][0]["id"] != ticket:
            raise Refused("only the front ticket can acquire")
        if state["lease"] is not None:
            raise Refused("front ticket already holds a live lease")
        entry = state["queue"][0]
        entry["until"] = now + WAIT
        lease = {"ticket": ticket, "fence": token(), "until": now + seconds}
        state["lease"] = lease
        self.write(old, state, deadline=lease["until"])
        return lease

    def held(self, ticket, fence):
        old, state = self.read()
        lease = state["lease"]
        if (lease is None or lease["ticket"] != ticket or lease["fence"] != fence
                or self.clock() >= lease["until"]):
            raise Refused("lease absent, expired or held by a different attempt")
        return old, state, lease

    def renew(self, ticket, fence, seconds):
        if type(seconds) is not int or not 10 <= seconds <= MAX_LEASE:
            raise Refused("lease duration must be between 10 and 1800 seconds")
        old, state, lease = self.held(ticket, fence)
        deadline = lease["until"]
        now = int(self.clock())
        state["queue"][0]["until"] = now + WAIT
        lease["until"] = now + seconds
        self.write(old, state, deadline=deadline)
        return lease

    def release(self, ticket, fence, *, retry):
        old, state, lease = self.held(ticket, fence)
        state["lease"] = None
        if not retry:
            del state["queue"][0]
        self.write(old, state, deadline=lease["until"])
        return {"ticket": ticket, "retained": retry}

    def cancel(self, ticket):
        old, state = self.read()
        self.prune(state, int(self.clock()))
        if state["lease"] is not None and state["lease"]["ticket"] == ticket:
            raise Refused("release a live lease using its fence")
        kept = [entry for entry in state["queue"] if entry["id"] != ticket]
        if kept == state["queue"]:
            raise Refused("no matching waiting ticket")
        state["queue"] = kept
        self.write(old, state)
        return {"ticket": ticket, "cancelled": True}

    def land(self, ticket, fence, base, head):
        if not matches(OID, base) or not matches(OID, head) or base == head:
            raise Refused("provide distinct exact tested base and candidate commit IDs")
        if self.ref(MAIN) != base:
            raise Refused("main moved; rebase and regate under the same queue ticket")
        if self.git("cat-file", "-t", head).strip() != b"commit" or (
                self.git("cat-file", "-t", base).strip() != b"commit"):
            raise Refused("base and head must be commits")
        self.git("merge-base", "--is-ancestor", base, head)
        old, state, lease = self.held(ticket, fence)
        state["lease"] = None
        del state["queue"][0]
        self.write(old, state, head=head, deadline=lease["until"])
        return {"landed": head, "base": base, "ticket": ticket}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--enable", action="store_true", help="explicitly opt into remote writes")
    parser.add_argument("--remote", default="origin")
    subs = parser.add_subparsers(dest="op", required=True)
    subs.add_parser("status")
    subs.add_parser("new-id")
    for name in ("enqueue", "acquire", "renew", "release", "cancel", "land"):
        sub = subs.add_parser(name)
        sub.add_argument("ticket")
        if name == "enqueue":
            sub.add_argument("--owner", required=True)
            sub.add_argument("--lane", required=True)
        if name in ("acquire", "renew"):
            sub.add_argument("--seconds", type=int, default=300)
        if name in ("renew", "release", "land"):
            sub.add_argument("fence")
        if name == "release":
            sub.add_argument("--retry", action="store_true")
        if name == "land":
            sub.add_argument("--base", required=True)
            sub.add_argument("--head", required=True)
    args = vars(parser.parse_args(argv))
    op = args.pop("op")
    remote = args.pop("remote")
    enabled = args.pop("enable")
    if op == "new-id":
        print(token())
        return 0
    if op != "status" and not enabled:
        parser.error("remote writes require --enable and lane adoption")
    try:
        queue = LandingQueue(Path.cwd(), remote)
        if op == "status":
            oid, state = queue.read()
            result = {"oid": oid, **state}
        else:
            result = getattr(queue, op)(**args)
        print(json.dumps(result, sort_keys=True))
    except (Refused, UnicodeError) as exc:
        print(f"landing lease: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
