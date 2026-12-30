#!/usr/bin/env python3
"""Opt-in FIFO landing queue and fenced fast-forward for participating lanes.

Two transports carry the same atomic compare-and-swap: Git
(``push --atomic --force-with-lease``) and the GitHub API (GraphQL
``updateRefs`` fenced by ``beforeOid``). Queue state is a commit whose
tree holds ``state.json`` because ``updateRefs`` only accepts commit
targets; the legacy bare-blob state written by Sprint 1020 is still
read, and the first write on either transport converts it.
"""
import argparse
import base64
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import tempfile
import io
import time
import urllib.error
import urllib.request
import uuid

LOCK = "refs/locks/develop"
MAIN = "refs/heads/main"
ZERO = "0" * 40
OID = re.compile(r"[0-9a-f]{40}(?:[0-9a-f]{24})?\Z")
TOKEN = re.compile(r"[0-9a-f]{32}\Z")
LABEL = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9._-]{0,47}\Z")
SLUG = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+\Z")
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


def parse_state(raw):
    if not 0 < len(raw) <= MAX_STATE:
        raise Refused("invalid queue state size")
    try:
        state = json.loads(raw, object_pairs_hook=unique_fields)
    except (ValueError, RecursionError) as exc:
        raise Refused("invalid queue state JSON") from exc
    validate(state)
    return state


class GitHubApi:
    """Minimal GitHub REST/GraphQL client for one repository."""

    def __init__(self, repo, token_value, opener=None):
        if not matches(SLUG, repo) or not token_value:
            raise Refused("API transport needs an owner/repo slug and a token")
        self.repo = repo
        self.token = token_value
        self.opener = opener or urllib.request.build_opener(_NoRedirect())
        self._repo_id = None

    def request(self, method, path, payload=None):
        data = json.dumps(payload).encode() if payload is not None else None
        req = urllib.request.Request("https://api.github.com" + path, data=data, method=method)
        req.add_header("Accept", "application/vnd.github+json")
        req.add_header("X-GitHub-Api-Version", "2022-11-28")
        req.add_header("Authorization", "Bearer " + self.token)
        if data:
            req.add_header("Content-Type", "application/json")
        try:
            with self.opener.open(req, timeout=60) as resp:
                body = resp.read()
                return resp.status, json.loads(body) if body else {}
        except urllib.error.HTTPError as exc:
            body = exc.read()
            try:
                return exc.code, json.loads(body) if body else {}
            except ValueError:
                return exc.code, {}
        except (OSError, ValueError) as exc:
            raise Refused("GitHub API did not confirm success; read current remote state") from exc

    def call(self, method, path, payload=None, ok=(200, 201)):
        status, body = self.request(method, path, payload)
        if status not in ok or not isinstance(body, dict):
            raise Refused(f"GitHub API {method} {path} returned {status}; "
                          "read current remote state")
        return body

    def graphql(self, query, variables):
        body = self.call("POST", "/graphql", {"query": query, "variables": variables})
        if body.get("errors") or not isinstance(body.get("data"), dict):
            raise Refused("GitHub GraphQL update was rejected; read current remote state")
        return body["data"]

    def repo_id(self):
        if self._repo_id is None:
            owner, name = self.repo.split("/")
            data = self.graphql(
                "query($owner:String!,$name:String!)"
                "{repository(owner:$owner,name:$name){id}}",
                {"owner": owner, "name": name})
            self._repo_id = data["repository"]["id"]
        return self._repo_id

    def update_refs(self, updates):
        """One atomic multi-ref CAS; every beforeOid must still hold."""
        self.graphql(
            "mutation($input:UpdateRefsInput!)"
            "{updateRefs(input:$input){clientMutationId}}",
            {"input": {"repositoryId": self.repo_id(), "refUpdates": updates}})


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        raise Refused("GitHub API redirect refused")


class LandingQueue:
    def __init__(self, root, remote="origin", clock=time.time, api=None):
        if not matches(LABEL, remote):
            raise Refused("select a configured remote by name")
        self.root = root
        self.remote = remote
        self.clock = clock
        self.api = api
        self._legacy_blob = ""
        self._read_empty = True
        if api is None:
            # A split fetch/push destination would make the observed state non-authoritative.
            read = self.git("remote", "get-url", "--all", remote).splitlines()
            write = self.git("remote", "get-url", "--push", "--all", remote).splitlines()
            if len(read) != 1 or read != write:
                raise Refused("remote must have exactly one identical fetch/push URL")

    def git(self, *args, data=None, env=None):
        try:
            return subprocess.run(["git", "-c", "credential.interactive=false", *args],
                                  cwd=self.root, input=data, capture_output=True,
                                  env={**os.environ, "GIT_TERMINAL_PROMPT": "0", **(env or {})},
                                  timeout=30, check=True).stdout
        except (OSError, subprocess.SubprocessError) as exc:
            raise Refused(f"Git {args[0]} did not confirm success; read current remote state") from exc

    # -- remote state ----------------------------------------------------

    def ref(self, name):
        if self.api is not None:
            status, body = self.api.request(
                "GET", f"/repos/{self.api.repo}/git/refs/{name[5:]}")
            if status == 404:
                return ""
            if status != 200 or not isinstance(body, dict):
                raise Refused("malformed remote ref response")
            oid = body.get("object", {}).get("sha", "")
            if not matches(OID, oid):
                raise Refused("malformed remote ref response")
            return oid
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
        state = parse_state(self._state_bytes(oid))
        self._read_empty = not state["queue"] and state["lease"] is None
        return oid, state

    def _state_bytes(self, oid):
        if self.api is not None:
            return self._api_state_bytes(oid)
        self.git("fetch", "--no-tags", "--no-write-fetch-head", "--", self.remote, LOCK)
        kind = self.git("cat-file", "-t", oid).strip()
        if kind == b"commit":
            listing = self.git("ls-tree", oid, "--", "state.json").split()
            if len(listing) != 4 or listing[1] != b"blob":
                raise Refused("queue state commit has no state.json blob")
            oid = listing[2].decode("ascii")
            if not matches(OID, oid):
                raise Refused("malformed queue state blob id")
        elif kind != b"blob":
            raise Refused("queue state is neither a blob nor a state commit")
        size = self.git("cat-file", "-s", oid)
        if not size.strip().isdigit() or not 0 < int(size) <= MAX_STATE:
            raise Refused("invalid queue state size")
        return self.git("cat-file", "blob", oid)

    def _api_blob(self, oid):
        body = self.api.call("GET", f"/repos/{self.api.repo}/git/blobs/{oid}")
        if body.get("encoding") != "base64" or not isinstance(body.get("content"), str):
            raise Refused("malformed queue state blob")
        try:
            return base64.b64decode(body["content"], validate=False)
        except ValueError as exc:
            raise Refused("malformed queue state blob") from exc

    def _api_state_bytes(self, oid):
        status, body = self.api.request(
            "GET", f"/repos/{self.api.repo}/git/commits/{oid}")
        if status == 200 and isinstance(body, dict):
            tree = body.get("tree", {}).get("sha", "")
            if not matches(OID, tree):
                raise Refused("malformed queue state commit")
            listing = self.api.call(
                "GET", f"/repos/{self.api.repo}/git/trees/{tree}")
            for entry in listing.get("tree", []):
                if entry.get("path") == "state.json" and entry.get("type") == "blob":
                    return self._api_blob(entry["sha"])
            raise Refused("queue state commit has no state.json blob")
        self._legacy_blob = oid
        return self._api_blob(oid)  # legacy bare-blob state

    # -- remote writes ---------------------------------------------------

    def write(self, old, state, *, head=None, base=None, deadline=None):
        state["generation"] = token()  # Make even a release a non-no-op CAS update.
        validate(state)
        obj = json.dumps(state, sort_keys=True, separators=(",", ":")).encode()
        if len(obj) > MAX_STATE:
            raise Refused("queue state too large")
        if deadline is not None and self.clock() >= deadline:
            raise Refused("lease expired before push")
        if self.api is not None:
            self._api_write(old, obj, head=head, base=base, deadline=deadline)
        else:
            self._git_write(old, obj, head=head)

    def _git_write(self, old, obj, *, head):
        blob = self.git("hash-object", "-w", "--stdin", data=obj).strip().decode("ascii")
        tree = self.git("mktree", data=f"100644 blob {blob}\tstate.json\n".encode())
        tree = tree.strip().decode("ascii")
        ident = {"GIT_AUTHOR_NAME": "landing-lease", "GIT_AUTHOR_EMAIL": "lease@invalid",
                 "GIT_COMMITTER_NAME": "landing-lease", "GIT_COMMITTER_EMAIL": "lease@invalid"}
        new = self.git("commit-tree", tree, "-m", "landing queue state", env=ident)
        new = new.strip().decode("ascii")
        if not matches(OID, new) or new == old:
            raise Refused("queue update could not be fenced")
        updates = [f"{new}:{LOCK}"]
        if head is not None:
            updates.append(f"{head}:{MAIN}")  # No force flag or +refspec for main.
        self.git("push", "--atomic", "--no-follow-tags", f"--force-with-lease={LOCK}:{old}",
                 "--", self.remote, *updates)

    def _api_write(self, old, obj, *, head, base, deadline):
        repo = self.api.repo
        blob = self.api.call("POST", f"/repos/{repo}/git/blobs",
                             {"content": base64.b64encode(obj).decode(),
                              "encoding": "base64"})["sha"]
        tree = self.api.call("POST", f"/repos/{repo}/git/trees",
                             {"tree": [{"path": "state.json", "mode": "100644",
                                        "type": "blob", "sha": blob}]})["sha"]
        new = self.api.call("POST", f"/repos/{repo}/git/commits",
                            {"message": "landing queue state", "tree": tree,
                             "parents": []})["sha"]
        if not matches(OID, new) or new == old:
            raise Refused("queue update could not be fenced")
        before = old or ZERO
        if old and old == self._legacy_blob:
            # updateRefs fences on commits only, so a legacy blob lock
            # cannot be CAS-converted. From an empty queue the delete +
            # create-only update below loses at most a racing ticket,
            # which its owner re-enqueues; a live queue must convert
            # through the Git transport instead.
            if not self._read_empty or head is not None:
                raise Refused("legacy blob queue is live; convert it with "
                              "the Git transport before using the API")
            status, _body = self.api.request(
                "DELETE", f"/repos/{repo}/git/refs/locks/develop")
            if status != 204:
                raise Refused("legacy queue conversion was rejected; "
                              "read current remote state")
            before = ZERO
        updates = [{"name": LOCK, "beforeOid": before,
                    "afterOid": new, "force": True}]
        if head is not None:
            tip = self._api_upload(base, head)
            updates.append({"name": MAIN, "beforeOid": base,
                            "afterOid": tip, "force": False})
        if deadline is not None and self.clock() >= deadline:
            raise Refused("lease expired before push")
        self.api.update_refs(updates)

    def _api_upload(self, base, head):
        """Recreate base..head server-side, asserting every tree hash.

        The landed tip can differ from the local head (the API normalizes
        commit timestamps); its tree is identical to the tested tree.
        """
        repo = self.api.repo
        chain = self.git("rev-list", "--reverse", f"{base}..{head}").split()
        if not chain:
            raise Refused("candidate has no commits past the tested base")
        parent = base
        for raw in chain:
            commit = raw.decode("ascii")
            parents = self.git("rev-list", "--parents", "-n", "1", commit).split()
            if len(parents) != 2:
                raise Refused("API transport lands linear history only")
            local_parent = parents[1].decode("ascii")
            entries = []
            diff = self.git("diff-tree", "--no-commit-id", "--name-status",
                            "--no-renames", "-r", commit).decode()
            for line in diff.splitlines():
                fields = line.split("\t")
                status, path = fields[0], fields[-1]
                if status.startswith("D"):
                    entries.append({"path": path, "mode": "100644",
                                    "type": "blob", "sha": None})
                    continue
                listing = self.git("ls-tree", commit, "--", path).split()
                mode, kind = listing[0].decode(), listing[1].decode()
                if kind == "commit":  # gitlink: the entry carries its own id
                    entries.append({"path": path, "mode": mode, "type": "commit",
                                    "sha": listing[2].decode()})
                    continue
                content = self.git("show", f"{commit}:{path}")
                blob = self.api.call(
                    "POST", f"/repos/{repo}/git/blobs",
                    {"content": base64.b64encode(content).decode(),
                     "encoding": "base64"})["sha"]
                entries.append({"path": path, "mode": mode, "type": "blob",
                                "sha": blob})
            parent_tree = self.git("rev-parse", f"{local_parent}^{{tree}}")
            tree = self.api.call(
                "POST", f"/repos/{repo}/git/trees",
                {"base_tree": parent_tree.strip().decode("ascii"),
                 "tree": entries})["sha"]
            want = self.git("rev-parse", f"{commit}^{{tree}}").strip().decode("ascii")
            if tree != want:
                raise Refused("uploaded tree does not match the tested tree")
            meta = self.git("log", "-1", "--format=%an%x00%ae%x00%aI%x00%cn%x00%ce%x00%cI",
                            commit).decode().strip().split("\0")
            message = self.git("log", "-1", "--format=%B", commit).decode()
            parent = self.api.call(
                "POST", f"/repos/{repo}/git/commits",
                {"message": message, "tree": tree, "parents": [parent],
                 "author": {"name": meta[0], "email": meta[1], "date": meta[2]},
                 "committer": {"name": meta[3], "email": meta[4],
                               "date": meta[5]}})["sha"]
        return parent

    # -- queue operations --------------------------------------------------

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

    def verify_claims(self, base, head):
        """Fail closed: run the candidate tree's claims checker before
        any queue write or push (Sprint 1420; the 1414 slip landed
        because no pre-push claims check ran, hosted Claims caught it
        after the fact). Trees without the claim system skip."""
        listing = self.git("ls-tree", "-r", "--name-only", head, "--",
                           "tools/verify/check_claims.py",
                           "in-flight/README.md").decode().splitlines()
        if len(listing) != 2:
            return
        archive = self.git("archive", head)
        common = self.git("rev-parse", "--git-common-dir").decode().strip()
        git_dir = Path(common)
        if not git_dir.is_absolute():
            git_dir = (Path(self.root) / git_dir).resolve()
        with tempfile.TemporaryDirectory() as tmp:
            with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
                tar.extractall(tmp, filter="data")
            env = {**os.environ, "GIT_DIR": str(git_dir),
                   "GIT_WORK_TREE": tmp, "GIT_TERMINAL_PROMPT": "0"}
            try:
                out = subprocess.run(
                    [sys.executable,
                     str(Path(tmp) / "tools/verify/check_claims.py"),
                     "--root", tmp, "--range", f"{base}..{head}"],
                    capture_output=True, text=True, timeout=180, env=env)
            except (OSError, subprocess.SubprocessError) as exc:
                raise Refused(f"claims check did not run: {exc}") from exc
            if out.returncode != 0:
                tail = (out.stdout + out.stderr).strip().splitlines()[-5:]
                raise Refused("claims check failed before landing: "
                              + " | ".join(tail))

    def land(self, ticket, fence, base, head):
        if not matches(OID, base) or not matches(OID, head) or base == head:
            raise Refused("provide distinct exact tested base and candidate commit IDs")
        if self.ref(MAIN) != base:
            raise Refused("main moved; rebase and regate under the same queue ticket")
        if self.git("cat-file", "-t", head).strip() != b"commit" or (
                self.git("cat-file", "-t", base).strip() != b"commit"):
            raise Refused("base and head must be commits")
        self.git("merge-base", "--is-ancestor", base, head)
        self.verify_claims(base, head)
        old, state, lease = self.held(ticket, fence)
        state["lease"] = None
        del state["queue"][0]
        self.write(old, state, head=head, base=base, deadline=lease["until"])
        landed = head if self.api is None else self.ref(MAIN)
        return {"landed": landed, "base": base, "ticket": ticket}


def github_slug(root, remote):
    url = subprocess.run(["git", "remote", "get-url", remote], cwd=root,
                         capture_output=True, text=True, timeout=30)
    match = re.search(r"github\.com[:/]([^/]+/[^/]+?)(?:\.git)?\s*$", url.stdout)
    if url.returncode or not match:
        raise Refused("API transport needs --repo owner/name for a non-GitHub remote")
    return match.group(1)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--enable", action="store_true", help="explicitly opt into remote writes")
    parser.add_argument("--remote", default="origin")
    parser.add_argument("--transport", choices=("git", "api"), default="git")
    parser.add_argument("--repo", help="owner/name for the API transport")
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
    transport = args.pop("transport")
    repo = args.pop("repo")
    enabled = args.pop("enable")
    if op == "new-id":
        print(token())
        return 0
    if op != "status" and not enabled:
        parser.error("remote writes require --enable and lane adoption")
    try:
        api = None
        if transport == "api":
            secret = os.environ.get("ZC_GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
            api = GitHubApi(repo or github_slug(Path.cwd(), remote), secret)
        queue = LandingQueue(Path.cwd(), remote, api=api)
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
